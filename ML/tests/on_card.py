"""The only test that uses the real graphics card: about two minutes, and nothing of it is kept. It is not a training.

    python tests/on_card.py [runs/<name>/net.pt]

How long every part of a step takes and how much memory it needs, with the networks of the real run; forty steps in half precision with
finite numbers; the same answers on the card as on the processor. Refuses to start while another program computes on the card, and
never takes more memory than was free."""
import subprocess
import sys
import time
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import corpus, exams, filter, songs  # noqa: E402
from zt_ml.intent import IntentNet, loss_of  # noqa: E402
from zt_ml.train_intent import LENGTHS, Songs, card_is_free  # noqa: E402

free, how = card_is_free(3.2)
if not free:
    sys.exit(f"the graphics card is in use ({how}): not now")
torch.set_num_threads(1)
begin = time.perf_counter()
room, total = torch.cuda.mem_get_info()
torch.cuda.set_per_process_memory_fraction(min(1.0, 0.85 * room / total))
print(f"card: {how}")
gen, bank = torch.Generator("cuda").manual_seed(1), corpus.Bank("cuda")


def clock():
    torch.cuda.synchronize()
    return time.perf_counter()


for studio in (False, True):
    torch.manual_seed(1)
    net = IntentNet(128, 4, 4, causal=not studio).to("cuda")
    opt = torch.optim.AdamW(net.parameters(), lr=1e-3, fused=True)
    scaler = torch.amp.GradScaler("cuda")
    print("studio" if studio else "live", f"network, {sum(p.numel() for p in net.parameters())} weights")
    for notes in ((16384, 32768, 49152) if not studio else (32768,)):
        source, took, seen, losses = Songs(notes, gen, "cuda", studio, bank, 0.65, 4), torch.zeros(4), 0, []
        torch.cuda.reset_peak_memory_stats()
        try:
            for k in range(3 + 10):
                t0 = clock()
                x = source.next()
                t1 = clock()
                with torch.autocast("cuda", dtype=torch.float16):
                    loss = loss_of(net, x)[0]
                t2 = clock()
                opt.zero_grad(set_to_none=True)
                scaler.scale(loss).backward()
                t3 = clock()
                scaler.unscale_(opt)
                torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
                scaler.step(opt)
                scaler.update()
                t4 = clock()
                losses.append(loss.item())
                if k >= 3:                                                       # the first ones prepare the card
                    took += torch.tensor([t1 - t0, t2 - t1, t3 - t2, t4 - t3])
                    seen += x["y"].numel()
        except torch.cuda.OutOfMemoryError:
            print(f"  {notes} stretches in a step do not fit")
            torch.cuda.empty_cache()
            break
        # The exact filter by itself, on the last songs.
        ask = [x[k] for k in ("y", "dur", "steady", "count", "mask", "minor", "bold", "heard", "seconds")]
        t0 = clock()
        for _ in range(3):
            filter.listen(*ask, causal=not studio, split=x["split"])
        exact = (clock() - t0) / 3
        ms = took / 10 * 1e3
        print(f"  {notes} stretches in a step: songs {ms[0]:.0f} ms, forward {ms[1]:.0f} (exact filter {1e3 * exact:.0f}), backward {ms[2]:.0f}, update {ms[3]:.0f}; "
              f"{seen / took.sum() / 1e3:.0f} thousand stretches a second; {torch.cuda.max_memory_reserved() / 2 ** 30:.1f} GB; loss {losses[0]:.3f} -> {losses[-1]:.3f}")
        assert all(v == v and v < 1e3 for v in losses), losses
        assert all(torch.isfinite(p).all() for p in net.parameters())
        torch.cuda.empty_cache()
    del net, opt
    torch.cuda.empty_cache()

# The same answers as on the processor, where the plug-in's numbers come from (32 bits).
path = sys.argv[1] if len(sys.argv) > 1 else None
nets = [exams.network(path, d) if path else IntentNet(64, 3).eval().to(d) for d in ("cpu", "cuda")]
filter.HALF = set()                                                             # 32 bits, as in the exams
if path is None:
    nets[1].load_state_dict(nets[0].state_dict())
x = songs.make(24, 96, torch.Generator().manual_seed(5), "cpu", bank=corpus.Bank(exam=True), real=1.0)
x.pop("split")
(n1, p1, c1), (n2, p2, c2) = (exams.read(net, x) for net in nets)
asked = (x["label"] >= 0)
same = (n1.gather(-1, p1.argmax(-1, keepdim=True)) == n2.gather(-1, p2.argmax(-1, keepdim=True)))[..., 0][asked].float().mean().item()
print(f"card against processor: the same note in {same:.2%} of {int(asked.sum())} questions; calm differs by {(c1 - c2).abs().max().item():.1e} at most")
assert same > 0.995
print(f"{time.perf_counter() - begin:.0f} seconds in all; memory in use now: "
      + subprocess.run(["nvidia-smi", "--query-gpu=memory.used", "--format=csv,noheader"], capture_output=True, text=True, timeout=30).stdout.strip())
