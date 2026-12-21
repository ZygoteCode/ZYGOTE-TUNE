"""End-to-end benchmark of the audio output on real singing (vocadito or VocalSet), for one or more renderers.

Every recording (first 15 s) goes through the engine; pitch, voicing and periodicity of input and output are
measured with ONE fixed analyser (the 0.4.1 renderer, centred, lag 4), whatever renderer is under test, and the
frames that count are chosen on the input alone, so all renderers are judged on the same frames. vocadito frames
must agree with the reference annotation; VocalSet has none (--dataset vocalset): confident frames count.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_real_output_benchmark.py [--quality live] [--every 1]
        [--cases hard,natural,up,down,neutral] renderer.exe ["renderer.exe::extra renderer arguments" ...]

Cases: hard (retune 0, vibrato 0, micro 0), natural (plug-in defaults), up / down (transpose +-300 cents, no
correction), neutral (no correction, no transpose: must return the input).
Columns: deviation from the nearest semitone (hard: every frame; natural: mean of each steady stretch, and every steady
frame: a slow slide over two notes is one stretch, and its mean lies between them however well each half is tuned), share
of frames off by more than 25 cents, voiced frames of the input that come out unvoiced, change of periodicity
(roughness), formant displacement in cents (harmonic peak envelopes of input and output matched frame by frame,
400 Hz - 4 kHz) and distance between the two envelopes, level change, and for neutral the residual re the input.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.io import wavfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from realbench import analysis, datasets, evaluate  # noqa: E402
from zt import render  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
METER = ROOT / "Research" / "Tools" / "zygote_tune_render_v0.4.1.exe"
WORK = analysis.WORK / "output"
SECONDS = 15.0
CASES = {
    "hard": ["--set", "retune=0", "--set", "vibrato=0", "--set", "micro=0"],
    "natural": [],
    "up": ["--set", "strength=0", "--set", "transpose=300"],
    "down": ["--set", "strength=0", "--set", "transpose=-300"],
    "neutral": ["--set", "strength=0", "--set", "limiter=0"],
}


def track(wav, csv, lo, hi):
    # the plug-in's rules without the chord ones (4, 8): they mark some clean single voices as chords
    subprocess.run([str(METER), "--analyze", str(wav), str(csv), "--min", str(lo), "--max", str(hi), "--lag", "4", "--checks", "771"],
                   check=True, capture_output=True)
    a = np.genfromtxt(csv, delimiter=",", names=True)
    csv.unlink()
    return a


def at(a, name, t):
    j = np.clip(np.searchsorted(a["time_s"], t), 0, len(a) - 1)
    return a[name][j]


GRID = 400.0 * 2.0 ** (np.arange(0, int(24 * np.log2(10)) + 1) / 24.0)  # 400 Hz - 4 kHz, 50 cents apart


def envelopes(x, fs, times, f0):
    """Harmonic peak levels (dB) of ~60 ms frames, interpolated on GRID: an envelope that does not see the pitch."""
    n = int(0.06 * fs)
    win, size = np.hanning(n), 1 << 14
    out = np.full((len(times), len(GRID)), np.nan)
    for i, (t, f) in enumerate(zip(times, f0)):
        c = int(t * fs)
        if c < n or c > len(x) - n or not f > 0:
            continue
        m = np.abs(np.fft.rfft(x[c - n // 2:c - n // 2 + n] * win, size))
        h = np.arange(1, int(min(5200.0, 0.45 * fs) / f) + 1) * f
        k = np.round(h * size / fs).astype(int)
        w = max(2, int(0.15 * f * size / fs))
        a = np.array([m[max(0, q - w):q + w + 1].max() for q in k])
        out[i] = np.interp(np.log2(GRID), np.log2(h), 20 * np.log10(a + 1e-9))
    return out


def displacement(a, b):
    """Per frame: the shift (cents) of envelope b against a that leaves the smallest spread, and the spread at rest."""
    lags = np.arange(-9, 10)
    cost = []
    for k in lags:
        u, v = (a[:, 9: a.shape[1] - 9], b[:, 9 + k: b.shape[1] - 9 + k])
        cost.append(np.std(v - u, axis=1))
    cost = np.array(cost)
    good = np.all(np.isfinite(cost), axis=0)
    cost = cost[:, good]
    i = np.clip(np.argmin(cost, axis=0), 1, len(lags) - 2)
    j = np.arange(cost.shape[1])
    lo, mid, hi = cost[i - 1, j], cost[i, j], cost[i + 1, j]
    den = lo - 2 * mid + hi
    return 50.0 * (lags[i] + np.where(np.abs(den) > 1e-9, 0.5 * (lo - hi) / np.where(np.abs(den) > 1e-9, den, 1.0), 0.0)), cost[9]


def one(job):
    path, exes, quality, cases = job
    if isinstance(path, Path):
        d = analysis.load(path)
        name, source, (lo, hi) = path.stem, datasets.DATA / d["meta"]["wav"], d["meta"]["range"]
    else:
        d, name, source, (lo, hi) = None, path.uid, path.wav, path.rng
    x, fs = analysis.read_mono(source)
    x = x[: int(SECONDS * fs)].astype(np.float32)
    WORK.mkdir(parents=True, exist_ok=True)
    stem = f"{name}.{os.getpid()}"
    wav = WORK / f"{stem}.wav"
    wavfile.write(str(wav), int(fs), x)
    a = track(wav, WORK / f"{stem}.in.csv", lo, hi)
    t = np.arange(0.1, len(x) / fs - 0.1, 0.0025)
    cin, vin, conf, per = at(a, "cents", t), at(a, "voiced", t) > 0.5, at(a, "confidence", t), at(a, "periodicity", t)
    if d is not None:
        ref = evaluate.metrics.truth_at(t, evaluate.grid(d, evaluate.offset_for("vocadito")), evaluate.FS_GRID)
        agree = np.abs(1200 * np.log2(np.maximum(at(a, "f0_hz", t), 1e-9) / np.maximum(ref, 1e-9))) < 50
        base = (ref > 0) & vin & (conf > 0.6) & agree
    else:
        base = vin & (conf > 0.8)
    sd = np.full(len(t), 1e9)
    for i in range(8, len(t) - 8):
        if base[i - 8:i + 9].all():
            sd[i] = np.std(cin[i - 8:i + 9])
    steady = sd < 15.0
    probe = np.flatnonzero(steady & (at(a, "f0_hz", t) < 420.0))[::12]  # enough harmonics to draw an envelope
    env_in = envelopes(x.astype(np.float64), fs, t[probe], at(a, "f0_hz", t[probe])) if len(probe) else None
    res = {}
    for exe in exes:
        for case in cases:
            out = WORK / f"{stem}.out.wav"
            tool, _, extra = exe.partition("::")
            subprocess.run([str(Path(tool).resolve()), str(wav), str(out), "--quality", quality, "--min", str(lo), "--max", str(hi), "--set", "curve=1"]
                           + CASES[case] + extra.split(), check=True, capture_output=True)
            y, _ = render.read_wav(out)
            y = np.asarray(y, dtype=np.float64).reshape(len(y), -1)[:, 0]
            r = {}
            n = min(len(x), len(y))
            if case == "neutral":
                e = y[:n] - x[:n]
                r["residual"] = 10 * np.log10((np.mean(e ** 2) + 1e-30) / np.mean(x[:n].astype(float) ** 2))
            else:
                b = track(out, WORK / f"{stem}.out.csv", lo, hi)
                vo, co, po = at(b, "voiced", t) > 0.5, at(b, "cents", t), at(b, "periodicity", t)
                r["lost"] = (int((base & ~vo).sum()), int(base.sum()))
                r["period"] = (po - per)[steady & vo]
                if case == "hard":
                    dev = np.abs((co + 50.0) % 100.0 - 50.0)
                    r["steady"], r["all"] = dev[steady & vo], dev[base & vo]
                elif case == "natural":
                    m, i = [], 0
                    while i < len(t):
                        j = i
                        while j < len(t) and steady[j] and vo[j]:
                            j += 1
                        if j - i >= 60:  # 150 ms
                            m.append(abs((np.mean(co[i:j]) + 50.0) % 100.0 - 50.0))
                        i = max(j, i + 1)
                    r["notes"] = np.array(m)
                    r["steady"] = np.abs((co + 50.0) % 100.0 - 50.0)[steady & vo]
                else:
                    s = 300.0 if case == "up" else -300.0
                    r["steady"] = np.abs(co - cin - s)[steady & vo]
                if env_in is not None:
                    ok = vo[probe]
                    r["formant"], r["shape"] = displacement(env_in[ok], envelopes(y[:n], fs, t[probe][ok], at(b, "f0_hz", t[probe][ok])))
                else:
                    r["formant"] = r["shape"] = np.zeros(0)
                rms = lambda z: np.sqrt(np.mean(z[: n // 960 * 960].reshape(-1, 960) ** 2, axis=1) + 1e-12)
                rx, ry = rms(x[:n].astype(float)), rms(y[:n])
                r["level"] = 20 * np.log10(ry / rx)[rx > 0.1 * rx.max()]
            out.unlink()
            res[(exe, case)] = r
    wav.unlink()
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exes", nargs="+")
    ap.add_argument("--quality", default="live")
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--cases", default="hard,natural,up,down,neutral")
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--dataset", default="vocadito", choices=("vocadito", "vocalset"))
    a = ap.parse_args()
    exes = a.exes
    cases = a.cases.split(",")
    if a.dataset == "vocadito":
        files = sorted(p for p in (analysis.WORK / "vocadito" / "npz_33ced62a").glob("*.npz") if not p.name.endswith(".part.npz"))[::a.every]
    else:
        files = datasets.vocalset_items(True)[::a.every]
    with ProcessPoolExecutor(max_workers=a.workers) as pool:
        res = list(pool.map(one, [(f, exes, a.quality, cases) for f in files]))
    print(f"{a.dataset}: {len(files)} recordings, {a.quality}")
    for case in cases:
        for exe in exes:
            r = [x[(exe, case)] for x in res]
            tool, _, extra = exe.partition("::")
            name = (Path(tool).stem.replace("zygote_tune_render_", "").replace("zygote_tune_render", "current") + " " + extra).strip()
            cat = lambda k: np.concatenate([q[k] for q in r])
            if case == "neutral":
                print(f"  {case:8s} {name:10s} residual vs input: worst {max(q['residual'] for q in r):7.1f} dB")
                continue
            lost = np.sum([q["lost"] for q in r], axis=0)
            tail = (f"lost voicing {lost[0] / lost[1]:.4f}  periodicity {np.mean(cat('period')):+.4f}  formants {np.median(cat('formant')):+5.0f} ct, envelope {np.median(cat('shape')):.2f} dB"
                    f"  level {np.median(cat('level')):+.2f} dB ({np.percentile(cat('level'), 5):+.2f}..{np.percentile(cat('level'), 95):+.2f})")
            if case == "hard":
                s, g = cat("steady"), cat("all")
                print(f"  {case:8s} {name:10s} steady: median {np.median(s):5.2f} p90 {np.percentile(s, 90):5.1f} >25 ct {np.mean(s > 25):.4f}"
                      f" | all voiced: median {np.median(g):5.2f} p90 {np.percentile(g, 90):5.1f} >25 ct {np.mean(g > 25):.4f} | {tail}")
            elif case == "natural":
                m, s = cat("notes"), cat("steady")
                print(f"  {case:8s} {name:10s} note centres ({len(m)}): median {np.median(m):5.2f} p90 {np.percentile(m, 90):5.1f}"
                      f" | steady frames: median {np.median(s):5.2f} p90 {np.percentile(s, 90):5.1f} >25 ct {np.mean(s > 25):.4f} | {tail}")
            else:
                s = cat("steady")
                print(f"  {case:8s} {name:10s} shift error: median {np.median(s):5.2f} p90 {np.percentile(s, 90):5.1f} | {tail}")


if __name__ == "__main__":
    main()
