"""The plug-in's MelodyDecoder (Source/DSP/PitchCorrection/MelodyDecoder.cpp, 0.7.0) in batches: the method a network
has to beat. Same states, same prior, same learning rule; one call per sung stretch."""
from __future__ import annotations

import torch

MAJOR = [6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88]
MINOR = [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17]
STRETCH = torch.tensor([1.0, 1.15, 1.3, 1.45])
ERROR = torch.tensor([18.0, 32.0, 58.0, 100.0])
OFFSET = (torch.arange(21) - 10) * 20.0


class MelodyDecoder:
    def __init__(self, mask, minor, amount=0.6, tonal=True):
        """mask: B, 12 allowed pitch classes from the tonic; minor: B, bool."""
        B = mask.shape[0]
        a = amount
        pull = min(1.0, 0.4 + a) if tonal else 0.0
        profile = torch.where(minor[:, None], torch.tensor(MINOR), torch.tensor(MAJOR)) ** (2 * pull)
        prior = (profile * mask).repeat(1, 11)[:, :128]
        self.prior = prior * mask.repeat(1, 11)[:, :128].sum(1, keepdim=True) / prior.sum(1, keepdim=True)
        self.count = mask.repeat(1, 11)[:, :128].sum(1).float()
        faithful, erratic = 0.9 - 0.35 * a, 0.5 + 0.8 * a * a
        ps = torch.tensor([faithful] + [(1 - faithful) * q for q in (0.45, 0.33, 0.22)])
        pe = torch.tensor([0.25, 0.30, 0.25, 0.20]) * erratic ** torch.arange(4)
        belief = ps[:, None, None] * pe[None, :, None] * torch.exp(-0.5 * (OFFSET / (30.0 + 50.0 * a * a)) ** 2)
        self.belief = (belief / belief.sum()).expand(B, 4, 4, 21).clone()
        self.pivot, self.weight = torch.zeros(B), torch.zeros(B)

    def density(self, cents):
        note = torch.floor((cents - 900) / 100).long()[:, None] + torch.arange(0, 20)
        y = torch.where(self.weight[:, None] > 0, self.pivot[:, None] + (cents - self.pivot)[:, None] * STRETCH, cents[:, None])
        z = (y[:, :, None, None, None] - OFFSET[None, None, None, :, None] - 100.0 * note[:, None, None, None]) / (ERROR[None, None, :, None, None] * STRETCH[None, :, None, None, None])
        d = 40.0 / (ERROR[None, None, :, None, None] * STRETCH[None, :, None, None, None]) * (1 + z * z / 3) ** -2
        near = ((note * 100.0 - cents[:, None]).abs() <= 1000) & (note >= 0) & (note < 128)   # as in C++: no notes below 0
        return note.clamp(0, 127), d * near[:, None, None, None]

    def decode(self, cents):
        note, d = self.density(cents)
        p = (self.belief[..., None] * d).sum((1, 2, 3)) * self.prior.gather(1, note)
        return note, p

    def learn(self, cents, seconds):
        w = (seconds / 0.2).clamp(0, 1)
        drift = (10.0 * w.sqrt()).clamp(min=4.0)
        k = (OFFSET[:, None] - OFFSET[None]).abs()
        move = torch.exp(-0.5 * (k / drift[:, None, None]) ** 2) + 1e-4 * w[:, None, None]
        move = move / move.sum(2, keepdim=True)
        belief = torch.einsum("bseo,bpo->bsep", self.belief, move)
        note, d = self.density(cents)
        seen = (d * self.prior.gather(1, note)[:, None, None, None]).sum(-1) / (18.0 * self.count / 128).clamp(min=1)[:, None, None, None]
        belief = belief * (seen + 0.02) ** w[:, None, None, None]
        self.belief = belief / belief.sum((1, 2, 3), keepdim=True)
        self.weight = (self.weight + w).clamp(max=24.0)
        self.pivot = self.pivot + (cents - self.pivot) * w / torch.maximum(self.weight, w)


def run(y, dur, mask, minor, amount=0.6):
    """Note meant by every stretch (B, J), y in semitones: decided with the whole stretch, learned from the previous ones."""
    dec, out = MelodyDecoder(mask, minor, amount), []
    for j in range(y.shape[1]):
        note, p = dec.decode(100 * y[:, j])
        out.append(note.gather(1, p.argmax(1, keepdim=True))[:, 0])
        dec.learn(100 * y[:, j], dur[:, j])
    return torch.stack(out, 1)


def nearest(y, mask):
    """The nearest allowed note."""
    n = torch.round(y).long()[..., None] + torch.arange(-6, 7)
    ok = mask[:, None].expand(*y.shape, 12).gather(2, n % 12)
    return n.gather(2, ((n - y[..., None]).abs() + 1e3 * ~ok).argmin(-1, keepdim=True))[..., 0]
