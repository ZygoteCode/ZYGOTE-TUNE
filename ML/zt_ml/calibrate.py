"""How sure the network must be before it overrules the nearest note, in the normal mode.

The nearest note is what every corrector plays and what a singer in tune wants. The network may choose another one only if it is at
least exp(margin) times more likely. A larger margin can only lower the harm (time where the nearest note was right and the network
leaves it), so the harm is monotone in the margin and conformal risk control applies (Angelopoulos et al. 2022): with n songs of
singers in tune, the smallest margin with

    (n mean harm + 1) / (n + 1) <= alpha

keeps the expected harm on the next such song under alpha, whatever the network is like. The promise is for songs like these: steady
simulated singers, heard as the planner hears real ones, at every moment of every note. On real recordings it is only measured.

    python -m zt_ml.calibrate runs/<name>/net.pt [--alpha 0.002] [--songs 600]
"""
from __future__ import annotations

import argparse
import sys

import torch

from . import corpus, exams, singer, songs

MARGINS = torch.arange(0.0, 15.01, 0.25)


def steady(size, gen, device="cpu"):
    """Singers in tune: errors of 5 to 25 cents, small offsets."""
    who = singer.draw(size, gen, device)
    r, n = torch.rand(size, 1, generator=gen, device=device), torch.randn(size, 1, generator=gen, device=device)
    zero = torch.zeros_like(r)
    return who | dict(error=0.05 + 0.20 * r, offset=0.12 * n, squeeze=1 + 0.02 * n.flip(0), wander=zero + 0.01, wrong=zero, short=zero, middle=zero, low=0.5 * who["low"])


def read(net, x, part=64):
    """Log odds of the network's note against the nearest allowed one, and both notes, for every question."""
    odds, meant = [], []
    near = exams.nearest(x)
    for i in range(0, len(x["y"]), part):
        z = {k: v[i:i + part] for k, v in x.items()}
        n, logp, _ = net(**z)
        k = logp.argmax(-1, keepdim=True)
        odds.append((logp.gather(-1, k) - logp.gather(-1, (near[i:i + part] - n[..., 0]).clamp(0, n.shape[-1] - 1)[..., None]))[..., 0])
        meant.append(n.gather(-1, k)[..., 0])
    return torch.cat(odds), torch.cat(meant), near


@torch.no_grad()
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("--alpha", type=float, default=0.002)
    ap.add_argument("--songs", type=int, default=600)
    ap.add_argument("--sets", default="voices-live,songs-live,voices-live-free,songs-live-free")
    a = ap.parse_args()
    torch.set_num_threads(1)
    if a.songs + 1 < 1 / a.alpha:
        sys.exit(f"{a.songs} songs cannot promise {a.alpha:.3%}: at least {int(1 / a.alpha)} are needed")
    net, bank = exams.network(a.net), corpus.Bank(exam=True)
    margins = {}
    for free in (False, True):
        x = songs.make(a.songs, 64, torch.Generator().manual_seed(2026 + free), "cpu", bank=bank, real=1.0, live=True, unset=float(free), singers=steady)
        x = {k: v for k, v in x.items() if k in ("y", "dur", "steady", "gap", "mask", "minor", "count", "heard", "seconds", "rested", "label", "weight")}
        odds, meant, near = read(net, x)
        w = x["weight"] * (x["label"] >= 0)
        harm = torch.stack([(((odds > m) & (near == x["label"]) & (meant != near)) * w).sum((1, 2)) / w.sum((1, 2)).clamp(min=1e-9) for m in MARGINS]).mean(1)
        good = (a.songs * harm + 1) / (a.songs + 1) <= a.alpha
        what = "no key set" if free else "key set"
        if not good.any():
            sys.exit(f"{what}: no margin up to {MARGINS[-1]:.0f} keeps the harm under {a.alpha:.3%} (at the largest it is {harm[-1]:.3%})")
        margins[free] = MARGINS[good.float().argmax()].item()
        print(f"{what}: margin {margins[free]:.2f}: expected harm on steady singers under {a.alpha:.2%} of the time ({a.songs} songs; at margin 0: {harm[0]:.2%})")
    pick = lambda x: MARGINS[0] + margins[bool(x["mask"].all())]

    def careful(x):
        odds, meant, near = read(net, x)
        return torch.where(odds > pick(x), meant, near)
    exams.report([("nearest note", exams.nearest), ("network", lambda x: read(net, x)[1]), ("network when it is sure", careful)], a.sets.split(","))


if __name__ == "__main__":
    main()
