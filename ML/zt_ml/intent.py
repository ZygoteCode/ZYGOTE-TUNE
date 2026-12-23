"""Which note was MEANT: a small transformer that weighs exact experts (docs/NEURAL_DESIGN.md section 3).

One token per sung stretch (3 to 5 a second, not 400 frames): a song is a few hundred tokens. Three experts are exact
for their own simple idea of singing: this singer's habits (bayes.py), the key, the phrases already sung (motif.py). The
network reads the song so far and what they made of it, and says how far to trust each, what else it knows of the
melody and where this singer would put each note:

    log p(n | y, past) = sum over k of a_k log e_k(n) + m(n | past) + c log f(y | n, past) - log Z

It starts at the plug-in as it is (singer and key with weight 1, the rest 0). The transformer runs once per stretch; the
last line is a few multiplications, evaluated again at every frame while the note goes on.

`causal=False` is the studio version: it reads the whole take, the stretch itself included, with two more experts that
read it backwards. Pitches are in semitones above the tonic of the lowest octave.
"""
from __future__ import annotations

import math

import torch
import torch.nn as nn
import torch.nn.functional as F

REACH = 8          # candidates: this many semitones either side of the sung pitch
LEAP = 16          # intervals told apart by the melodic term
MIXTURE = 3        # ways this singer may treat a note
DEGREES = 4.0      # of freedom of the error (Student's t)
FIRST = {3: [1.0, 1.0, 0.0], 5: [1.0, 1.0, 0.0, 0.0, 0.0]}   # weights of the experts at the start: the plug-in 0.7.0


def centre_of(y, dur, memory=0.97):
    """Mean of the pitch sung so far, long notes counting more, up to and including every stretch."""
    w = dur.clamp(max=0.6) * memory ** -torch.arange(y.shape[1], device=y.device, dtype=torch.float32)
    return torch.cumsum(w * y, 1) / torch.cumsum(w, 1)


def features(y, dur, gap, mask, known, extra):
    """B, J, inputs. mask: allowed pitch classes from the tonic; known: 1 when the key is set, 0 when it is a guess;
    extra: offset, stretch - 1, error, pivot, distance from the note, P(new phrase), and the same read backwards."""
    B, J = y.shape
    low = torch.floor(y)
    part, k = y - low, low.long()
    chroma = torch.zeros(B, J, 12, device=y.device).scatter_add(2, (k % 12)[..., None], (1 - part)[..., None])
    chroma = chroma.scatter_add(2, ((k + 1) % 12)[..., None], part[..., None])
    turn = 2 * math.pi * y
    move = torch.diff(y, dim=1, prepend=y[:, :1])
    grid = torch.arange(-12, 13, device=y.device, dtype=torch.float32)
    steps = torch.exp(-0.5 * ((move[..., None].clamp(-12, 12) - grid) / 0.6) ** 2)
    one = [torch.sin(turn), torch.cos(turn), (y - centre_of(y, dur)) / 6.0, torch.log(dur.clamp(0.04, 4.0) / 0.3),
           torch.log1p(gap.clamp(0, 2.0) / 0.05) - 1.0, (torch.arange(J, device=y.device) == 0).float().expand(B, J)]
    for e in extra.split(6, -1):
        one += [2 * e[..., 0], 5 * e[..., 1], 2 * e[..., 2] - 0.8, (y - e[..., 3]).clamp(-12, 12) / 6.0, 2 * e[..., 4].clamp(-2, 2), 2 * e[..., 5] - 1]
    return torch.cat([chroma, torch.stack(one, -1), steps, mask.float()[:, None].expand(B, J, 12), known.float()[:, None, None].expand(B, J, 1)], -1)


def rotate(x, base=10000.0):
    """Rotary position embedding (B, H, J, D)."""
    J, D = x.shape[-2:]
    f = base ** (-torch.arange(0, D, 2, device=x.device).float() / D)
    a = torch.arange(J, device=x.device).float()[:, None] * f
    s, c = a.sin().to(x.dtype), a.cos().to(x.dtype)
    u, v = x[..., 0::2], x[..., 1::2]
    return torch.stack([u * c - v * s, u * s + v * c], -1).flatten(-2)


class Block(nn.Module):
    def __init__(self, d, heads, causal, wide=2):
        super().__init__()
        self.heads, self.causal = heads, causal
        self.n1, self.n2 = nn.LayerNorm(d), nn.LayerNorm(d)
        self.qkv, self.out = nn.Linear(d, 3 * d, bias=False), nn.Linear(d, d, bias=False)
        self.up, self.down = nn.Linear(d, wide * d), nn.Linear(wide * d, d)
        nn.init.zeros_(self.out.weight), nn.init.zeros_(self.down.weight), nn.init.zeros_(self.down.bias)

    def forward(self, x):
        B, J, d = x.shape
        q, k, v = self.qkv(self.n1(x)).reshape(B, J, 3, self.heads, d // self.heads).permute(2, 0, 3, 1, 4)
        a = F.scaled_dot_product_attention(rotate(q), rotate(k), v, is_causal=self.causal)
        x = x + self.out(a.transpose(1, 2).reshape(B, J, d))
        return x + self.down(F.gelu(self.up(self.n2(x)), approximate="tanh"))


class IntentNet(nn.Module):
    def __init__(self, d=64, layers=2, heads=4, causal=True):
        super().__init__()
        self.causal, self.config = causal, dict(d=d, layers=layers, heads=heads, causal=causal)
        self.experts = 3 if causal else 5
        self.enter = nn.Linear(12 + 6 + (6 if causal else 12) + 25 + 13, d)
        self.start = nn.Linear(13, d)
        self.state = nn.Linear(4, d, bias=False)                                 # causal: the filter just before the stretch
        self.blocks = nn.ModuleList(Block(d, heads, causal) for _ in range(layers))
        self.norm = nn.LayerNorm(d)
        self.melody = nn.Linear(d, 2 * LEAP + 1 + 12)
        self.singer = nn.Linear(d, 4 * MIXTURE + 1)
        self.trust = nn.Linear(d, self.experts)
        for m in (self.melody, self.singer, self.trust):
            nn.init.zeros_(m.weight), nn.init.zeros_(m.bias)
        with torch.no_grad():
            self.singer.bias[2 * MIXTURE:3 * MIXTURE] = torch.tensor([-1.6, -0.6, 0.4])   # precise, vague, off by a lot
            self.singer.bias[-1] = -3.0                                                   # c starts near 0
            self.trust.bias[:] = torch.tensor(FIRST[self.experts])

    def read(self, x, mask, known, extra):
        x = self.enter(x)
        if self.causal:                                                          # what came before the stretch, and the filter now
            x = torch.cat([self.start(torch.cat([mask.float(), known.float()[:, None]], -1))[:, None], x[:, :-1]], 1)
            x = x + self.state(torch.stack([2 * extra[..., 0], 5 * extra[..., 1], 2 * extra[..., 2] - 0.8, 2 * extra[..., 5] - 1], -1))
        for b in self.blocks:
            x = b(x)
        return self.norm(x)

    def forward(self, y, dur, gap, mask, known, heard, evidence, experts, extra):
        """Notes around round(heard) (B, J, M, 2 REACH + 1) and their log p."""
        h = self.read(features(y, dur, gap, mask, known, extra), mask, known, extra)
        with torch.autocast(y.device.type, enabled=False):                       # half precision is for the transformer only
            return self.weigh(h.float(), y, dur, mask, heard, evidence, experts)

    def weigh(self, h, y, dur, mask, heard, evidence, experts):
        (B, J), M, C = y.shape, heard.shape[2], 2 * REACH + 1
        near = torch.round(heard).long()
        n = near[..., None] + torch.arange(-REACH, REACH + 1, device=y.device)
        c = centre_of(y, dur)
        if self.causal:                                                          # intervals from the previous stretch
            base = torch.round(torch.cat([y[:, :1], y[:, :-1]], 1)).long()
            c = torch.cat([y[:, :1], c[:, :-1]], 1)
        else:
            base, c = torch.round(y).long(), c[:, -1:].expand(B, J)
        out = self.melody(h)
        flat = n.reshape(B, J, M * C)
        melody = out[..., :2 * LEAP + 1].gather(2, (flat - base[..., None]).clamp(-LEAP, LEAP) + LEAP) + out[..., 2 * LEAP + 1:].gather(2, flat % 12)
        s = self.singer(h)
        w, shift, scale, stretch = (v[:, :, None, None] for v in s[..., :-1].reshape(B, J, 4, MIXTURE).unbind(2))     # B, J, 1, 1, mixture
        spread = torch.sqrt((F.softplus(scale) + 0.03) ** 2 + (0.30 ** 2 / (1 + evidence / 0.04))[..., None, None])
        c = c[:, :, None, None, None]
        at = c + (1 + 0.5 * torch.tanh(stretch)) * (n.float()[..., None] - c) + shift
        z = (heard[..., None, None] - at) / spread
        like = torch.logsumexp(F.log_softmax(w, -1) - 0.5 * (DEGREES + 1) * torch.log1p(z * z / DEGREES) - torch.log(spread), -1)
        total = torch.einsum("bjk,bjmkc->bjmc", self.trust(h), experts) + melody.reshape(B, J, M, C) + 1.2 * torch.sigmoid(s[..., -1:])[..., None] * like
        allowed = mask[:, None].expand(B, J, 12).gather(2, flat % 12).reshape(B, J, M, C)
        return n, F.log_softmax(total.masked_fill(~allowed, -1e4), -1)


def loss_of(net, note, inputs):
    """Cross-entropy of the note that was meant, long notes counting more; and the share of time on it (whole stretch)."""
    n, logp = net(**inputs)
    k = note[..., None] - n[..., 0]
    ok = (note >= 0)[..., None] & (k >= 0) & (k < n.shape[-1]) & inputs["mask"].gather(1, note % 12)[..., None]
    w = ok * (0.35 + inputs["dur"].clamp(max=1.0))[..., None]
    ce = -logp.gather(3, k.clamp(0, n.shape[-1] - 1)[..., None])[..., 0]
    right = (logp.argmax(-1) == k) & ok
    return (w * ce).sum() / w.sum(), ((w * right)[..., 0].sum() / w[..., 0].sum()).detach()
