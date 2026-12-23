"""Key and singer together, when nobody has set the key.

An Auto Key that counts the notes sung cannot work for a singer who is flat: it does not know which notes they are. And
the singer's offset cannot be found without knowing which notes are likely. Together they can: only the right pair puts
every note of the song on the degrees of one scale. 24 keys times the 336 states of the singer (bayes.py), exact:

    P(K, singer | y_1..j)  is proportional to  P(K, singer | y_1..j-1) * sum over n of P(n | K) p(y_j | n, singer)

The densities do not depend on the key, so 24 keys cost little more than one. A song a semitone lower sung a semitone
sharper is the same song: without an accompaniment nobody can tell, and the likelier singer (the smaller offset) wins.
"""
from __future__ import annotations

import torch

from .bayes import KEYS, OFFSETS, ROWS, _constants

CHROMATIC = 0.12   # weight of a note outside the scale against its tonal weight


def profiles(device, pull=2.0):
    """K, 12: how likely every pitch class is in C major, C# major, ..., C minor, ..."""
    _, _, _, _, major, minor, _, _ = _constants(torch.device(device))
    out = []
    for profile, steps in ((major, [0, 2, 4, 5, 7, 9, 11]), (minor, [0, 2, 3, 5, 7, 8, 10])):
        w = profile ** pull
        inside = torch.full((12,), CHROMATIC, device=device)
        inside[steps] = 1.0
        if steps[2] == 3:
            inside[11] = 0.6                                                     # the leading note of a minor key
        w = w * inside
        out += [torch.roll(w / w.sum(), k) for k in range(12)]
    return torch.stack(out)


def follow(y, dur, amount=0.6, change=0.002, spread=(30.0, 50.0)):
    """now B, J, ROWS: log p(n | y up to and including the stretch) up to a constant; keys B, J, 24: P(key) after it."""
    device, (B, J) = y.device, y.shape
    stretch, error, off, apart, _, _, ladder, k = _constants(torch.device(device))
    prof = profiles(device)                                                      # K, 12
    K, a = prof.shape[0], amount
    faithful = 0.9 - 0.35 * a
    ps = torch.tensor([faithful, (1 - faithful) * 0.45, (1 - faithful) * 0.33, (1 - faithful) * 0.22], device=device)
    pe = torch.tensor([0.25, 0.30, 0.25, 0.20], device=device) * (0.5 + 0.8 * a * a) ** torch.arange(4, device=device)
    one = ps[:, None, None] * pe[None, :, None] * torch.exp(-0.5 * (off / (spread[0] + spread[1] * a * a)) ** 2)
    belief = (one / one.sum() / K).expand(B, K, 4, 4, OFFSETS).reshape(B, K * 16, OFFSETS)
    pivot, heavy = torch.zeros(B, device=device), torch.zeros(B, device=device)
    inverse, now, keys = 1.0 / (error * stretch[:, None]), [], []
    for j in range(J):
        cents = 100 * y[:, j]
        low = torch.floor((cents - 900) / 100)
        at = torch.where(heavy[:, None] > 0, pivot[:, None] + (cents - pivot)[:, None] * stretch, cents[:, None])
        t = 1 + (((at - 100 * low[:, None] + 200.0)[:, :, None, None] - ladder) * inverse[..., None]) ** 2 / 3
        d = (40.0 * inverse[..., None] / (t * t)).unfold(3, OFFSETS, 5).reshape(B, 16, KEYS, OFFSETS)
        n = low.long()[:, None] + k                                              # B, KEYS
        prior = prof[:, n % 12].permute(1, 0, 2) * 12                            # B, K, KEYS: relative to a mean note
        # sum over offsets for every key and state, then over states
        b = belief.reshape(B, K, 16, OFFSETS)
        p = torch.einsum("bsno,bKso->bKn", d, b)                                 # p(y, K | n)
        post = (p * prior).sum(1)
        rows = torch.full((B, ROWS + 1), 1e-9, device=device)
        rows.scatter_(1, torch.where((n >= 0) & (n < ROWS), n, ROWS), post + 1e-9)
        now.append(torch.log(rows[:, :ROWS]))
        w = (dur[:, j] / 0.2).clamp(0, 1)
        drift = (10.0 * w.sqrt()).clamp(min=4.0)
        move = torch.exp(-0.5 * apart / drift[:, None, None] ** 2) + 1e-4 * w[:, None, None]
        move = move / move.sum(2, keepdim=True)
        seen = torch.einsum("bsno,bKn->bKso", d, prior) / 18.0
        b = torch.bmm(b.reshape(B, K * 16, OFFSETS), move.transpose(1, 2)).reshape(B, K, 16, OFFSETS)
        b = b * (seen + 0.02) ** w[:, None, None, None]
        b = b / b.sum((1, 2, 3), keepdim=True)
        b = (1 - change) * b + change * b.sum(1, keepdim=True) / K               # the song may change key
        keys.append(b.sum((2, 3)))
        belief = b.reshape(B, K * 16, OFFSETS)
        heavy = (heavy + w).clamp(max=24.0)
        pivot = pivot + (cents - pivot) * w / torch.maximum(heavy, w).clamp(min=1e-6)
    return torch.stack(now, 1), torch.stack(keys, 1)
