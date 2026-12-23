"""Trains an intent network within a time budget. Everything is made on the training device; the bank of real melodies (5 MB) is read once.

    python -m zt_ml.train_intent --name intent-live --minutes 25                 the real run, on the graphics card
    python -m zt_ml.train_intent --name intent-studio --studio --minutes 20
    python -m zt_ml.train_intent --name try --device cpu --minutes 5 --d 64 --layers 2 --notes 5376 --pool data/a.pt

Why it is fast (docs/NEURAL_DESIGN.md section 6): a song is a few hundred stretches, not millions of samples; songs, singers
and the exact experts are computed in big batches on the card, each of them once, and serve several steps; every stretch
is tried several times at the head for one pass of the transformer; the learning rate follows the clock, so the run ends
annealed whatever the speed of the card.

Safe on a computer that is also used for other things: waits while another program computes on the card (--wait), saves
every two minutes and goes on from there after a power cut, stops at the end of a step when ML/runs/stop exists, and
never touches another program.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import sys
import time
from pathlib import Path

import torch

from . import corpus, songs
from .intent import IntentNet, loss_of

RUNS = Path(__file__).resolve().parents[1] / "runs"
LENGTHS = ((20, 0.35), (64, 0.25), (192, 0.40))   # stretches in a song, share of the stretches: beginnings, verses, songs


def card_is_free(need_gb):
    """Nobody else is computing on the card and there is room. Reads nvidia-smi, changes nothing."""
    ask = lambda q: subprocess.run(["nvidia-smi", f"--query-{q}", "--format=csv,noheader,nounits"], capture_output=True, text=True, timeout=30).stdout
    try:
        free = float(ask("gpu=memory.free").split()[0]) / 1024
        load = float(ask("gpu=utilization.gpu").split()[0])
    except (OSError, IndexError, ValueError, subprocess.TimeoutExpired):
        return True, "nvidia-smi does not answer"
    return free >= need_gb and load < 35, f"{free:.1f} GB free, {load:.0f} % busy"


def wait_for_card(need_gb, patient):
    calm = 0
    while calm < 3:                                                              # three quiet looks in a row, ten seconds apart
        free, how = card_is_free(need_gb)
        calm = calm + 1 if free else 0
        if not free and not patient:
            sys.exit(f"the graphics card is in use ({how}); add --wait to start when it is free")
        print(f"card: {how}{'' if free else ', waiting'}", flush=True)
        time.sleep(10 if free else 60)


class Songs:
    """An endless stream of batches of about `notes` stretches. Songs are made `ahead` batches at a time: the exact experts
    walk along the song one stretch after the other, which costs the same for 200 songs or for 2000."""

    def __init__(self, notes, gen, device, studio, ahead, bank, real):
        self.notes, self.gen, self.device, self.studio, self.ahead, self.bank, self.real = notes, gen, device, studio, ahead, bank, real
        self.store, self.turn = [], 0

    def next(self):
        if not self.store:
            shares = [s for _, s in LENGTHS]
            u, k = (self.turn * 0.618033988749895) % 1.0, 0                      # golden ratio: the shares come out even over time
            while k < len(LENGTHS) - 1 and u >= sum(shares[:k + 1]):
                k += 1
            self.turn += 1
            length = LENGTHS[k][0]
            size = max(1, self.notes // length)
            note, x = songs.make(size * self.ahead, length, self.gen, self.device, unknown=0.0, tries=0 if self.studio else 3, studio=self.studio, bank=self.bank, real=self.real)
            self.store = [(note[i:i + size], {n: v[i:i + size] for n, v in x.items()}) for i in range(0, size * self.ahead, size)]
        return self.store.pop()


class Pool:
    """Songs made before, for short runs on the processor."""

    def __init__(self, paths, notes, gen):
        self.parts, self.notes, self.gen, self.turn = [torch.load(p, weights_only=True) for p in paths], notes, gen, 0

    def next(self):
        note, x = self.parts[self.turn % len(self.parts)]
        self.turn += 1
        k = torch.randint(0, len(note), (max(1, self.notes // note.shape[1]),), generator=self.gen)
        return note[k], {n: v[k].float() if v.dtype == torch.float16 else v[k] for n, v in x.items()}


def make_pool(path, wanted, length, seed, studio):
    gen, parts = torch.Generator().manual_seed(seed), []
    while sum(len(p[0]) for p in parts) < wanted:
        note, x = songs.make(128, length, gen, "cpu", unknown=0.0, studio=studio)
        parts.append((note, {k: v.half() if v.dtype == torch.float32 else v for k, v in x.items()}))
    torch.save((torch.cat([p[0] for p in parts]), {k: torch.cat([p[1][k] for p in parts]) for k in parts[0][1]}), path)


@torch.no_grad()
def examine(net, exam):
    """Cross-entropy and share of time on the right note, on songs kept aside."""
    net.eval()
    out = [loss_of(net, note, x) for note, x in exam]
    net.train()
    return sum(o[0].item() for o in out) / len(out), sum(o[1].item() for o in out) / len(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--name", required=True)
    ap.add_argument("--minutes", type=float, default=25, help="of training: waiting and time before a power cut do not count twice")
    ap.add_argument("--device", default="cuda")
    ap.add_argument("--studio", action="store_true", help="reads the whole take, forwards and backwards")
    ap.add_argument("--d", type=int, default=128)
    ap.add_argument("--layers", type=int, default=4)
    ap.add_argument("--heads", type=int, default=4)
    ap.add_argument("--notes", type=int, default=49152, help="stretches in a step")
    ap.add_argument("--ahead", type=int, default=6, help="steps served by one batch of songs")
    ap.add_argument("--rate", type=float, default=2e-3)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--wait", action="store_true", help="start when the graphics card is free")
    ap.add_argument("--fresh", action="store_true", help="forget an interrupted run with this name")
    ap.add_argument("--real", type=float, default=0.65, help="share of real melodies (ML/data/melodies.npz, made by build_corpus.py)")
    ap.add_argument("--pool", default="", help="processor: files with songs made before")
    ap.add_argument("--make-pool", type=int, default=0, help="write the file --pool with this many songs of --length, and stop")
    ap.add_argument("--length", type=int, default=112)
    a = ap.parse_args()
    if a.device == "cpu":
        torch.set_num_threads(1)
    if a.make_pool:
        return make_pool(a.pool, a.make_pool, a.length, a.seed, a.studio)
    cuda = a.device.startswith("cuda")
    if cuda:
        os.environ.setdefault("PYTORCH_CUDA_ALLOC_CONF", "max_split_size_mb:256")
        wait_for_card(3.2, a.wait)
    torch.manual_seed(a.seed)
    gen = torch.Generator(a.device).manual_seed(a.seed)
    net = IntentNet(a.d, a.layers, a.heads, causal=not a.studio).to(a.device)
    mean = IntentNet(a.d, a.layers, a.heads, causal=not a.studio).to(a.device)
    mean.load_state_dict(net.state_dict())
    decay = [p for p in net.parameters() if p.dim() > 1]
    rest = [p for p in net.parameters() if p.dim() <= 1]
    opt = torch.optim.AdamW([{"params": decay, "weight_decay": 0.02}, {"params": rest, "weight_decay": 0.0}], lr=a.rate, betas=(0.9, 0.98), fused=cuda)
    scaler = torch.amp.GradScaler("cuda", enabled=cuda)
    run = RUNS / a.name
    run.mkdir(parents=True, exist_ok=True)
    state, step, seen, spent = run / "state.pt", 0, 0, 0.0
    if state.exists() and not a.fresh:
        z = torch.load(state, map_location=a.device, weights_only=True)
        if z["config"] == net.config:
            net.load_state_dict(z["net"]), mean.load_state_dict(z["mean"]), opt.load_state_dict(z["opt"]), scaler.load_state_dict(z["scaler"])
            step, seen, spent = z["step"], z["seen"], z["spent"]
            gen.manual_seed(a.seed + 1 + step)                                   # other songs than those already heard
            print(f"goes on from step {step}, {spent / 60:.1f} minutes", flush=True)
    bank = corpus.Bank(a.device) if a.real > 0 and not a.pool else None           # stops here if the bank is not there
    source = Pool(a.pool.split(","), a.notes, gen) if a.pool else Songs(a.notes, gen, a.device, a.studio, a.ahead, bank, a.real)
    aside = torch.Generator(a.device).manual_seed(777)
    sizes = ((20, 512), (64, 128), (192, 48)) if cuda else ((20, 64), (64, 24))
    held = corpus.Bank(a.device, exam=True) if corpus.BANK.exists() else None     # real tunes no network has seen
    exam = [songs.make(n, length, aside, a.device, unknown=0.0, studio=a.studio, bank=held, real=1.0) for length, n in sizes]
    start = examine(mean, exam)
    text = open(run / "log.txt", "a", encoding="utf-8")

    def say(line):
        try:
            print(line, flush=True)
        except OSError:                                                          # the window that was showing it is gone: go on
            pass
        text.write(line + "\n"), text.flush()
    say(f"{a.name}: {sum(p.numel() for p in net.parameters())} weights, {a.minutes:g} minutes; before training: cross-entropy {start[0]:.4f}, right {start[1]:.4f}")

    def save(name, done):
        z = {"config": net.config, "net": net.state_dict(), "mean": mean.state_dict(), "opt": opt.state_dict(), "scaler": scaler.state_dict(), "step": step, "seen": seen, "spent": spent}
        if done:
            z = {"config": net.config, "weights": mean.state_dict(), "steps": step, "notes": seen, "minutes": spent / 60}
        torch.save(z, run / (name + ".part"))
        os.replace(run / (name + ".part"), run / name)                           # never a half-written file

    budget, clock, told, kept, sums, count = 60 * a.minutes, time.perf_counter(), spent, spent, torch.zeros(2, device=a.device), 0
    first = (spent, seen)
    while spent < budget and not (RUNS / "stop").exists():
        now = spent / budget
        rate = a.rate * min(1.0, (step + 1) / 200) * (0.01 + 0.99 * 0.5 * (1 + math.cos(math.pi * now)))
        for g in opt.param_groups:
            g["lr"] = rate
        note, x = source.next()
        with torch.autocast("cuda", dtype=torch.float16, enabled=cuda):
            loss, right = loss_of(net, note, x)
        opt.zero_grad(set_to_none=True)
        scaler.scale(loss).backward()
        scaler.unscale_(opt)
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        scaler.step(opt)
        scaler.update()
        step, seen, count = step + 1, seen + note.numel(), count + 1
        with torch.no_grad():
            keep = min(0.998, (step + 1) / (step + 20))
            torch._foreach_lerp_(list(mean.parameters()), list(net.parameters()), 1 - keep)
            sums += torch.stack([loss.detach().float(), right.float()])
        tick = time.perf_counter()
        spent, clock = spent + tick - clock, tick
        if spent - told > min(60.0, budget / 10) or step == 50:
            told = spent
            c, r = (sums / count).tolist()                                       # waits for the card: only now and then
            e, q = examine(mean, exam)
            sums.zero_()
            count = 0
            pace = (seen - first[1]) / max(spent - first[0], 1e-6)
            say(f"{spent / 60:5.1f} min  step {step:6d}  {seen / 1e6:8.1f} M stretches ({pace / 1e6:.2f} M/s)  train {c:.4f} {r:.4f}  kept aside {e:.4f} {q:.4f}"
                + (f"  {torch.cuda.max_memory_allocated() / 2 ** 30:.1f} GB" if cuda else ""))
            clock = time.perf_counter()                                          # the examination is not training time
        if spent - kept > 120:
            kept = spent
            save("state.pt", False)
            clock = time.perf_counter()
    save("net.pt", True)
    save("state.pt", False)
    e, q = examine(mean, exam)
    say(f"done: {spent / 60:.1f} minutes, {step} steps, {seen / 1e6:.0f} M stretches (about {seen / 2.6 / 3600:.0f} hours of singing); kept aside {start[0]:.4f} -> {e:.4f}, right {start[1]:.4f} -> {q:.4f}")
    (run / "config.json").write_text(json.dumps(vars(a) | {"steps": step, "stretches": seen, "right": q, "cross_entropy": e}, indent=1))


if __name__ == "__main__":
    main()
