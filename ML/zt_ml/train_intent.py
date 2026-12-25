"""Trains an intent network within a time budget. Everything is made on the training device; the bank of real melodies (5 MB) and
the copies of how the planner hears (2 MB) are read once.

    python -m zt_ml.train_intent --name intent-live --unset 1 --stretches 20 --start weights/intent-live.ztn     the real run, on the graphics card (run_all.py)
    python -m zt_ml.train_intent --name intent-studio --studio --unset 0.5 --stretches 45 --start weights/intent-studio.ztn
    python -m zt_ml.train_intent --name try --device cpu --minutes 5 --d 64 --layers 3 --notes 1152

Why it is fast (docs/NEURAL_DESIGN.md section 6): a song is a few hundred stretches, not millions of samples; songs, singers and
hearing are a few hundred operations for a batch of any size; the exact parts have no loop over the song and their gradient is
written by hand where it counts; the learning rate follows the clock, so the run ends annealed whatever the speed of the card.

Safe on a computer that is also used for other things: waits while another program computes on the card (--wait), saves
every two minutes and goes on from there after a power cut, goes back to the last good state if a number stops being one, stops at
the end of a step when ML/runs/stop exists, and never touches another program.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import random
import subprocess
import sys
import time
from pathlib import Path

import torch

from . import corpus, songs
from .filter import listen
from .intent import IntentNet, loss_of

RUNS = Path(__file__).resolve().parents[1] / "runs"
SMALLEST = 24576                                   # stretches in a step on the card: with fewer a network that was good gets worse (25 December 2026)
LENGTHS = ((32, 0.20), (128, 0.30), (512, 0.50))   # stretches in a song, share of the stretches: beginnings, verses, songs (what the plug-in remembers)
SHORTER = ((32, 0.25), (96, 0.30), (256, 0.45))    # for short runs on the processor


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
    """An endless stream of batches of about `notes` stretches, with what the exact filter says of them. Songs and filter are most of the work of a step and
    need no gradient: the last KEPT batches wait in the memory of the computer, every step takes one of them at random, and a new one is made every `again`
    steps. A network this small, which sees tens of thousands of songs, does not learn them by heart."""

    KEPT = 40

    def __init__(self, notes, gen, device, studio, bank, real, tries, lengths=LENGTHS, again=6, unset=0.35):
        self.notes, self.gen, self.device, self.studio, self.bank, self.real, self.tries, self.lengths, self.turn = notes, gen, device, studio, bank, real, tries, lengths, 0
        self.again, self.unset, self.waiting, self.step, self.lot = again, unset, [], 0, random.Random(1)

    def next(self):
        if len(self.waiting) < 8 or self.step % self.again == 0:
            self.waiting = self.waiting[-self.KEPT + 1:] + [self.move(self.fresh(), "cpu")]
        self.step += 1
        return self.move(self.lot.choice(self.waiting), self.device)

    @staticmethod
    def move(x, device):
        """To the card and back; numbers of the filter in half precision while they wait."""
        if not str(device).startswith("cuda") and not any(torch.is_tensor(v) and v.is_cuda for v in x.values()):
            return x
        def one(v, exact):
            if not torch.is_tensor(v):
                return v
            if device == "cpu":
                v = v.half() if exact and v.is_floating_point() else v
                return v.cpu().pin_memory()
            v = v.to(device, non_blocking=True)
            return v.float() if exact and v.is_floating_point() else v
        return {k: tuple(one(u, True) for u in v) if k == "exact" else one(v, False) for k, v in x.items()}

    def fresh(self):
        u, k = (self.turn * 0.618033988749895) % 1.0, 0                          # golden ratio: the shares come out even over time
        while k < len(self.lengths) - 1 and u >= sum(s for _, s in self.lengths[:k + 1]):
            k += 1
        self.turn += 1
        length = self.lengths[k][0]
        x = songs.make(max(1, self.notes // length), length, self.gen, self.device, studio=self.studio, tries=self.tries, bank=self.bank, real=self.real, unset=self.unset)
        x["exact"] = listen(*(x[k] for k in ("y", "dur", "steady", "count", "mask", "minor", "bold", "heard", "seconds")), causal=not self.studio, split=x["split"])
        return x


def room(net, a, source, say):
    """The number of stretches in a step that goes through the card fastest without filling it: a few steps of each, a quarter of a minute."""
    whole = torch.cuda.mem_get_info()[0] + torch.cuda.memory_reserved()          # what is free, and what this program holds already
    best, fastest = 8192, 0.0
    for notes in (16384, 24576, 32768, 40960, 49152, 65536):
        source.notes, source.waiting = notes, []
        try:
            torch.cuda.empty_cache()
            torch.cuda.reset_peak_memory_stats()
            for k in range(8 + 2 * source.again):                                # the first ones to begin with; then two new ones, and the rest again
                if k == 8:
                    torch.cuda.synchronize()
                    begin, seen = time.perf_counter(), 0
                x = source.next()
                with torch.autocast("cuda", dtype=torch.float16):
                    loss = loss_of(net, x, a.help_rounds)[0]
                loss.backward()
                net.zero_grad(set_to_none=True)
                seen = seen + x["y"].numel() if k >= 8 else 0
            torch.cuda.synchronize()
            pace, used = seen / (time.perf_counter() - begin), torch.cuda.max_memory_reserved()
        except torch.cuda.OutOfMemoryError:
            say(f"  {notes} stretches in a step do not fit")
            net.zero_grad(set_to_none=True)
            break
        say(f"  {notes} stretches in a step: {pace / 1e3:.0f} k/s, {used / 2 ** 30:.1f} of {whole / 2 ** 30:.1f} GB")
        if pace > 1.03 * fastest and used < 0.90 * whole:                        # beyond that Windows moves memory out of the card, and everything slows down
            best, fastest = notes, pace
    torch.cuda.empty_cache()
    source.notes, source.turn, source.waiting = best, 0, []
    return source.notes


@torch.no_grad()
def examine(net, exam):
    """Cross-entropy and share of the time on the right note, on songs kept aside."""
    net.eval()
    out = [loss_of(net, x) for x in exam]
    net.train()
    return sum(o[1].item() for o in out) / len(out), sum(o[2].item() for o in out) / len(out)


def sound(net):
    """Every weight is a number."""
    return bool(torch.stack([p.detach().abs().amax() for p in net.parameters()]).amax().isfinite())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--name", required=True)
    ap.add_argument("--minutes", type=float, default=25, help="of training: waiting and time before a power cut do not count twice")
    ap.add_argument("--stretches", type=float, default=0, help="instead of --minutes: this many millions of stretches. Whoever else uses the card makes it longer, not worse")
    ap.add_argument("--steps", type=int, default=0, help="instead of --minutes: this many steps (to compare networks on a busy computer)")
    ap.add_argument("--device", default="cuda")
    ap.add_argument("--studio", action="store_true", help="reads the whole take, forwards and backwards")
    ap.add_argument("--d", type=int, default=128)
    ap.add_argument("--layers", type=int, default=4)
    ap.add_argument("--heads", type=int, default=4)
    ap.add_argument("--notes", type=int, default=0, help="stretches in a step; 0: what suits the card best")
    ap.add_argument("--tries", type=int, default=4, help="questions for each of them")
    ap.add_argument("--again", type=int, default=6, help="how often every batch is used")
    ap.add_argument("--unset", type=float, default=0.35, help="share of songs for which nobody set a key")
    ap.add_argument("--rate", type=float, default=3e-3)
    ap.add_argument("--help-rounds", type=float, default=0.25, help="weight of what every round believes of the stretches themselves")
    ap.add_argument("--start", help="begin from the weights of this network (runs/<name>/net.pt, or a file for the plug-in), not from nothing")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--wait", action="store_true", help="start when the graphics card is free")
    ap.add_argument("--fresh", action="store_true", help="forget an interrupted run with this name")
    ap.add_argument("--modern", type=float, default=0.35, help="share of modern music among the real melodies")
    ap.add_argument("--real", type=float, default=0.65, help="share of real melodies (ML/data/melodies.npz, made by build_corpus.py)")
    a = ap.parse_args()
    if a.device == "cpu":
        torch.set_num_threads(1)
    cuda = a.device.startswith("cuda")
    if cuda:
        wait_for_card(3.2, a.wait)
        free, total = torch.cuda.mem_get_info()
        torch.cuda.set_per_process_memory_fraction(min(1.0, 0.92 * free / total))  # beyond what is free Windows would move other programs' memory
    torch.manual_seed(a.seed)
    gen = torch.Generator(a.device).manual_seed(a.seed)
    net, mean = (IntentNet(a.d, a.layers, a.heads, causal=not a.studio).to(a.device) for _ in range(2))
    if a.start:
        from . import export
        before = export.read(a.start) if a.start.endswith(".ztn") else None
        z = dict(config=before.config, weights=before.state_dict()) if before else torch.load(a.start, map_location=a.device, weights_only=True)
        if z["config"] != net.config:
            sys.exit(f"{a.start}: another kind of network")
        net.load_state_dict(z["weights"])
    mean.load_state_dict(net.state_dict())
    decay, rest = [p for p in net.parameters() if p.dim() > 1], [p for p in net.parameters() if p.dim() <= 1]
    opt = torch.optim.AdamW([{"params": decay, "weight_decay": 0.02}, {"params": rest, "weight_decay": 0.0}], lr=a.rate, betas=(0.9, 0.97), fused=cuda)
    scaler = torch.amp.GradScaler("cuda", enabled=cuda)
    run = RUNS / a.name
    run.mkdir(parents=True, exist_ok=True)
    state, step, seen, spent, calmer = run / "state.pt", 0, 0, 0.0, 1.0
    config = net.config | {"seed": a.seed, "notes": a.notes, "rate": a.rate} | ({"start": a.start} if a.start else {})

    def load():
        z = torch.load(state, map_location=a.device, weights_only=True)
        net.load_state_dict(z["net"]), mean.load_state_dict(z["mean"]), opt.load_state_dict(z["opt"]), scaler.load_state_dict(z["scaler"])
        return z["step"], z["seen"], z["spent"]
    if a.fresh:
        state.unlink(missing_ok=True)
    elif state.exists() and torch.load(state, map_location="cpu", weights_only=True)["config"] == config:
        step, seen, spent = load()
        gen.manual_seed(a.seed + 1000 + step)                                    # other songs than those already heard
        print(f"goes on from step {step}, {spent / 60:.1f} minutes", flush=True)
    bank = corpus.Bank(a.device, share=a.modern) if a.real > 0 else None                          # stops here if the bank is not there
    source = Songs(a.notes or 1152, gen, a.device, a.studio, bank, a.real, a.tries, LENGTHS if cuda else SHORTER, a.again, a.unset)
    aside = torch.Generator(a.device).manual_seed(777)
    held = corpus.Bank(a.device, exam=True) if corpus.BANK.exists() else None     # real tunes no network has seen
    exam = [songs.make(n, length, aside, a.device, studio=a.studio, bank=held, real=1.0, unset=a.unset) for length, n in (((32, 768), (128, 192), (512, 48)) if cuda else ((32, 96), (96, 32), (256, 12)))]
    for x in exam:
        x["exact"] = listen(*(x[k] for k in ("y", "dur", "steady", "count", "mask", "minor", "bold", "heard", "seconds")), causal=not a.studio, split=x["split"])
    start = examine(mean, exam)
    text = open(run / "log.txt", "a", encoding="utf-8")

    def say(line):
        try:
            print(line, flush=True)
        except OSError:                                                          # the window that was showing it is gone: go on
            pass
        text.write(line + "\n"), text.flush()
    say(f"{a.name}: {sum(p.numel() for p in net.parameters())} weights, {f'{a.stretches:g} million stretches' if a.stretches else f'{a.minutes:g} minutes'}; before training: cross-entropy {start[0]:.4f}, right {start[1]:.4f}")
    while cuda and not a.notes:
        size = room(net, a, source, say)
        if size >= SMALLEST or not a.wait:
            say(f"  {size} it is")
            break
        say("  somebody else is on the card: steps this small would teach little. Waiting")
        wait_for_card(4.5, True)

    def save(name, done):
        z = {"config": config, "net": net.state_dict(), "mean": mean.state_dict(), "opt": opt.state_dict(), "scaler": scaler.state_dict(), "step": step, "seen": seen, "spent": spent}
        if done:
            # use: whether it has learned songs with a key set, and with none; elsewhere the plug-in does without it
            z = {"config": net.config, "weights": mean.state_dict(), "steps": step, "notes": seen, "minutes": spent / 60, "use": [a.unset < 1, a.unset > 0]}
        torch.save(z, run / (name + ".part"))
        os.replace(run / (name + ".part"), run / name)                           # never a half-written file

    done = lambda: step / a.steps if a.steps else seen / (1e6 * a.stretches) if a.stretches else spent / (60 * a.minutes)
    clock, told, kept, sums, count = time.perf_counter(), spent, spent, torch.zeros(3, device=a.device), 0
    first, weights, means = (spent, seen), list(net.parameters()), list(mean.parameters())
    if not state.exists():
        save("state.pt", False)
    clock = time.perf_counter()
    while done() < 1 and not (RUNS / "stop").exists():
        now = done()
        rate = calmer * a.rate * min(1.0, (step + 1) / 200) * (0.01 + 0.99 * 0.5 * (1 + math.cos(math.pi * min(now, 1.0))))
        for g in opt.param_groups:
            g["lr"] = rate
        x = source.next()
        with torch.autocast("cuda", dtype=torch.float16, enabled=cuda):
            loss, ce, right = loss_of(net, x, a.help_rounds)
        opt.zero_grad(set_to_none=True)
        scaler.scale(loss).backward()
        scaler.unscale_(opt)
        norm = torch.nn.utils.clip_grad_norm_(weights, 1.0)
        if not cuda and not norm.isfinite():
            raise SystemExit(f"step {step}: a gradient is not a number")          # the card skips such a step by itself (GradScaler)
        scaler.step(opt)
        scaler.update()
        step, seen, count = step + 1, seen + x["y"].numel(), count + 1
        with torch.no_grad():
            torch._foreach_lerp_(means, weights, 1 - min(0.998, (step + 1) / (step + 20)))
            sums += torch.stack([ce.float(), right.float(), torch.nan_to_num(norm.detach().float(), 0, 0, 0)])
        tick = time.perf_counter()
        spent, clock = spent + tick - clock, tick
        if spent - told > (60.0 if a.steps or a.stretches else min(60.0, 6 * a.minutes)) or step == 50:
            told = spent
            c, r, n = (sums / count).tolist()                                    # waits for the card: only now and then
            sums.zero_()
            count = 0
            if not (math.isfinite(c) and sound(net)):
                calmer *= 0.5
                step, seen, _ = load()
                say(f"{spent / 60:5.1f} min  a number stopped being one: back to step {step}, learning half as fast")
                clock = time.perf_counter()
                continue
            e, q = examine(mean, exam)
            pace = (seen - first[1]) / max(spent - first[0], 1e-6)
            say(f"{spent / 60:5.1f} min  step {step:6d}  {seen / 1e6:8.2f} M stretches ({pace / 1e3:.1f} k/s)  train {c:.4f} {r:.4f}  gradient {n:.2f}  kept aside {e:.4f} {q:.4f}"
                + (f"  {torch.cuda.max_memory_allocated() / 2 ** 30:.1f} GB" if cuda else ""))
            clock = time.perf_counter()                                          # the examination is not training time
        if spent - kept > 120 and sound(net):
            kept = spent
            save("state.pt", False)
            clock = time.perf_counter()
    save("state.pt", False)
    if (RUNS / "stop").exists() and done() < 1:
        return say(f"stopped after {spent / 60:.1f} minutes, {step} steps: the same command goes on from here")   # no net.pt: it is not finished
    save("net.pt", True)
    e, q = examine(mean, exam)
    say(f"done: {spent / 60:.1f} minutes, {step} steps, {seen / 1e6:.2f} M stretches; kept aside {start[0]:.4f} -> {e:.4f}, right {start[1]:.4f} -> {q:.4f}")
    (run / "config.json").write_text(json.dumps(vars(a) | {"steps": step, "stretches": seen, "right": q, "cross_entropy": e}, indent=1))


if __name__ == "__main__":
    main()
