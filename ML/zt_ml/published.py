"""Rescue as it was published in 0.7.0 (MelodyDecoder), every song of a batch at once: the baseline of the exams.

The densities depend on offset and note only through their difference, and the offsets (20
cents) divide the notes (100 cents), so 116 values per state serve all the 21 x 20 pairs: a strided window, no copies.
decoder.py is the plain version of the same maths; tests/test_published.py holds the two together.
"""
from __future__ import annotations

import functools

import torch

from .decoder import MAJOR, MINOR

KEYS = 20          # notes considered around the sung pitch
OFFSETS = 21
ROWS = 72          # notes told apart: six octaves from the lowest tonic


@functools.lru_cache(maxsize=4)
def _constants(device):
    t = lambda v: torch.tensor(v, device=device)
    off = (torch.arange(OFFSETS, device=device) - 10) * 20.0
    return (t([1.0, 1.15, 1.3, 1.45]), t([18.0, 32.0, 58.0, 100.0]), off, (off[:, None] - off[None]) ** 2, t(MAJOR), t(MINOR),
            torch.arange(OFFSETS + 5 * (KEYS - 1), device=device) * 20.0, torch.arange(KEYS, device=device))


def prior_of(mask, minor, tonal, amount=0.6):
    """B, ROWS: probability of every note before anything is heard, from the key."""
    _, _, _, _, major, minor_, _, _ = _constants(torch.device(mask.device))
    pull = torch.where(tonal, min(1.0, 0.4 + amount), 0.0)
    weight = torch.where(minor[:, None], minor_, major) ** (2 * pull[:, None]) * mask
    weight = weight.repeat(1, ROWS // 12)
    return weight / weight.sum(1, keepdim=True)


def follow(y, dur, mask, minor, tonal, heard=None, amount=0.6, learned=None):
    """y: B, J semitones, the pitch of the whole stretch; heard: B, J, M what may be heard of it before it is over. Returns
    now    B, J, M, ROWS: log p(heard | note) for every note from the lowest tonic up, as this singer is believed to
           sing it (None without `heard`);
    whole  B, J, ROWS: the same for the whole stretch;
    singer B, J, 4: offset, stretch - 1, error (semitones) and pivot believed before every stretch;
    missed B, J: how far from the note decided the whole stretch was, in semitones.
    learned (B, J): the stretches it learns from; the others leave no trace."""
    device, (B, J) = y.device, y.shape
    stretch, error, off, apart, major, minor_, ladder, k = _constants(torch.device(device))
    a = torch.as_tensor(amount, device=device, dtype=torch.float32).expand(B)
    pull = torch.where(tonal, (0.4 + a).clamp(max=1.0), torch.zeros(B, device=device))
    weight = torch.where(minor[:, None], minor_, major) ** (2 * pull[:, None]) * mask
    count = mask.sum(1).float()
    weight = weight * (count / weight.sum(1))[:, None]                            # relative to the mean allowed note
    mean = 1.0 / (18.0 * count / 12).clamp(min=1)
    faithful = 0.9 - 0.35 * a
    ps = torch.stack([faithful, (1 - faithful) * 0.45, (1 - faithful) * 0.33, (1 - faithful) * 0.22], 1)
    pe = torch.tensor([0.25, 0.30, 0.25, 0.20], device=device) * (0.5 + 0.8 * a * a)[:, None] ** torch.arange(4, device=device)
    belief = ps[:, :, None, None] * pe[:, None, :, None] * torch.exp(-0.5 * (off / (30.0 + 50.0 * a * a)[:, None]) ** 2)[:, None, None]
    belief = belief / belief.sum((1, 2, 3), keepdim=True)
    pivot, heavy = torch.zeros(B, device=device), torch.zeros(B, device=device)
    inverse = 1.0 / (error * stretch[:, None])                                   # S, E
    def rows(n, p):                                                              # notes outside the rows go to one more, dropped
        n = torch.where((n >= 0) & (n < ROWS), n, ROWS)
        return torch.full((B, ROWS + 1), -12.0, device=device).scatter(1, n, torch.log(p + 1e-5))[:, :ROWS]

    def density(cents):
        low = torch.floor((cents - 900) / 100)
        at = torch.where(heavy[:, None] > 0, pivot[:, None] + (cents - pivot)[:, None] * stretch, cents[:, None])
        # meant - 100 n = at - off - 100 (low + k): one value for every off / 20 + 5 k
        z = (at - 100 * low[:, None] + 200.0)[:, :, None, None] - ladder
        t = 1 + (z * inverse[..., None]) ** 2 / 3                                # Student's t, 3 degrees of freedom
        t = 40.0 * inverse[..., None] / (t * t)                                  # B, S, E, 116
        return low.long(), t.unfold(3, OFFSETS, 5)                               # B, S, E, KEYS, OFFSETS (a view)

    now, whole, singer, missed = [], [], [], []
    for j in range(J):
        mass = belief.sum(3)
        singer.append(torch.stack([(belief * off).sum((1, 2, 3)) / 100, (mass.sum(2) * (stretch - 1)).sum(1), (mass.sum(1) * error).sum(1) / 100,
                                   torch.where(heavy > 0, pivot / 100, y[:, j])], 1))
        if heard is not None:
            tries = []
            for m in range(heard.shape[2]):
                low, d = density(100 * heard[:, j, m])
                tries.append(rows(low[:, None] + k, torch.einsum("bseko,bseo->bk", d, belief)))
            now.append(torch.stack(tries, 1))
        cents = 100 * y[:, j]
        low, d = density(cents)
        n = low[:, None] + k
        prior = weight.gather(1, n % 12)
        alone = torch.einsum("bseko,bseo->bk", d, belief)
        whole.append(rows(n, alone))
        q = alone * prior
        missed.append(y[:, j] - (q * n).sum(1) / q.sum(1).clamp(min=1e-12))
        w = (dur[:, j] / 0.2).clamp(0, 1)
        drift = (10.0 * w.sqrt()).clamp(min=4.0)
        move = torch.exp(-0.5 * apart / drift[:, None, None] ** 2) + 1e-4 * w[:, None, None]
        move = move / move.sum(2, keepdim=True)                                  # B, to, from
        seen = torch.einsum("bseko,bk->bseo", d, prior) * mean[:, None, None, None]
        then = torch.einsum("bseo,bpo->bsep", belief, move) * (seen + 0.02) ** w[:, None, None, None]
        then = then / then.sum((1, 2, 3), keepdim=True)
        use = torch.ones(B, dtype=torch.bool, device=device) if learned is None else learned[:, j]
        belief, w = torch.where(use[:, None, None, None], then, belief), w * use
        heavy = (heavy + w).clamp(max=24.0)
        pivot = pivot + (cents - pivot) * w / torch.maximum(heavy, w).clamp(min=1e-6)
    whole = torch.stack(whole, 1)
    return torch.stack(now, 1) if now else None, whole, torch.stack(singer, 1), torch.stack(missed, 1)
