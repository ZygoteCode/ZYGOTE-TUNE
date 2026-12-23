"""From the notes that were sung to the stretches the plug-in hears.

The planner does not see notes: it cuts the performance where the pitch comes to rest. Measured on 91 recordings with the
C++ planner (docs/NEURAL_DESIGN.md section 5): 2 to 19 % of the notes come out in more pieces, more often the worse the
singer; short notes get lost; scoops, turns and glides leave short stretches that belong to no note. Without this a
network learns to count on a tidy score it will never see. Everything happens in batches on the training device.
"""
from __future__ import annotations

import torch


def hear(note, y, dur, gap, singer, gen: torch.Generator, amount=1.0):
    """note, y, dur, gap of the stretches (B, J), in order; note = -1 where no note was meant. The same J: songs lose
    what does not fit."""
    B, J = y.shape
    device = y.device
    r = lambda: torch.rand(B, J, generator=gen, device=device)
    n = lambda: torch.randn(B, J, generator=gen, device=device)
    level = (singer["error"] / 0.6).clamp(max=1.5)
    before = torch.cat([y[:, :1], y[:, :-1]], 1)
    lost = r() < amount * torch.where(dur < 0.16, 0.18, 0.006)
    cut = (r() < amount * (0.03 + 0.12 * level)) & (dur > 0.22) & ~lost
    extra = (r() < amount * 0.13) & (torch.arange(J, device=device) > 0)
    # An extra stretch: on the way from the note before, or a scoop below (sometimes above) the note that comes.
    way = r()
    scoop = y - torch.where(r() < 0.8, 1.0, -1.0) * (0.35 + 1.3 * r())
    pitch = torch.where(r() < 0.45, before + (y - before) * way, scoop)
    share = 0.3 + 0.4 * r()
    bend = (0.08 + 0.22 * level) * n()
    slots = [  # note, pitch, length, silence before it, there or not
        (torch.full_like(note, -1), pitch, 0.08 + 0.12 * r(), gap, extra),
        (note, torch.where(cut, y + bend * (1 - share), y), torch.where(cut, dur * share, dur), torch.where(extra, torch.zeros_like(gap), gap), ~lost),
        (note, y - bend * share, dur * (1 - share), torch.zeros_like(gap), cut)]
    put = lambda k: torch.stack([s[k] for s in slots], 2).reshape(B, 3 * J)
    there = put(4)
    order = torch.argsort((~there).to(torch.uint8), dim=1, stable=True)[:, :J]
    out = [put(k).gather(1, order) for k in range(4)]
    empty = ~there.gather(1, order)                                              # past the end of the song
    out[0] = torch.where(empty, -1, out[0])
    return out[0], out[1], out[2].clamp(min=0.05), out[3], ~empty
