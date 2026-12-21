"""What happens to a real vibrato: how much is left when it is switched off, whether notes glitch, where the centre lands.

Professional singers with vibrato (VocalSet), rendered with the settings a user gets from the plug-in modes. Pitch of input
and output is measured with ONE fixed analyser (the 0.4.1 renderer, centred), whatever renderer is under test. Vibrato
stretches are chosen on the input alone: single notes of 0.3 s or more with a 3.5-9 Hz modulation of 25 cents or more.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_vibrato_benchmark.py [--every 5] [--quality live,standard,high]
        [--cases off,keep] [--mode studio] renderer.exe ["renderer.exe::extra renderer arguments" ...]

Columns, for low (< 440 Hz) and high notes: extent of the vibrato left in the output against the input (cents, half
peak to peak; mean, and median, which one octave slip of the analyser does not move), how far the centre of the stretch is from the nearest semitone, glitches per second (output pitch jumps
of 40 cents or more within 5 ms that the input does not have) and target note changes per second inside one sung note.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile
from scipy.ndimage import uniform_filter1d

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_real_output_benchmark as out  # noqa: E402
from realbench import analysis, datasets  # noqa: E402

HOP = 0.0025
# the plug-in's mode table (Source/Parameters/ParameterLayout.cpp, applyModeDefaults)
MODES = {
    "engine": "",
    "studio": "retune=25 curve=1 strength=1 flex=5 stabilizer=0.5 transition=0 micro=0.8 shortResp=0.4 natSustain=0.4 pitchSustain=0.3 humanize=0.1 release=0.5",
    "live": "retune=20 curve=0 strength=1 flex=5 stabilizer=0.4 transition=0 micro=0.9 shortResp=0.3 natSustain=0.3 release=0.4",
    "modern": "retune=10 curve=1 strength=1 stabilizer=0.6 transition=1 micro=0.5 shortResp=0.6 natSustain=0.5 pitchSustain=0.5 release=0.3",
    "studio050": "retune=15 curve=1 strength=1 flex=0 stabilizer=0.5 transition=0 micro=0.8 shortResp=0.5 pitchSustain=0.3 release=0",  # since 0.5.0
    "hard": "retune=0 curve=0 strength=1 stabilizer=0.7 transition=1 micro=0 shortResp=1 pitchSustain=1 release=0",
}
CASES = {"off": "vibrato=0", "minus": "vibrato=-1", "keep": "vibrato=1"}
SOS = signal.butter(2, (3.5, 9.0), "bandpass", fs=1.0 / HOP, output="sos")


def settings(text):
    return [a for s in text.split() for a in ("--set", s)]


def stretches(cents, voiced):
    """(start, end) of single notes (their vibrato-free centre stays within 80 cents) with a sustained vibrato in the input."""
    res = []
    i, n = 0, len(cents)
    while i < n:
        j = i
        while j < n and voiced[j] and (j == i or abs(cents[j] - cents[j - 1]) < 100):
            j += 1
        if j - i >= 120:
            x = cents[i:j]
            m = uniform_filter1d(uniform_filter1d(x, 71, mode="nearest"), 15, mode="nearest")
            still = np.abs(np.gradient(m)) / HOP < 260
            k = 0
            while k < j - i:
                e = k
                while e < j - i and still[e] and abs(m[e] - m[k]) < 80:
                    e += 1
                if e - k >= 120 and extent(x[k + 16:e]) >= 25:
                    res.append((i + k + 16, i + e))
                k = max(e, k + 1)
        i = max(j, i + 1)
    return res


def extent(cents):
    band = signal.sosfiltfilt(SOS, cents - np.mean(cents))
    return float(np.sqrt(2 * np.mean(band[20:-20] ** 2)))


def one(job):
    item, exes, qualities, cases, mode, seconds = job
    lo, hi = item.rng
    x, fs = analysis.read_mono(item.wav)
    x = x[: int(seconds * fs)].astype(np.float32)
    out.WORK.mkdir(parents=True, exist_ok=True)
    stem = f"vib.{item.uid}.{os.getpid()}"
    wav, csv, frames, o = (out.WORK / f"{stem}{s}" for s in (".wav", ".csv", ".frames.csv", ".out.wav"))
    wavfile.write(str(wav), int(fs), x)
    a = out.track(wav, csv, lo, hi)
    t = np.arange(0.1, len(x) / fs - 0.1, HOP)
    ci, vi = out.at(a, "cents", t), (out.at(a, "voiced", t) > 0.5) & (out.at(a, "confidence", t) > 0.5)
    seg = stretches(ci, vi)
    res = {}
    for exe in exes:
        tool, _, extra = exe.partition("::")
        for q in qualities:
            for case in cases:
                rows = []
                if seg:
                    subprocess.run([str(Path(tool).resolve()), str(wav), str(o), "--quality", q, "--min", str(lo), "--max", str(hi), "--frames", str(frames)]
                                   + settings(MODES[mode]) + settings(CASES[case]) + extra.split(), check=True, capture_output=True)
                    b = out.track(o, csv, lo, hi)
                    co, vo = out.at(b, "cents", t), out.at(b, "voiced", t) > 0.5
                    f = np.genfromtxt(frames, delimiter=",", names=True)
                    j = np.clip(np.searchsorted(f["time_s"], t), 0, len(f) - 1)
                    tg = f["target_cents"][j]
                    for s, e in seg:
                        ok = vo[s:e]
                        c = np.interp(np.arange(s, e), np.arange(s, e)[ok], co[s:e][ok]) if ok.sum() > 100 else None
                        if c is None:
                            continue
                        mid = np.mean(c)
                        step = np.abs(c[2:] - c[:-2]) >= 40
                        same = np.abs(ci[s + 2:e] - ci[s:e - 2]) >= 25
                        g = step & ~np.convolve(same, np.ones(9), mode="same").astype(bool)
                        glitches = int(np.sum(g[1:] & ~g[:-1]))
                        flips = int(np.sum(np.abs(np.diff(tg[s:e])) > 50))
                        rows.append((np.mean(ci[s:e]), (e - s) * HOP, extent(ci[s:e]), extent(c), abs((mid + 50) % 100 - 50), glitches, flips,
                                     float(np.percentile(np.abs(c - mid), 95))))
                    o.unlink()
                    frames.unlink()
                res[(exe, q, case)] = rows
    wav.unlink()
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exes", nargs="+")
    ap.add_argument("--quality", default="live,standard,high")
    ap.add_argument("--cases", default="off,keep")
    ap.add_argument("--mode", default="studio", choices=sorted(MODES))
    ap.add_argument("--every", type=int, default=5)
    ap.add_argument("--offset", type=int, default=0)
    ap.add_argument("--seconds", type=float, default=12.0)
    ap.add_argument("--workers", type=int, default=6)
    a = ap.parse_args()
    items = [i for i in datasets.vocalset_items(True) if "vibrato" in i.uid][a.offset::a.every]
    qualities, cases = a.quality.split(","), a.cases.split(",")
    with ProcessPoolExecutor(max_workers=a.workers) as pool:
        res = list(pool.map(one, [(i, a.exes, qualities, cases, a.mode, a.seconds) for i in items]))
    print(f"{len(items)} recordings with vibrato, mode {a.mode}")
    for q in qualities:
        for case in cases:
            for exe in a.exes:
                tool, _, extra = exe.partition("::")
                name = (Path(tool).stem.replace("zygote_tune_render_", "") + " " + extra).strip()
                r = np.array([row for x in res for row in x[(exe, q, case)]])
                text = ""
                for lab, m in (("low", r[:, 0] < 6900), ("high", r[:, 0] >= 6900)):
                    k = r[m]
                    if len(k):
                        s = k[:, 1].sum()
                        text += (f" | {lab} ({len(k)} notes): extent {np.average(k[:, 2], weights=k[:, 1]):5.1f} -> {np.average(k[:, 3], weights=k[:, 1]):5.1f} ct (median {np.median(k[:, 3]):5.1f})"
                                 f"  95 % within {np.average(k[:, 7], weights=k[:, 1]):5.1f}  centre off {np.median(k[:, 4]):4.1f}  glitches {k[:, 5].sum() / s:5.2f}/s  target flips {k[:, 6].sum() / s:4.2f}/s")
                print(f"  {q:8s} vibrato {case:5s} {name:12s}{text}")


if __name__ == "__main__":
    main()
