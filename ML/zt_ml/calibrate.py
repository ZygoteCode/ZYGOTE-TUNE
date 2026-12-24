"""Never hurting a singer in tune: how sure the plug-in must be before it leaves the nearest note.

The nearest note is what every corrector plays and what a singer in tune wants. Two numbers, each with a key set and with none, both
found on steady simulated singers, heard as the planner hears real ones, at every moment of every note:

margin  normal mode, where the filter answers alone: another note only if it is at least exp(margin) times more likely. A larger margin can
        only lower the harm (time where the nearest note was right and it is left), so conformal risk control applies (Angelopoulos et
        al. 2022): with n songs, the smallest number with (n mean harm + 1) / (n + 1) <= alpha keeps the expected harm on the next such
        song under alpha, whatever decides. The 1 is what the promise costs: few songs make the margin so large that nothing is ever
        overruled;
guard   Rescue: the nearest note is exp(guard x how sure the filter is that this singer sings in tune) times better (intent.choose). Every
        bit of it is taken from those who need Rescue, so it is the smallest with which steady singers are on the right note as much of
        the time as with the published 0.7.0: not half a point less, with 95 % confidence, paired by song.

On real recordings both are only measured.

    python -m zt_ml.calibrate runs/<name>/net.pt [--songs 3000] [--device cuda]          writes runs/<name>/safety.json, which export.py puts in the file
                                                                                         (the guard: a network is asked in Rescue only)
    python -m zt_ml.calibrate none                                                      of the plug-in without a network: IntentDecoder.h, kGuard and kMargin
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import torch

from . import corpus, exams, singer, songs
from .intent import choose, nearest, overrule

STEPS = torch.arange(0.0, 15.01, 0.25)
MARGIN_HARM, AS_GOOD = 0.002, 0.005        # shares of the time: harm in the normal mode; less than this is no difference in Rescue


def steady(size, gen, device="cpu", bold=None):
    """Singers in tune, whatever was said of them: errors of 5 to 25 cents, small offsets."""
    who = singer.draw(size, gen, device)
    r, n = torch.rand(size, 1, generator=gen, device=device), torch.randn(size, 1, generator=gen, device=device)
    zero = torch.zeros_like(r)
    return who | dict(error=0.05 + 0.20 * r, offset=0.12 * n, squeeze=1 + 0.02 * n.flip(0), wander=zero + 0.01, wrong=zero, short=zero, middle=zero, low=0.5 * who["low"])


@torch.no_grad()
def find(task):
    """The smallest number that keeps its promise, for the normal mode (margin) or Rescue (guard), with a key set or none; and what to say of it."""
    path, size, device, free, normal = task
    torch.set_num_threads(1)
    net = exams.network(path, device) if path != "none" else exams.Exact().to(device)
    what = "no key set" if free else "key set"
    # The same songs for both. Normal mode: twelve moments of every stretch, in a row; the planner asks all the time and holds what it took.
    x = songs.make(size, 64, torch.Generator().manual_seed(2026 + free), "cpu", bank=corpus.Bank(exam=True), real=1.0, live=True, unset=float(free), singers=steady,
                   amount=0.0 if normal else exams.AMOUNT, tries=12 if normal else 4)
    x.pop("split")
    old = None if normal else exams.released(x)
    notes, logp, calm = (v.to(device) for v in exams.read(net, x))
    heard, mask, label, seconds, w = (x[k].to(device) for k in ("heard", "mask", "label", "seconds", "weight"))
    near, w = nearest(heard, mask), w * (label >= 0)
    share = lambda good: (good * w).sum((1, 2)) / w.sum((1, 2)).clamp(min=1e-9)   # of the time, song by song
    if normal:
        lost = lambda m: share((overrule(notes, logp, seconds, heard, mask, m) != near) & (near == label)).mean().item()
        kept = lambda m: (size * lost(m) + 1) / (size + 1) <= MARGIN_HARM
        low, high = -1, len(STEPS) - 1                                           # the harm falls as the margin grows: halve what is left
        if not kept(STEPS[high].item()):
            sys.exit(f"margin, {what}: nothing up to {STEPS[-1]:.0f} keeps the harm under {MARGIN_HARM:.2%} (at the largest it is {lost(STEPS[-1].item()):.2%})")
        while high - low > 1:
            half = (low + high) // 2
            low, high = (low, half) if kept(STEPS[half].item()) else (half, high)
        margin = STEPS[high].item()
        return margin, f"{what}, normal mode: a steady singer loses {lost(0.0):.2%} of the time with nothing done, {lost(margin):.2%} with margin {margin:.2f} (promised: {MARGIN_HARM:.1%})"
    right = lambda said: share(said == label)
    before = right(old.to(device))
    best, tried = (-9.0, 0.0), []
    for g in STEPS.tolist():
        better = right(choose(notes, logp, calm, heard, mask, g)) - before
        tried.append(better.mean().item())
        surely = tried[-1] - 1.645 * better.std().item() / math.sqrt(size)
        best = max(best, (surely, -g))
        if surely >= -AS_GOOD:
            break
    else:
        print(f"guard, {what}: steady singers may lose {-best[0]:.2%} against 0.7.0 whatever it is")
    guard = -best[1] if surely < -AS_GOOD else g
    return guard, (f"{what}, Rescue: steady singers are on the right note {before.mean():.2%} of the time with 0.7.0, {tried[0]:+.2%} with nothing done, "
                   f"{tried[int(guard / STEPS[1])]:+.2%} with guard {guard:.2f}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("--songs", type=int, default=3000, help="the promise costs 1 / songs of the harm allowed: with 600 nearly all of it")
    ap.add_argument("--device", default="cpu")
    a = ap.parse_args()
    if a.songs + 1 < 1 / MARGIN_HARM:
        sys.exit(f"{a.songs} songs cannot promise {MARGIN_HARM:.1%}: at least {int(1 / MARGIN_HARM)} are needed")
    tasks = [(a.net, a.songs, a.device, free, normal) for normal in ((True, False) if a.net == "none" else (False,)) for free in (False, True)]
    with ProcessPoolExecutor(4 if a.device == "cpu" else 2) as pool:             # one thread each; the songs are made on the processor
        found = list(pool.map(find, tasks))
    print("\n".join(text for _, text in found))
    guard = [number for number, _ in found[-2:]]
    if a.net == "none":
        return print(f"kGuard {guard}, kMargin {[number for number, _ in found[:2]]}")
    out = Path(a.net).parent / "safety.json"
    out.write_text(json.dumps({"guard": guard}), encoding="utf-8")
    print(out)


if __name__ == "__main__":
    main()
