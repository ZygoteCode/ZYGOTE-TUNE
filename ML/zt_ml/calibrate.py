"""How sure the network must be before it overrules the nearest note, in the normal mode.

The nearest note is what every corrector plays and what a singer in tune wants. The network may choose another one only if
it is at least exp(margin) times more likely. A larger margin can only lower the harm (time where the nearest note was
right and the network leaves it), so the harm is monotone in the margin and conformal risk control applies (Angelopoulos
et al. 2022): with n songs of singers in tune, the smallest margin with

    (n mean harm + 1) / (n + 1) <= alpha

keeps the expected harm on the next such song under alpha, whatever the network is like. Nothing is assumed about it.

    python -m zt_ml.calibrate runs/<name>/net.pt [--alpha 0.002]
"""
from __future__ import annotations

import argparse

import torch

from . import evaluate_intent as E, singer, songs, melody
from .intent import IntentNet

MARGINS = torch.arange(0.0, 12.01, 0.25)


def read(net, batch):
    """Log odds of the network's note against the nearest allowed one, and both notes."""
    y, dur, gap, note, mask, minor, valid = batch
    n, logp = net(**songs.inputs_of(y, dur, gap, mask, torch.ones(len(y), dtype=torch.bool), studio=not net.causal))
    n, logp = n[:, :, 0], logp[:, :, 0]
    near = E.nearest(y, mask)
    k = logp.argmax(-1, keepdim=True)
    odds = logp.gather(2, k)[..., 0] - logp.gather(2, (near - n[..., 0]).clamp(0, n.shape[-1] - 1)[..., None])[..., 0]
    return odds, n.gather(2, k)[..., 0], near


def steady_singers(size, length, seed):
    """Songs of singers in tune: errors of 5 to 25 cents, small offsets."""
    gen = torch.Generator().manual_seed(seed)
    note, dur, gap, mask, place = melody.generate(size, length, gen, places=True)
    who = singer.draw(size, gen)
    who["error"] = 0.05 + 0.20 * torch.rand(size, 1, generator=gen)
    who["offset"] = 0.12 * torch.randn(size, 1, generator=gen)
    who["squeeze"] = 1 + 0.02 * torch.randn(size, 1, generator=gen)
    who["wrong"], who["short"], who["flat"] = (torch.zeros(size, 1) for _ in range(3))
    return singer.sing(note, dur, who, gen, place), dur, gap, note, mask, songs.minor_of(mask), torch.ones_like(note, dtype=torch.bool)


@torch.no_grad()
def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("net")
    ap.add_argument("--alpha", type=float, default=0.002)
    ap.add_argument("--songs", type=int, default=600)
    a = ap.parse_args()
    torch.set_num_threads(1)
    z = torch.load(a.net, map_location="cpu", weights_only=True)
    net = IntentNet(**z["config"])
    net.load_state_dict(z["weights"])
    net.eval()
    batch = steady_singers(a.songs, 64, 2026)
    odds, meant, near = read(net, batch)
    dur, note = batch[1], batch[3]
    harm = torch.stack([((((odds > m) & (near == note) & (meant != note)) * dur).sum(1) / dur.sum(1)).mean() for m in MARGINS])
    good = (len(note) * harm + 1) / (len(note) + 1) <= a.alpha
    margin = MARGINS[good.float().argmax()].item() if good.any() else MARGINS[-1].item()
    print(f"margin {margin:.2f}: expected harm on singers in tune under {100 * a.alpha:.2f} % of the time ({len(note)} songs; at margin 0: {100 * harm[0]:.2f} %)")
    for name, sets in (("18 tunes, cut as the plug-in does", E.tune_songs(4, rough=1.0)), ("91 real melodies", [(s, E.songs(s)) for s in E.SINGERS]), ("120 notes, by error", E.long_songs(200))):
        print(name)
        cells = {"nearest note": [], "network, margin 0": [], "network, calibrated": []}
        for s, b in sets:
            odds, meant, near = read(net, b)
            w = b[1] * b[6]
            for label, k in zip(cells, (near, meant, torch.where(odds > margin, meant, near))):
                cells[label].append(f"{s} {((k == b[3]) * w).sum() / w.sum():.3f}")
        for label, c in cells.items():
            print(f"  {label:22s} " + " | ".join(c))


if __name__ == "__main__":
    main()
