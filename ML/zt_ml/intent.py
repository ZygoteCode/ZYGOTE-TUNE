"""Which note was MEANT: belief propagation unrolled into a small network (docs/NEURAL_DESIGN.md section 3).

One token per stretch told by the plug-in (hearing.py), scraps of glides included. Every layer is one round of the same
reasoning, with what is exact done exactly and everything else learned:

  0  what can be known exactly of singer and key together, all possibilities weighed (filter.py): the first belief;
  G  is this stretch a note, or a piece of the way from one note to the next?
  K  which key the song is in: how well each of the 24 explains the notes so far, starting from what the user set (or from
     nothing: the scale left on Chromatic);
  M  from what is believed of the notes so far, this singer's habits in closed form: offset, interval factor, typical error
     (weighted least squares over the stretches already sung, running sums, a long and a short memory);
  .  a transformer block reads the song, those habits and the beliefs of the round before;
  P  what comes next: what the filter expects; the degrees of the keys of this round; the steps of real melodies from the last note it
     holds for real (counted, steps.py), scraps skipped; and a pointer that copies what was believed where the song went the
     same way. The block chooses the mixture;
  E  Bayes' rule with where this singer would put every note: the new belief of every stretch, handed to the next round.

    log q(n) = a log[ sum_k K(k) ( v0 D_k(n) + v1 sum_i G(i) sum_m q'_i(m) T_k(n | m) ) + v2 sum_i A(i) q'_i(n) + v3 E(n) ] + m(n) + b log f(y | n) - log Z

f is a mixture of what the exact filter says and of what this round has learned of the singer. The last round answers the
questions of the plug-in: which note is being sung, from the pitch heard so far. Untrained it answers as the filter does; training
moves it from there. All stretches are computed at once: no loop over the song. causal=False is the studio version: every round
sees the whole take, before and after. Pitches are semitones above a tonic. The same numbers as Source/DSP/Neural.
"""
from __future__ import annotations

import functools
import math

import torch
import torch.nn as nn
import torch.nn.functional as F

from .filter import FAR, KEYS, REACH, ROWS, SORTS, WINDOW, listen, moves, profiles
from .hearing import settling
from .singer import length_factor

LEAP = 16               # intervals told apart by the learned melodic term
MIXTURE = 4             # ways this singer may treat a note
LIKELY = 4              # how many readings of the last note are followed
READ = 12 + 2 + 5 + 25 + 12
HABITS, BELIEF, EXACT = 12, 4, 7 + SORTS - 1 + 1
NEVER = -1e4


class Mixture(torch.autograd.Function):
    """log sum_k exp(g_k) (1 + (u_k - v_k m)^2 / 5)^-3 for m = -REACH .. REACH: how well every note around the pitch explains it,
    a mixture of Student's t. With its exact gradient, one pass instead of thirty."""

    @staticmethod
    def forward(ctx, u, v, g):
        m = torch.arange(-REACH, REACH + 1, device=u.device, dtype=u.dtype)[:, None]
        z = torch.addcmul(u[..., None, :], v[..., None, :], m, value=-1)          # ..., WINDOW, MIXTURE
        r = torch.reciprocal(1 + 0.2 * z * z)
        top = g.amax(-1, keepdim=True)
        a = r * r * r * torch.exp(g - top)[..., None, :]
        s = a.sum(-1, keepdim=True) + 1e-30
        ctx.save_for_backward(z.mul_(r), a.div_(s), m)
        return torch.log(s[..., 0]) + top

    @staticmethod
    def backward(ctx, G):
        zr, p, m = ctx.saved_tensors
        h = G[..., None] * p
        f = -1.2 * h * zr
        return f.sum(-2), -(f * m).sum(-2), h.sum(-2)


@functools.lru_cache(maxsize=16)
def _turns(J, D, device, dtype, base=1000.0):
    f = base ** (-torch.arange(0, D, 2, device=device).float() / D)
    a = torch.arange(J, device=device).float()[:, None] * f
    return a.sin().to(dtype), a.cos().to(dtype)


def rotate(x):
    """Rotary position embedding (B, H, J, D)."""
    s, c = _turns(x.shape[-2], x.shape[-1], x.device, x.dtype)
    u, v = x.chunk(2, -1)
    return torch.cat([u * c - v * s, u * s + v * c], -1)


class Block(nn.Module):
    def __init__(self, d, heads, causal, wide=2):
        super().__init__()
        self.heads, self.causal = heads, causal
        self.n1, self.n2 = nn.LayerNorm(d), nn.LayerNorm(d)
        self.qkv, self.out = nn.Linear(d, 3 * d, bias=False), nn.Linear(d, d, bias=False)
        self.up, self.down = nn.Linear(d, wide * d), nn.Linear(wide * d, d)
        nn.init.zeros_(self.out.weight), nn.init.zeros_(self.down.weight), nn.init.zeros_(self.down.bias)

    def forward(self, x, seen):
        B, J, d = x.shape
        q, k, v = self.qkv(self.n1(x)).reshape(B, J, 3, self.heads, d // self.heads).permute(2, 0, 3, 1, 4)
        q, k = rotate(q), rotate(k)
        a = F.scaled_dot_product_attention(q, k, v, is_causal=True) if self.causal else F.scaled_dot_product_attention(q, k, v, attn_mask=seen)
        x = x + self.out(a.transpose(1, 2).reshape(B, J, d))
        return x + self.down(F.gelu(self.up(self.n2(x)), approximate="tanh"))


def later(x):
    """Every place gets what belongs to the stretch before it."""
    return torch.cat([torch.zeros_like(x[:, :1]), x[:, :-1]], 1)


def turned(v, root, way):
    """Something said of the twelve notes of the octave from the tonic, said from C instead (way 1), or back (-1), when the tonic
    is only known as probabilities."""
    n = torch.arange(12, device=v.device)
    return (v[..., (n[:, None] - way * n) % 12] * root[..., None, :]).sum(-1)


def logs(seconds, steady, gap):
    """Lengths as the network reads them: about 0 for what is usual, about 1 for twice or three times as much."""
    return torch.stack([torch.log(seconds.clamp(0.01, 4.0) / 0.2), torch.log((steady + 0.01).clamp(max=4.0) / 0.08), torch.log1p(gap.clamp(0, 2.0) / 0.05) - 1.0], -1)


class IntentNet(nn.Module):
    def __init__(self, d=64, layers=3, heads=4, causal=True):
        super().__init__()
        self.causal, self.config = causal, dict(d=d, layers=layers, heads=heads, causal=causal)
        self.enter, self.start, self.pause, self.exact = nn.Linear(READ, d), nn.Linear(12, d), nn.Linear(2, d), nn.Linear(EXACT, d)
        self.blocks = nn.ModuleList(Block(d, heads, causal) for _ in range(layers))
        self.norms = nn.ModuleList(nn.LayerNorm(d) for _ in range(layers))
        self.habits = nn.ModuleList(nn.Linear(HABITS, d) for _ in range(layers))
        self.told = nn.ModuleList(nn.Linear(WINDOW + 12 + BELIEF, d) for _ in range(layers - 1))
        self.sizes = [2 * LEAP + 1, 12, MIXTURE, MIXTURE, MIXTURE, MIXTURE, 1, 5, 2]
        # K: what the user set (a major key, a minor key, nothing) says of the key of the song; how much a note says of it.
        # Mostly the key it is in, sometimes its relative (songs.settings): whoever sets a key is believed.
        guess = torch.full((3, KEYS), -4.0)
        for mode, own, relative in ((0, 0, 12 + 9), (1, 12, 3)):
            guess[mode, own], guess[mode, relative] = 4.0, 2.0
        guess[2] = 0.0
        self.set, self.tonal = nn.Parameter(guess), nn.Parameter(torch.tensor([-0.4, -0.4, -1.5]))   # with no key set the filter has counted the notes already
        self.head = nn.Linear(d, sum(self.sizes))                                 # the same for all rounds
        self.ask, self.key = nn.Linear(d, 32, bias=False), nn.Linear(d, 32, bias=False)
        self.note = nn.Sequential(nn.Linear(6 + BELIEF, 16), nn.Tanh(), nn.Linear(16, 1))       # G
        self.sure = nn.Sequential(nn.Linear(4, 16), nn.Tanh(), nn.Linear(16, 2 * MIXTURE + 3))  # what a pitch is worth after so long
        for m in [self.head, *self.told, self.note[2], self.sure[2]]:
            nn.init.zeros_(m.weight), nn.init.zeros_(m.bias)
        # Four ways to treat a note: as learned of this singer, over the song and lately; in tune; anything.
        self.register_buffer("wide", torch.log(torch.tensor([1.0, 1.0, 1.0, 4.0])))
        self.register_buffer("usual", torch.log(torch.tensor([0.45, 0.25, 0.20, 0.10])))
        # Before any training the answer is the filter's. The keys of the rounds, their steps, copies, what the next note says (studio) and
        # their own view of the singer have a foot in the door, and grow as far as they help.
        self.register_buffer("sources", torch.log(torch.tensor([0.45, 0.05, 0.05, 0.10, 0.45])))
        self.first = 3.0
        # shrinkage of offset and intervals, first guess of the error and how much it counts, uncertainty at the start of a note
        self.prior = nn.Parameter(torch.tensor([0.0, 2.0, math.log(0.22), 1.0, 0.0]))

    # --- the pieces of a round ---------------------------------------------------------------------------------------------

    def running(self, v, memory):
        """Sum over the stretches before every place (and after it, for the studio), those far away counting less. Shifted, not
        subtracted: what belongs to the place itself never enters, not even as a rounding error."""
        J = v.shape[1]
        k = torch.arange(J, device=v.device, dtype=v.dtype).reshape((1, J) + (1,) * (v.dim() - 2))
        g = memory ** -k
        past = later(torch.cumsum(v * g, 1)) / g
        if self.causal:
            return past
        return past + (later(torch.cumsum(v.flip(1) * g, 1)) / g).flip(1)

    def singer(self, q, rows, y, dur, real):
        """M: weighted least squares of the pitch sung on the note believed. Returns centre, offset, factor, error, weight, each
        (B, J, 2): over the song, and lately."""
        n = rows.to(q.dtype)
        note = (q * n).sum(-1)
        doubt = (q * (n - note[..., None]) ** 2).sum(-1)
        w = real / (length_factor(dur.clamp(min=0.05)) ** 2 + 4 * doubt)
        s = torch.stack([w, w * note, w * y, w * note * note, w * note * y, w * y * y], -1)
        W, wn, wy, wnn, wny, wyy = torch.stack([self.running(s, 0.99), self.running(s, 0.88)], 2).unbind(-1)
        W1 = W.clamp(min=1e-6)
        mn, my = wn / W1, wy / W1
        cnn, cny, cyy = (wnn / W1 - mn * mn).clamp(min=0), wny / W1 - mn * my, (wyy / W1 - my * my).clamp(min=0)
        a, b, c, d = self.prior[:4].exp().unbind()
        factor = (W * cny + b) / (W * cnn + b)
        offset = W * (my - mn) / (W + a)
        left = (cyy - 2 * factor * cny + factor ** 2 * cnn).clamp(min=0) + (my - mn - offset) ** 2
        return mn, offset, factor, torch.sqrt((W * left + d * c * c) / (W + d) + 1e-4), W

    def last(self, real, full):
        """What the last real note before every place was (B, J, ROWS), everything after it being scraps: the sum over stretches i of
        real_i full_i times (1 - real) of all those between, in log2(span) steps. In training the last 32 of them are enough."""
        span = 32 if self.training else full.shape[1]
        shift = lambda v, k, fill: F.pad(v, (0, 0, k, 0), value=fill)[:, :v.shape[1]]
        what, none = shift(real[..., None] * full, 1, 0.0), shift(1 - real[..., None], 1, 1.0)
        k = 1
        while k < span:
            what, none, k = what + none * shift(what, k, 0.0), none * shift(none, k, 1.0), 2 * k
        return what

    def keys(self, full, real, dur, state, degrees, found):
        """K: P(key) at every place (B, J, KEYS). degrees: P(note of the octave | key) for the kind of melody it seems to be there;
        found: what the filter says of the key, when none was set."""
        chroma = full.reshape(*full.shape[:2], ROWS // 12, 12).sum(2)
        says = (torch.log(12 * degrees) * chroma[:, :, None]).sum(-1)
        w = real * torch.sqrt((dur / 0.3).clamp(0.1, 2.0)) * self.tonal.exp()[state][:, None]
        start = self.set[state][:, None] + torch.where((state == 2)[:, None, None], torch.log(found + 1e-5), 0.0)
        return torch.softmax(start + self.running(w[..., None] * says, 0.99), -1)

    def expect(self, h, w, full, real, there, key, degrees, allowed, ahead):
        """P: log of the mixture of what the keys, real melodies, the song itself and the filter (ahead) lead to expect, on all rows (B, J,
        ROWS); the last real note; and what the pointer asks for, what every stretch answers and how much of a note it is."""
        B, J, _ = full.shape
        order = torch.arange(J, device=full.device)
        tune = (key[..., None] * degrees).sum(2).repeat(1, 1, ROWS // 12) * allowed
        tune = tune / tune.sum(2, keepdim=True)
        table = key @ moves(torch.device(full.device)).to(full.dtype)             # steps from every note of the octave, here
        far = torch.arange(FAR, device=full.device)
        last = self.last(real, full)

        def walk(note, back):
            """One step on from the likely readings of a note; back: one step before them."""
            mass, m = note.topk(LIKELY, -1)
            n = m[..., None] + (13 - far if back else far - 13)                   # B, J, LIKELY, FAR
            p = table.gather(2, (((n if back else m[..., None]) % 12) * FAR + far).reshape(B, J, LIKELY * FAR)).reshape(n.shape) * mass[..., None]
            p = full.new_zeros(B, J, ROWS + 26).scatter_add(2, (n + 13).reshape(B, J, LIKELY * FAR), p.reshape(B, J, LIKELY * FAR))[..., 13:-13] * (tune if back else allowed)
            return p / p.sum(2, keepdim=True).clamp(min=1e-9) * note.sum(2, keepdim=True)
        parts = [tune, walk(last, False)]
        # The pointer: attention over the stretches before, scraps counting little. Never written out as a table of J by J, which would not
        # fit for long songs: "strictly before" is everything moved one place on, behind a first place that says nothing.
        ask, point, worth = self.ask(h) / math.sqrt(32), self.key(h), torch.log(real.clamp(min=1e-4))[..., None]
        # 40 channels, the last seven empty: with a number that is not a multiple of 8 the card would write the table after all.
        q, k = F.pad(torch.cat([ask, torch.ones_like(worth)], -1), (0, 7)), F.pad(torch.cat([point, worth], -1), (0, 7))
        if self.causal:
            nothing = F.pad(torch.full_like(worth[:, :1], NEVER), (32, 7))
            k, v = torch.cat([nothing, k[:, :-1]], 1), later(full)
            copy = F.scaled_dot_product_attention(q[:, None], k[:, None], v[:, None], is_causal=True, scale=1.0)[:, 0]
        else:
            free = (order[None] != order[:, None]) & (there > 0)[:, None]
            alone = ~free.any(-1)
            copy = F.scaled_dot_product_attention(q[:, None], k[:, None], full[:, None], attn_mask=(free | (torch.eye(J, dtype=torch.bool, device=h.device) & alone[..., None]))[:, None], scale=1.0)[:, 0]
            copy = copy * ~alone[..., None]
        parts.append(copy)
        if not self.causal:                                                      # what the next note says of this one
            parts.append(walk(self.last(real.flip(1), full.flip(1)).flip(1), True))
        parts.append(ahead)
        have = torch.stack([p.detach().sum(-1) for p in parts], -1)               # no note before, none after, nothing to copy
        which = [0, 1, 2, 4] if self.causal else [0, 1, 2, 3, 4]
        w = torch.softmax((w[..., which] + self.sources[which]).masked_fill(have < 1e-3, NEVER), -1)
        mix = 1e-4 * tune + 1e-9
        for i, p in enumerate(parts):
            mix = mix + w[..., i:i + 1] * p
        return torch.log(mix), last, (ask, point, worth)

    def weigh(self, out, habits, known, exact, pitch, seconds, steady, whole):
        """E: log q for the notes around `pitch` (B, J, M). known: everything but the pitch, on all rows, NEVER outside the key.
        exact: log p(pitch | note) by the filter. whole: the stretch is over; otherwise the pitch is still settling."""
        _, _, weight, shift, bend, wide, part, _, trust = out.split(self.sizes, -1)
        centre, offset, factor, error, some = habits
        B, J, M = pitch.shape
        middle = torch.round(pitch)
        rows = middle.long()[..., None] + torch.arange(-REACH, REACH + 1, device=pitch.device)
        prior = known.gather(2, (rows + 2 * REACH).clamp(0, known.shape[2] - 1).reshape(B, J, M * WINDOW)).reshape(rows.shape)
        more = self.sure(torch.cat([logs(seconds, steady, seconds)[..., :2], torch.full_like(seconds, 0.0 if whole else 1.0)[..., None], torch.log(error[:, :, None, :1].expand(B, J, M, 1))], -1))
        g = lambda v: v[:, :, None]                                               # B, J, 1, MIXTURE
        both, one = lambda v: torch.cat([v, v[..., :1], v[..., :1]], -1), torch.ones_like(offset)
        at, slope = torch.cat([offset, 0 * offset], -1) + shift, torch.cat([factor, one], -1) + 0.5 * torch.tanh(bend)
        spread = torch.exp(self.wide + wide.clamp(-3, 3)) * both(error)
        c = torch.where(g(both(some)) > 1e-5, g(both(centre)), pitch[..., None])  # nothing was sung before: around the note itself
        loose = 0.06 if whole else self.prior[4].exp() * settling(seconds)[..., None]
        scale = torch.sqrt((g(spread) * length_factor(seconds if whole else seconds + 0.12)[..., None]) ** 2 + (loose * torch.exp(more[..., :MIXTURE].clamp(-3, 3))) ** 2)
        slope, sharp = g(slope), torch.reciprocal(scale)
        like = Mixture.apply((pitch[..., None] - c - g(at) - slope * (middle[..., None] - c)) * sharp, slope * sharp, F.log_softmax(g(weight) + more[..., MIXTURE:2 * MIXTURE] + self.usual, -1) - torch.log(scale))
        part = self.first + g(part) + more[..., -3:-2]                            # how much of it is the filter's
        like = torch.logaddexp(F.logsigmoid(part) + exact, F.logsigmoid(-part) + like)
        a, b = (2 * torch.sigmoid(g(trust) + more[..., -2:])).split(1, -1)
        total = torch.where(prior > 0.5 * NEVER, a * prior + b * like, NEVER)
        z = torch.logsumexp(total, -1, keepdim=True)
        return rows, total - z, z[..., 0]

    # --- all rounds --------------------------------------------------------------------------------------------------------

    def read(self, y, dur, steady, mask, there):
        B, J = y.shape
        low = torch.floor(y)
        part, k = y - low, low.long()
        chroma = y.new_zeros(B, J, 12).scatter_add(2, (k % 12)[..., None], (1 - part)[..., None]).scatter_add(2, ((k + 1) % 12)[..., None], part[..., None])
        turn, step = 2 * math.pi * y, torch.diff(y, dim=1, prepend=y[:, :1])
        w = there * steady.clamp(0.005, 0.6)
        run = self.running(torch.stack([w, w * y], -1), 0.985)
        near = torch.exp(-0.5 * ((step[..., None].clamp(-12, 12) - torch.arange(-12, 13, device=y.device)) / 0.6) ** 2)
        one = torch.stack([torch.sin(turn), torch.cos(turn), torch.where(run[..., 0] > 1e-5, y - run[..., 1] / run[..., 0].clamp(min=1e-5), torch.zeros_like(y)).clamp(-18, 18) / 6,
                           (torch.arange(J, device=y.device) == 0).to(y.dtype).expand(B, J), step.clamp(-12, 12) / 4], -1)
        return torch.cat([chroma, one, logs(dur, steady, dur)[..., :2], near, mask.to(y.dtype)[:, None].expand(B, J, 12)], -1)

    def forward(self, y, dur, steady, gap, mask, minor, bold, count, heard, seconds, rested, split=None, exact=None, **_):
        """Stretches: pitch, length, how much of it rested, pause before it (B, J). bold (B): Rescue Amount, 0 in the normal mode. Questions (B, J, M): pitch, seconds and rest heard
        so far of the stretch of that place. Answers: notes around round(heard) (B, J, M, WINDOW) and their log p; after every round
        what is believed of the stretches themselves, a list of (notes, log p, the hidden things it decided on the way); and how sure the
        filter was, before every stretch, that this singer sings in tune (B, J). exact: what filter.listen said, when it was asked before."""
        B, J = y.shape
        order = torch.arange(J, device=y.device)
        there = (order < count[:, None]).to(y.dtype)
        x = self.enter(self.read(y, dur, steady, mask, there))
        first, pause = self.start(mask.to(y.dtype))[:, None], logs(gap, gap, gap)[..., 2:]
        # The pause after a stretch: unknown to the live network; nothing follows the last one.
        after = 0 * pause if self.causal else later((pause * there[..., None]).flip(1)).flip(1)
        x = torch.cat([first, x[:, :-1]], 1) if self.causal else x + first
        x = x + self.pause(torch.cat([pause, after], -1))                         # the one before is known when the stretch begins
        seen = None if self.causal else (there > 0)[:, None, None]
        n = torch.arange(ROWS, device=y.device)
        allowed = mask[:, None, n % 12].to(y.dtype)
        inside = torch.where(allowed > 0, 0.0, NEVER).to(y.dtype)
        state = torch.where(mask.all(1), 2, minor.long())                         # nobody set a key: Chromatic
        # Before the first round: the exact filter.
        rows = torch.round(y).long()[..., None] + torch.arange(-REACH, REACH + 1, device=y.device)
        edge = lambda v: F.pad(v, (2 * REACH, 2 * REACH), value=NEVER)
        near = lambda v: v.expand(B, J, ROWS + 4 * REACH).gather(2, (rows + 2 * REACH).clamp(0, ROWS + 4 * REACH - 1))
        with torch.autocast(y.device.type, enabled=False):
            exact, belief, asked, ahead, found, kinds, facts, calm = exact or listen(y, dur, steady, count, mask, minor, bold, heard, seconds, self.causal, split)
            ahead = ahead * allowed
            ahead = ahead / ahead.sum(2, keepdim=True).clamp(min=1e-9)
            table = profiles(torch.device(y.device)).to(y.dtype)
            degrees = sum(kinds[..., z, None, None] * table[z] for z in range(SORTS))                                                    # B, J, KEYS, 12
        logq = torch.log_softmax(belief + near(edge(inside)), -1)
        x = x + self.exact(torch.cat([facts[..., :1], 3 * facts[..., 1:2], facts[..., 2:3] + 1.5, 2 * facts[..., 3:], (state == 2).to(y.dtype)[:, None, None].expand(B, J, 1), kinds[..., 1:], bold[:, None, None].expand(B, J, 1)], -1))
        rounds = []
        belief = torch.zeros(B, J, BELIEF, device=y.device, dtype=y.dtype)
        times = torch.cat([logs(dur, steady, gap), after, (y - later(y)).abs().clamp(max=6)[..., None] / 3, (steady / dur.clamp(min=0.01))[..., None]], -1)
        for l, block in enumerate(self.blocks):
            with torch.autocast(y.device.type, enabled=False):
                q = torch.exp(logq)
                gate = 1.5 + 2.0 * times[..., 1] + 3 * self.note(torch.cat([times, belief], -1))[..., 0]
                real = there * torch.sigmoid(gate)
                habits = self.singer(q, rows, y, dur, real)
                centre, offset, factor, error, weight = habits
                known = (weight > 1e-5).to(y.dtype)
                told = torch.cat([offset, 3 * (factor - 1), torch.log(error) + 1.5, torch.log1p(weight) - 1.5, ((later(y) if self.causal else y)[..., None] - centre).clamp(-12, 12) / 6 * known, known], -1)
                full = y.new_zeros(B, J, ROWS + 4 * REACH).scatter_add(2, (rows + 2 * REACH).clamp(0, ROWS + 4 * REACH - 1), q)[..., 2 * REACH:-2 * REACH] * there[..., None]
            x = block(x + self.habits[l](told), seen)
            with torch.autocast(y.device.type, enabled=False):
                h = self.norms[l](x.to(y.dtype))
                out = self.head(h)
                key = self.keys(full, real, dur, state, degrees, found)
                expected, last, points = self.expect(h, out[..., -7:-2], full, real, there, key, degrees, allowed, ahead)
                # The learned melodic term: by interval from the last real note (from its own pitch in the studio), and by degree.
                base = last.detach().argmax(-1) if self.causal else torch.round(y).long()
                leap = out[..., :2 * LEAP + 1].gather(2, (n - base[..., None]).clamp(-LEAP, LEAP) + LEAP) * ((last.detach().sum(-1, keepdim=True) > 1e-3) if self.causal else 1.0)
                root = key.reshape(B, J, 2, 12).sum(2)                            # by degree of whatever key it is
                degree = turned(out[..., 2 * LEAP + 1:2 * LEAP + 13], root, 1)
                everything = edge(expected + leap + degree.repeat(1, 1, ROWS // 12) + inside)
                rows, logq, surprise = self.weigh(out, habits, everything, exact[:, :, None], y[..., None], dur[..., None], steady[..., None], True)
                rows, logq = rows[:, :, 0], logq[:, :, 0]
                a, b = 2 * LEAP + 13 + MIXTURE, 2 * LEAP + 13 + 2 * MIXTURE         # where this singer would put the notes, over the song and lately
                aims = dict(centre=centre, at=offset + out[..., a:a + 2], slope=factor + 0.5 * torch.tanh(out[..., b:b + 2]), error=torch.log(error[..., 0]), known=known[..., 0])
                rounds.append((rows, logq, dict(gate=gate, key=key, points=points, **aims)))
                if l + 1 < len(self.blocks):
                    q = torch.exp(logq)
                    note = (q * rows).sum(-1)
                    belief = torch.stack([y - note, (q * (rows - note[..., None]) ** 2).sum(-1).clamp(min=1e-6).sqrt(), -(q * logq.clamp(min=-20)).sum(-1), surprise[..., 0].clamp(-12, 4) / 4], -1)
                    chroma = turned(q.new_zeros(B, J, 12).scatter_add(2, rows % 12, q), root, -1)
                    back = self.told[l](torch.cat([q, chroma, belief], -1) * there[..., None])
                    x = x + (later(back) if self.causal else back)
        with torch.autocast(y.device.type, enabled=False):
            notes, logp, _ = self.weigh(out, habits, everything, asked, heard, seconds, rested, not self.causal)
        return notes, logp, rounds, calm


def nearest(pitch, mask):
    """The allowed note next to every pitch (B, ...): what every corrector plays."""
    n = torch.round(pitch).long()[..., None] + torch.arange(-6, 7, device=pitch.device)
    allowed = mask.reshape(len(mask), *[1] * (pitch.dim() - 1), 12).expand(*pitch.shape, 12).gather(-1, n % 12)
    return n.gather(-1, ((n - pitch[..., None]).abs() + 1e3 * ~allowed).argmin(-1, keepdim=True))[..., 0]


ALWAYS = 0.3            # how much of the answer is the exact filter's, whatever happens


def together(alone, logp, calm):
    """Filter and network answer together, a mixture of their logarithms: some of the filter always, which keeps the names of the notes in place, and all of it when
    it is sure that the singer is in tune (IntentDecoder::weigh, TakeReader::read). Notes that are not allowed have less than half of NEVER in both."""
    c = (ALWAYS + (1 - ALWAYS) * calm.clamp(0, 1)).reshape(*calm.shape, *[1] * (logp.dim() - calm.dim()))
    good = (alone > 0.5 * NEVER) & (logp > 0.5 * NEVER)
    return torch.log_softmax(torch.where(good, c * alone + (1 - c) * logp, torch.where(logp > 0.5 * NEVER, logp, NEVER)).float(), -1)


GROSS = 0.5             # how much more than another a mistake of over two semitones costs


def choose(notes, logp, calm, pitch, mask, guard):
    """The note to play. Who sings in tune wants the nearest one: it is `guard` nats better (with a key set, with none) as far as the singer
    is known to be such, and a singer who is not loses nothing. When it is unsure it stays where a mistake would be small: the note with the
    least expected cost, not the likeliest. (IntentDecoder::weigh and decode do the same.)"""
    near = nearest(pitch, mask)
    here, none = guard if isinstance(guard, (tuple, list)) else (guard, guard)
    bonus = (torch.where(mask.all(1), none, here)[:, None].to(calm.dtype) * calm).reshape(*calm.shape, *[1] * (notes.dim() - calm.dim()))
    p = torch.softmax(logp + bonus * (notes == near[..., None]), -1)
    beside = F.avg_pool1d(p.reshape(-1, 1, WINDOW), 5, 1, 2).reshape(p.shape) * 5  # P(at most two semitones from it)
    return notes.gather(-1, torch.where(logp > 0.1 * NEVER, p + GROSS * beside, -1.0).argmax(-1, keepdim=True))[..., 0]


def overrule(notes, logp, seconds, pitch, mask, margin):
    """The note to play in the normal mode (IntentDecoder::overrule): the nearest one, unless another is more than exp(margin) times as
    likely. The questions (last dimension of seconds) are taken in the order of time: a note that was put in place of the nearest needs
    half the margin to stay."""
    near, best = nearest(pitch, mask), logp.argmax(-1, keepdim=True)
    note = notes.gather(-1, best)[..., 0]
    odds = logp.gather(-1, best)[..., 0] - (logp * (notes == near[..., None])).sum(-1)
    order, out, held = seconds.argsort(-1), near.clone(), torch.full_like(near[..., :1], -99)
    for k in order.split(1, -1):
        n, nearby = note.gather(-1, k), near.gather(-1, k)
        held = torch.where((n != nearby) & (odds.gather(-1, k) > margin * torch.where(n == held, 0.5, 1.0)), n, nearby)
        out.scatter_(-1, k, held)
    return out


INNER = dict(gate=0.10, key=0.05, aim=0.10, error=0.03, copy=0.05)               # weights of the hidden things in the loss


def inner_loss(hidden, x, causal=True):
    """The simulator knows what a round has to find out on the way to the note: which stretches are notes, the key, where the singer was
    aiming, how much they miss, which earlier note of the song this one repeats. Every exact part is taught its own job."""
    J = x["y"].shape[1]
    there = (torch.arange(J, device=x["y"].device) < x["count"][:, None]).float()
    note = (x["spot"] >= 0).float()
    mean = lambda v, w: (v * w).sum() / w.sum().clamp(min=1.0)
    out = dict(gate=mean(F.binary_cross_entropy_with_logits(hidden["gate"], note, reduction="none"), there))
    out["key"] = mean(-torch.log(hidden["key"].gather(2, x["key"][..., None])[..., 0] + 1e-6), there)
    sung = hidden["centre"] + hidden["at"] + hidden["slope"] * (x["whole"][..., None] - hidden["centre"])
    off = (sung - torch.nan_to_num(x["aimed"])[..., None]) / 0.3
    known = note * hidden["known"] * (x["whole"] >= 0)
    out["aim"] = mean(F.smooth_l1_loss(off, torch.zeros_like(off), reduction="none").clamp(max=8).mean(-1), known)
    out["error"] = mean((hidden["error"] - torch.log(x["error"])[:, None]) ** 2, known)
    # Which earlier stretch is the same place of the same phrase: a table of J by J, for one song in four.
    ask, point, worth = (v[::4] for v in hidden["points"])
    spot, order = x["spot"][::4], torch.arange(J, device=x["y"].device)
    before = order[None] < order[:, None] if causal else (order[None] != order[:, None]) & (there[::4, None] > 0)
    p = torch.log_softmax((torch.bmm(ask, point.transpose(1, 2)) + worth.transpose(1, 2)).masked_fill(~before, NEVER), -1)
    same = (spot[:, :, None] == spot[:, None]) & (spot[:, None] >= 0) & before
    out["copy"] = mean(-torch.logsumexp(p.masked_fill(~same, NEVER), -1).clamp(min=-20), same.any(-1).float())
    return sum(INNER[k] * v for k, v in out.items())


def loss_of(net, x, help=0.25):
    """Cross-entropy of the note being sung, over the time sung (very long notes capped), of the stretches after every round, and of the
    hidden things. Returns the loss, the cross-entropy of the questions, and the share of the sung time on the right note."""
    n, logp, rounds, _ = net(**x)
    label, w = x["label"], x["weight"] * x["weight"].shape[-1]
    if "exact" in x:
        # What the plug-in answers is a mixture (together): it learns inside it.
        _, _, asked, after, *_, calm = x["exact"]
        inside = (n >= 0) & (n < ROWS)
        alone = asked + torch.log(after.gather(2, n.clamp(0, ROWS - 1).flatten(2)).reshape(n.shape) + 1e-9)
        alone = torch.log_softmax(torch.where(inside & (logp > 0.5 * NEVER), alone, NEVER).float(), -1)
        logp = together(alone, logp, calm)

    def cost(label):
        k = label[..., None] - n[..., 0:1]                                        # which of the notes considered
        k, near = k.clamp(0, WINDOW - 1), ((k >= 0) & (k < WINDOW))[..., 0] & (x["label"] >= 0)
        ce = -logp.gather(-1, k)[..., 0]
        return ce, near & (ce < -0.5 * NEVER), k                                  # known: not an accidental outside the scale
    if x.get("split"):
        # No key set: a semitone higher or lower is right too, but the same for the whole song. The nearest to what the network
        # says is the right one; what else is known of the song moves with it.
        with torch.no_grad():
            free = torch.arange(len(label), device=label.device) < x["split"]
            all_ = torch.stack([(torch.where(good, ce, 30.0).clamp(max=30) * w * (x["label"] >= 0)).sum((1, 2)) for ce, good, _ in (cost(label + u) for u in (-1, 0, 1))])
            up = torch.where(free, all_.argmin(0) - 1, 0)
        label = label + up[:, None, None]
        x = x | dict(whole=torch.where(x["whole"] >= 0, x["whole"] + up[:, None], -1))
        if "key" in x:
            x = x | dict(key=x["key"] // 12 * 12 + (x["key"] + up[:, None]) % 12)
    ce, known, k = cost(label)
    v = (0.05 + w.clamp(max=1.5)) * (w > 0) * known
    main = (v * ce.clamp(max=30)).sum() / v.sum().clamp(min=1e-6)
    right = (w * known * (logp.argmax(-1) == k[..., 0])).sum() / (w * known).sum().clamp(min=1e-6)
    side, u = 0.0, 0.05 + x["dur"].clamp(max=1.5)
    for r, lq, hidden in rounds:
        if "spot" in x:
            side = side + inner_loss(hidden, x, net.causal) / help
        k = x["whole"][..., None] - r[..., 0:1]
        ce = -lq.gather(-1, k.clamp(0, WINDOW - 1))[..., 0]
        good = u * ((k >= 0) & (k < WINDOW))[..., 0] * (x["whole"] >= 0) * (ce < -0.5 * NEVER)
        side = side + (good * ce.clamp(max=30)).sum() / good.sum().clamp(min=1e-6)
    return main + help * side / len(rounds), main.detach(), right.detach()
