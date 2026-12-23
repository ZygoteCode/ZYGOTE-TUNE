"""How people miss notes, as a simulator that runs in batches on the training device.

Every song gets a singer: a constant offset, squeezed intervals, a typical error per note, a reference that wanders,
errors that follow the previous one, errors that come back with the phrase, leaps that fall short, high notes that go
flat, now and then a wrong note. Ranges from Berkowska & Dalla Bella 2013 (occasional singers: median error 88 cents, up
to 973), Pfordresher & Brown 2007 (squeezed intervals), Mauch, Frieler & Dixon 2014 (19 cents per note, slow drift):
docs/RESEARCH.md. The benchmark singers (Research/Python/run_rescue_benchmark.py) come from another simulator on purpose.
"""
from __future__ import annotations

import torch


def draw(batch: int, gen: torch.Generator, device="cpu"):
    """Parameters of `batch` singers, in semitones. Each habit is drawn by itself: a steady singer may be flat, a
    singer in tune may be erratic."""
    n = lambda: torch.randn(batch, 1, generator=gen, device=device)
    r = lambda: torch.rand(batch, 1, generator=gen, device=device)
    kind, sort = r(), r()
    error = torch.where(kind < 0.45, 0.07 + 0.20 * r(), torch.where(kind < 0.82, 0.22 + 0.45 * r(), 0.55 + 0.70 * r()))
    offset = n() * torch.where(sort < 0.40, 0.15, torch.where(sort < 0.80, 0.55, 0.95))
    loose = (error / 0.6).clamp(max=1.0)
    return {"offset": offset.clamp(-2.5, 2.5), "squeeze": torch.where(r() < 0.28, 1.0 - 0.38 * r(), 1.0 + 0.03 * n()), "error": error,
            "wander": 0.015 + 0.09 * r() * loose, "follow": 0.55 * r() * loose, "short": 0.15 * r() * loose, "flat": 0.08 * r() * loose,
            "wrong": 0.03 * r() * loose, "breath": 0.05 + 0.30 * loose * r(), "habit": 0.8 * r()}


def sing(note, dur, singer, gen: torch.Generator, place=None):
    """Mean sung pitch of every note, in semitones on the same axis as `note`. place: which note of which phrase it is
    (melody.generate), for the errors that come back with the phrase."""
    B, J = note.shape
    device = note.device
    n = lambda *shape: torch.randn(*(shape or (B, J)), generator=gen, device=device)
    x = note.float()
    centre = x.mean(1, keepdim=True)
    y = centre + singer["squeeze"] * (x - centre) + singer["offset"]
    y = y + torch.cumsum(singer["wander"] * n(), 1) * 0.5 ** 0.5                 # the inner reference moves
    y = y - singer["short"] * torch.diff(x, dim=1, prepend=x[:, :1])            # leaps that fall short
    y = y - singer["flat"] * (x - centre - 4).clamp(min=0)                       # flat at the top
    e = n() / n(5, B, J).square().mean(0).sqrt().clamp(min=0.2)                  # Student's t, 5 degrees of freedom
    if place is not None:
        own = n(B, int(place.max()) + 1).gather(1, place)
        e = torch.sqrt(1 - singer["habit"]) * e + torch.sqrt(singer["habit"]) * own
    e = e * singer["error"]
    f = singer["follow"]                                                        # e_j = f e_{j-1} + sqrt(1 - f^2) w_j, as a filter
    k = f ** torch.arange(24, device=device)
    e = (torch.nn.functional.pad(e * torch.sqrt(1 - f * f), (23, 0)).unfold(1, 24, 1) * k.flip(1)[:, None]).sum(-1)
    y = y + e
    wrong = torch.rand(B, J, generator=gen, device=device) < singer["wrong"]
    y = torch.where(wrong, y + 2.0 * torch.sign(n()) * (1 + torch.rand(B, J, generator=gen, device=device)), y)
    # wander inside the note: what is left of it in the mean gets smaller with the length of the note
    return y + singer["breath"] * n() / torch.sqrt(1 + dur / 0.12)
