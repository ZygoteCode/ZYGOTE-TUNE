"""An accompaniment as audio, from its notes: a band that never plays the same way twice, to try the listener of the plug-in on (backing.py).

Not beautiful, but with what makes listening hard: overtones of many colours, instruments that decay or swell, detuned pads, distorted guitars,
drums, a room, and a tuning that need not be A = 440 Hz. NumPy only.
"""
from __future__ import annotations

import numpy as np

FS = 24000
KINDS = ("piano", "organ", "pad", "guitar", "distorted", "strings", "bells")


def _wave(kind, f, n, rng, detune):
    """One note of n samples at f Hz, about 0.1 strong."""
    t = np.arange(n) / FS
    H = max(1, min(24, int(0.45 * FS / f)))
    h = np.arange(1, H + 1)
    slope = {"piano": 1.3, "organ": 0.9, "pad": 1.4, "guitar": 1.1, "distorted": 1.0, "strings": 1.0, "bells": 0.8}[kind] + rng.normal(0, 0.15)
    a = h ** -slope * np.exp(rng.normal(0, 0.5, H))
    if kind == "organ":
        a *= np.isin(h, (1, 2, 3, 4, 6, 8, 10, 12, 16)) + 0.05
    stretch = {"piano": 4e-4, "bells": 3e-2}.get(kind, 0.0)
    fr = f * h * np.sqrt(1 + stretch * h * h)
    keep = fr < 0.47 * FS
    fr, a, h = fr[keep], a[keep], h[keep]
    if kind in ("piano", "guitar", "bells", "distorted"):
        life = {"piano": 1.6, "guitar": 1.0, "bells": 1.2, "distorted": 4.0}[kind] * (220.0 / f) ** 0.4
        env = np.exp(-t[None] * (0.6 + 0.4 * h[:, None] ** 0.7) / life)
    else:
        env = np.minimum(1.0, t / {"organ": 0.01, "pad": 0.15, "strings": 0.06}[kind])[None]
    voices = 3 if kind in ("pad", "strings") else 1
    x = np.zeros(n)
    for _ in range(voices):
        c = 2 ** (detune * rng.normal() / 1200) if voices > 1 else 1.0
        x += np.einsum("h,ht->t", a / voices, env * np.cos(2 * np.pi * c * fr[:, None] * t[None] + rng.uniform(0, 2 * np.pi, len(fr))[:, None]))
    x /= np.sqrt(np.sum(a * a)) + 1e-9
    r = min(n, int(0.02 * FS))
    x[-r:] *= np.linspace(1, 0, r)
    x[:24] *= np.linspace(0, 1, min(24, n))[:len(x[:24])]
    return 0.1 * x


def render(notes, drums, seconds, seed, tuning=0.0, kinds=None):
    """notes: rows of start, end, pitch, program. Stereo, FS."""
    rng = np.random.default_rng(seed)
    n = int(seconds * FS)
    out = np.zeros((2, n + FS))
    parts = {}
    for p in np.unique(notes[:, 3]):
        parts[p] = (kinds[int(p) % len(kinds)] if kinds else KINDS[rng.integers(len(KINDS))], rng.uniform(0.25, 0.75), rng.uniform(0.5, 1.2), rng.uniform(2, 10))
    dirty = np.zeros((2, n + FS))
    for s, e, pitch, p in notes:
        if s >= seconds:
            continue
        kind, pan, level, detune = parts[p]
        i, m = int(s * FS), int(min(e - s + 0.05, 4.0) * FS)
        if m < 64:
            continue
        x = level * _wave(kind, 440 * 2 ** ((pitch - 69 + tuning / 100) / 12), m, rng, detune)
        bus = dirty if kind == "distorted" else out
        m = min(m, bus.shape[1] - i)
        bus[0, i:i + m] += np.sqrt(1 - pan) * x[:m]
        bus[1, i:i + m] += np.sqrt(pan) * x[:m]
    out += 0.12 * np.tanh(dirty * rng.uniform(4, 14))
    if len(drums) == 0 and rng.random() < 0.5:                                    # half of the songs without a drummer get one
        beat = rng.uniform(0.35, 0.65)
        drums = np.arange(0, seconds, beat / 2)
    gain = rng.uniform(0.0, 1.0)
    for k, s in enumerate(drums):
        i = int(s * FS)
        if i >= n:
            break
        m = int(0.12 * FS)
        t = np.arange(m) / FS
        which = k % 4
        x = np.sin(2 * np.pi * (50 * t + 4 * (1 - np.exp(-t * 40)))) * np.exp(-t * 25) if which == 0 else rng.normal(size=m) * np.exp(-t * (35 if which == 2 else 90)) * (0.6 if which == 2 else 0.25)
        m = min(m, out.shape[1] - i)
        out[:, i:i + m] += 0.25 * gain * x[:m]
    if rng.random() < 0.8:                                                       # a room
        long = rng.uniform(0.15, 1.2)
        m = int(long * FS)
        for c in range(2):
            ir = rng.normal(size=m) * np.exp(-6.9 * np.arange(m) / m) / np.sqrt(m / 14)
            size = 1 << int(np.ceil(np.log2(out.shape[1] + m)))
            out[c] += rng.uniform(0.05, 0.35) * np.fft.irfft(np.fft.rfft(out[c], size) * np.fft.rfft(ir, size), size)[:out.shape[1]]
    out = out[:, :n]
    return (0.12 * out / (np.sqrt(np.mean(out ** 2)) + 1e-9)).astype(np.float32)
