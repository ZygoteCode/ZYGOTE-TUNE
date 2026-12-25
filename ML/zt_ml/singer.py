"""How people miss notes, as a simulator that runs in batches on the training device.

Every song gets a singer, alone or over a track: a constant offset, squeezed intervals, a typical error per note that is larger
on short notes, a reference that wanders (not over a track), errors that come back with the phrase and, in erratic singers, drag
on from note to note, first notes of a phrase that come in low, extremes drawn to the middle, tones and semitones drawn towards
each other, now and then a wrong note.

Measured on 40 songs of 29 singers (vocadito, notes written by two musicians; docs/NEURAL_DESIGN.md section 4): median error
0.35 semitones on notes under 0.15 s, 0.27 under 0.3, 0.20 under 0.6 and 0.11 beyond; hardly any correlation between the errors of
neighbouring notes; intervals 2 % too small; semitones too wide and tones too narrow by 0.15 to 0.25. The range beyond good
singers follows 15 published measurements on about 2,000 people (Yeom 2022, Berkowska 2013, Pfordresher 2007, 2010 and 2021, Mauch 2014,
Dai 2015, Larrouy-Maestri 2014, Hutchins 2014; the table is in section 4).
"""
from __future__ import annotations

import torch

REFERENCE = 0.45   # seconds: the length of note the typical error is given for
FREEDOM = 7        # degrees of freedom of the errors (Student's t)


def length_factor(seconds, power=0.45):
    """How much larger the error of a note is because of its length."""
    return (seconds.clamp(0.06, 4.0) / REFERENCE) ** -power


def draw(batch: int, gen: torch.Generator, device="cpu", bold=None):
    """Parameters of `batch` singers, in semitones. Each habit is drawn by itself: a steady singer may be flat, a
    singer in tune may be erratic. bold (batch): what the user said of the singer with Rescue Amount, 0 (nothing: the normal mode) to 1.
    So often the singer is one of those who need Rescue; otherwise anybody, and then two in five are precise: most people who
    use a corrector sing decently, and must not lose by it. The filter expects the same two crowds (filter.CROWDS)."""
    n = lambda: torch.randn(batch, 1, generator=gen, device=device)
    r = lambda: torch.rand(batch, 1, generator=gen, device=device)
    needy = r() < (torch.zeros(batch, 1, device=device) if bold is None else bold[:, None])
    kind, sort, track = r(), r(), r() < 0.5
    either = lambda a, b: torch.where(needy, a, b)
    error = 0.9 * torch.where(kind < either(0.15, 0.42), 0.05 + 0.09 * r(), torch.where(kind < either(0.48, 0.80), 0.12 + 0.20 * r(),
                                                                                      torch.where(kind < either(0.82, 0.95), 0.28 + 0.34 * r(), 0.55 + 0.60 * r())))
    loose = (error / 0.5).clamp(max=1.0)
    alone = n() * torch.where(sort < 0.40, 0.14, torch.where(sort < 0.80, 0.50, 0.90))
    over = -0.10 + n() * torch.where(sort < 0.65, 0.12, torch.where(sort < 0.90, 0.40, 0.90))
    lost = n() * torch.where(sort < 0.35, 0.25, torch.where(sort < 0.75, 0.55, 0.95))
    wander = (0.055 * torch.exp(0.62 * n())).clamp(max=0.25)                     # who sings alone: 40 cents in 50 notes, one in ten 90
    return {"offset": either(lost, torch.where(track, over, alone)).clamp(-2.4, 2.4), "squeeze": torch.where(r() < either(0.33, 0.05 + 0.25 * loose), 1.0 - 0.38 * r(), 0.985 + 0.025 * n()), "error": error,
            "power": 0.20 + 0.40 * r(), "wander": torch.where(track, 0.2 * wander, wander), "follow": torch.where(track, 0.15 * r(), -0.05 + 0.25 * r() + 0.35 * r() * loose), "again": torch.where(track, torch.zeros_like(track).float(), 0.05 * r()),
            "blur": 0.25 * r(), "short": 0.03 * r(), "middle": 0.05 * r() * loose, "wrong": 0.03 * r() * loose, "habit": 0.2 + 0.7 * r(), "low": torch.where(r() < 0.25, 2.0, 0.5) * r(),
            "lean": torch.where(track, 0.20 * r(), 0.05 * r())}


def sing(note, dur, gap, singer, gen: torch.Generator, place=None):
    """Mean sung pitch of every note, in semitones on the same axis as `note`; and where this singer was aiming, without the accidents
    of the moment. place: which note of which phrase it is (melody.generate), for the errors that come back with the phrase."""
    B, J = note.shape
    device = note.device
    n = lambda *shape: torch.randn(*(shape or (B, J)), generator=gen, device=device)
    r = lambda: torch.rand(B, J, generator=gen, device=device)
    size = J if place is None else 1024
    back = lambda v: v.gather(1, place % size) if place is not None else v        # what comes back with the phrase
    x = note.float()
    centre = x.mean(1, keepdim=True)
    step = torch.diff(x, dim=1, prepend=x[:, :1])
    y = centre + singer["squeeze"] * (x - centre) + singer["offset"]
    breath = (gap > 0.25) & (torch.arange(J, device=device) > 0)
    # The inner reference moves; after a breath it is sometimes another.
    y = y + torch.cumsum(singer["wander"] * n() + 0.6 * n() * (breath & (r() < singer["again"])), 1) if "again" in singer else y + torch.cumsum(singer["wander"] * n(), 1)
    y = y - singer["short"] * step * (step >= 8)                                 # wide leaps up fall short
    small = (step.abs() == 1) | (step.abs() == 2)
    y = y + singer["blur"] * torch.sign(step) * (1.5 - step.abs()) * small       # tones and semitones drawn towards each other
    far = x - centre
    y = y - singer["middle"] * torch.sign(far) * (far.abs() - 4).clamp(min=0)    # lowest and highest notes drawn to the middle
    t = lambda *shape: n(*shape) / n(FREEDOM, *shape).square().mean(0).sqrt().clamp(min=0.3)
    e = torch.sqrt(1 - singer["habit"]) * t(B, J) + torch.sqrt(singer["habit"]) * back(t(B, size))
    f = singer["follow"]                                                        # e_j = f e_{j-1} + sqrt(1 - f^2) w_j, as a filter
    k = torch.sign(f) ** torch.arange(12, device=device) * f.abs() ** torch.arange(12, device=device)
    e = (torch.nn.functional.pad(e * torch.sqrt(1 - f * f), (11, 0)).unfold(1, 12, 1) * k.flip(1)[:, None]).sum(-1)
    e = e * (1 - singer["lean"] * torch.sign(e))                                 # further below than above
    e = e - singer["low"] * ((gap > 0.25) | (torch.arange(J, device=device) == 0)) * r()
    aim, y = y, y + e * singer["error"] * length_factor(dur, singer["power"])
    wrong = back(torch.rand(B, size, generator=gen, device=device)) < singer["wrong"]
    return torch.where(wrong, y + torch.sign(back(n(B, size))) * (1 + (back(torch.rand(B, size, generator=gen, device=device)) < 0.6)), y), aim
