"""Batches for the intent networks: melodies, singers, and what the exact experts say about every stretch."""
from __future__ import annotations

import torch

from . import bayes, hearing, melody, motif, singer
from .intent import REACH

LIVE, STUDIO = 3, 5            # experts


def minor_of(mask):
    return mask[:, 3] & ~mask[:, 4]


def _around(x, centre):
    """x: ..., ROWS on absolute notes -> the 2 REACH + 1 of them around `centre` (...)."""
    n = torch.round(centre).long()[..., None] + torch.arange(-REACH, REACH + 1, device=x.device)
    inside = (n >= 0) & (n < bayes.ROWS)
    return torch.where(inside, x.gather(-1, n.clamp(0, bayes.ROWS - 1)), torch.full((), -12.0, device=x.device))


def inputs_of(y, dur, gap, mask, known, heard=None, evidence=None, studio=False, amount=0.6):
    """What the network reads. heard, evidence: B, J, M (pitch and seconds of the stretch so far); without them the whole
    stretch is heard. Experts, as log scores of the notes around the pitch heard: this singer, the key, the phrases sung
    before; studio adds the singer and the phrases read backwards from the end of the take."""
    B, J = y.shape
    minor = minor_of(mask)
    key = bayes.prior_of(mask, minor, known, amount)
    now, whole, who, missed = bayes.follow(y, dur, mask, minor, known, heard, amount)
    before, _, free = motif.recall(y, dur, whole, key)
    if heard is None:
        now, heard, evidence = whole[:, :, None], y[..., None], dur[..., None]
    M = heard.shape[2]
    wide = lambda x: _around(x[:, :, None].expand(B, J, M, bayes.ROWS), heard)
    keys = torch.log(key + 1e-6)[:, None].expand(B, J, bayes.ROWS)
    experts = [_around(now, heard), wide(keys), wide(torch.log(before + 1e-6))]
    extra = [who, missed[..., None], free[..., None]]
    if studio:
        back = lambda x: x.flip(1)
        _, whole2, who2, missed2 = bayes.follow(back(y), back(dur), mask, minor, known, None, amount)
        before2, _, free2 = motif.recall(back(y), back(dur), whole2, key)
        experts += [wide(back(whole2)), wide(torch.log(back(before2) + 1e-6))]
        extra += [back(who2), back(missed2)[..., None], back(free2)[..., None]]
    return dict(y=y, dur=dur, gap=gap, mask=mask, known=known, heard=heard, evidence=evidence, experts=torch.stack(experts, -2), extra=torch.cat(extra, -1))


@torch.no_grad()
def make(size, length, gen, device, unknown=0.2, tries=0, studio=False, rough=1.0, bank=None, real=0.65):
    """note, inputs. unknown: share of the songs whose key is not set. tries: ways the same stretch may be heard while it
    goes on (0: only the whole one). rough: how untidily the performance is cut into stretches (hearing.py). bank, real:
    real melodies (corpus.Bank) and their share; the others are generated: more keys, exercises, songs nobody wrote."""
    taken = round(real * size) if bank is not None else 0
    parts = ([bank.draw(taken, length, gen)] if taken else []) + ([melody.generate(size - taken, length, gen, device, places=True)] if taken < size else [])
    note, dur, gap, mask, place = (torch.cat(p) for p in zip(*parts))
    who = singer.draw(size, gen, device)
    y = singer.sing(note, dur, who, gen, place)
    if rough:
        note, y, dur, gap, _ = hearing.hear(note, y, dur, gap, who, gen, rough * torch.rand(size, 1, generator=gen, device=device) * 1.5)
    known = torch.rand(size, generator=gen, device=device) >= unknown
    turn = torch.where(known, 0, torch.randint(0, 12, (size,), generator=gen, device=device))[:, None]
    note, y, mask = torch.where(note < 0, -1, note + turn), y + turn, mask | ~known[:, None]
    heard = tau = None
    if tries:
        shape = y.shape + (tries,)
        tau = dur[..., None] * torch.rand(shape, generator=gen, device=device).clamp(min=0.12)
        tau[..., 0] = dur
        heard = y[..., None] + 0.25 * torch.randn(shape, generator=gen, device=device) * torch.sqrt(1 / (1 + tau / 0.04) - 1 / (1 + dur[..., None] / 0.04)).clamp(min=0)
    return note, inputs_of(y, dur, gap, mask, known, heard, tau, studio)
