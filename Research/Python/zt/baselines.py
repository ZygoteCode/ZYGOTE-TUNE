"""Reference pitch trackers implemented here from their papers, used as baselines.

yin(): de Cheveigne & Kawahara (2002), steps 1-5 (difference function, CMNDF, absolute threshold
0.1, parabolic interpolation), causal frames ending at the hop instant, window = 2 x the longest
period; acf(): normalised autocorrelation peak picking. Both are written for this benchmark and are
not the authors' code.
"""
from __future__ import annotations

import numpy as np


def _frames(x, fs, fmin, hop_s):
    tau_max = int(np.ceil(fs / fmin)) + 1
    w = tau_max
    hop = max(1, int(round(hop_s * fs)))
    starts = np.arange(0, len(x) - (w + tau_max), hop)
    return starts, w, tau_max


def yin(x, fs, fmin=65.0, fmax=1200.0, hop_s=0.0025, threshold=0.1):
    x = np.asarray(x, dtype=float)
    starts, w, tau_max = _frames(x, fs, fmin, hop_s)
    tau_min = max(2, int(np.floor(fs / fmax)))
    times, f0, voiced = [], [], []
    for s in starts:
        seg = x[s:s + w + tau_max]
        a = seg[:w]
        # difference function via direct dot products (FFT-free, fine for a benchmark)
        e = np.cumsum(np.concatenate(([0.0], seg ** 2)))
        ea = e[w]
        r = np.correlate(seg[:w + tau_max], a, mode="valid")[:tau_max + 1]
        eb = e[np.arange(tau_max + 1) + w] - e[np.arange(tau_max + 1)]
        d = np.maximum(ea + eb - 2.0 * r, 0.0)
        cm = np.ones_like(d)
        cs = np.cumsum(d[1:])
        cm[1:] = d[1:] * np.arange(1, len(d)) / np.maximum(cs, 1e-20)
        tau = -1
        for k in range(tau_min, tau_max - 1):
            if cm[k] < threshold:
                while k + 1 < tau_max and cm[k + 1] < cm[k]:
                    k += 1
                tau = k
                break
        if tau < 0:
            k = tau_min + int(np.argmin(cm[tau_min:tau_max]))
            tau, v = k, False
        else:
            v = True
        if 1 <= tau < tau_max:
            a0, b0, c0 = cm[tau - 1], cm[tau], cm[tau + 1]
            den = a0 - 2 * b0 + c0
            frac = 0.5 * (a0 - c0) / den if abs(den) > 1e-12 else 0.0
            tau = tau + np.clip(frac, -0.5, 0.5)
        times.append((s + (w + tau_max) / 2) / fs)
        f0.append(fs / tau)
        voiced.append(v and np.sqrt(ea / w) > 1e-4)
    return np.array(times), np.array(f0), np.array(voiced)


def acf(x, fs, fmin=65.0, fmax=1200.0, hop_s=0.0025, threshold=0.5):
    x = np.asarray(x, dtype=float)
    starts, w, tau_max = _frames(x, fs, fmin, hop_s)
    tau_min = max(2, int(np.floor(fs / fmax)))
    times, f0, voiced = [], [], []
    for s in starts:
        seg = x[s:s + w + tau_max]
        a = seg[:w]
        r = np.correlate(seg, a, mode="valid")[:tau_max + 1]
        e = np.cumsum(np.concatenate(([0.0], seg ** 2)))
        eb = e[np.arange(tau_max + 1) + w] - e[np.arange(tau_max + 1)]
        nccf = r / np.sqrt(e[w] * eb + 1e-20)
        k = tau_min + int(np.argmax(nccf[tau_min:tau_max]))
        times.append((s + (w + tau_max) / 2) / fs)
        f0.append(fs / k)
        voiced.append(nccf[k] > threshold and np.sqrt(e[w] / w) > 1e-4)
    return np.array(times), np.array(f0), np.array(voiced)
