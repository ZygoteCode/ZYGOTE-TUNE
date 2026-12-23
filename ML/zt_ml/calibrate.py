"""Never hurting a singer in tune: how sure the network must be before it leaves the nearest note.

The nearest note is what every corrector plays and what a singer in tune wants. Two numbers, each with a key set and with none, both
found on steady simulated singers, heard as the planner hears real ones, at every moment of every note:

margin  normal mode: the network may choose another note only if it is at least exp(margin) times more likely. A larger margin can only
        lower the harm (time where the nearest note was right and the network leaves it), so conformal risk control applies
        (Angelopoulos et al. 2022): with n songs, the smallest number with (n mean harm + 1) / (n + 1) <= alpha keeps the expected harm on
        the next such song under alpha, whatever the network is like;
guard   Rescue: the nearest note is exp(guard x how sure the filter is that this singer sings in tune) times better (intent.choose). Every
        bit of it is taken from those who need Rescue, so it is the smallest with which steady singers are on the right note as much of
        the time as with the published 0.7.0: not half a point less, with 95 % confidence, paired by song.

On real recordings both are only measured.

    python -m zt_ml.calibrate runs/<name>/net.pt [--songs 600] [--device cuda]          writes runs/<name>/safety.json, which export.py puts in the file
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
from .intent import choose, nearest

STEPS = torch.arange(0.0, 15.01, 0.25)
MARGIN_HARM, AS_GOOD = 0.002, 0.005        # shares of the time: harm in the normal mode; less than this is no difference in Rescue


def steady(size, gen, device="cpu", bold=None):
    """Singers in tune, whatever was said of them: errors of 5 to 25 cents, small offsets."""
    who = singer.draw(size, gen, device)
    r, n = torch.rand(size, 1, generator=gen, device=device), torch.randn(size, 1, generator=gen, device=device)
    zero = torch.zeros_like(r)
    return who | dict(error=0.05 + 0.20 * r, offset=0.12 * n, squeeze=1 + 0.02 * n.flip(0), wander=zero + 0.01, wrong=zero, short=zero, middle=zero, low=0.5 * who["low"])


def smallest_margin(harm, songs_, what):
    good = (songs_ * harm + 1) / (songs_ + 1) <= MARGIN_HARM
    if not good.any():
        sys.exit(f"margin, {what}: nothing up to {STEPS[-1]:.0f} keeps the harm under {MARGIN_HARM:.2%} (at the largest it is {harm[-1]:.2%})")
    return STEPS[good.float().argmax()].item()


def smallest_guard(better, what):
    """better: how much more of the time every song is on the right note than with 0.7.0, for every one of STEPS."""
    surely = better.mean(1) - 1.645 * better.std(1) / math.sqrt(better.shape[1])
    if not (surely >= -AS_GOOD).any():
        print(f"guard, {what}: steady singers may lose {-surely.max():.2%} against 0.7.0 whatever it is")
        return STEPS[surely.argmax()].item()
    return STEPS[(surely >= -AS_GOOD).float().argmax()].item()


@torch.no_grad()
def harm(task):
    """For every one of STEPS, the normal mode: how much of the time steady singers lose; Rescue: how much more of it each of them is on the
    right note than with 0.7.0, and how much that was."""
    path, size, device, free, normal = task
    torch.set_num_threads(1)
    net = exams.network(path, device)
    x = songs.make(size, 64, torch.Generator().manual_seed(2026 + free), "cpu", bank=corpus.Bank(exam=True), real=1.0, live=True, unset=float(free), singers=steady,
                   amount=0.0 if normal else exams.AMOUNT)                       # the same songs for both
    x.pop("split")
    notes, logp, calm = exams.read(net, x)
    near, w = nearest(x["heard"], x["mask"]), x["weight"] * (x["label"] >= 0)
    lost = lambda said: ((((said != near) & (near == x["label"])) * w).sum((1, 2)) / w.sum((1, 2)).clamp(min=1e-9)).mean()
    if not normal:
        right = lambda said: ((said == x["label"]) * w).sum((1, 2)) / w.sum((1, 2)).clamp(min=1e-9)
        old = right(exams.released(x))
        return torch.stack([right(choose(notes, logp, calm, x["heard"], x["mask"], g.item())) - old for g in STEPS]), old.mean()
    best = logp.argmax(-1, keepdim=True)
    meant, odds = notes.gather(-1, best)[..., 0], (logp.gather(-1, best) - (logp * (notes == near[..., None])).sum(-1, keepdim=True))[..., 0]
    return torch.stack([lost(torch.where(odds > m, meant, near)) for m in STEPS])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("--songs", type=int, default=600)
    ap.add_argument("--device", default="cpu")
    a = ap.parse_args()
    if a.songs + 1 < 1 / MARGIN_HARM:
        sys.exit(f"{a.songs} songs cannot promise {MARGIN_HARM:.1%}: at least {int(1 / MARGIN_HARM)} are needed")
    tasks = [(a.net, a.songs, a.device, free, normal) for free in (False, True) for normal in (True, False)]
    if a.device == "cpu":
        with ProcessPoolExecutor(4) as pool:                                     # one thread each
            curves = list(pool.map(harm, tasks))
    else:
        curves = [harm(t) for t in tasks]
    margin, guard = [], []
    for free, sure, (better, old) in ((False, *curves[:2]), (True, *curves[2:])):
        what = "no key set" if free else "key set"
        margin.append(smallest_margin(sure, a.songs, what))
        guard.append(smallest_guard(better, what))
        k = int((STEPS == guard[-1]).float().argmax())
        print(f"{what}: in the normal mode a steady singer loses {sure[0]:.2%} of the time with nothing done, under {MARGIN_HARM:.1%} with margin {margin[-1]:.2f}; in Rescue they "
              f"are on the right note {old:.2%} of the time with 0.7.0, {better[0].mean():+.2%} with nothing done, {better[k].mean():+.2%} with guard {guard[-1]:.2f}")
    out = Path(a.net).parent / "safety.json"
    out.write_text(json.dumps({"margin": margin, "guard": guard}), encoding="utf-8")
    print(out)


if __name__ == "__main__":
    main()
