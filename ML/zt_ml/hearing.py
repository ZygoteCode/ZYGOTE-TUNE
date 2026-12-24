"""From the notes that were sung to what the plug-in hears of them.

The planner does not see notes. It cuts the performance wherever the pitch moves on, tells the network every stretch longer than
30 ms, scoops, glides and falls included, and asks it at every moment which note is being sung. How it cuts is not modelled here
but copied: every simulated note takes a real one of about the same length and the same place between two notes of the key, and
every step from one note to the next a real step of about the same size, pause and lengths (ML/build_hearing.py: twenty songs
of real voices through the C++ planner, at eight tunings, Live and Standard). With them come their scraps, the pitch heard so
far at every moment, and which note a musician heard there. Everything happens in batches on the training device.
"""
from __future__ import annotations

import functools
import math
from pathlib import Path

import numpy as np
import torch

TABLES = Path(__file__).resolve().parents[1] / "data" / "hearing.npz"
# How often two notes are heard as one, measured on the same songs (build_hearing.py prints it): with a key set, with none; pause < 20 ms, 20-100;
# same pitch, semitone, tone, wider; length of the shorter one, under 0.08 s, 0.12, 0.2, 0.4 and beyond.
JOINED = [[[[0.59, 0.58, 0.68, 0.54, 0.47], [0.26, 0.38, 0.48, 0.42, 0.0], [0.19, 0.12, 0.07, 0.03, 0.0], [0.02, 0.015, 0.0, 0.0, 0.0]],
           [[0.0, 0.05, 0.0, 0.0, 0.0], [0.055, 0.14, 0.075, 0.085, 0.0], [0.027, 0.01, 0.01, 0.0, 0.0], [0.0] * 5]],
          [[[0.47, 0.52, 0.59, 0.51, 0.44], [0.245, 0.33, 0.31, 0.235, 0.0], [0.125, 0.06, 0.018, 0.0, 0.0], [0.02, 0.017, 0.0, 0.0, 0.0]],
           [[0.0, 0.05, 0.0, 0.0, 0.0], [0.067, 0.086, 0.03, 0.053, 0.0], [0.0, 0.0, 0.012, 0.0, 0.0], [0.0] * 5]]]
SHORTER = (0.08, 0.12, 0.2, 0.4)
LOST_AT, LOST = [math.log(v) for v in (0.05, 0.07, 0.10, 0.15)], [0.55, 0.32, 0.03, 0.01]
# Pauses between two notes of a phrase, consonants mostly, in seconds: 17 quantiles; same pitch, semitone, tone, wider. In scores they are zero.
PAUSES = [[0.000, 0.000, 0.006, 0.012, 0.017, 0.023, 0.029, 0.046, 0.075, 0.099, 0.116, 0.134, 0.145, 0.180, 0.203, 0.273, 0.401],
          [0.000, 0.000, 0.000, 0.001, 0.006, 0.012, 0.020, 0.029, 0.046, 0.075, 0.099, 0.110, 0.134, 0.157, 0.186, 0.215, 0.447],
          [0.000, 0.000, 0.006, 0.006, 0.006, 0.006, 0.006, 0.006, 0.017, 0.023, 0.041, 0.070, 0.099, 0.123, 0.145, 0.186, 0.430],
          [0.000, 0.006, 0.006, 0.006, 0.006, 0.006, 0.023, 0.035, 0.058, 0.075, 0.093, 0.116, 0.139, 0.163, 0.203, 0.308, 0.441]]
LOOKS, SCRAPS, NONE = 8, 3, 9
EDGE = 7                                                                         # numbers before the scraps of an edge
CANDIDATES = 48
LOWEST, HIGHEST = -7.4, 75.2                                                     # rows: the tracker hears from 40 to 2500 Hz at most (PitchAnalyzer.cpp), whatever the tonic


def settling(seconds):
    """How far the pitch heard so far is from the pitch of the whole stretch, in semitones (one sigma): a first guess for the network."""
    return 0.08 + 0.50 * torch.exp(-seconds / 0.11)


def interpolate(x, at, value):
    """Piecewise linear, constant outside."""
    at, value = torch.as_tensor(at, device=x.device, dtype=x.dtype), torch.as_tensor(value, device=x.device, dtype=x.dtype)
    k = torch.searchsorted(at, x.contiguous()).clamp(1, len(at) - 1)
    w = ((x - at[k - 1]) / (at[k] - at[k - 1])).clamp(0, 1)
    return value[k - 1] + w * (value[k] - value[k - 1])


@functools.lru_cache(maxsize=2)
def copies(device):
    """Mains and edges of Standard, Live, and the same with no key set; where each part begins and how long it is."""
    z = np.load(TABLES)

    def join(k):
        parts = [z[f"{m}_{k}"] for m in ("standard", "live", "standard_free", "live_free")]
        size = np.array([len(p) for p in parts])
        return torch.tensor(np.concatenate(parts), device=device), torch.tensor(np.stack([np.cumsum(size) - size, size], 1), device=device)
    return *join("mains"), *join("edges")


def border(y, mask):
    """Distance of a pitch from the nearest place where the tracker changes its mind, half-way between two notes of the key."""
    n = torch.arange(-12, 25, device=y.device)
    allowed = mask[:, n % 12]                                                     # B, 37
    up = torch.where(allowed, n, 99).flip(1).cummin(1).values.flip(1)            # the nearest allowed note from here on
    up = torch.cat([up[:, 1:], up[:, :1] * 0 + 99], 1)
    half = torch.where(allowed & (up < 99), 0.5 * (n + up), 99.0)                # B, 37
    grid = (torch.arange(240, device=y.device) + 0.5) / 20
    table = (grid[None, :, None] - half[:, None]).abs().amin(2)
    return table.gather(1, ((y % 12) * 20).long().clamp(0, 239))


def breathe(note, dur, gap, gen):
    """Scores tie one note to the next, voices hardly ever: real pauses where the score has none, taken from the note before."""
    B, S = note.shape
    gap = torch.where(gap < 0.02, torch.zeros_like(gap), gap)                    # a tick between two notes of a score is no silence
    kind = torch.diff(note, dim=1, prepend=note[:, :1]).abs().clamp(max=3)
    u = torch.rand(B, S, generator=gen, device=note.device) * 15.999
    table, k = torch.tensor(PAUSES, device=note.device), u.long()
    pause = table[kind, k] + (u - k) * (table[kind, k + 1] - table[kind, k])
    pause = torch.where((gap < 0.02) & (torch.arange(S, device=note.device) > 0), pause, torch.zeros_like(pause))
    before = torch.cat([dur[:, :1], dur[:, :-1]], 1)
    pause = torch.minimum(pause, 0.5 * before)
    return dur - torch.cat([pause[:, 1:], 0 * pause[:, :1]], 1), gap + pause


def hear(note, y, dur, gap, mask, singer, gen: torch.Generator, length, tries=4, studio=False, live=None, aim=None, place=None):
    """note, y, dur, gap: B, S notes that were sung. Returns a dictionary:
    y, dur, steady, gap (B, length): the stretches told to the network (pitch, length, how much of it rested, pause before);
        count (B): how many; whole (B, length): the note meant with each, -1 for none and past the end; at (B, length): when it began,
        in the seconds of the notes that were sung;
    label, heard, seconds, rested, weight (B, length, tries): moments at which the network is asked, while the stretch of that
        place goes on: the note being sung, pitch, seconds and rest heard so far, and the sung time the moment stands for;
    with aim and place (singer.sing), what only a simulator knows (B, length): aimed: where the singer was aiming with that note, no
        number for a scrap; spot: which note of which phrase it is, -1 for a scrap.
    studio: one question for each stretch, when it is over."""
    B, S = y.shape
    device, J = y.device, length
    r = lambda *shape: torch.rand(shape, generator=gen, device=device)
    mains, many, edges, more = copies(device)
    order = torch.arange(S, device=device).expand(B, S)
    start = torch.cumsum(gap + dur, 1) - dur

    # Notes heard as one, and short ones not heard at all.
    kind = torch.diff(note, dim=1, prepend=note[:, :1]).abs().clamp(max=3)
    shorter = torch.bucketize(torch.minimum(dur, torch.cat([dur[:, :1], dur[:, :-1]], 1)), torch.tensor(SHORTER, device=device))
    p = torch.tensor(JOINED, device=device)[mask.all(1).long()[:, None], (gap >= 0.02).long(), kind, shorter] * (gap < 0.10)
    group = torch.cumsum(~((r(B, S) < p) & (order > 0)), 1) - 1
    zero = torch.zeros(B, S, device=device)
    size = zero.scatter_add(1, group, dur)
    pitch = zero.scatter_add(1, group, dur * y) / size.clamp(min=1e-6)
    first = torch.full((B, S), S - 1, device=device).scatter_reduce(1, group, order, "amin")
    last = torch.zeros(B, S, dtype=torch.long, device=device).scatter_reduce(1, group, order, "amax")
    longest = dur + 1e-6 * order
    longest = longest == zero.scatter_reduce(1, group, longest, "amax").gather(1, group)
    of_longest = lambda v: torch.zeros(B, S + 1, dtype=v.dtype, device=device).scatter(1, torch.where(longest, group, S), v)[:, :S]
    label = of_longest(note)
    inner = [zero.scatter_add(1, group, dur * aim) / size.clamp(min=1e-6), of_longest(place)] if aim is not None else []
    alive = (size > 0) & (r(B, S) > interpolate(torch.log(size.clamp(min=1e-3)), LOST_AT, LOST))
    at = torch.where(alive, torch.cumsum(alive, 1) - 1, S)
    pack = lambda v: torch.zeros(B, S + 1, dtype=v.dtype, device=device).scatter(1, at, v)[:, :S]
    size, pitch, first, last, label, groups = pack(size), pack(pitch), pack(first), pack(last), pack(label), alive.sum(1)
    inner = [pack(v) for v in inner]
    begin, finish = start.gather(1, first), (start + dur).gather(1, last)
    there = order < groups[:, None]
    span = (finish - begin).clamp(min=0.02)

    # A real note for every note, a real step for every step: the most alike of some drawn at random.
    live = torch.zeros(B, 1, dtype=torch.bool, device=device) if studio else (r(B, 1) < 0.5) if live is None else torch.full((B, 1), bool(live), device=device)
    kind = live.long()[:, 0] + 2 * mask.all(1)                                   # with no key the tracker may stop at any semitone
    pick = lambda n: n[kind, 0][:, None, None] + torch.minimum((r(B, S, CANDIDATES) * n[kind, 1][:, None, None]).long(), n[kind, 1][:, None, None] - 1)
    came, goes = y.gather(1, first), y.gather(1, last)                           # the first and the last of the notes heard as one
    length_, edge_, leaving, coming = torch.log(span), border(pitch, mask), border(goes, mask), border(came, mask)
    k = pick(many)
    far = (length_[..., None] - torch.log(mains[k, 0].clamp(min=0.02))).abs() / 0.15 + (edge_[..., None] - mains[k, 1]).abs() / 0.15
    main = k.gather(2, far.argmin(2, keepdim=True))[..., 0]
    nxt = lambda v: torch.cat([v[:, 1:], v[:, -1:]], 1)
    step, pause = nxt(came) - goes, (nxt(begin) - finish).clamp(min=0)
    k = pick(more)
    e = edges[k][..., :EDGE - 1]
    far = (step[..., None] - e[..., 0]).abs() / (0.35 + 0.25 * step[..., None].abs()) + torch.log((pause[..., None] + 0.01) / (e[..., 1] + 0.01)).abs() \
        + (length_[..., None] - torch.log(e[..., 2].clamp(min=0.02))).abs() / 0.4 + (nxt(length_)[..., None] - torch.log(e[..., 3].clamp(min=0.02))).abs() / 0.4 \
        + (leaving[..., None] - e[..., 4]).abs() / 0.3 + (nxt(coming)[..., None] - e[..., 5]).abs() / 0.3
    edge = k.gather(2, far.argmin(2, keepdim=True))[..., 0]

    # The stretches in the order they are told: a note, the scraps on the way to the next one.
    m, e = mains[main][..., :5], edges[edge]
    scraps = e[..., EDGE:].reshape(B, S, SCRAPS, 6 + 4 * LOOKS)[..., :6]
    shake = torch.exp(0.25 * torch.randn(B, 1, generator=gen, device=device))     # some voices hold a note better than others
    silent = torch.cat([e[..., EDGE - 1:EDGE], scraps[..., 3]], 2)               # pauses before the next note, before each scrap
    most = silent.argmax(2, keepdim=True)
    silent = silent.scatter(2, most, (silent.gather(2, most) + (pause - e[..., 1])[..., None]).clamp(0, 10))
    how, value = scraps[..., 4], scraps[..., 5]
    way = torch.where(how == 0, goes[..., None] + value * step[..., None], torch.where(how == 1, goes[..., None], nxt(came)[..., None]) + value)
    way = way + 12 * (torch.ceil((LOWEST - way).clamp(min=0) / 12) - torch.ceil((way - HIGHEST).clamp(min=0) / 12))    # beyond its reach the tracker takes another octave
    flag = torch.cat([there[..., None], (scraps[..., 0] > 0) & (order < groups[:, None] - 1)[..., None]], 2).reshape(B, 4 * S)
    row = lambda a, b: torch.cat([a[..., None], b], 2).reshape(B, 4 * S)
    lasts = span * m[..., 2].clamp(0.2, 1.6)
    pieces = dict(y=row(pitch + m[..., 4] * shake, way), dur=row(lasts, scraps[..., 1]), steady=row(lasts * m[..., 3], scraps[..., 2]),
                  gap=row(torch.cat([torch.ones(B, 1, device=device), silent[:, :-1, 0]], 1), silent[..., 1:]),
                  at=row(begin, finish[..., None].expand(B, S, SCRAPS)))
    seat = torch.where(flag, torch.cumsum(flag, 1) - 1, J).clamp(max=J)
    write = lambda v: torch.zeros(B, J + 1, dtype=v.dtype, device=device).scatter(1, seat, v)[:, :J]
    out = {k: write(v) for k, v in pieces.items()}
    out["gap"] = torch.round(out["gap"] * 400) / 400                              # the planner counts frames of 2.5 ms
    count = flag.sum(1).clamp(max=J)
    out["count"] = count
    inside = order.new_zeros(1) + torch.arange(J, device=device) < count[:, None]

    # The moments, and the note sung at each of them.
    which = write(torch.arange(4 * S, device=device).expand(B, 4 * S))            # B, J: which piece is told at every place
    g, slot = which // 4, which % 4
    of = lambda v: v.gather(1, g)
    looks = torch.where((slot == 0)[..., None, None], mains[:, 6:].reshape(-1, LOOKS, 4)[of(main)],
                        edges[:, EDGE:].reshape(-1, SCRAPS, 6 + 4 * LOOKS)[of(edge), (slot - 1).clamp(min=0), 6:].reshape(B, J, LOOKS, 4))
    code = looks[..., 3]
    f1, l1, f2 = of(first), of(last), of(nxt(first))
    if studio:
        looks, tries = None, 1
    else:
        # A moment anywhere in the stretch, and what was heard of the real one after as many seconds: a voice settles in its own time, however
        # long the note. Once the real one is over it goes on as in its second half.
        u, a_note = r(B, J, tries), (slot == 0)[..., None]
        t, took = u * out["dur"][..., None], (mains[of(main), 0] * mains[of(main), 2]).clamp(min=0.01)[..., None]
        beyond = a_note & (t >= took)
        some = torch.where(beyond, 0.5 + 0.5 * r(B, J, tries), torch.where(a_note, t / took, u))
        looks = looks.gather(2, (some * LOOKS).long().clamp(max=LOOKS - 1)[..., None].expand(B, J, tries, 4))
        seconds = torch.where(beyond, t, looks[..., 0])
        now = of(begin)[..., None] + u * of(span)[..., None]
        own = (torch.searchsorted(start, now.reshape(B, J * tries), right=True).reshape(B, J, tries) - 1).clamp(min=0)
        own = torch.minimum(torch.maximum(own, f1[..., None]), l1[..., None])
        c = looks[..., 3]
        index = torch.where(a_note, own, torch.where(c == 0, l1[..., None], f2[..., None]))
        there_ = lambda v: v.gather(1, index.reshape(B, J * tries)).reshape(B, J, tries)
        # Of notes heard as one the plug-in hears the mean so far.
        sums = [torch.cumsum(v, 1) - v for v in ((dur * y).double(), dur.double())]
        part = torch.minimum((now - there_(start)).clamp(min=1e-3), there_(dur))
        above, below = (there_(v) - v.gather(1, f1)[..., None] for v in sums)
        mean = ((above + part * there_(y)) / (below + part)).to(y.dtype)
        heard = torch.where(a_note, mean + (mains[of(main), 4] * shake)[..., None], out["y"][..., None]) + looks[..., 2] * shake[..., None]
        out |= dict(label=torch.where((c == NONE) | ~inside[..., None], -1, there_(note)), heard=heard, seconds=seconds, rested=looks[..., 1] * seconds / looks[..., 0].clamp(min=0.0025),
                    weight=(out["dur"] * inside)[..., None].expand(B, J, tries) / tries)
    ends = torch.where((code == 0).sum(2) >= (code == 1).sum(2), note.gather(1, l1), note.gather(1, f2))
    whole = torch.where(slot == 0, of(label), torch.where((code == NONE).sum(2) > LOOKS // 2, -1, ends))
    out["whole"] = torch.where(inside, whole, -1)
    if inner:
        a_note = inside & (slot == 0)
        out |= dict(aimed=torch.where(a_note, of(inner[0]), float("nan")), spot=torch.where(a_note, of(inner[1]), -1))
    if studio:
        one = lambda v: v[..., None]
        out |= dict(label=one(out["whole"]), heard=one(out["y"]), seconds=one(out["dur"]), rested=one(out["steady"]), weight=one(out["dur"] * (out["whole"] >= 0)))
    return out
