"""Melodies as tensors, made in batches on the training device.

A generator written from what is known about sung melodies: small steps, a turn back after a leap, phrases that begin on
the tonic, the fifth or the third and come back, verses, cadences on stable degrees, scales and arpeggios. Real melodies
from a public-domain corpus are planned beside it (docs/NEURAL_DESIGN.md section 6). Pitches are semitones above the tonic
of the lowest octave, so the key is always "0": the plug-in subtracts the key root before the network.
"""
from __future__ import annotations

import functools

import torch

# (scale steps, weight). The first two are what most songs use.
SCALES = [([0, 2, 4, 5, 7, 9, 11], 0.46), ([0, 2, 3, 5, 7, 8, 10], 0.24), ([0, 2, 3, 5, 7, 8, 11], 0.05), ([0, 2, 3, 5, 7, 9, 10], 0.05),
          ([0, 2, 4, 5, 7, 9, 10], 0.05), ([0, 1, 3, 5, 7, 8, 10], 0.02), ([0, 2, 4, 6, 7, 9, 11], 0.02), ([0, 2, 4, 7, 9], 0.05),
          ([0, 3, 5, 7, 10], 0.04), ([0, 3, 5, 6, 7, 10], 0.02)]
PULL = [1.55, 0.5, 0.95, 1.1, 1.15, 0.95, 0.5, 1.75, 0.8, 0.85, 0.7, 0.5]   # degrees of the scale: tonic, third and fifth draw the melody
PHRASE = 12       # most notes in a phrase
TEMPLATES = 9     # different phrases in a song
STEPS = torch.tensor([-7, -5, -4, -3, -2, -1, 0, 1, 2, 3, 4, 5, 7])
STEP_WEIGHT = torch.tensor([0.003, 0.006, 0.014, 0.022, 0.065, 0.330, 0.20, 0.275, 0.070, 0.032, 0.022, 0.006, 0.004])
BEATS = torch.tensor([0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0])
BEAT_WEIGHT = torch.tensor([0.10, 0.38, 0.06, 0.28, 0.08, 0.08, 0.02])


@functools.lru_cache(maxsize=4)
def scale_tables(device):
    """ladder[s, p]: semitone of step p (0..63) of scale s; mask[s, 12]; size[s]; pull[s, 12]: weight of each step."""
    ladder = [[12 * (p // len(steps)) + steps[p % len(steps)] for p in range(64)] for steps, _ in SCALES]
    mask = [[k in steps for k in range(12)] for steps, _ in SCALES]
    pull = [[PULL[steps[i % len(steps)]] for i in range(12)] for steps, _ in SCALES]
    return (torch.tensor(ladder, device=device), torch.tensor(mask, device=device), torch.tensor([len(steps) for steps, _ in SCALES], device=device),
            torch.tensor(pull, device=device))


def generate(batch: int, length: int, gen: torch.Generator, device="cpu", places=False):
    """note [B, J] (semitones above the lowest tonic), dur, gap [B, J] in seconds, mask [B, 12] of the scale.
    places: also which note of which phrase each one is [B, J] (the same number where a phrase comes back)."""
    ladder, masks, size, pull = scale_tables(torch.device(device))
    weights = torch.tensor([w for _, w in SCALES], device=device)
    scale = torch.multinomial(weights, batch, replacement=True, generator=gen)
    s = size[scale]                                                              # notes in an octave of the scale
    B, M, L = batch, TEMPLATES, PHRASE
    r = lambda *shape: torch.rand(shape, generator=gen, device=device)

    # Phrases of a song: a walk on the scale ladder that likes small steps, turns back after a leap and stays in a range.
    lens = torch.randint(4, L + 1, (B, M), generator=gen, device=device)
    span = 1.8 + 2.2 * r(B, 1)                                                    # how far the melody strays, in steps
    stay = 0.08 + 0.55 * r(B, 1) ** 1.5                                          # taste for repeated notes: a syllable each
    centre = 2 * s[:, None] + torch.randint(0, 8, (B, 1), generator=gen, device=device)
    where = torch.zeros(B, M, L, device=device)
    # Phrases begin on the tonic, the fifth or the third far more often than elsewhere, the first one above all.
    first = torch.arange(-6, 7, device=device).float()
    degree = torch.remainder(first.long() + centre[..., None], s[:, None, None])
    semitone = ladder[scale][:, None].gather(2, degree)
    welcome = torch.tensor([1.0, 0.08, 0.16, 0.30, 0.34, 0.14, 0.05, 0.60, 0.08, 0.12, 0.06, 0.05], device=device)[semitone]
    welcome = welcome ** torch.where(torch.arange(M, device=device) == 0, 1.3, 0.7)[None, :, None] * torch.exp(-0.5 * (first / span[..., None]) ** 2)
    pos = first[torch.multinomial(welcome.reshape(B * M, -1), 1, generator=gen).reshape(B, M)]
    last = torch.zeros(B, M, device=device)
    table, weight = STEPS.to(device).float(), STEP_WEIGHT.to(device)
    for k in range(L):
        where[:, :, k] = pos
        landing = pos[..., None] + table                                         # B, M, steps
        degree = torch.remainder(landing.long() + centre[..., None], s[:, None, None])
        w = weight * torch.exp(-0.5 * (landing / span[..., None]) ** 2) * pull[scale][:, None].expand(B, M, 12).gather(2, degree)
        turn = torch.where((last[..., None].abs() >= 3) & (table * last[..., None] > 0), 0.35, 1.0)
        w = w * turn * torch.where(table == 0, stay[..., None] / 0.20, 1.0)
        step = table[torch.multinomial(w.reshape(-1, len(table)), 1, generator=gen).reshape(B, M)]
        pos, last = pos + step, step
    # Some phrases are scales, arpeggios or turns: straight lines on the ladder.
    line = r(B, M) < 0.10 + 0.5 * (r(B, 1) < 0.06)
    slope = torch.tensor([1.0, -1.0, 2.0, -2.0], device=device)[torch.randint(0, 4, (B, M), generator=gen, device=device)]
    k = torch.arange(L, device=device).float()
    top = torch.randint(3, 9, (B, M), generator=gen, device=device).float()[..., None]
    top = torch.where(slope[..., None].abs() > 1, (top / 2).ceil(), top)
    run = top - (torch.remainder(k, 2 * top) - top).abs()                        # up and down again
    where = torch.where(line[..., None], where[..., :1] + slope[..., None] * run, where)
    # Rhythm of every phrase: a small vocabulary of durations each song uses more than the others.
    taste = BEAT_WEIGHT.to(device) * torch.exp(0.8 * torch.randn(B, 1, len(BEATS), generator=gen, device=device))
    beats = BEATS.to(device)[torch.multinomial(taste.expand(B, M, -1).reshape(B * M, -1), L, replacement=True, generator=gen)].reshape(B, M, L)
    beat = 0.33 + 0.45 * r(B, 1)
    tail = torch.arange(L, device=device) == (lens - 1)[..., None]
    beats = torch.where(tail, beats.clamp(min=1.0) * (1.0 + r(B, M, 1)), beats)

    # The song: phrases that come back, sometimes moved by a step or with another ending.
    P = length // 4 + 2
    fresh = r(B, P) < 0.35 + 0.65 * r(B, 1)                                      # some songs hardly repeat, some do nothing else
    which = torch.randint(0, M, (B, P), generator=gen, device=device)
    which = torch.where(fresh, which, torch.arange(P, device=device).expand(B, P) // 2 % 2)
    which[:, 0] = 0
    moved = torch.where(r(B, P) < 0.18, torch.randint(-2, 3, (B, P), generator=gen, device=device), torch.zeros_like(which))
    ends = torch.cumsum(lens.gather(1, which), 1)                                # B, P
    j = torch.arange(length, device=device).expand(B, length)
    verse = torch.randint(24, 100, (B, 1), generator=gen, device=device)         # some songs start again after a verse
    j = torch.where(r(B, 1) < 0.35, j % verse, j)
    p = torch.searchsorted(ends.contiguous(), j.contiguous(), right=True).clamp(max=P - 1)
    inner = j - torch.where(p > 0, ends.gather(1, (p - 1).clamp(min=0)), torch.zeros_like(p))
    t = which.gather(1, p)
    flat = t * L + inner.clamp(max=L - 1)
    step = where.reshape(B, -1).gather(1, flat) + moved.gather(1, p)
    dur = beats.reshape(B, -1).gather(1, flat) * beat
    is_tail = inner == lens.gather(1, t) - 1
    # Varied notes, cadences on the tonic triad, an occasional note outside the scale.
    step = torch.where(r(B, length) < 0.04, step + torch.sign(r(B, length) - 0.5), step)
    step = (step + centre).round().long().clamp(0, 63)
    note = ladder[scale].gather(1, step)
    stable = torch.stack([ladder[scale].gather(1, (step + d).clamp(0, 63)) for d in (0, -1, 1, -2, 2)], -1)
    rank = torch.zeros(12, device=device)
    rank[[0, 7, 4, 3]] = torch.tensor([3.0, 2.0, 1.0, 1.0], device=device)
    best = (rank[stable % 12] - 0.45 * torch.tensor([0.0, 1, 1, 2, 2], device=device)).argmax(-1, keepdim=True)
    note = torch.where(is_tail & (r(B, length) < 0.55), stable.gather(-1, best)[..., 0], note)
    note = torch.where(r(B, length) < 0.015, note + torch.where(r(B, length) < 0.5, 1, -1), note)
    dur = (dur * torch.exp(0.12 * torch.randn(B, length, generator=gen, device=device))).clamp(0.07, 6.0)
    breath = torch.cat([torch.ones(B, 1, dtype=torch.bool, device=device), is_tail[:, :-1]], 1)
    gap = torch.where(breath, 0.15 + 0.7 * r(B, length), torch.where(r(B, length) < 0.45, 0.02 + 0.10 * r(B, length), torch.zeros_like(dur)))
    return (note, dur, gap, masks[scale]) + ((flat,) if places else ())


# What singers sing to warm up, and to try a plug-in: degrees of the scale, 7 to the octave.
EXERCISES = [
    [0, 1, 2, 3, 4, 3, 2, 1], [0, 1, 2, 3, 4, 5, 6, 7, 6, 5, 4, 3, 2, 1], [0, 1, 2, 3, 4, 5, 6, 7, 8, 7, 6, 5, 4, 3, 2, 1],
    [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1], [7, 6, 5, 4, 3, 2, 1, 0],
    [0, 2, 4, 2], [0, 2, 4, 7, 4, 2], [0, 2, 4, 7, 9, 7, 4, 2], [0, 2, 4, 7, 9, 11, 14, 11, 9, 7, 4, 2], [0, 2, 4, 6, 7, 6, 4, 2],
    [0, 2, 1, 3, 2, 4, 3, 5, 4, 6, 5, 7, 7, 5, 6, 4, 5, 3, 4, 2, 3, 1, 2, 0], [0, 4, 2, 7, 4, 9, 7, 4, 2, 4, 1, 0], [0, 7, 0], [4, 3, 2, 1, 0],
]


def exercise(batch, length, gen, device="cpu"):
    """Scales, arpeggios, thirds, octaves: over and over, or each time one degree higher. The same five things as generate()."""
    r = lambda *shape: torch.rand(shape, generator=gen, device=device)
    longest = max(map(len, EXERCISES))
    size = torch.tensor([len(e) for e in EXERCISES], device=device)
    table = torch.tensor([e + [0] * (longest - len(e)) for e in EXERCISES], device=device)
    k = (r(batch) * len(EXERCISES)).long()
    order, n = torch.arange(length, device=device).expand(batch, length), size[k][:, None]
    turn, at = order // n, order % n
    climb = (r(batch, 1) < 0.35).long()                                          # one degree higher every time, back after an octave
    degree = table[k].gather(1, at) + climb * (turn % 7)
    minor = r(batch) < 0.25
    scales = torch.tensor([[0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]], device=device)
    scale = scales[minor.long()]
    note = scale.gather(1, degree % 7) + 12 * (degree // 7) + 12
    mask = torch.zeros(batch, 12, dtype=torch.bool, device=device).scatter(1, scale, True)
    last = at == n - 1
    beat = 0.12 + 0.9 * r(batch, 1) ** 2
    dur = beat * torch.exp(0.08 * torch.randn(batch, length, generator=gen, device=device)) * torch.where(last, 1.8, 1.0)
    first = (at == 0) & (order > 0)
    gap = torch.where(first & (r(batch, 1) < 0.7), 0.25 + 0.6 * r(batch, length), torch.zeros_like(dur))
    return note, dur, gap, mask, at + longest * climb * (turn % 7)
