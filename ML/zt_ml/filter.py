"""What can be known exactly of singer and key, for all moments of all songs at once.

A singer is an offset, an interval factor and a typical error; a song has one of 24 keys and is of one of two kinds (steps.KINDS: songs,
triads). Given these the notes are taken as independent, so how well a state explains the song so far is a sum over the
stretches, and the posterior at every place is the softmax of a running sum: no loop over the song.

    log P(state | y_1 .. y_{j-1}) = log prior(state) + sum_{i<j} 0.993^(j-i) w_i log( 0.94 s sum_n D_state(n) f(y_i | n, singer) + 0.06 / 12 ) + const

s, the interval factor, is there because squeezed intervals bring more notes near any pitch: without it such a singer explains
everything.

What is believed of a singer before a note is sung depends on what the user said with Rescue Amount (bold): a mixture of two crowds, anybody
and those who need Rescue (CROWDS; the simulator draws its singers from the same two, singer.draw).

With a key set by the user there are 2 x 609 states; with none (the scale left on Chromatic) 2 x 3528, the key being one of the unknowns
and the offset within half a semitone, because a song sung a semitone lower is the same song in another key. With a key, 32 states drawn at
even steps of the cumulative posterior stand for all the others when a note is weighed (summing them all changes nothing). With none
they do not: 48 melodies share them, and 1.5 points are lost on real voices; there every singer is weighed, with the notes expected of
them in all keys together. Nothing is learned here and no gradient passes: the network starts from what this says (intent.py). The same
numbers as Source/DSP/PitchCorrection/SongFilter.cpp.
"""
from __future__ import annotations

import functools
import math

import torch

from .hearing import settling
from .singer import length_factor
from .steps import KIND_SHARE, KINDS

REACH, WINDOW, KEYS, SORTS = 8, 17, 24, len(KINDS)
STRETCH = (0.64, 0.70, 0.76, 0.82, 0.88, 0.94, 1.0)       # interval factors
ERROR = (0.11, 0.28, 0.65)                                # typical errors, semitones on a note of 0.45 s
FINE = 7                                                  # offsets in a semitone
# How usual each of them is among anybody, and among those who need Rescue. Offsets: share, centre, spread.
CROWDS = (dict(stretch=(0.04, 0.05, 0.06, 0.07, 0.08, 0.12, 0.58), error=(0.50, 0.32, 0.18),
               offset=((0.20, 0.0, 0.14), (0.20, 0.0, 0.50), (0.10, 0.0, 0.90), (0.325, -0.1, 0.12), (0.125, -0.1, 0.40), (0.05, -0.1, 0.90))),
          dict(stretch=(0.07, 0.08, 0.09, 0.10, 0.10, 0.12, 0.44), error=(0.25, 0.40, 0.35),
               offset=((0.35, 0.0, 0.25), (0.40, 0.0, 0.55), (0.25, 0.0, 0.95))))
STATES, MEMORY = 32, 0.993
SPREAD, POWER = 3.5, 0.3     # semitones the first note may be from the middle of the song; how fast errors shrink with the length of a note
REST, FULL, STRANGE, FLOOR = 0.01, 0.15, 0.06, 0.06   # seconds of rest that say nothing, and everything; share of stretches that are anything; semitones
AT_ONCE = {"cuda": 8192, "cpu": 256}                  # stretches computed together: what fits in memory, or in the cache
HALF = True                                           # on the card, distances in half precision (training); the exams want what the plug-in computes


@functools.lru_cache(maxsize=4)
def _grid(device):
    """The singers, with a key and with none: (offset, factor, error, how usual among anybody, how usual among those who need Rescue),
    by offset, then factor and error."""
    out = []
    for free in (False, True):
        o = (torch.arange(FINE) + 0.5) / FINE - 0.5 if free else torch.arange(-2 * FINE, 2 * FINE + 1) / FINE
        rows = []
        for i, s in enumerate(STRETCH):
            for k, e in enumerate(ERROR):
                usual = []
                for crowd in CROWDS:
                    # The offset is counted at the first note sung, not at the middle of the song: squeezed intervals move it.
                    reach = torch.zeros(len(o))
                    for turn in range(-3, 4) if free else (0,):
                        for share, centre, wide in crowd["offset"]:
                            sd = math.hypot(wide, SPREAD * (1 - s), 0.05)
                            reach += share * torch.exp(-0.5 * ((o + turn - centre) / sd) ** 2) / sd
                    usual.append(crowd["stretch"][i] * crowd["error"][k] * reach + 1e-9)
                rows.append(torch.stack([o, torch.full_like(o, s), torch.full_like(o, e), *usual], 1))
        out.append(torch.stack(rows, 1).reshape(-1, 5).to(device))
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


def _some(y, dur, steady, there, mask, minor, bold, heard, seconds, free, causal):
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

    # How well every state explains every stretch: for every singer how near each of the notes around the pitch is, then a matrix product with
    # how usual those notes are in every kind of melody and key. On the card in half precision: y - n and (1 - s) (n - pivot) are
    # small numbers, differences of the pitches themselves would not be exact.
    small = torch.float16 if device.type == "cuda" and HALF else y.dtype
    at = torch.arange(-REACH, REACH + 1, device=device)
    around = torch.round(y)[..., None] + at                                      # B, J, WINDOW
    sharp = torch.reciprocal(torch.sqrt((e * length_factor(dur.clamp(min=0.03), POWER)[..., None]) ** 2 + FLOOR ** 2)).to(small)[:, :, None]   # B, J, 1, S
    z = (y[..., None] - around)[..., None].to(small) - o.to(small) + (1 - s).to(small) * (around - pivot[..., None])[..., None].to(small)
    z = z.mul_(sharp).clamp_(-200, 200).square_().mul_(0.2).add_(1).reciprocal_().pow(3).mul_(sharp)                                         # a Student's t, 5 degrees of freedom
    d = profile.gather(2, (around.long() % 12).reshape(B, 1, J * WINDOW).expand(-1, P, -1)).reshape(B, P, J, WINDOW).transpose(1, 2)         # B, J, P, WINDOW
    fit = torch.matmul(d, z.to(y.dtype))                                         # B, J, P, S
    del z
    w = there * ((steady - REST) / FULL).clamp(0, 1) * (torch.arange(J, device=device) >= first)     # what came before it cannot be placed yet
    evidence = (torch.log((1 - STRANGE) * 0.3796 * s * fit + STRANGE / 12) * w[..., None, None]).reshape(B, J, P * S)
    crowd = torch.log((1 - bold[:, None]) * singers[:, 3] + bold[:, None] * singers[:, 4])                                                   # B, S
    post = torch.softmax((usual[None, :, None] + crowd[:, None]).reshape(B, 1, P * S) + _running(evidence, causal), -1)
    del evidence, fit
    both = post.reshape(B, J, P, S)
    melody, singer = both.sum(3), both.sum(2)                                    # B, J, P and B, J, S
    kinds = melody.reshape(B, J, SORTS, -1).sum(3)
    key = melody.reshape(B, J, SORTS, KEYS).sum(2) if free else None
    about = torch.stack([o, s - 1, torch.log(e)], 1)
    mean = singer @ about
    facts = torch.cat([mean, (singer @ about ** 2 - mean ** 2).clamp(min=0).sqrt()], -1)
    calm = singer @ ((e < 0.2) & (o.abs() < 0.3) & (s > 0.93)).to(y.dtype)
    # Who stands for all of them when a note is weighed, and the notes expected of each: P(singer, note of the octave) (B, J, some, 12).
    if free:
        offset, factor, error = (v.expand(1, 1, S) for v in (o, s, e))
        said = torch.matmul(both.transpose(2, 3), profile[:, None])
    else:
        u = (torch.arange(STATES, device=device, dtype=y.dtype) + 0.5) / STATES
        k = torch.searchsorted(torch.cumsum(post, 2).contiguous(), u.expand(B, J, STATES).contiguous()).clamp(max=P * S - 1)
        offset, factor, error = singers[k % S][..., :3].unbind(-1)               # B, J, STATES
        said = profile.gather(1, (k // S).reshape(B, J * STATES, 1).expand(-1, -1, 12)).reshape(B, J, STATES, 12) / STATES
    del post, both
    begun = torch.arange(J, device=device)[None] > first if causal else torch.ones(B, J, dtype=torch.bool, device=device)

    def answer(pitch, longer, blur):
        """log p(pitch | note), all singers together, and log of that times P(note): (B, J, WINDOW)."""
        m = torch.round(pitch)[..., None] + at                                    # B, J, WINDOW
        c = torch.where(begun, pivot, pitch)[..., None]
        sharp = torch.reciprocal(torch.sqrt((error * longer[..., None]) ** 2 + (blur[..., None] if torch.is_tensor(blur) else blur) ** 2)).to(small)
        z = (pitch[..., None] - m)[..., None].to(small) - offset[:, :, None].to(small) + (1 - factor)[:, :, None].to(small) * (m - c)[..., None].to(small)
        z = z.mul_(sharp[:, :, None]).clamp_(-200, 200)
        p = z.square_().mul_(0.2).add_(1).reciprocal_().pow(3).mul_(sharp[:, :, None]).to(y.dtype)                                      # B, J, WINDOW, some
        d = said.gather(3, (m.long() % 12)[:, :, None].expand(-1, -1, said.shape[2], -1)).transpose(2, 3)
        both, alone = (p * d).sum(-1), d.sum(-1)
        return torch.log(both / alone.clamp(min=1e-9) + 1e-9), torch.log(both + 1e-9)
    whole, belief = answer(y, length_factor(dur.clamp(min=0.03), POWER), FLOOR)
    asked = [answer(heard[..., m], length_factor(seconds[..., m] + 0.12, POWER), settling(seconds[..., m]))[0] for m in range(M)] if causal else [whole]
    if key is None:
        key = torch.zeros(B, J, KEYS, device=device, dtype=y.dtype)
        key.scatter_(2, torch.where(minor, 12, 0)[:, None, None].expand(-1, J, 1), 1.0)
    return whole, belief, torch.stack(asked, 2), key, kinds, facts, calm


@torch.no_grad()
def listen(y, dur, steady, count, mask, minor, bold, heard, seconds, causal=True, split=None):
    """bold (B): Rescue Amount, 0 in the normal mode. split: the first so many songs are the ones without a key, when the caller knows (it
    saves waiting for the card).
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
    songs = max(1, AT_ONCE.get(y.device.type, 256) // J)
    parts = []
    for some, alone in [(k, True) for k in order[:split].split(songs)] + [(k, False) for k in order[split:].split(songs)]:
        if len(some):
            parts.append(_some(y[some], dur[some], steady[some], there[some], mask[some], minor[some], bold[some], heard[some], seconds[some], alone, causal))
    back = torch.argsort(order)
    return tuple(torch.cat(p)[back] for p in zip(*parts))
