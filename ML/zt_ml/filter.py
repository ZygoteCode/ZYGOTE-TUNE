"""What can be known exactly of singer and key, for all moments of all songs at once.

A singer is an offset, an interval factor and a typical error; a key is one of 24. Given both, the notes of a song are taken as
independent, so how well a state explains the song so far is a sum over the stretches, and the posterior at every place is the
softmax of a running sum: no loop over the song.

    log P(state | y_1 .. y_{j-1}) = log prior(state) + sum_{i<j} 0.993^(j-i) w_i log( 0.97 s sum_n D_key(n) f(y_i | n, singer) + 0.03 / 12 ) + const

s, the interval factor, is there because squeezed intervals bring more notes near any pitch: without it such a singer explains
everything.

With a key set by the user there are 609 states; with none (the scale left on Chromatic) 3528, the key being one of the unknowns
and the offset within half a semitone, because a song sung a semitone lower is the same song in another key. The posterior is
handed on as 32 states drawn at even steps of its cumulative sum, which stand for all the others. Nothing is learned here and
no gradient passes: the network starts from what this says (intent.py).
"""
from __future__ import annotations

import functools
import math

import torch

from .hearing import settling
from .singer import length_factor
from .steps import DEGREES

REACH, WINDOW, KEYS = 8, 17, 24
STRETCH = ((0.64, 0.04), (0.70, 0.05), (0.76, 0.06), (0.82, 0.07), (0.88, 0.08), (0.94, 0.12), (1.0, 0.58))   # interval factor, how usual
ERROR = ((0.11, 0.42), (0.28, 0.35), (0.65, 0.23))                             # semitones on a note of 0.45 s
FINE = 7                # offsets in a semitone
OFFSETS = ((0.20, 0.0, 0.14), (0.20, 0.0, 0.50), (0.10, 0.0, 0.90), (0.325, -0.1, 0.12), (0.125, -0.1, 0.40), (0.05, -0.1, 0.90))   # share, centre, spread (singer.py)
STATES, MEMORY = 32, 0.993
SPREAD, POWER = 3.5, 0.3     # semitones the first note may be from the middle of the song; how fast errors shrink with the length of a note
REST, FULL, STRANGE, FLOOR = 0.01, 0.25, 0.06, 0.06   # seconds of rest that say nothing, and everything; share of stretches that are anything; semitones


@functools.lru_cache(maxsize=4)
def _grid(device):
    """(offset, stretch, error, key, log prior) of the states with a key and with none; and log P(note of the octave | key)."""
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
        g = torch.stack(rows, 1).reshape(-1, 4)                                  # by offset, then stretch and error
        if free:
            key = torch.arange(KEYS)[:, None].expand(KEYS, len(g)).reshape(-1, 1).float()
            g = torch.cat([g.repeat(KEYS, 1), key], 1)
            g[:, 3] += torch.log(torch.where(key[:, 0] < 12, 0.65, 0.35))
        else:
            g = torch.cat([g, torch.zeros(len(g), 1)], 1)
        out.append(g.to(device))
    d = torch.tensor(DEGREES) + 0.004
    d = d[:, (torch.arange(12) - torch.arange(12)[:, None]) % 12].reshape(KEYS, 12)
    return out[0], out[1], (d / d.sum(1, keepdim=True)).to(device)


def _running(v, causal):
    """Sum over the stretches before every place, and after it for the studio; those far away count less."""
    J = v.shape[1]
    g = MEMORY ** -torch.arange(J, device=v.device, dtype=v.dtype)[None, :, None]
    before = lambda u: torch.cat([torch.zeros_like(u[:, :1]), torch.cumsum(u * g, 1)[:, :-1]], 1) / g
    return before(v) if causal else before(v) + before(v.flip(1)).flip(1)


def _one(y, dur, steady, there, mask, minor, heard, seconds, free, causal):
    B, J, M = heard.shape
    known, unknown, degrees = _grid(torch.device(y.device))
    known, unknown, degrees = known.to(y.dtype), unknown.to(y.dtype), degrees.to(y.dtype)
    at = torch.arange(-REACH, REACH + 1, device=y.device)
    if free:
        grid = unknown[:len(unknown) // KEYS]                                    # the singers; the key is a matrix product
        profile = degrees[None].expand(B, KEYS, 12)
    else:
        grid = known
        profile = degrees[torch.where(minor, 12, 0)][:, None] * mask[:, None]
        profile = profile / profile.sum(2, keepdim=True)                         # B, 1, 12
    # The first stretch that rested is where the offset is counted; before it nothing is known.
    rested = (steady > 0.06) & (there > 0)
    first = torch.where(rested.any(1), rested.long().argmax(1), 0)[:, None]
    pivot = y.gather(1, first)                                                   # B, 1
    o, s, e = grid[:, 0], grid[:, 1], grid[:, 2]

    # How well every state explains every stretch, one of the notes around the pitch at a time (memory). On the card in half
    # precision: y - n and (1 - s) (n - pivot) are small numbers, differences of the pitches themselves would not be exact.
    small = torch.float16 if y.device.type == "cuda" else y.dtype
    middle = torch.round(y)
    sharp = torch.reciprocal(torch.sqrt((e * length_factor(dur.clamp(min=0.03), POWER)[..., None]) ** 2 + FLOOR ** 2)).to(small)   # B, J, singers
    shift, squeezed, share = o.to(small), (1 - s).to(small), profile.to(small)
    fit = 0.0
    for a in range(-REACH, REACH + 1):
        z = ((y - middle - a)[..., None].to(small) - shift + squeezed * (middle + a - pivot)[..., None].to(small)).mul_(sharp).clamp_(-200, 200)
        z = z.square_().mul_(0.2).add_(1).reciprocal_()
        z = z.pow(3).mul_(sharp)                                                 # a Student's t, 5 degrees of freedom
        d = share.gather(2, ((middle + a).long() % 12)[:, None].expand(-1, profile.shape[1], -1)).transpose(1, 2)              # B, J, keys
        fit = fit + (z[:, :, None] * d[..., None] if free else z * d)
    w = there * ((steady - REST) / FULL).clamp(0, 1) * (torch.arange(J, device=y.device) >= first)   # what came before it cannot be placed yet
    evidence = torch.log((1 - STRANGE) * 0.3796 * s * fit.to(y.dtype) + STRANGE / 12).reshape(B, J, -1) * w[..., None]
    prior = (unknown if free else known)[:, 3]
    post = torch.softmax(prior + _running(evidence, causal), -1)                 # B, J, states
    key = post.reshape(B, J, KEYS, -1).sum(3) if free else None
    # 32 states at even steps of the cumulative sum stand for all.
    u = (torch.arange(STATES, device=y.device, dtype=y.dtype) + 0.5) / STATES
    k = torch.searchsorted(torch.cumsum(post, 2).contiguous(), u.expand(B, J, STATES).contiguous()).clamp(max=post.shape[2] - 1)
    state = (unknown if free else known)[k]                                      # B, J, STATES, 5
    habits = torch.stack([state[..., 0].mean(2), state[..., 1].mean(2) - 1, torch.log(state[..., 2]).mean(2), state[..., 0].std(2), state[..., 1].std(2), torch.log(state[..., 2]).std(2)], -1)
    begun = torch.arange(J, device=y.device)[None] > first if causal else torch.ones(B, J, dtype=torch.bool, device=y.device)

    def answer(pitch, longer, blur):
        """log p(pitch | note), the 32 states together, and log of that times P(note): (B, J, WINDOW)."""
        m = torch.round(pitch)[..., None] + at                                    # B, J, WINDOW
        c = torch.where(begun, pivot, pitch)[..., None]
        sharp = torch.reciprocal(torch.sqrt((state[..., 2] * longer[..., None]) ** 2 + (blur[..., None] if torch.is_tensor(blur) else blur) ** 2)).to(small)
        z = (pitch[..., None] - m)[..., None].to(small) - state[..., 0][:, :, None].to(small) + (1 - state[..., 1])[:, :, None].to(small) * (m - c)[..., None].to(small)
        z = z.mul_(sharp[:, :, None]).clamp_(-200, 200)
        p = z.square_().mul_(0.2).add_(1).reciprocal_().pow(3).mul_(sharp[:, :, None])      # B, J, WINDOW, STATES
        p, chroma = p.to(y.dtype), m.long() % 12
        if free:
            d = degrees[state[..., 4].long()].gather(3, chroma[:, :, None].expand(-1, -1, STATES, -1)).transpose(2, 3)
            both, alone = (p * d).mean(-1), d.mean(-1)
            return torch.log(both / alone.clamp(min=1e-9) + 1e-9), torch.log(both + 1e-9)
        p = p.mean(-1)
        return torch.log(p + 1e-9), torch.log(p * profile.expand(B, J, 12).gather(2, chroma) + 1e-9)
    whole, belief = answer(y, length_factor(dur.clamp(min=0.03), POWER), FLOOR)
    if not causal:
        return whole, belief, key, habits, whole[:, :, None]
    asked = [answer(heard[..., m], length_factor(seconds[..., m] + 0.12, POWER), settling(seconds[..., m]))[0] for m in range(M)]
    return whole, belief, key, habits, torch.stack(asked, 2)


@torch.no_grad()
def listen(y, dur, steady, count, mask, minor, heard, seconds, causal=True, split=None):
    """split: the first so many songs are the ones without a key, when the caller knows (it saves waiting for the card).
    Returns, for the WINDOW notes around every pitch, log p(pitch | note) of the stretches (B, J, WINDOW) and of the questions
    (B, J, M, WINDOW); log P(note | everything up to and including the stretch) (B, J, WINDOW), not normalised;
    P(key | before) (B, J, KEYS); six numbers on the singer (B, J, 6)."""
    B, J = y.shape
    there = (torch.arange(J, device=y.device) < count[:, None]).to(y.dtype)
    free = mask.all(1)
    parts = []
    if split is None:
        order = torch.argsort((~free).long(), stable=True)
        split = int(free.sum())
    else:
        order = torch.arange(B, device=y.device)
    for k, alone in ((order[:split], True), (order[split:], False)):
        if len(k):
            whole, belief, key, habits, asked = _one(y[k], dur[k], steady[k], there[k], mask[k], minor[k], heard[k], seconds[k], alone, causal)
            if key is None:
                key = torch.zeros(len(k), J, KEYS, device=y.device, dtype=y.dtype)
                key.scatter_(2, torch.where(minor[k], 12, 0)[:, None, None].expand(-1, J, 1), 1.0)
            parts.append((whole, belief, key, habits, asked))
    back = torch.argsort(order)
    return tuple(torch.cat(p)[back] for p in zip(*parts))
