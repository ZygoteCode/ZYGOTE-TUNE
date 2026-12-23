"""What can be known exactly of singer and key, for all moments of all songs at once.

A singer is an offset, an interval factor and a typical error; a song has one of 24 keys and is of one of two kinds (steps.KINDS: songs,
triads). Given these the notes are taken as independent, so how well a state explains the song so far is a sum over the
stretches, and the posterior at every place is the softmax of a running sum: no loop over the song.

    log P(state | y_1 .. y_{j-1}) = log prior(state) + sum_{i<j} 0.993^(j-i) w_i log( 0.94 s sum_n D_state(n) f(y_i | n, singer) + 0.06 / 12 ) + const

s, the interval factor, is there because squeezed intervals bring more notes near any pitch: without it such a singer explains
everything.

With a key set by the user there are 2 x 609 states; with none (the scale left on Chromatic) 2 x 3528, the key being one of the unknowns
and the offset within half a semitone, because a song sung a semitone lower is the same song in another key. The posterior is
handed on as 32 states drawn at even steps of its cumulative sum, which stand for all the others. Nothing is learned here and
no gradient passes: the network starts from what this says (intent.py). The same numbers as Source/DSP/PitchCorrection/SongFilter.cpp.
"""
from __future__ import annotations

import functools
import math

import torch

from .hearing import settling
from .singer import length_factor
from .steps import KIND_SHARE, KINDS

REACH, WINDOW, KEYS, SORTS = 8, 17, 24, len(KINDS)
STRETCH = ((0.64, 0.04), (0.70, 0.05), (0.76, 0.06), (0.82, 0.07), (0.88, 0.08), (0.94, 0.12), (1.0, 0.58))   # interval factor, how usual
ERROR = ((0.11, 0.42), (0.28, 0.35), (0.65, 0.23))                             # semitones on a note of 0.45 s
FINE = 7                # offsets in a semitone
OFFSETS = ((0.20, 0.0, 0.14), (0.20, 0.0, 0.50), (0.10, 0.0, 0.90), (0.325, -0.1, 0.12), (0.125, -0.1, 0.40), (0.05, -0.1, 0.90))   # share, centre, spread (singer.py)
STATES, MEMORY = 32, 0.993
SPREAD, POWER = 3.5, 0.3     # semitones the first note may be from the middle of the song; how fast errors shrink with the length of a note
REST, FULL, STRANGE, FLOOR = 0.01, 0.25, 0.06, 0.06   # seconds of rest that say nothing, and everything; share of stretches that are anything; semitones
AT_ONCE = 8192               # stretches of songs without a key computed together (memory)


@functools.lru_cache(maxsize=4)
def _grid(device):
    """The singers, with a key and with none: (offset, factor, error, log prior), by offset, then factor and error."""
    out = []
    for free in (False, True):
        o = (torch.arange(FINE) + 0.5) / FINE - 0.5 if free else torch.arange(-2 * FINE, 2 * FINE + 1) / FINE
        rows = []
        for s, ps in STRETCH:
            for e, pe in ERROR:
                # The offset is counted at the first note sung, not at the middle of the song: squeezed intervals move it.
                reach = torch.zeros(len(o))
                for turn in range(-3, 4) if free else (0,):
                    for share, centre, wide in OFFSETS:
                        sd = math.hypot(wide, SPREAD * (1 - s), 0.05)
                        reach += share * torch.exp(-0.5 * ((o + turn - centre) / sd) ** 2) / sd
                rows.append(torch.stack([o, torch.full_like(o, s), torch.full_like(o, e), torch.log(ps * pe * reach + 1e-9)], 1))
        out.append(torch.stack(rows, 1).reshape(-1, 4).to(device))
    return out


@functools.lru_cache(maxsize=4)
def profiles(device):
    """P(note of the octave | kind, key) (SORTS, KEYS, 12): major on twelve roots, then minor."""
    d = torch.tensor(KINDS, device=device)
    d = d / d.sum(2, keepdim=True)
    turned = (torch.arange(12, device=device) - torch.arange(12, device=device)[:, None]) % 12   # root, note -> degree
    return d[:, :, turned].reshape(SORTS, KEYS, 12)


def _running(v, causal):
    """Sum over the stretches before every place, and after it for the studio; those far away count less."""
    J = v.shape[1]
    g = MEMORY ** -torch.arange(J, device=v.device, dtype=v.dtype)[None, :, None]
    before = lambda u: torch.cat([torch.zeros_like(u[:, :1]), torch.cumsum(u * g, 1)[:, :-1]], 1) / g
    return before(v) if causal else before(v) + before(v.flip(1)).flip(1)


def _some(y, dur, steady, there, mask, minor, heard, seconds, free, causal):
    """Songs that all have a key set, or all none."""
    B, J, M = heard.shape
    device = y.device
    singers = _grid(torch.device(device))[int(free)].to(y.dtype)
    table = profiles(torch.device(device)).to(y.dtype)
    if free:                                                                     # what a melody may be: kind and key, or kind alone
        profile = table.reshape(1, SORTS * KEYS, 12).expand(B, -1, -1)
        usual = torch.log(torch.tensor([p * q for p in KIND_SHARE for q in [0.65] * 12 + [0.35] * 12], device=device, dtype=y.dtype))
    else:
        profile = table[:, torch.where(minor, 12, 0)].transpose(0, 1) * mask[:, None]
        profile = profile / profile.sum(2, keepdim=True)
        usual = torch.log(torch.tensor(KIND_SHARE, device=device, dtype=y.dtype))
    P, S = profile.shape[1], len(singers)
    # The first stretch that rested is where the offset is counted; before it nothing is known.
    rested = (steady > 0.06) & (there > 0)
    first = torch.where(rested.any(1), rested.long().argmax(1), 0)[:, None]
    pivot = y.gather(1, first)                                                   # B, 1
    o, s, e = singers[:, 0], singers[:, 1], singers[:, 2]

    # How well every state explains every stretch, one of the notes around the pitch at a time (memory). On the card in half
    # precision: y - n and (1 - s) (n - pivot) are small numbers, differences of the pitches themselves would not be exact.
    small = torch.float16 if device.type == "cuda" else y.dtype
    middle = torch.round(y)
    sharp = torch.reciprocal(torch.sqrt((e * length_factor(dur.clamp(min=0.03), POWER)[..., None]) ** 2 + FLOOR ** 2)).to(small)         # B, J, S
    shift, squeezed, share = o.to(small), (1 - s).to(small), profile.to(small)
    fit = 0.0
    for a in range(-REACH, REACH + 1):
        z = ((y - middle - a)[..., None].to(small) - shift + squeezed * (middle + a - pivot)[..., None].to(small)).mul_(sharp).clamp_(-200, 200)
        z = z.square_().mul_(0.2).add_(1).reciprocal_()
        z = z.pow(3).mul_(sharp)                                                 # a Student's t, 5 degrees of freedom
        d = share.gather(2, ((middle + a).long() % 12)[:, None].expand(-1, P, -1)).transpose(1, 2)                                       # B, J, P
        fit = fit + z[:, :, None] * d[..., None]
    w = there * ((steady - REST) / FULL).clamp(0, 1) * (torch.arange(J, device=device) >= first)     # what came before it cannot be placed yet
    evidence = (torch.log((1 - STRANGE) * 0.3796 * s * fit.to(y.dtype) + STRANGE / 12) * w[..., None, None]).reshape(B, J, P * S)
    post = torch.softmax((usual[:, None] + singers[:, 3]).reshape(-1) + _running(evidence, causal), -1)
    del evidence, fit
    melody = post.reshape(B, J, P, S).sum(3)                                     # B, J, P
    kinds = melody.reshape(B, J, SORTS, -1).sum(3)
    key = melody.reshape(B, J, SORTS, KEYS).sum(2) if free else None
    # 32 states at even steps of the cumulative sum stand for all.
    u = (torch.arange(STATES, device=device, dtype=y.dtype) + 0.5) / STATES
    k = torch.searchsorted(torch.cumsum(post, 2).contiguous(), u.expand(B, J, STATES).contiguous()).clamp(max=P * S - 1)
    del post
    who = singers[k % S]                                                         # B, J, STATES, 4
    offset, factor, error = who[..., 0], who[..., 1], who[..., 2]
    said = profile.gather(1, (k // S).reshape(B, J * STATES, 1).expand(-1, -1, 12)).reshape(B, J, STATES, 12)
    facts = torch.stack([offset.mean(2), factor.mean(2) - 1, torch.log(error).mean(2), offset.std(2), factor.std(2), torch.log(error).std(2)], -1)
    calm = ((error < 0.2) & (offset.abs() < 0.3) & (factor > 0.93)).to(y.dtype).mean(2)
    begun = torch.arange(J, device=device)[None] > first if causal else torch.ones(B, J, dtype=torch.bool, device=device)
    at = torch.arange(-REACH, REACH + 1, device=device)

    def answer(pitch, longer, blur):
        """log p(pitch | note), the 32 states together, and log of that times P(note): (B, J, WINDOW)."""
        m = torch.round(pitch)[..., None] + at                                    # B, J, WINDOW
        c = torch.where(begun, pivot, pitch)[..., None]
        sharp = torch.reciprocal(torch.sqrt((error * longer[..., None]) ** 2 + (blur[..., None] if torch.is_tensor(blur) else blur) ** 2)).to(small)
        z = (pitch[..., None] - m)[..., None].to(small) - offset[:, :, None].to(small) + (1 - factor)[:, :, None].to(small) * (m - c)[..., None].to(small)
        z = z.mul_(sharp[:, :, None]).clamp_(-200, 200)
        p = z.square_().mul_(0.2).add_(1).reciprocal_().pow(3).mul_(sharp[:, :, None]).to(y.dtype)                                      # B, J, WINDOW, STATES
        d = said.gather(3, (m.long() % 12)[:, :, None].expand(-1, -1, STATES, -1)).transpose(2, 3)
        both, alone = (p * d).mean(-1), d.mean(-1)
        return torch.log(both / alone.clamp(min=1e-9) + 1e-9), torch.log(both + 1e-9)
    whole, belief = answer(y, length_factor(dur.clamp(min=0.03), POWER), FLOOR)
    asked = [answer(heard[..., m], length_factor(seconds[..., m] + 0.12, POWER), settling(seconds[..., m]))[0] for m in range(M)] if causal else [whole]
    if key is None:
        key = torch.zeros(B, J, KEYS, device=device, dtype=y.dtype)
        key.scatter_(2, torch.where(minor, 12, 0)[:, None, None].expand(-1, J, 1), 1.0)
    return whole, belief, torch.stack(asked, 2), key, kinds, facts, calm


@torch.no_grad()
def listen(y, dur, steady, count, mask, minor, heard, seconds, causal=True, split=None):
    """split: the first so many songs are the ones without a key, when the caller knows (it saves waiting for the card).
    Returns, for the WINDOW notes around every pitch, log p(pitch | note) of the stretches (B, J, WINDOW); log P(note | everything up to and
    including the stretch), not normalised (B, J, WINDOW); log p(pitch | note) of the questions (B, J, M, WINDOW); and what is
    known before every stretch: P(key) (B, J, KEYS), P(kind) (B, J, SORTS), six numbers on the singer (B, J, 6), and how sure it is that they
    sing in tune (B, J)."""
    B, J = y.shape
    there = (torch.arange(J, device=y.device) < count[:, None]).to(y.dtype)
    if split is None:
        free = mask.all(1)
        order = torch.argsort((~free).long(), stable=True)
        split = int(free.sum())
    else:
        order = torch.arange(B, device=y.device)
    songs = max(1, AT_ONCE // J)
    parts = []
    for some, alone in [(k, True) for k in order[:split].split(songs)] + [(k, False) for k in order[split:].split(4 * songs)]:
        if len(some):
            parts.append(_some(y[some], dur[some], steady[some], there[some], mask[some], minor[some], heard[some], seconds[some], alone, causal))
    back = torch.argsort(order)
    return tuple(torch.cat(p)[back] for p in zip(*parts))
