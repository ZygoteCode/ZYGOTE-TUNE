"""Batches for the note-intent networks: melodies, singers, and what the plug-in hears of them. No loops over the notes: a batch
of any size costs a few hundred operations."""
from __future__ import annotations

import torch

from . import hearing, melody, singer
from .filter import UP


EXERCISES = 0.10   # share of scales and arpeggios
CHANGING = 0.20    # share of the songs without a key set that change key on the way


def minor_of(mask):
    return mask[:, 3] & ~mask[:, 4]


def melodies(size, length, gen, device, bank=None, real=0.65, beginning=0.5):
    """note, dur, gap (B, length), mask (B, 12), place (B, length): real tunes (corpus.Bank), generated ones, exercises."""
    taken = round(real * size) if bank is not None else 0
    drill = round(EXERCISES * size) if real < 1 else 0
    parts = [bank.draw(taken, length, gen, beginning)] if taken else []
    parts += [melody.exercise(drill, length, gen, device)] if drill else []
    parts += [melody.generate(size - taken - drill, length, gen, device, places=True)] if taken + drill < size else []
    mixed = torch.randperm(size, generator=gen, device=device)
    return [torch.cat(p)[mixed] for p in zip(*parts)]


def settings(note, mask, gen, unset):
    """What the user set in the plug-in: mostly the key of the song; for the first `unset` songs nothing (Chromatic, as the plug-in
    comes: the notes counted from a C that has nothing to do with the song); sometimes its relative key, or a scale with other
    notes in it."""
    B, device = len(note), note.device
    u, minor = torch.rand(B, 1, generator=gen, device=device), minor_of(mask)[:, None]
    free = torch.arange(B, device=device)[:, None] < unset
    other, wide = ~free & (u < 0.12), ~free & (u > 0.92)
    up = torch.where(free, (torch.rand(B, 1, generator=gen, device=device) * 12).long(), torch.where(other, torch.where(minor, 9, 3), 0))
    n = torch.arange(12, device=device)
    mask = mask.gather(1, (n - up) % 12)
    more = torch.rand(B, 12, generator=gen, device=device) < 0.25
    return note + up, mask | free | (wide & more), up[:, 0]


@torch.no_grad()
def make(size, length, gen, device, studio=False, tries=4, bank=None, real=0.65, live=None, unset=0.35, singers=singer.draw, amount=None):
    """What the network reads and what it should answer: a dictionary of hearing.hear(), with mask, minor and split, the number of
    songs without a key, which come first (unset: their share); and what only a simulator knows: the key of the song (major on
    twelve roots, then minor) and the error of the singer. amount: Rescue Amount for all, or anything. length: places for stretches; a
    note takes 1.4 of them, with the scraps around it."""
    note, dur, gap, mask, place = melodies(size, max(8, round(0.8 * length)), gen, device, bank, real)
    split = round(unset * size)
    minor = minor_of(mask)
    note, mask, up = settings(note, mask, gen, split)
    # Now and then the song goes a semitone or two up on the way, more often late than soon. With a key set the user says so.
    order, r = torch.arange(note.shape[1], device=device)[None], lambda: torch.rand(size, 1, generator=gen, device=device)
    begins = (note.shape[1] * (0.25 + 0.65 * r().sqrt())).long().clamp(max=note.shape[1] - 1)
    ways, share = torch.tensor(list(UP), device=device), torch.tensor(list(UP.values()), device=device)
    moved = ways[torch.multinomial(share, size, replacement=True, generator=gen)][:, None] * ((r() < CHANGING) & (torch.arange(size, device=device)[:, None] < split))
    note = note + moved * (order >= begins)
    # Singing is quicker than scores: half of the sung notes last less than 0.2 s (hearing.py). Every song has its own pace.
    pace = torch.exp(-0.25 + 0.45 * torch.randn(size, 1, generator=gen, device=device)).clamp(0.3, 1.8)
    # Rescue Amount: one song in four in the normal mode, where nobody said anything of the singer; otherwise anywhere.
    bold = torch.rand(size, generator=gen, device=device) if amount is None else torch.full((size,), float(amount), device=device)
    if amount is None:
        bold = torch.where(torch.rand(size, generator=gen, device=device) < 0.25, torch.zeros_like(bold), bold)
    who = singers(size, gen, device, bold)
    dur, gap = (dur * pace).clamp(0.05, 6.0), gap * pace.clamp(min=0.6)
    dur, gap = hearing.breathe(note, dur, gap, gen)
    y, aim = singer.sing(note, dur, gap, who, gen, place)
    # With no key and no other instrument a song sung a semitone low is the same song in another key: what can be asked is that the
    # whole melody stays in one, the nearest to the voice.
    down = torch.where(torch.arange(size, device=device) < split, torch.round(who["offset"][:, 0]), 0.0).long()
    x = hearing.hear(note + down[:, None], y, dur, gap, mask, who, gen, length, tries, studio, live, aim, place)
    since = (torch.cumsum(gap + dur, 1) - dur).gather(1, begins)                 # when the first note in the new key begins
    key = 12 * minor[:, None] + (up[:, None] + down[:, None] + moved * (x["at"] >= since - 0.02)) % 12
    return x | dict(mask=mask, minor=minor_of(mask), bold=bold, split=split, key=key, error=who["error"][:, 0])
