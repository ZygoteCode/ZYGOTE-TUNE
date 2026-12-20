"""Pitch, correction and quality metrics (definitions: docs/VALIDATION.md section 3)."""
from __future__ import annotations

import numpy as np

from .signals import hz_to_cents


def truth_at(times, f0, fs):
    idx = np.clip(np.round(np.asarray(times) * fs).astype(int), 0, len(f0) - 1)
    return f0[idx]


def pitch_metrics(times, est_hz, est_voiced, f0, fs, confidence=None, edge=0.03):
    """Frame metrics against ground truth. Frames within `edge` s of a voicing boundary are
    excluded from pitch-accuracy metrics (their reference is ill-defined)."""
    times = np.asarray(times)
    ref = truth_at(times, f0, fs)
    ref_v = ref > 0
    # exclude frames near voicing edges
    vv = (f0 > 0).astype(np.int8)
    edges = np.flatnonzero(np.diff(vv)) / fs
    near = np.zeros(len(times), dtype=bool)
    for e in edges:
        near |= np.abs(times - e) < edge
    # signal start and end: analysis windows are incomplete there for every system
    near |= (times < 0.05) | (times > len(f0) / fs - 0.05)
    est_v = np.asarray(est_voiced, dtype=bool)
    out = {}
    m = ref_v & ~near
    both = m & est_v & (np.asarray(est_hz) > 0)
    err = np.full(len(times), np.nan)
    err[both] = hz_to_cents(np.asarray(est_hz)[both]) - hz_to_cents(ref[both])
    ae = np.abs(err[both])
    n_ref = max(1, int(np.count_nonzero(m)))
    out["frames"] = int(np.count_nonzero(m))
    out["recall"] = float(np.count_nonzero(m & est_v)) / n_ref
    out["RPA50"] = float(np.count_nonzero(ae <= 50)) / n_ref          # raw pitch accuracy (mir_eval style)
    chroma = np.abs((err[both] + 600.0) % 1200.0 - 600.0)
    out["RCA50"] = float(np.count_nonzero(chroma <= 50)) / n_ref
    out["GPE20pct"] = float(np.count_nonzero(np.abs(np.asarray(est_hz)[both] / ref[both] - 1.0) > 0.2)) / max(1, len(ae))
    out["octave_err"] = float(np.count_nonzero(np.abs(np.abs(err[both]) - 1200.0) < 150.0)
                              + np.count_nonzero(np.abs(np.abs(err[both]) - 2400.0) < 150.0)) / max(1, len(ae))
    fine = ae[ae <= 50]
    out["median_abs_cents"] = float(np.median(ae)) if len(ae) else float("nan")
    out["fine_rmse_cents"] = float(np.sqrt(np.mean(fine ** 2))) if len(fine) else float("nan")
    # voicing decision error over all frames away from edges
    vm = ~near
    out["VDE"] = float(np.count_nonzero(est_v[vm] != ref_v[vm])) / max(1, int(np.count_nonzero(vm)))
    if confidence is not None:
        conf = np.asarray(confidence)[both]
        correct = ae <= 50
        bins = np.linspace(0, 1, 6)
        ece = 0.0
        for lo, hi in zip(bins[:-1], bins[1:]):
            sel = (conf >= lo) & (conf < hi if hi < 1 else conf <= hi)
            if np.any(sel):
                ece += np.count_nonzero(sel) / len(conf) * abs(np.mean(correct[sel]) - np.mean(conf[sel]))
        out["ECE"] = float(ece)
    return out


def deviation_from_grid(cents, ref_offset=0.0):
    """Signed distance (cents) from the nearest equal-tempered note."""
    c = np.asarray(cents) - ref_offset
    return c - 100.0 * np.round(c / 100.0)


def target_switch_rate(targets, times):
    t = np.asarray(targets)
    switches = np.count_nonzero(np.abs(np.diff(t)) > 1.0)
    span = max(1e-9, times[-1] - times[0])
    return switches / span


def settling_time(times, values, target, start, tol=5.0):
    """First time after `start` from which |value - target| stays within tol cents."""
    sel = np.flatnonzero(times >= start)
    if len(sel) == 0:
        return float("nan")
    ok = np.abs(np.asarray(values)[sel] - target) <= tol
    for i in range(len(ok)):
        if ok[i:].all():
            return float(times[sel[i]] - start)
    return float("nan")
