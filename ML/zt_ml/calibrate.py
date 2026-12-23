"""Never hurting a singer in tune: how sure the network must be before it leaves the nearest note.

The nearest note is what every corrector plays and what a singer in tune wants. Two numbers, both found on steady simulated singers,
heard as the planner hears real ones, at every moment of every note:

margin  normal mode: the network may choose another note only if it is at least exp(margin) times more likely;
guard   Rescue: the nearest note is exp(guard x how sure the filter is that this singer sings in tune) times better (intent.choose).
        A singer who does not sing in tune loses nothing by it.

A larger number can only lower the harm (time where the nearest note was right and the network leaves it), so the harm is monotone and
conformal risk control applies (Angelopoulos et al. 2022): with n songs, the smallest number with

    (n mean harm + 1) / (n + 1) <= alpha

keeps the expected harm on the next such song under alpha, whatever the network is like. On real recordings it is only measured.

    python -m zt_ml.calibrate runs/<name>/net.pt [--songs 600]          writes runs/<name>/safety.json, which export.py puts in the file
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

import torch

from . import corpus, exams, singer, songs
from .intent import choose, nearest

STEPS = torch.arange(0.0, 15.01, 0.25)
MARGIN_HARM, GUARD_HARM = 0.002, 0.025      # share of the time: normal mode, Rescue


def steady(size, gen, device="cpu"):
    """Singers in tune: errors of 5 to 25 cents, small offsets."""
    who = singer.draw(size, gen, device)
    r, n = torch.rand(size, 1, generator=gen, device=device), torch.randn(size, 1, generator=gen, device=device)
    zero = torch.zeros_like(r)
    return who | dict(error=0.05 + 0.20 * r, offset=0.12 * n, squeeze=1 + 0.02 * n.flip(0), wander=zero + 0.01, wrong=zero, short=zero, middle=zero, low=0.5 * who["low"])


def smallest(harm, songs_, alpha, what):
    good = (songs_ * harm + 1) / (songs_ + 1) <= alpha
    if not good.any():
        sys.exit(f"{what}: nothing up to {STEPS[-1]:.0f} keeps the harm under {alpha:.2%} (at the largest it is {harm[-1]:.2%})")
    return STEPS[good.float().argmax()].item()


@torch.no_grad()
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("--songs", type=int, default=600)
    a = ap.parse_args()
    torch.set_num_threads(1)
    if a.songs + 1 < 1 / MARGIN_HARM:
        sys.exit(f"{a.songs} songs cannot promise {MARGIN_HARM:.1%}: at least {int(1 / MARGIN_HARM)} are needed")
    net, bank, margin, guard = exams.network(a.net), corpus.Bank(exam=True), [], 0.0
    for free in (False, True):
        x = songs.make(a.songs, 64, torch.Generator().manual_seed(2026 + free), "cpu", bank=bank, real=1.0, live=True, unset=float(free), singers=steady)
        x = {k: v for k, v in x.items() if k in ("y", "dur", "steady", "gap", "mask", "minor", "count", "heard", "seconds", "rested", "label", "weight")}
        notes, logp, calm = exams.read(net, x)
        near, w = nearest(x["heard"], x["mask"]), x["weight"] * (x["label"] >= 0)
        lost = lambda said: ((((said != near) & (near == x["label"])) * w).sum((1, 2)) / w.sum((1, 2)).clamp(min=1e-9)).mean()
        best = logp.argmax(-1, keepdim=True)
        meant, odds = notes.gather(-1, best)[..., 0], (logp.gather(-1, best) - (logp * (notes == near[..., None])).sum(-1, keepdim=True))[..., 0]
        what = "no key set" if free else "key set"
        sure = torch.stack([lost(torch.where(odds > m, meant, near)) for m in STEPS])
        kind = torch.stack([lost(choose(notes, logp, calm, x["heard"], x["mask"], g)) for g in STEPS])
        margin.append(smallest(sure, a.songs, MARGIN_HARM, f"margin, {what}"))
        guard = max(guard, smallest(kind, a.songs, GUARD_HARM, f"guard, {what}"))
        print(f"{what}: a steady singer loses {sure[0]:.2%} of the time with nothing done; margin {margin[-1]:.2f} keeps it under {MARGIN_HARM:.1%}, guard {guard:.2f} under {GUARD_HARM:.1%}")
    out = Path(a.net).parent / "safety.json"
    out.write_text(json.dumps({"margin": margin, "guard": guard}), encoding="utf-8")
    print(out)


if __name__ == "__main__":
    main()
