"""Vectorised copies of the reference trackers in zt/baselines.py (same frames, same maths).

zt/baselines.py computes r(tau) with np.correlate frame by frame, which is too slow for hours of
audio. Here r(tau) comes from one batched FFT per chunk of frames (no circular wrap: the FFT size
is >= W + tau_max); everything else (difference function, CMNDF, absolute threshold 0.1 with the
descent to the local minimum, parabolic refinement, NCCF peak picking, RMS gate, time stamps) is
the same expression. check_equivalence() compares both implementations on a signal.
"""
from __future__ import annotations

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view


def _setup(x, fs, fmin, fmax, hop_s):
    tau_max = int(np.ceil(fs / fmin)) + 1
    w = tau_max
    hop = max(1, int(round(hop_s * fs)))
    starts = np.arange(0, len(x) - (w + tau_max), hop)
    tau_min = max(2, int(np.floor(fs / fmax)))
    return tau_min, tau_max, w, hop, starts


def _chunks(x, fs, fmin, fmax, hop_s, chunk=1500):
    """Yields (starts, cm-or-None inputs) per chunk: r, energies and frame bookkeeping."""
    tau_min, tau_max, w, hop, starts = _setup(x, fs, fmin, fmax, hop_s)
    L = w + tau_max
    n = 1 << int(np.ceil(np.log2(L)))
    if len(starts) == 0:
        return
    win = sliding_window_view(x, L)[::hop][: len(starts)]
    taus = np.arange(tau_max + 1)
    for c0 in range(0, len(starts), chunk):
        seg = np.asarray(win[c0:c0 + chunk], dtype=float)
        e = np.concatenate((np.zeros((len(seg), 1)), np.cumsum(seg ** 2, axis=1)), axis=1)
        ea = e[:, w]
        A = np.fft.rfft(seg[:, :w], n, axis=1)
        B = np.fft.rfft(seg, n, axis=1)
        r = np.fft.irfft(np.conj(A) * B, n, axis=1)[:, : tau_max + 1]
        eb = e[:, taus + w] - e[:, taus]
        yield starts[c0:c0 + chunk], r, ea, eb, (tau_min, tau_max, w)


def yin(x, fs, fmin=65.0, fmax=1200.0, hop_s=0.0025, threshold=0.1):
    x = np.asarray(x, dtype=float)
    T, F, V = [], [], []
    for st, r, ea, eb, (tau_min, tau_max, w) in _chunks(x, fs, fmin, fmax, hop_s):
        d = np.maximum(ea[:, None] + eb - 2.0 * r, 0.0)
        cm = np.ones_like(d)
        cs = np.cumsum(d[:, 1:], axis=1)
        cm[:, 1:] = d[:, 1:] * np.arange(1, d.shape[1]) / np.maximum(cs, 1e-20)
        rows = np.arange(len(d))
        below = cm[:, tau_min:tau_max - 1] < threshold
        found = below.any(axis=1)
        k0 = tau_min + np.argmax(below, axis=1)
        stop = np.ones_like(cm, dtype=bool)                  # stop[k]: k + 1 >= tau_max or cm[k+1] >= cm[k]
        stop[:, : tau_max - 1] = cm[:, 1:tau_max] >= cm[:, : tau_max - 1]
        cols = np.arange(cm.shape[1])
        tau_found = np.argmax(stop & (cols[None, :] >= k0[:, None]), axis=1)
        tau_nf = tau_min + np.argmin(cm[:, tau_min:tau_max], axis=1)
        tau = np.where(found, tau_found, tau_nf)
        a0, b0, c0 = cm[rows, tau - 1], cm[rows, tau], cm[rows, tau + 1]
        den = a0 - 2.0 * b0 + c0
        ok = np.abs(den) > 1e-12
        frac = np.where(ok, 0.5 * (a0 - c0) / np.where(ok, den, 1.0), 0.0)
        tauf = tau + np.clip(frac, -0.5, 0.5)
        T.append((st + (w + tau_max) / 2) / fs)
        F.append(fs / tauf)
        V.append(found & (np.sqrt(ea / w) > 1e-4))
    if not T:
        return np.zeros(0), np.zeros(0), np.zeros(0, dtype=bool)
    return np.concatenate(T), np.concatenate(F), np.concatenate(V)


def acf(x, fs, fmin=65.0, fmax=1200.0, hop_s=0.0025, threshold=0.5):
    x = np.asarray(x, dtype=float)
    T, F, V = [], [], []
    for st, r, ea, eb, (tau_min, tau_max, w) in _chunks(x, fs, fmin, fmax, hop_s):
        nccf = r / np.sqrt(ea[:, None] * eb + 1e-20)
        k = tau_min + np.argmax(nccf[:, tau_min:tau_max], axis=1)
        peak = nccf[np.arange(len(k)), k]
        T.append((st + (w + tau_max) / 2) / fs)
        F.append(fs / k)
        V.append((peak > threshold) & (np.sqrt(ea / w) > 1e-4))
    if not T:
        return np.zeros(0), np.zeros(0), np.zeros(0, dtype=bool)
    return np.concatenate(T), np.concatenate(F), np.concatenate(V)


def check_equivalence(x, fs, fmin, fmax, seconds=3.0):
    """Fraction of frames where the vectorised and the original trackers agree (voicing equal and
    F0 within 0.01 cent), on the first `seconds` of x."""
    import sys
    from pathlib import Path
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from zt import baselines  # noqa: E402

    x = np.asarray(x[: int(seconds * fs)], dtype=float)
    out = {}
    for name, fast, slow in (("yin", yin, baselines.yin), ("acf", acf, baselines.acf)):
        t1, f1, v1 = fast(x, fs, fmin, fmax)
        t2, f2, v2 = slow(x, fs, fmin, fmax)
        same = (v1 == v2) & (np.abs(1200 * np.log2(f1 / f2)) < 0.01)
        out[name] = {"frames": int(len(t1)), "agree": float(np.mean(same)) if len(t1) else float("nan"),
                     "time_equal": bool(len(t1) == len(t2) and np.allclose(t1, t2))}
    return out
