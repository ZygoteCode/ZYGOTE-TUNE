"""How clean the tuned voice is, with a meter that neither an octave slip nor a change of timbre can deceive.

A pitch tracker on the output reads an octave slip as a jump, and another pitch where the timbre changes. Here the output is compared with itself
one period before, and that period is searched only near the one expected (the pitch of the input moved by the planned shift).

    .venv\\Scripts\\python.exe -I Research\\Python\\run_period_meter.py [--set vibrato|straight|vocadito] [--every 3] [--quality live]
        [--case studio|flat|hard|<cents>] [--band 800,2000] [--workers 6] renderer.exe ["renderer.exe::extra renderer arguments" ...]

Columns, over the stretches where the input itself is clean (its own period strength above 0.985): mean loss of period strength, frames that fall below
0.97 (share, and events a second), jumps of 40 cents or more within 5 ms that the input does not have, changes of the target note a second.
Two outputs with another balance of low and high harmonics are only comparable band by band: --band filters input and output alike.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from numpy.lib.stride_tricks import sliding_window_view
from scipy import signal
from scipy.io import wavfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_real_output_benchmark as out  # noqa: E402
import run_vibrato_benchmark as vibrato  # noqa: E402
from realbench import analysis, datasets  # noqa: E402

CASES = {"studio": vibrato.MODES["studio"] + " vibrato=1", "flat": vibrato.MODES["studio"] + " vibrato=0", "hard": vibrato.MODES["hard"] + " vibrato=0"}
SPAN = 0.09                                                                      # the period may be this far from the one expected
STEP = 2                                                                         # analysis frames of 2.5 ms between two windows


def period_strength(y, centres, periods):
    """Largest normalised correlation of a period and a half with what came one period before, and that period in samples."""
    r, p = np.full(len(centres), np.nan), np.zeros(len(centres))
    for i, (c, t) in enumerate(zip(centres, periods)):
        n, far = int(1.5 * t), int(t * (1 + SPAN)) + 2
        a = int(c) - n // 2 - far
        s = y[max(a, 0):a + far + n]
        if a < 0 or len(s) < far + n:
            continue
        lags = np.arange(int(t * (1 - SPAN)), far)
        m, b = sliding_window_view(s, n)[far - lags], s[far:]
        q = (m @ b) / np.sqrt((m * m).sum(1) * (b @ b) + 1e-20)
        k = int(np.argmax(q))
        r[i], p[i] = q[k], lags[k]
        if 0 < k < len(q) - 1:                                                   # between two samples: a parabola
            p[i] += 0.5 * (q[k - 1] - q[k + 1]) / (q[k - 1] - 2 * q[k] + q[k + 1] - 1e-20)
    return r, p


def one(job):
    item, exes, quality, sets, seconds, band = job
    lo, hi = getattr(item, "rng", (65, 1200))
    x, fs = analysis.read_mono(item.wav)
    fs, x = int(fs), x[: int(seconds * fs)].astype(np.float32)
    out.WORK.mkdir(parents=True, exist_ok=True)
    stem = f"period.{Path(str(item.uid)).name}.{os.getpid()}"
    wav, tuned, frames = (out.WORK / f"{stem}{s}" for s in (".wav", ".out.wav", ".csv"))
    wavfile.write(str(wav), fs, x)
    only = (lambda s: signal.sosfiltfilt(signal.butter(4, band, "bandpass", fs=fs, output="sos"), s)) if band else (lambda s: s)
    own, res = None, []
    for exe in exes:
        tool, _, extra = exe.partition("::")
        subprocess.run([str(Path(tool).resolve()), str(wav), str(tuned), "--quality", quality, "--min", str(lo), "--max", str(hi), "--frames", str(frames)]
                       + vibrato.settings(sets) + extra.split(), check=True, capture_output=True)
        y = wavfile.read(tuned)[1].astype(float)
        y = only(y if y.ndim == 1 else y.mean(1))
        f = np.genfromtxt(frames, delimiter=",", names=True)
        if own is None:                                                          # the same windows for every renderer
            v, t = (f["voiced"] > 0.5) & (f["confidence"] > 0.5), f["time_s"]
            v[:-20] &= v[20:]
            v[20:] &= v[:-20]
            k = np.flatnonzero(v & (t > 0.1) & (t < len(x) / fs - 0.15))[::STEP]
            period = fs / (440 * 2 ** ((f["input_cents"][k] - 6900) / 1200))
            own = k, t[k] * fs, period, *period_strength(only(x.astype(float)), t[k] * fs, period)
        k, at, period, before, lag = own
        shift = np.clip(f["shift_cents"][k], -1200, 1200)
        after, moved = period_strength(y, at, period / 2 ** (shift / 1200))
        ok, near = np.isfinite(before) & np.isfinite(after) & (before > 0.985), np.diff(k, prepend=-9) <= STEP + 1
        lost = ok & (after < 0.97)
        interval = 1200 * np.log2(np.maximum(lag, 1) / np.maximum(moved, 1))
        jump, change = ok & near & (np.abs(np.diff(interval, prepend=0)) > 40), near & (np.abs(np.diff(f["target_cents"][k], prepend=0)) > 50)
        starts = lambda m: int((m[1:] & ~m[:-1]).sum())
        res.append((ok.sum(), np.sum((before - after)[ok]), lost.sum(), starts(lost), starts(jump), change.sum()))
    for p in (wav, tuned, frames):
        p.unlink()
    return np.array(res, float)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exes", nargs="+")
    ap.add_argument("--set", default="vibrato", choices=("vibrato", "straight", "vocadito"))
    ap.add_argument("--quality", default="live")
    ap.add_argument("--case", default="studio", help="studio, flat (vibrato off), hard, or a transposition in cents")
    ap.add_argument("--band", help="lowest,highest frequency in Hz")
    ap.add_argument("--every", type=int, default=3)
    ap.add_argument("--seconds", type=float, default=12.0)
    ap.add_argument("--workers", type=int, default=6)
    a = ap.parse_args()
    items = datasets.vocadito_items() if a.set == "vocadito" else [i for i in datasets.vocalset_items(True) if ("vibrato" in i.uid) == (a.set == "vibrato")]
    sets = CASES.get(a.case) or f"strength=0 transpose={float(a.case)}"
    band = [float(v) for v in a.band.split(",")] if a.band else None
    with ProcessPoolExecutor(a.workers) as pool:
        total = sum(pool.map(one, [(i, a.exes, a.quality, sets, a.seconds, band) for i in items[::a.every]]))
    print(f"{a.set}: {len(items[::a.every])} recordings, {a.quality}, {a.case}" + (f", {a.band} Hz" if band else ""))
    for exe, (n, loss, lost, events, jumps, changes) in zip(a.exes, total):
        tool, _, extra = exe.partition("::")
        s = n * STEP * 0.0025
        print(f"  {(Path(tool).stem.replace('zygote_tune_render', '').strip('_') or 'current') + ' ' + extra:24s} {s:5.0f} s  period strength lost {loss / n:.5f}  below 0.97 {100 * lost / n:.3f} %, "
              f"{events / s:.3f} times/s  pitch jumps {jumps / s:.3f}/s  note changes {changes / s:.3f}/s")


if __name__ == "__main__":
    main()
