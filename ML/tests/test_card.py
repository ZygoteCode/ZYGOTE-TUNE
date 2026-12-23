"""The training step on a graphics card that is only imagined: every tensor on the right device, every kind of number where it
belongs, without touching the card (it may be busy). Then the same step in half precision on the processor, with real numbers."""
import os
import sys
from pathlib import Path

os.environ["CUDA_VISIBLE_DEVICES"] = ""
import torch  # noqa: E402
from torch._subclasses.fake_tensor import FakeTensorMode  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import corpus, filter, hearing, songs, steps  # noqa: E402
from zt_ml.intent import IntentNet, loss_of  # noqa: E402

torch.set_num_threads(1)
bank = corpus.Bank("cpu")
real = {k: v for k, v in vars(bank).items() if isinstance(v, torch.Tensor)}
tables = hearing.copies(torch.device("cpu"))
with FakeTensorMode(allow_non_fake_inputs=True):                                 # one card for both: constants are kept from the first use
    there = lambda t: torch.empty(t.shape, dtype=t.dtype, device="cuda")
    imagined = tuple(there(t) for t in tables)
    for k, v in real.items():
        setattr(bank, k, there(v))
    bank.device, copies, hearing.copies = "cuda", hearing.copies, lambda device: imagined
    for studio in (False, True):
        x = songs.make(8, 32, None, "cuda", studio=studio, bank=bank)
        wrong = {k: str(v.device) for k, v in x.items() if k != "split" and v.device.type != "cuda"}
        assert not wrong, wrong
        with torch.device("cuda"):
            net = IntentNet(32, 2, 4, causal=not studio)
        with torch.autocast("cuda", dtype=torch.float16):
            loss, ce, right = loss_of(net, x)
        assert loss.dtype == torch.float32 and loss.device.type == "cuda"
        loss.backward()
        bad = [n for n, p in net.named_parameters() if p.grad is None or p.grad.dtype != torch.float32 or p.grad.device.type != "cuda"]
        assert not bad, bad
        print("studio" if studio else "live", "step on an imagined card: every tensor in its place")
for k, v in real.items():
    setattr(bank, k, v)
bank.device = "cpu"
hearing.copies = copies
gen = torch.Generator().manual_seed(3)
x = songs.make(8, 96, gen, "cpu", bank=bank)
torch.manual_seed(1)
net = IntentNet(32, 2, 4)
with torch.no_grad():
    for p in net.parameters():
        p.add_(0.05 * torch.randn_like(p))
full = loss_of(net, x)[0]
with torch.autocast("cpu", dtype=torch.bfloat16):
    half = loss_of(net, x)[0]
half.backward()
print(f"loss in full precision {full.item():.5f}, blocks in half precision {half.item():.5f}")
# The large tables of the filter as the card computes them, in 16 bits, against 64: what the network reads, and the first belief.
x = songs.make(24, 96, gen, "cpu", bank=bank)
f = lambda k: x[k].double() if x[k].is_floating_point() else x[k]
ask = lambda t: filter.listen(*(t(f(k)) for k in ("y", "dur", "steady", "count", "mask", "minor", "bold", "heard", "seconds")))
exact = ask(lambda v: v)
filter.HALF = {"cuda", "cpu"}
rough = ask(lambda v: v.float() if v.is_floating_point() else v)
filter.HALF = {"cuda"}
inside, free = torch.arange(96)[None] < x["count"][:, None], x["mask"].all(1)
for name, a, b in zip(("stretches", "beliefs", "questions", "expected", "key", "kinds", "singer", "calm"), exact, rough):
    d = (a - b.double()).abs()
    if a.shape[-1] == 17:                                                        # the notes that count
        d = d * (a > a.amax(-1, keepdim=True) - 5)
    none, some = d[free][inside[free]].mean().item(), d[~free][inside[~free]].mean().item()
    print(f"  16 bits, {name:9s} differ on average by {none:.5f} with no key set, {some:.5f} with one")
    # With a key 32 states stand for all, and a rounding may put one next to another: as good, but not the same.
    assert none < 0.004 and some < (0.03 if a.shape[-1] == 17 else 0.004), name
