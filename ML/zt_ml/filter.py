"""What can be known exactly of singer and key, for all moments of all songs at once.

A singer is an offset, an interval factor and a typical error; a song has one of 24 keys and is of one of two kinds (steps.KINDS: songs,
triads). Given these a note depends on the one before it and on nothing else, and what the one before it was is judged from its own pitch.
How well a state explains the song so far is then a sum over the stretches, and the posterior at every place is the softmax of a running
sum: no loop over the song.

    log P(state | y_1 .. y_{j-1}) = log prior(state) + sum_{i<j} 0.993^(j-i) w_i log( 0.94 sum_n E_state(n) f(y_i | n, singer) + 0.06 / 12 ) + const
    E_state(n) = s D_state(n) / 2 + sqrt(s) sum_m P(m | y_l, state) T_state(n | m) / 2       m: the note of l, the last stretch before i that rested

D is how usual the notes of the octave are, T how melodies move from each of them (steps.py, counted on real ones), s the interval factor: squeezed
intervals bring more notes near any pitch, and without it such a singer explains everything. By the book the steps, a whole probability, need no
such factor; real stretches carry pieces of the way from note to note, which shorten what is heard, and its root does best. Both halves
and the root were chosen on 145 melodies of the training side: +1.9 points (1.1 to 2.9) with a key set, +0.7 with none.

Songs repeat themselves. Wherever the last six notes that rested went the same way before, in pitch and rhythm, what came there is expected
again (remembered(), in closed form): +0.5 points (0.3 to 0.8) on 100 melodies of the training side with a key set, +0.3 with none.

What is believed of a singer before a note is sung depends on what the user said with Rescue Amount (bold): a mixture of two crowds, anybody
and those who need Rescue (CROWDS; the simulator draws its singers from the same two, singer.draw).

With a key set by the user there are 2 x 609 states; with none (the scale left on Chromatic) 2 x 3528, the key being one of the unknowns
and the offset within half a semitone, because a song sung a semitone lower is the same song in another key. Then the offset is only known on a
circle: a singer 55 cents flat is as well 45 cents sharp in the next key, and the names of the notes would jump between the two. Within a
eighth of a tone, and as long as little is known of the singer, the nearest name is the right one; beyond, the side from which the singer got
there is kept, up to 75 cents, and the song keeps one name for every note. (Without the second condition one song in sixty of a singer in
tune was named a semitone off because of its first notes; with it none in 240.) With a key, 32 states drawn at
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
from .steps import KIND_SHARE, KINDS, STEPS

REACH, WINDOW, KEYS, SORTS = 8, 17, 24, len(KINDS)
ROWS = 72                                                 # notes told apart: six octaves from the lowest tonic
FAR = 27                                                  # steps from -13 (anything beyond an octave) to 13
CLOSE = 5                                                 # with no key set the offset is within half a semitone: further notes than these say nothing of a step
LINKED = 0.5                                              # how much a note follows from the last real one; the rest is how usual it is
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
REPEATED = 0.25                                           # with a key set, how much a note says when it is the last one again
CONTEXT, TOLERANT, NOVEL, TRUST = 6, 0.2, 0.2, 0.9        # notes compared; what a note that differs still counts; how much of a match new music is worth; at most
RHYTHM = 0.35                                             # how much the lengths of two notes that agree may differ (one sigma of the logarithm)
REST, FULL, STRANGE, FLOOR = 0.01, 0.15, 0.06, 0.06   # seconds of rest that say nothing, and everything; share of stretches that are anything; semitones
WALK = 0.07                                               # semitones the reference of a singer moves from stretch to stretch
AT_A_TIME = 8                                             # stretches between two steps of the reference in training: one after the other is slow on the card
ANEW = (0.01, 0.002)                                      # how likely somebody else might as well be singing from here on: live, and in a take that is over
AFTER_ALL, OFTEN, AS_FLAT = 0.25, 0.98, 0.5               # with a singer who is remembered: how likely it is somebody else; what a stretch counts for how they are on the whole; how
                                                          # likely they are as flat or sharp again
WINDS = 3                                                 # with no key set, how many semitones the reference may be from the key, either way
MOVES = (0.01, 0.002)                                     # how likely the reference is somewhere else from here on, in the same key: live, and in a take that is over
KEEP = 4.0                                                # the names of the notes stay until others are so many times likelier
LEASH = (1.0, 0.0, 0.6)                                   # how much it counts, for the names, that so large a distance from the key is unusual: when nobody said
                                                          # anything of the singer, and from this Rescue Amount on, when they may be anywhere
WALKS = (0.04, 0.07, 0.07)                                # with no key set, WALK by how much the singer errs: who sings precisely drifts slowly too
STEADIER = (0.1, 1.0, 1.0)                                # ... times this, by how much the singer errs: who sings precisely does not lose the key
CHANGES = (0.002, 0.0007)                                 # how likely the song changes key here, the singer staying where they are
UP = {1: 0.36, 2: 0.32, 3: 0.08, 4: 0.03, 5: 0.05, 7: 0.03, -1: 0.04, -2: 0.05, -3: 0.04}                      # by how many semitones songs do
ELSE = (0.0001, 0.00005)                                    # how likely the key is another from here on
AGREES = 0.25                                             # how much it counts, for the names of the notes, that they agree with a backing track
AT_ONCE = {"cuda": 16384, "cpu": 256}                  # stretches computed together: what fits in memory, or in the cache
HALF = {"cuda"}                                       # where the large tables are in half precision (training); the exams want what the plug-in computes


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


@functools.lru_cache(maxsize=4)
def moves(device):
    """P(step | key, note of the octave before) (KEYS, 12 FAR)."""
    t = torch.tensor(STEPS, device=device)
    edge = torch.full((2, 12, 1), 2e-5, device=device)
    turned = (torch.arange(12, device=device) - torch.arange(12, device=device)[:, None]) % 12   # root, note -> degree
    return torch.cat([edge, t, edge], 2)[:, turned].reshape(KEYS, 12 * FAR)


@functools.lru_cache(maxsize=4)
def chains(device):
    """P(step | kind of melody, key, note of the octave before) (SORTS, KEYS, 12, FAR): as counted for songs; for triads the same steps, as
    far as they lead to a note of the triad."""
    songs = moves(device).reshape(KEYS, 12, FAR)
    to = (torch.arange(12, device=device)[:, None] + torch.arange(-13, 14, device=device)) % 12
    triads = songs * profiles(device)[1][:, to]
    return torch.stack([songs, triads / triads.sum(2, keepdim=True)])


@functools.lru_cache(maxsize=8)
def _roads(device, dtype, reach):
    """From P(note before, step) to the note that comes, as places in a flat table: for the 2 reach + 1 notes around the last one and the
    2 reach + FAR that are one step from any of them (12 middles, before, after), 12 FAR where there is no way."""
    before = torch.arange(2 * reach + 1, device=device)[:, None]
    step = torch.arange(2 * reach + FAR, device=device) - before
    chroma = (torch.arange(12, device=device)[:, None, None] + before - reach) % 12
    return torch.where((step >= 0) & (step < FAR), chroma * FAR + step.clamp(0, FAR - 1), 12 * FAR)


def _running(v, weight, start, causal):
    """start + the sum over the stretches before every place of weight x v, and after it for the studio; those far away count less. Shifted,
    not subtracted: what belongs to the place itself never enters, not even as a rounding error."""
    B, J, N = v.shape
    g = MEMORY ** -torch.arange(J, device=v.device, dtype=start.dtype)
    out = start.expand(B, J, N).clone()
    if J > 1:
        past = (v[:, :-1] * (weight * g)[:, :-1, None]).cumsum_(1)
        out[:, 1:].addcmul_(past, (1 / g)[None, 1:, None])
        if not causal:
            coming = (v[:, 1:] * (weight / g)[:, 1:, None]).flip(1).cumsum_(1).flip(1)
            out[:, :-1].addcmul_(coming, g[None, :-1, None])
    return out


@functools.lru_cache(maxsize=8)
def _steps(device, dtype, times=1):
    """How the offset moves from one stretch to the next, in sevenths of a semitone: to, from."""
    apart = torch.arange(4 * FINE + 1)[:, None] - torch.arange(4 * FINE + 1)[None]
    ways = torch.exp(-0.5 * (apart / FINE / (WALK * math.sqrt(times))) ** 2)
    return (ways / ways.sum(0, keepdim=True)).to(device, dtype)


def _walking(v, weight, start, causal, first=None):
    """With a key set. As _running(), for a singer whose reference moves: from stretch to stretch the offset walks a little, and now and then somebody else might
    as well be singing. A forward pass, and one from the end for the studio. first: P(state) before anything is sung, when the singer is known."""
    B, J, N = v.shape
    n, L = 4 * FINE + 1, len(STRETCH) * len(ERROR)
    P = N // (n * L)
    size = min(J, AT_A_TIME) if v.device.type in HALF else 1
    ways = _steps(v.device, start.dtype, size)                                   # in 32 bits on the card too: half precision has no small probabilities
    anybody, renew = torch.softmax(start.expand(B, 1, N)[:, 0], -1), 1 - (1 - ANEW[0 if causal else 1]) ** size

    def move(q, back):
        """P(state) one stretch on; back: how well what comes after agrees with every state, one stretch before."""
        anew = (anybody * q).sum(1, keepdim=True) if back else anybody
        q = torch.matmul(ways.T if back else ways, q.reshape(B, P, n, L))
        return (1 - renew) * q.reshape(B, N) + renew * anew

    def go(q, back=False):
        out = torch.empty(B, J, N, device=v.device, dtype=start.dtype)
        for i in range(0, J, size):
            here = slice(J - min(J, i + size), J - i) if back else slice(i, i + size)
            says = v[:, here].to(start.dtype) * weight[:, here, None]
            says = says.flip(1).cumsum(1).flip(1) if back else says.cumsum(1)    # what the stretches of this step have said when each of them is over
            before = torch.nn.functional.pad(says[:, 1:], (0, 0, 0, 1)) if back else torch.nn.functional.pad(says[:, :-1], (0, 0, 1, 0))
            out[:, here] = torch.log(q + 1e-30)[:, None] + before
            whole = says[:, 0] if back else says[:, -1]
            q = q * torch.exp(whole - whole.amax(1, keepdim=True))
            q = move(q / q.sum(1, keepdim=True).clamp(min=1e-30), back)
        return out
    before = go(anybody if first is None else first)
    return before if causal else before + go(torch.full_like(anybody, 1.0 / N), True)


def _far(bold, dtype, device):
    """How usual it is that a singer has these habits and is so far from the key, up to WINDS semitones and a half: (B, distances, L)."""
    x = torch.arange(-WINDS * FINE - FINE // 2, WINDS * FINE + FINE // 2 + 1, device=device, dtype=dtype) / FINE
    i, k = torch.arange(len(STRETCH), device=device).repeat_interleave(len(ERROR)), torch.arange(len(ERROR), device=device).repeat(len(STRETCH))
    s, out = torch.tensor(STRETCH, device=device, dtype=dtype)[i], 1e-9
    for c, of in enumerate(CROWDS):
        reach = 0.0
        for share, centre, wide in of["offset"]:
            sd = torch.sqrt(wide ** 2 + (SPREAD * (1 - s)) ** 2 + 0.05 ** 2)     # counted at the first note sung, not at the middle of the song: squeezed intervals move it
            reach = reach + share * torch.exp(-0.5 * ((x[:, None] - centre) / sd) ** 2) / sd
        reach = reach * (torch.tensor(of["stretch"], device=device, dtype=dtype)[i] * torch.tensor(of["error"], device=device, dtype=dtype)[k])
        out = out + ((1 - bold) if c == 0 else bold)[:, None, None].to(dtype) * reach
    return out / out.sum((1, 2), keepdim=True)


def _kept(mass):
    """A singer half-way between two keys is as well in the one as in the other, and the names of the notes must not jump between the two: the reference that
    was chosen is followed, half a semitone around it, until another is KEEP times likelier. mass: P(distance from the key) (B, J, X). Returns which
    distances count."""
    if mass.device.type != "cpu":                                                # a loop over the song, of small numbers
        return _kept(mass.cpu()).to(mass.device)
    B, J, X = mass.shape
    half = FINE // 2
    total = torch.cumsum(torch.nn.functional.pad(mass, (half + 1, half)), 2)
    near = total[..., FINE:] - total[..., :-FINE]                                # B, J, X: how likely the reference is within half a semitone of every place
    x = torch.arange(X)
    out, c = torch.empty_like(mass), near[:, 0].argmax(1)
    best = near.argmax(2)
    most = near.amax(2)
    for j in range(J):
        around = (x[None] - c[:, None]).abs()
        stay = torch.where(around <= 2, near[:, j] - 1e-6 * around, -1.0).argmax(1)
        c = torch.where(most[:, j] > KEEP * near[:, j].gather(1, stay[:, None])[:, 0], best[:, j], stay)
        out[:, j] = (x[None] - c[:, None]).abs() <= half
    return out


def _standing(v, weight, start, causal):
    """As _running(), with no key set, for a song that may change key: P(key as it is sung, offset) (B, J, KEYS, FINE), habits and kinds of melody together."""
    B, J, N = v.shape
    size = min(J, AT_A_TIME) if v.device.type in HALF else 1
    changes = 1 - (1 - CHANGES[0 if causal else 1]) ** size
    g = MEMORY ** torch.arange(size + 1, device=v.device, dtype=start.dtype)
    start = start[:, 0]                                                          # B or 1, N

    def on(s, way):
        """What was known, faded, or the key is another from here on: log of how much likelier than at the beginning every state is."""
        q = torch.softmax(start + s, -1).reshape(B, SORTS, 2, 12, -1)
        q = (1 - changes) * q + changes * sum(by * torch.roll(q, way * up, 3) for up, by in UP.items())
        return torch.log(q.reshape(B, N) + 1e-30) - start

    def go(back):
        s, out = torch.zeros(B, N, device=v.device, dtype=start.dtype), []
        for i in range(0, J, size):
            here = slice(J - min(J, i + size), J - i) if back else slice(i, i + size)
            e = v[:, here].to(start.dtype) * weight[:, here, None]
            if back:
                e = e.flip(1)
            n = e.shape[1]
            fade = g[:n]                                                         # what is k stretches further away counts that much less
            before = (torch.cumsum(e / fade[None, :, None], 1) - e / fade[None, :, None]) * fade[None, :, None]
            known = s[:, None] * fade[None, :, None] + before
            out.append(known.flip(1) if back else known)
            s = on((s * fade[-1] + before[:, -1] + e[:, -1]) * g[1], -1 if back else 1)
        return torch.cat(out[::-1] if back else out, 1)
    s = go(False)
    return s if causal else s + go(True)


def _wandering(v, weight, far, causal, known=None, says_key=None, under=None, instead=None, leash=None):
    """With no key set: the key has a name, which stays; the singer has a reference, which walks, as far as it likes. States: kind of melody, key,
    distance of the reference from it, habits. What a stretch says of them depends on two things only, the key as it is sung (a semitone higher for every
    semitone the reference is above the key) and the offset within a semitone, as in _running(). v: what every stretch says (B, J, SORTS KEYS FINE L).
    known: P(state) to begin with, when song and singer are known (as `far`, with the keys: B, SORTS, 2, 12, X, L). says_key: P(key) from elsewhere, against
    how usual it is (B, J, KEYS). under(j, P(state as it is sung)): how well stretch j agrees with what sounded under it, were the key so many semitones lower,
    as a logarithm (B, 2 WINDS + 1). leash (B): LEASH. instead: what is to be added to log P(state) of every place, for that place alone (B, J, N).
    Returns log P(state as it is sung) (B, J, N); how likely the key is every number of semitones from it (B, J, SORTS KEYS, FINE, 2 WINDS + 1), says_key
    counted; the distance, in semitones (B, J); and which distances count (B, J, X).

    On the card the reference takes a step for every AT_A_TIME stretches: between two steps nothing moves, so what is known at the first of them and the sum
    of what the others say are enough for all."""
    B, J, N = v.shape
    L, W, dtype, device = len(STRETCH) * len(ERROR), 2 * WINDS + 1, far.dtype, v.device
    X = W * FINE
    size = min(J, AT_A_TIME) if device.type in HALF and under is None else 1
    apart = torch.arange(X, device=device)[:, None] - torch.arange(X, device=device)[None]
    speed = torch.tensor(WALKS, device=device)[:, None, None] * math.sqrt(size)
    ways = torch.exp(-0.5 * (apart / FINE / speed) ** 2)                         # by error: to, from
    # Steps much smaller than a seventh of a semitone: one now and then, so that on the whole it goes as far.
    small = (FINE * speed) ** 2 / 2
    rarely = torch.where(apart == 0, 1 - 2 * small, torch.where(apart.abs() == 1, small, torch.zeros_like(small)))
    ways = torch.where(FINE * speed < 0.45, rarely, ways).to(dtype)
    ways = ways / ways.sum(1, keepdim=True)
    share = torch.tensor(KIND_SHARE, device=device, dtype=dtype)[:, None, None]
    name = torch.tensor([0.65 / 12] * 12 + [0.35 / 12] * 12, device=device, dtype=dtype)
    turned = lambda f: f.transpose(1, 2)[:, None, None, None]                    # B, X, L -> B, 1, 1, 1, L, X: the places last, side by side, for the walk
    anybody = (share[None] * name.reshape(1, 1, 2, 12))[..., None, None] * turned(far)                                                       # B, SORTS, 2, 12, L, X
    usual = turned(far / far.sum(1, keepdim=True))                               # P(distance | habits)
    changes, other = (1 - (1 - r[0 if causal else 1]) ** size for r in (CHANGES, ELSE))
    moves = 1 - (1 - MOVES[0 if causal else 1] * torch.tensor(STEADIER, device=device, dtype=dtype).repeat(len(STRETCH))) ** size
    moves = moves[:, None]                                                       # by habits: L, 1
    stays = 1 - moves - changes - other
    another = lambda q, way: sum(by * torch.roll(q, way * up, 3) for up, by in UP.items())
    turns = range(-WINDS, WINDS + 1)
    all_, shape = (1, 2, 3, 4, 5), (SORTS, 2, 12, L)
    spread = lambda e: torch.cat([torch.roll(e, -u, 3) for u in turns], 5)       # by the key as it is sung (B, SORTS, 2, 12, L, FINE) -> by its name (..., X)
    gather = lambda q: torch.stack([torch.roll(p, u, 3) for u, p in zip(turns, q.split(FINE, 5))], 5)                                        # and back: ..., L, W, FINE
    last = lambda e: e.reshape(*e.shape[:-1], SORTS, 2, 12, FINE, L).transpose(-1, -2)                                                       # ..., N -> ..., SORTS, 2, 12, L, FINE

    def walk(q, w):                                                              # habits come with their errors in turn: ..., L, X
        return torch.stack([(q[..., k::len(ERROR), :].reshape(-1, X) @ w[k]).reshape(*q.shape[:4], -1, X) for k in range(len(ERROR))], 5).reshape(q.shape)

    def on(q):
        q = q / q.sum(all_, keepdim=True).clamp(min=1e-30)
        return stays * walk(q, ways.transpose(1, 2)) + moves * q.sum(5, keepdim=True) * usual + changes * another(q, 1) + other * anybody

    def back(q):
        q = q / q.amax(all_, keepdim=True).clamp(min=1e-30)
        return stays * walk(q, ways) + moves * (q * usual).sum(5, keepdim=True) + changes * another(q, -1) + other * (q * anybody).sum(all_, keepdim=True)
    post, how, mass = (v.new_empty(*size_, dtype=dtype) for size_ in ((B, J, N), (B, J, SORTS * KEYS, FINE, W), (B, J, X)))

    def keep(here, q, e):
        """What is known at the places `here`: q, and what is known besides of every one of them, as a logarithm (B, n, N)."""
        g = gather(q)                                                            # B, SORTS, 2, 12, L, W, FINE
        whole = torch.log(g.sum(5) + 1e-30)
        if leash is not None:
            g = g * (usual ** leash.to(dtype)[:, None, None, None, None, None]).reshape(*usual.shape[:-1], W, FINE)
        n = e.shape[1]
        p = last(e) + whole[:, None]                                             # B, n, SORTS, 2, 12, L, FINE
        p = p - p.amax((2, 3, 4, 5, 6), keepdim=True)
        p = p - torch.log(torch.exp(p).sum((2, 3, 4, 5, 6), keepdim=True))
        post[:, here] = p.transpose(5, 6).reshape(B, n, N)
        p = torch.exp(p)
        r = torch.einsum("bsmrluo,bnsmrlo->bnsmruo", g / torch.exp(whole)[..., None, :].clamp(min=1e-30), p)
        all_of = p.sum(5)                                                        # B, n, SORTS, 2, 12, FINE
        if says_key is not None:
            k = says_key[:, here].to(dtype).reshape(B, n, 1, 2, 12)
            r = r * torch.stack([torch.roll(k, u, 4) for u in turns], 5)[..., None]
        m = r.sum((2, 3, 4)).reshape(B, n, X)
        mass[:, here] = m / m.sum(2, keepdim=True).clamp(min=1e-30)
        how[:, here] = (r / all_of[..., None, :].clamp(min=1e-30)).reshape(B, n, SORTS * KEYS, W, FINE).transpose(3, 4)
    q = anybody.expand(B, *shape, X) if known is None else known.transpose(4, 5)
    q = q / q.sum(all_, keepdim=True)
    blocks = [slice(i, min(J, i + size)) for i in range(0, J, size)]
    ahead, agrees = [], []

    def told(here):
        return v[:, here].to(dtype) * weight[:, here, None]

    def says(k, e):
        e = spread(torch.exp(last(e - e.amax(1, keepdim=True))))
        return e if under is None else e * agrees[k]

    def compare(k, q):
        if under is not None:
            sung = gather(q).sum(5).transpose(4, 5).reshape(B, N)
            agrees.append(torch.exp(under(k, sung / sung.sum(1, keepdim=True))).repeat_interleave(FINE, 1)[:, None, None, None, None, :])
    for k, here in enumerate(blocks):
        e = told(here)
        if causal:
            keep(here, q, torch.cumsum(e, 1) - e)
        else:
            ahead.append(q)
        compare(k, q)
        if k + 1 < len(blocks):
            q = on(q * says(k, e.sum(1)))
    if not causal:
        q = torch.ones_like(anybody).expand(B, *shape, X)
        for k in range(len(blocks) - 1, -1, -1):
            e = told(blocks[k])
            whole = e.sum(1)
            rest = whole[:, None] - e                                            # all the others between the same two steps
            keep(blocks[k], ahead[k] * q, rest if instead is None else rest + instead[:, blocks[k]].to(dtype))
            ahead[k] = None
            if k:
                q = back(q * says(k, whole))
    kept = _kept(mass) if says_key is None else torch.ones_like(mass)            # a track holds the names by itself
    at = torch.arange(-WINDS * FINE - FINE // 2, WINDS * FINE + FINE // 2 + 1, device=device, dtype=dtype) / FINE
    mass = mass * kept
    return post, how * kept.reshape(B, J, 1, W, FINE).transpose(3, 4), (mass * at).sum(2) / mass.sum(2).clamp(min=1e-30), kept


def _put(pitch, centre, sharp, offset, factor, small):
    """How near every singer would put the notes around a pitch: the notes, and (1 + z^2 / 5)^-3 with z in units of their error, a Student's t
    with 5 degrees of freedom (..., WINDOW, singers). These are the largest tables of the whole training: one product of small matrices
    and two operations in place, nothing else."""
    m = torch.round(pitch)[..., None] + torch.arange(-REACH, REACH + 1, device=pitch.device)
    sung = torch.stack([pitch[..., None] - m, torch.ones_like(m), m - centre[..., None]], -1).to(small)     # small numbers: differences of pitches
    z = torch.matmul(sung, torch.stack([sharp, -offset * sharp, (1 - factor) * sharp], -2).to(small))
    torch.addcmul(z.new_ones(()), z, z, value=0.2, out=z)
    return m.long(), z.pow_(-3) if z.device.type == "cuda" else z.reciprocal_().pow_(3)


def _named(p, turn):
    """P(key) by the names of the notes. p: P(first name of the key, offset) (..., KEYS, FINE); turn: by how many semitones the names move (..., FINE)."""
    root = torch.arange(KEYS, device=p.device)
    return p.gather(-2, (root - root % 12)[:, None] + (root[:, None] + turn[..., None, :]) % 12).sum(-1)


def _some(y, dur, steady, there, mask, minor, bold, heard, seconds, free, causal, track=None, known=None, about=None):
    """Songs that all have a key set, or all none."""
    B, J, M = heard.shape
    device, dtype = y.device, y.dtype
    small = torch.float16 if device.type in HALF else dtype
    singers = _grid(torch.device(device))[int(free)].to(dtype)
    table, chain = profiles(torch.device(device)).to(dtype), chains(torch.device(device)).to(dtype)
    if free:                                                                     # what a melody may be: kind and key, or kind alone
        profile, chain = table.reshape(1, SORTS * KEYS, 12).expand(B, -1, -1), chain.reshape(1, SORTS * KEYS, 12, FAR)
        usual = torch.log(torch.tensor([p * q for p in KIND_SHARE for q in [0.65] * 12 + [0.35] * 12], device=device, dtype=dtype))
    else:
        profile = table[:, torch.where(minor, 12, 0)].transpose(0, 1) * mask[:, None]
        profile = profile / profile.sum(2, keepdim=True)
        chain = chain[:, torch.where(minor, 12, 0)].transpose(0, 1) * mask[:, (torch.arange(12, device=device)[:, None] + torch.arange(-13, 14, device=device)) % 12][:, None]
        chain = chain / chain.sum(3, keepdim=True).clamp(min=1e-9)
        usual = torch.log(torch.tensor(KIND_SHARE, device=device, dtype=dtype))
    P, S = profile.shape[1], len(singers)
    # The first stretch that rested is where the offset is counted; before it nothing is known. Where none ever does, live never begins (nobody
    # can know that none will come), and a whole take is counted from its first stretch.
    rested = (steady > 0.06) & (there > 0)
    first = torch.where(rested.any(1), rested.long().argmax(1), J if causal else 0)[:, None]
    pivot = y.gather(1, first % J)                                               # B, 1
    o, s, e = singers[:, 0], singers[:, 1], singers[:, 2]
    crowd = torch.log((1 - bold[:, None]) * singers[:, 3] + bold[:, None] * singers[:, 4])                                                   # B, S
    begun = torch.arange(J, device=device)[None] > first if causal else torch.ones(B, J, dtype=torch.bool, device=device)

    # How near this singer would put the notes around every stretch, and what that makes of it in every kind of melody and key.
    long = length_factor(dur.clamp(min=0.03), POWER)
    sharp = torch.reciprocal(torch.sqrt((e * long[..., None]) ** 2 + FLOOR ** 2)).to(small)                                                  # B, J, S
    m, near = _put(y, pivot.expand(B, J), sharp, o.to(small), s.to(small), small)
    near.mul_(sharp[:, :, None])                                                 # B, J, WINDOW, S
    d = profile.gather(2, (m % 12).reshape(B, 1, J * WINDOW).expand(-1, P, -1)).reshape(B, P, J, WINDOW).transpose(1, 2)                     # B, J, P, WINDOW
    if track is not None and not free:                                           # what sounds under a stretch makes some notes more usual there
        near = near * torch.exp(track["chord"]).gather(2, m % 12)[..., None].to(small)
    fit = torch.matmul(d.to(small), near)                                        # B, J, P, S

    # The last stretch before it that rested: which note it was, for every state, and where melodies go from there.
    last = torch.nn.functional.pad(torch.where(rested, torch.arange(J, device=device), -1).cummax(1).values[:, :-1], (1, 0), value=-1)       # B, J
    linked = LINKED * (last >= 0).to(small)[:, :, None, None]
    last = last.clamp(min=0)
    back = lambda v: v.gather(1, last.reshape(B, J, *[1] * (v.dim() - 2)).expand(-1, -1, *v.shape[2:]))
    reach = CLOSE if free else REACH                                             # notes on either side of a pitch that matter for a step
    C, middle = 2 * reach + 1, back(m[:, :, REACH:REACH + 1])[..., 0]            # the note the last one was nearest to
    now = near[:, :, REACH - reach:REACH + reach + 1]
    before, whole = back(now), back(fit)                                         # how near; all together (the state's belief is their ratio)
    peak = before.amax(2, keepdim=True).clamp_(min=1e-6)                          # in half precision a singer who would be nowhere near is zero
    before.div_(peak)
    whole.div_(peak).add_(1e-6)
    joint = torch.nn.functional.pad(((profile[:1] if free else profile)[..., None] * chain).flatten(2), (0, 1))                              # 1 or B, P, 12 FAR + 1: the note before, and the step
    around = torch.arange(-reach, reach + 1, device=device)
    step = ((m[:, :, REACH] - middle)[..., None, None] + around - around[:, None]).clamp(-13, 13) + 13 + FAR * ((middle[..., None] + around) % 12)[..., None]  # B, J, C before, C now
    if free:
        t = joint[0].T.contiguous().to(small)[step.reshape(B, J, C * C)]
        pair = torch.matmul(t.transpose(2, 3), (before[:, :, :, None] * now[:, :, None]).reshape(B, J, C * C, S))
    else:
        t = joint.gather(2, step.reshape(B, 1, -1).expand(-1, P, -1)).reshape(B, P, J, C, C).transpose(1, 2).reshape(B, J, P * C, C)
        pair = torch.matmul(t.to(small), now).reshape(B, J, P, C, S).mul_(before[:, :, None]).sum(3)
    near_ = near if free else None
    del near, now, t
    # Squeezed intervals bring more notes near any pitch: s for the profile, which is one an octave; its root for the steps (see above).
    dense, denser = (0.94 * 0.3796 * s).to(small), (0.94 * 0.3796 * torch.sqrt(s)).to(small)
    says = lambda v: v.add_(STRANGE / 12).log_().reshape(B, J, P * S)
    w = there * ((steady - REST) / FULL).clamp(0, 1) * (torch.arange(J, device=device) >= first)     # what came before it cannot be placed yet
    # Twenty times the same note are not twenty witnesses that it is a usual one: a psalm on one tone made a singer in tune look flat. With no
    # key set the note that is repeated tells the key, and counts in full.
    if not free:
        w = w * torch.where((linked[:, :, 0, 0] > 0) & ((y - y.gather(1, last)).abs() < 0.5), REPEATED, 1.0)
    start = (usual[None, :, None] + crowd[:, None]).reshape(B, 1, P * S)
    first_ = None
    if known is not None:
        # A singer and a song heard before, or somebody else after all. Who sings alone starts anew every time: how flat they were counts by half.
        if free:
            far = _far(bold, dtype, device)
            place = torch.nn.functional.pad(known["offset"].to(dtype), (far.shape[1] // 2 - 2 * FINE,) * 2)
            wide = AS_FLAT * place + (1 - AS_FLAT) * far.sum(2)
            share, names = (torch.tensor(v, device=device, dtype=dtype) for v in (KIND_SHARE, [0.65 / 12] * 12 + [0.35 / 12] * 12))
            of = lambda key, where: torch.einsum("s,bk,bxl->bskxl", share, key, where).reshape(B, SORTS, 2, 12, *where.shape[1:])
            then = of(known["key"].to(dtype), wide[..., None] * known["habit"][:, None].to(dtype))
            first_ = (1 - AFTER_ALL) * then / then.sum((1, 2, 3, 4, 5), keepdim=True).clamp(min=1e-12) + AFTER_ALL * of(names.expand(B, KEYS), far)
        else:
            at_all = torch.arange(-2 * FINE, 2 * FINE + 1, device=device, dtype=dtype) / FINE
            away = sum(share * torch.exp(-0.5 * ((at_all - centre) / max(wide_, 0.05)) ** 2) / max(wide_, 0.05) * w_ for c, w_ in zip(CROWDS, (1 - bold[:, None], bold[:, None])) for share, centre, wide_ in c["offset"])
            wide = AS_FLAT * known["offset"] + (1 - AS_FLAT) * away / away.sum(1, keepdim=True)   # B, 4 FINE + 1
            then = ((torch.tensor(KIND_SHARE, device=device, dtype=dtype)[None, :, None] * wide[:, None])[..., None] * known["habit"][:, None, None]).reshape(B, P, S)
            first_ = ((1 - AFTER_ALL) * then / then.sum((1, 2), keepdim=True).clamp(min=1e-12) + AFTER_ALL * torch.softmax(start, -1)[:, 0].reshape(B, P, S)).reshape(B, P * S)
    instead = None
    if causal:
        both = says(fit.mul_((1 - linked) * dense).addcdiv_(pair.mul_(linked * denser), whole))
        walks = both if free else _walking(both, w, start, True, first_)
    else:
        # Read from both ends: what comes after a stretch counts without the link to it, or its own pitch would come back that way.
        alone_ = says(fit * dense)
        both = says(fit.mul_((1 - linked) * dense).addcdiv_(pair.mul_(linked * denser), whole))
        walks = both if free else _walking(both, w, start, False, first_)
        away = (w * MEMORY ** (torch.arange(J, device=device) - last))[..., None] * (linked[:, :, 0] > 0)
        instead = torch.zeros(B, J, P * S, device=device, dtype=dtype).scatter_add_(1, last[..., None].expand(-1, -1, P * S), (alone_ - both).to(dtype) * away)
        if not free:
            walks += instead
        del alone_
    if free:
        # Which key it is: a backing track says it, or the notes sung so far do, read as if the reference stood still: walking, it would explain any key.
        # The notes are read in that key, with the reference where it has gone.
        under, level, turns = None, o.reshape(FINE, -1)[:, 0], []
        if track is not None and track["chord"] is not None:
            heard_ = torch.exp(track["chord"]).to(dtype)

            def under(j, q):
                sung = (torch.matmul(d[:, j].transpose(1, 2).to(dtype), q.reshape(B, P, S)) * near_[:, j].to(dtype)).sum(2)                  # B, WINDOW: which notes, by the names they are sung with
                sung = sung / sung.sum(1, keepdim=True).clamp(min=1e-9)
                fits = torch.stack([(sung * heard_[:, j].gather(1, (m[:, j] - u) % 12)).sum(1) for u in range(-WINDS, WINDS + 1)], 1)
                return AGREES * w[:, j, None] * torch.log(fits.clamp(min=1e-3))
        prior = torch.tensor([0.65 / 12] * 12 + [0.35 / 12] * 12, device=device, dtype=dtype)
        elsewhere = None if track is None else (torch.exp(track["key"].to(dtype)) + 1e-9) / prior
        leash = LEASH[0] + (LEASH[1] - LEASH[0]) * (bold / LEASH[2]).clamp(max=1)
        post, how, place, kept = _wandering(both, w, _far(bold, dtype, device), causal, first_, elsewhere, under, instead, leash)
        if track is None:
            # Who stands still has been, on the whole, where the reference was in the time he remembers.
            still = start + _standing(both, w, start, causal)
            still = torch.softmax(still if instead is None else still + instead, -1).reshape(B, J, SORTS, KEYS, FINE, -1).sum((2, 5))        # B, J, KEYS, FINE
            fade = MEMORY ** (torch.arange(J, device=device)[:, None] - torch.arange(J, device=device)[None]).abs().to(dtype)
            fade = torch.tril(fade) if causal else fade
            found = _named(still, torch.round((place @ fade.T / fade.sum(1))[..., None] - level).long())                                       # B, J, KEYS
            elsewhere = (found + 1e-9) / prior
        root = (torch.arange(P, device=device) % KEYS)[:, None]
        post = torch.softmax(post, -1)
        if track is None:
            # Within half a semitone of where the reference is followed every offset has one name only.
            k = kept.reshape(B, J, -1, FINE).argmax(2)                           # B, J, FINE
            each = how.gather(4, k[:, :, None, :, None].expand(-1, -1, P, -1, 1))[..., 0]                                                    # B, J, P, FINE
            name = root // 12 * 12 + (root % 12 - (k[:, :, None] - WINDS)) % 12
            turns.append((k - WINDS, each * elsewhere.gather(2, name.reshape(B, J, -1)).reshape(name.shape)))
        else:
            turns = [(torch.full((B, J, FINE), u, device=device), how[..., k]) for k, u in enumerate(range(-WINDS, WINDS + 1))]
        by_offset = post.reshape(B, J, P, FINE, -1).sum(4)
        total = sum((by_offset * each).sum((2, 3)) for _, each in turns).clamp(min=1e-12)[..., None, None]
        turns = [(u, (each / total).repeat_interleave(S // FINE, 3)) for u, each in turns]
        del by_offset, how
    else:
        post = torch.softmax(walks, -1)
    del both, walks, instead
    del fit, pair
    both = post.reshape(B, J, P, S)
    melody = both.sum(3)                                                         # B, J, P
    kinds = melody.reshape(B, J, SORTS, -1).sum(3)
    # Who stands for all of them when a note is weighed, and the notes expected of each: how usual they are, P(singer, note of the octave)
    # (B, J, some, 12); and one step on from the last one, P(singer, note), for the R notes from `lowest` on (B, J, R, some).
    if free:
        level = o.reshape(FINE, -1)[:, 0]
        n, root = torch.arange(12, device=device), torch.arange(SORTS * KEYS, device=device)
        t = joint[0][:, _roads(torch.device(device), dtype, reach)].permute(1, 0, 2, 3).reshape(12, P * C, -1).to(small)                     # 12, P C, one step on
        R, r_ = t.shape[2], torch.arange(t.shape[2], device=device)[:, None]
        key, says_, ahead_all, offsets = 0.0, [], [], []
        for turn, how in turns:                                                  # one naming of the notes, or five with how likely each is
            each_ = both * how
            said = torch.matmul(each_.transpose(2, 3), profile[:, None])
            of_key = (root - root % 12)[:, None] + (root[:, None] + turn[:, :, None]) % 12                                                    # B, J, P, FINE
            key = key + each_.reshape(B, J, P, FINE, -1).sum(4).gather(2, of_key).sum(3).reshape(B, J, SORTS, KEYS).sum(2)
            says_.append(said.reshape(B, J, FINE, -1, 12).gather(4, ((n + turn[..., None]) % 12)[:, :, :, None].expand(-1, -1, -1, S // FINE, -1)).reshape(B, J, S, 12))
            ahead = torch.matmul(t.transpose(1, 2)[middle % 12], ((each_ / whole).to(small)[:, :, :, None] * before[:, :, None]).reshape(B, J, P * C, S))
            r = r_ + turn[:, :, None]                                                                                                         # B, J, R, FINE
            ahead = ahead.reshape(B, J, R, FINE, -1).gather(2, r.clamp(0, R - 1)[..., None].expand(-1, -1, -1, -1, S // FINE))
            ahead_all.append(ahead.mul_(((r >= 0) & (r < R))[..., None]).reshape(B, J, R, S))
            offsets.append(o + turn[..., None].expand(-1, -1, -1, S // FINE).reshape(B, J, S))
        T = len(turns)
        said, ahead, offset, s, e = torch.cat(says_, 2), torch.cat(ahead_all, 3), torch.cat(offsets, 2), s.repeat(T), e.repeat(T)
        singer, factor, error = said.sum(3), s.expand(1, 1, S * T), e.expand(1, 1, S * T)
        del says_, ahead_all
        flat = offset
    else:
        key = torch.zeros(B, J, KEYS, device=device, dtype=dtype)
        key.scatter_(2, torch.where(minor, 12, 0)[:, None, None].expand(-1, J, 1), 1.0)
        singer, flat = both.sum(2), o
        u = (torch.arange(STATES, device=device, dtype=dtype) + 0.5) / STATES
        k = torch.searchsorted(torch.cumsum(post, 2).contiguous(), u.expand(B, J, STATES).contiguous()).clamp(max=P * S - 1)
        offset, factor, error = singers[k % S][..., :3].unbind(-1)               # B, J, STATES
        said = profile.gather(1, (k // S).reshape(B, J * STATES, 1).expand(-1, -1, 12)).reshape(B, J, STATES, 12) / STATES
        share = before.gather(3, (k % S)[:, :, None].expand(-1, -1, C, -1)) / (whole.reshape(B, J, P * S).gather(2, k)[:, :, None] * STATES)
        t = joint[:, :, _roads(torch.device(device), dtype, reach)].permute(0, 2, 1, 3, 4).to(small)                                         # B, 12, P, C, one step on
        R = t.shape[4]
        t = t[torch.arange(B, device=device)[:, None], middle % 12]                                                                           # B, J, P, C, R
        ahead = torch.matmul(t.transpose(3, 4), share[:, :, None])                                                                            # B, J, P, R, STATES
        ahead = ahead.gather(2, (k // S)[:, :, None, None].expand(-1, -1, 1, R, -1))[:, :, 0]
    if about is not None:                                                        # what to begin with the next time: how the singer was on the whole, and the key
        flat_ = torch.round((flat.expand(B, J, -1) if free else flat[None, None].expand(B, J, -1)) * FINE).long().clamp(-2 * FINE, 2 * FINE) + 2 * FINE
        of = torch.zeros(B, J, 4 * FINE + 1, device=device, dtype=dtype).scatter_add_(2, flat_, singer)
        fade = OFTEN ** torch.arange(J - 1, -1, -1, device=device, dtype=dtype) * there
        mean = lambda v: (v * fade[..., None]).sum(1) / fade.sum(1, keepdim=True)
        # The key as it was over the song, where it was sure of it: a song that changed key begins in the first one again.
        surely = ((key[..., :12] + torch.roll(key[..., 12:], 3, -1)).amax(2) ** 4 * there + 1e-12)[..., None]
        about.append(dict(offset=mean(of), habit=mean(singer.reshape(B, J, -1, len(STRETCH) * len(ERROR)).sum(2)), key=(key * surely).sum(1) / surely.sum(1)))
    del post, both, whole, before
    # How usual the notes of the octave are, then the notes one step on from `lowest`, for every one of them: (B, J, 12 + R, some). Times 256: half
    # precision has no very small numbers.
    lowest = middle - reach - 13
    notes = torch.cat([(said * ((256 * (1 - linked)) * factor[..., None])).transpose(2, 3).to(small), ahead.mul_(256 * linked * torch.sqrt(factor)[:, :, None].to(small))], 2)
    # Of the singer: means, then how unsure they are; and how surely they sing in tune.
    size = torch.log(e)
    mean = torch.stack([(singer * flat).sum(2), singer @ (s - 1), singer @ size], -1)
    square = torch.stack([(singer * flat ** 2).sum(2), singer @ (s - 1) ** 2, singer @ size ** 2], -1)
    facts = torch.cat([mean, (square - mean ** 2).clamp(min=0).sqrt()], -1)
    calm = (singer * ((e < 0.2) & (flat.abs() < 0.3) & (s > 0.93))).sum(2)

    # What comes next, whoever sings and whatever the key: on all rows (B, J, ROWS).
    all_notes = notes.sum(3, dtype=dtype) / 256

    def places(n):
        """Where notes (B, J, anything) are in `notes`: by octave, and one step on."""
        r = n - lowest[..., None]
        return n % 12, 12 + r.clamp(0, R - 1), (r >= 0) & (r < R)

    def expected(n):
        """P(note)."""
        octave, ahead_, there_ = places(n)
        return all_notes.gather(2, octave) + torch.where(there_, all_notes.gather(2, ahead_), 0.0)

    # log p(pitch | note), all singers together, and log of that times P(note): of the stretches, then of the questions (B, J, 1 + M, WINDOW).
    pitch, long, blur = y[..., None], long[..., None], torch.full_like(y, FLOOR)[..., None]
    if causal:
        pitch, long = torch.cat([pitch, heard], 2), torch.cat([long, length_factor(seconds + 0.12, POWER)], 2)
        blur = torch.cat([blur, settling(seconds)], 2)
    Q = pitch.shape[2]
    sharp = torch.reciprocal(torch.sqrt((error[:, :, None] * long[..., None]) ** 2 + blur[..., None] ** 2)).to(small)                         # B, J, Q, some
    m, near = _put(pitch, torch.where(begun[..., None], pivot[..., None], pitch), sharp, offset[:, :, None].to(small), factor[:, :, None].to(small), small)
    near = near.mul_(sharp[..., None, :]).reshape(B, J, Q * WINDOW, -1)
    m = m.reshape(B, J, Q * WINDOW)
    each = torch.matmul(near, notes.transpose(2, 3)).to(dtype)                   # B, J, Q WINDOW, 12 + R
    octave, ahead_, there_ = places(m)
    all_ = each.gather(3, octave[..., None])[..., 0] + torch.where(there_, each.gather(3, ahead_[..., None])[..., 0], 0.0)
    all_ = (all_ / 256).reshape(B, J, Q, WINDOW)
    like, belief = torch.log(all_ / expected(m).reshape(all_.shape).clamp(min=1e-9) + 1e-9), torch.log(all_[:, :, 0] + 1e-9)
    after = expected(torch.arange(ROWS, device=device).expand(B, J, ROWS))
    return like[:, :, 0], belief, like[:, :, 1:] if causal else like, after, key, kinds, facts, calm


def remembered(notes, long, rested, causal):
    """What came where the song went the same way: P(note) (B, J, ROWS), and how far to believe it (B, J). notes: what is believed of every
    stretch (B, J, ROWS); long: the logarithm of its length. Only stretches that rested are notes. Live: the six before a place against the six
    before every note already sung. Studio: three before and three after, against all the others."""
    B, J, _ = notes.shape
    device, order = notes.device, torch.arange(J, device=notes.device)
    before = torch.cumsum(rested, 1) - rested.long()                             # B, J: how many notes there were before every place
    seat = torch.where(rested, before, J)
    write = lambda v: v.new_zeros(B, J + 1, *v.shape[2:]).scatter_(1, seat.reshape(B, J, *[1] * (v.dim() - 2)).expand_as(v), v)[:, :J]
    notes, long = write(notes), write(long)                                      # one after the other, without the scraps
    there = order < rested.sum(1, keepdim=True)
    alike = torch.bmm(notes, notes.transpose(1, 2)) * torch.exp(-0.5 * ((long[:, :, None] - long[:, None]) / RHYTHM) ** 2) * there[:, None]
    alike = TOLERANT + (1 - TOLERANT) * alike                                    # B, J, J
    nobody = torch.nn.functional.pad(alike, (CONTEXT, CONTEXT, CONTEXT, CONTEXT), value=TOLERANT)                                            # so are places outside the song
    # Place r comes after note r - 1; note i is taken for what comes there if what is before it is alike.
    look = lambda r, i: nobody[:, CONTEXT + r:CONTEXT + r + J + 1, CONTEXT + i:CONTEXT + i + J]
    match = 1.0
    for c in range(1, CONTEXT + 1 if causal else CONTEXT // 2 + 1):
        match = match * look(-c, -c)                                             # B, J + 1, J
    if causal:
        match = torch.where(order < torch.arange(J + 1, device=device)[:, None], match, 0.0) * there[:, None]
        match = match.gather(1, before[..., None].expand(-1, -1, J))             # B, J, J
    else:
        after = 1.0
        for c in range(1, CONTEXT // 2 + 1):
            after = after * look(c - 1, c)                                       # place r comes before note r
        match = match.gather(1, before[..., None].expand(-1, -1, J)) * after.gather(1, (before + rested)[..., None].expand(-1, -1, J)) * there[:, None]
        match = torch.where(rested[..., None] & (order == before[..., None]), 0.0, match)
    found = match.sum(2)
    return torch.bmm(match, notes) / found.clamp(min=1e-9)[..., None], TRUST * found / (found + NOVEL)


@torch.no_grad()
def listen(y, dur, steady, count, mask, minor, bold, heard, seconds, causal=True, split=None, track=None, known=None, about=None):
    """bold (B): Rescue Amount, 0 in the normal mode. split: the first so many songs are the ones without a key, when the caller knows (it
    saves waiting for the card). track: what is heard in a backing track by the time of every stretch (backing.py): key (B, J, KEYS), log P(key |
    track), which only counts when nobody set one; chord (B, J, 12), the logarithm of how much more usual every note of the octave is over what
    sounded under the stretch. What sounds under a question is for the caller to add. known: what about.append() was given the last time these songs were
    sung by these people: offset (B, 4 FINE + 1), habit (B, factors x errors) and key (B, KEYS).
    Returns, for the WINDOW notes around every pitch, log p(pitch | note) of the stretches (B, J, WINDOW); log P(note | everything up to and
    including the stretch), not normalised (B, J, WINDOW); log p(pitch | note) of the questions (B, J, M, WINDOW); and what is
    known before every stretch: P(note) on all rows (B, J, ROWS), P(key) (B, J, KEYS), P(kind) (B, J, SORTS), six numbers
    on the singer (B, J, 6), and how sure it is that they sing in tune (B, J)."""
    B, J = y.shape
    there = (torch.arange(J, device=y.device) < count[:, None]).to(y.dtype)
    if split is None:
        free = mask.all(1)
        order = torch.argsort((~free).long(), stable=True)
        split = int(free.sum())
    else:
        order = torch.arange(B, device=y.device)
    songs = lambda room: max(1, room // (1 if y.device.type in HALF or y.device.type == "cpu" else 4) // J)                                   # whole numbers of 32 bits, less room
    room = AT_ONCE.get(y.device.type, 256)
    parts = []
    for some, alone in [(k, True) for k in order[:split].split(songs(room if y.device.type == "cpu" else room // 2))] + [(k, False) for k in order[split:].split(songs(room))]:
        if len(some):
            parts.append(_some(y[some], dur[some], steady[some], there[some], mask[some], minor[some], bold[some], heard[some], seconds[some], alone, causal,
                               None if track is None else {k: v[some] for k, v in track.items()}, None if known is None else {k: v[some] for k, v in known.items()}, about))
    back = torch.argsort(order)
    if about:
        about[:] = [{k: torch.cat([a[k] for a in about])[back] for k in about[0]}]
    whole, belief, asked, after, *about = (torch.cat(p)[back] for p in zip(*parts))
    inside = lambda n: mask[:, None].expand(B, J, 12).gather(2, n % 12)
    rows = torch.arange(ROWS, device=y.device)
    fair = lambda p: p / p.sum(2, keepdim=True).clamp(min=1e-9)
    after = fair(after * mask[:, None, rows % 12])
    n = torch.round(y).long()[..., None] + torch.arange(-REACH, REACH + 1, device=y.device)
    seen = inside(n) & (n >= 0) & (n < ROWS)
    sounds = track["chord"].gather(2, n % 12) if track is not None else 0.0
    belief = belief + sounds
    notes = y.new_zeros(B, J, ROWS).scatter_add_(2, n.clamp(0, ROWS - 1), torch.softmax(torch.where(seen, belief, -1e4), 2) * seen)
    again, trust = remembered(notes, torch.log(dur.clamp(0.03, 4.0)), (steady > 0.06) & (there > 0), causal)
    after = (1 - trust[..., None]) * after + trust[..., None] * fair(again * mask[:, None, rows % 12])
    belief = whole + sounds + torch.log(torch.where(seen, after.gather(2, n.clamp(0, ROWS - 1)), 0.0) + 1e-9)
    return whole, belief, asked, after, *about
