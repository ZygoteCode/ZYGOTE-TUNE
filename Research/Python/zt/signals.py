"""Synthetic sung material with exact ground truth (F0 per sample, voicing mask).

The generator is deliberately simple and fully documented (docs/VALIDATION.md section 2): a
harmonic glottal-like source with a spectral tilt, shaped by a formant envelope evaluated at each
harmonic, optional breath noise, jitter/shimmer, consonant noise bursts, additive noise and
clipping. It is not a substitute for real recordings; it gives exact references.
"""
from __future__ import annotations

from dataclasses import dataclass, field

import numpy as np

FREF = 440.0 * 2.0 ** (-69.0 / 12.0)  # MIDI note 0


def cents_to_hz(c):
    return FREF * 2.0 ** (np.asarray(c, dtype=float) / 1200.0)


def hz_to_cents(f):
    return 1200.0 * np.log2(np.maximum(np.asarray(f, dtype=float), 1e-6) / FREF)


VOWELS = {  # formant centre frequencies (Hz) and bandwidths, rough averages
    "a": ((750, 1200, 2600, 3500), (90, 110, 160, 220)),
    "e": ((480, 1900, 2600, 3500), (70, 110, 160, 220)),
    "i": ((300, 2300, 3000, 3700), (60, 100, 150, 220)),
    "o": ((500, 850, 2500, 3400), (80, 100, 160, 220)),
    "u": ((320, 800, 2400, 3300), (60, 90, 150, 220)),
}


@dataclass
class Voice:
    tilt_db_per_oct: float = -12.0
    vowel: str = "a"
    breath: float = 0.0        # breath-noise amplitude relative to the harmonic part
    jitter: float = 0.0        # relative period jitter (std), e.g. 0.005
    shimmer: float = 0.0       # relative amplitude jitter (std)
    formant_scale: float = 1.0
    seed: int = 1


@dataclass
class Signal:
    x: np.ndarray
    f0: np.ndarray            # ground-truth F0 per sample, 0 where unvoiced
    fs: float
    name: str
    meta: dict = field(default_factory=dict)


def envelope(freqs, vowel="a", scale=1.0):
    fc, bw = VOWELS[vowel]
    f = np.asarray(freqs, dtype=float)
    env = np.full_like(f, 0.05)
    for c, b in zip(fc, bw):
        c = c * scale
        env = env + 1.0 / np.sqrt(1.0 + ((f - c) / (0.5 * b)) ** 2) * (c / 1000.0) ** -0.5
    return env


def synth(f0, fs, voice: Voice = Voice(), gain=0.25):
    """Harmonic synthesis of an F0 trajectory (0 = silence). Returns float32 audio."""
    rng = np.random.default_rng(voice.seed)
    f0 = np.asarray(f0, dtype=float)
    n = len(f0)
    voiced = f0 > 0
    f_eff = np.where(voiced, f0, 100.0)
    if voice.jitter > 0:
        # slow-varying period perturbation (per ~cycle)
        jit = rng.normal(0.0, voice.jitter, n // 64 + 2)
        f_eff = f_eff * (1.0 + np.interp(np.arange(n) / 64.0, np.arange(len(jit)), jit))
    phase = np.cumsum(2.0 * np.pi * f_eff / fs)
    out = np.zeros(n)
    kmax = int(min(60, 0.45 * fs / max(40.0, np.min(f_eff))))
    for k in range(1, kmax + 1):
        fk = k * f_eff
        amp = envelope(fk, voice.vowel, voice.formant_scale) * 2.0 ** (voice.tilt_db_per_oct / 6.0206 * np.log2(k))
        amp = np.where(fk < 0.45 * fs, amp, 0.0)
        out += amp * np.sin(k * phase)
    if voice.shimmer > 0:
        sh = rng.normal(0.0, voice.shimmer, n // 64 + 2)
        out *= 1.0 + np.interp(np.arange(n) / 64.0, np.arange(len(sh)), sh)
    if voice.breath > 0:
        noise = rng.standard_normal(n)
        # crude spectral shaping: one-pole high-pass + glottal-cycle modulation
        hp = noise - np.concatenate(([0.0], noise[:-1])) * 0.85
        out += voice.breath * np.std(out) / max(np.std(hp), 1e-9) * hp * (0.6 + 0.4 * np.sin(phase))
    # 10 ms fades at voicing edges
    ramp = np.convolve(voiced.astype(float), np.ones(int(0.01 * fs)) / int(0.01 * fs), mode="same")
    out *= ramp
    out = out / max(np.max(np.abs(out)), 1e-9) * gain * 3.0
    return out.astype(np.float32)


def add_noise(x, snr_db, seed=3):
    rng = np.random.default_rng(seed)
    p = np.mean(x.astype(float) ** 2)
    noise = rng.standard_normal(len(x)) * np.sqrt(p / 10.0 ** (snr_db / 10.0))
    return (x + noise).astype(np.float32)


def melody(notes, fs, detune=None, vibrato=None, gap=0.04, glide=0.0):
    """notes: list of (midi, seconds). detune: cents per note. vibrato: (rate, extent cents, onset s).
    Returns the F0 trajectory with silent gaps between notes (and optional glides)."""
    traj = []
    for i, (m, dur) in enumerate(notes):
        n = int(dur * fs)
        t = np.arange(n) / fs
        c = np.full(n, 100.0 * m + (detune[i] if detune is not None else 0.0))
        if vibrato is not None and dur > vibrato[2]:
            rate, ext, onset = vibrato
            env = np.clip((t - onset) / 0.15, 0.0, 1.0)
            c = c + ext * env * np.sin(2.0 * np.pi * rate * np.maximum(t - onset, 0.0))
        if glide > 0 and i > 0 and gap == 0:
            prev = 100.0 * notes[i - 1][0] + (detune[i - 1] if detune is not None else 0.0)
            g = min(n, int(glide * fs))
            c[:g] = prev + (c[g] - prev) * 0.5 * (1.0 - np.cos(np.pi * np.arange(g) / g))
        traj.append(cents_to_hz(c))
        if gap > 0:
            traj.append(np.zeros(int(gap * fs)))
    return np.concatenate(traj)


def pitch_suite(fs=48000.0):
    """The pitch-detection benchmark set (docs/VALIDATION.md, table 2.1)."""
    S = []
    t = lambda sec: np.arange(int(sec * fs)) / fs
    # pure tones and harmonic complexes
    for hz in (82.4, 196.0, 440.0, 880.0):
        f0 = np.full(int(1.0 * fs), hz)
        S.append(Signal((0.3 * np.sin(2 * np.pi * hz * t(1.0))).astype(np.float32), f0, fs, f"sine {hz:g} Hz"))
    f0 = np.full(int(1.5 * fs), 150.0)
    S.append(Signal(synth(f0, fs, Voice(tilt_db_per_oct=-6, vowel="a")), f0, fs, "harmonic 150 Hz"))
    # male / female / falsetto / child-like vowels
    for name, hz, vw, tilt in (("male vowel 110 Hz", 110.0, "a", -12), ("male vowel 165 Hz", 165.0, "o", -12),
                               ("female vowel 262 Hz", 262.0, "e", -12), ("female vowel 440 Hz", 440.0, "a", -12),
                               ("falsetto 587 Hz", 587.0, "u", -24), ("high soprano 880 Hz", 880.0, "i", -15)):
        f0 = np.full(int(1.5 * fs), hz)
        S.append(Signal(synth(f0, fs, Voice(tilt_db_per_oct=tilt, vowel=vw, jitter=0.003, shimmer=0.02)), f0, fs, name))
    # vocal fry-like (low, irregular)
    f0 = np.full(int(1.5 * fs), 62.0)
    S.append(Signal(synth(f0, fs, Voice(tilt_db_per_oct=-6, vowel="a", jitter=0.03, shimmer=0.15)), f0, fs, "vocal fry 62 Hz",
                    {"min_hz": 50.0}))
    # vibrato, glissando, melisma
    f0 = cents_to_hz(5700 + 90 * np.sin(2 * np.pi * 5.8 * t(2.0)))
    S.append(Signal(synth(f0, fs, Voice(vowel="a", jitter=0.003)), f0, fs, "vibrato 5.8 Hz +-90 ct"))
    f0 = cents_to_hz(5500 + 1200 * np.clip(t(1.6) - 0.3, 0, 1.0))
    S.append(Signal(synth(f0, fs, Voice(vowel="o")), f0, fs, "glissando 1 octave"))
    notes = [(60 + d, 0.09) for d in (0, 2, 4, 5, 7, 5, 4, 2, 0, 2, 4, 7, 9, 7, 4, 0)]
    f0 = melody(notes, fs, gap=0.0, glide=0.02)
    S.append(Signal(synth(f0, fs, Voice(vowel="e")), f0, fs, "melisma 90 ms notes"))
    # breathy, distorted, noisy
    f0 = np.full(int(1.5 * fs), 220.0)
    S.append(Signal(synth(f0, fs, Voice(vowel="a", breath=0.8)), f0, fs, "breathy 220 Hz"))
    x = synth(f0, fs, Voice(vowel="a"))
    S.append(Signal(np.tanh(6.0 * x).astype(np.float32) * 0.3, f0, fs, "distorted 220 Hz"))
    for snr in (20, 10, 5, 0):
        S.append(Signal(add_noise(synth(f0, fs, Voice(vowel="e")), snr, seed=snr), f0, fs, f"noisy SNR {snr} dB"))
    # sung phrase with gaps (voicing decisions)
    notes = [(57, 0.5), (59, 0.3), (60, 0.3), (62, 0.7), (60, 0.4), (57, 0.8)]
    f0 = melody(notes, fs, detune=[20, -25, 10, -15, 30, -5], vibrato=(5.5, 60, 0.3), gap=0.12)
    S.append(Signal(add_noise(synth(f0, fs, Voice(vowel="a", jitter=0.004, shimmer=0.03)), 30), f0, fs, "phrase with gaps"))
    return S
