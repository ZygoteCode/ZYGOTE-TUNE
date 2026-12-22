"""Transposition accuracy that a change of timbre cannot fake (VALIDATION 8.11).

A pitch tracker run on the output reads a different pitch when the spectral envelope changes, even through a fixed EQ,
which cannot move a pitch: a static +-12 dB EQ on a pure resampler raises the "shift error" of
run_real_output_benchmark.py from 0.76 to 1.23 cents. Here every clear harmonic of the input is found in the output
(1-8, both at least 20 dB above their neighbourhood, 43 ms Hann frames every 20 ms on steady voiced frames) and the
ratio of their frequencies is taken, median over the harmonics, without weighting by level. A control row applies that
static EQ to the first renderer's output: an honest meter does not move.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_transposition_meter.py [--quality live] [--every 1]
        renderer.exe ["renderer.exe::extra arguments" ...]
"""
import os, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
from scipy import signal as sg
from scipy.io import wavfile
ROOT = Path(__file__).resolve().parents[2]; sys.path.insert(0, str(Path(__file__).resolve().parent))
from realbench import analysis  # noqa: E402
import argparse
METER = ROOT / "Research/Tools/zygote_tune_render_v0.4.1.exe"
W = analysis.WORK / "ratio"; W.mkdir(parents=True, exist_ok=True)
N, PAD = 2048, 8


def eq(y, fs):
    def peak(f0, gdb, q):
        A = 10 ** (gdb / 40); w = 2 * np.pi * f0 / fs; al = np.sin(w) / (2 * q)
        b = np.array([1 + al * A, -2 * np.cos(w), 1 - al * A]); a = np.array([1 + al / A, -2 * np.cos(w), 1 - al / A])
        return b / a[0], a / a[0]
    for f0, g in ((1500.0, 12.0), (400.0, -6.0)):
        b, a = peak(f0, g, 0.7); y = sg.lfilter(b, a, y)
    return y


def peaks(seg, fs, freqs):
    m = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), N * PAD)); lm = np.log(m + 1e-12)
    out = []
    for f in freqs:
        k = int(round(f * N * PAD / fs)); r = max(2, int(0.035 * f * N * PAD / fs))
        if k + r + 1 >= len(m) or k - r < 1:
            out.append((np.nan, 0.0)); continue
        j = k - r + int(np.argmax(m[k - r:k + r + 1]))
        if j <= 0 or j >= len(m) - 1:
            out.append((np.nan, 0.0)); continue
        d = 0.5 * (lm[j - 1] - lm[j + 1]) / (lm[j - 1] - 2 * lm[j] + lm[j + 1])
        floor = np.median(m[max(0, k - 4 * r):k + 4 * r])
        out.append(((j + d) * fs / (N * PAD), 20 * np.log10(m[j] / (floor + 1e-12))))
    return out


def one(job):
    path, EXES, QUALITY = job
    d = analysis.load(path)
    from realbench import datasets
    src, (lo, hi) = datasets.DATA / d["meta"]["wav"], d["meta"]["range"]
    x, fs = analysis.read_mono(src); x = x[: int(15 * fs)].astype(np.float32)
    stem = f"{path.stem}.{os.getpid()}"; wav = W / f"{stem}.wav"; wavfile.write(str(wav), int(fs), x)
    csv = W / f"{stem}.csv"
    subprocess.run([str(METER), "--analyze", str(wav), str(csv), "--min", str(lo), "--max", str(hi), "--lag", "4", "--checks", "771"], check=True, capture_output=True)
    a = np.genfromtxt(csv, delimiter=",", names=True); csv.unlink()
    res = {}
    for shift in (300, -300):
        r = 2 ** (shift / 1200)
        outs = []
        for exe in EXES:
            tool, _, extra = exe.partition("::")
            o = W / f"{stem}.o.wav"
            subprocess.run([tool, str(wav), str(o), "--quality", QUALITY, "--min", str(lo), "--max", str(hi), "--set", "strength=0", "--set", f"transpose={shift}"] + extra.split(), check=True, capture_output=True)
            y = wavfile.read(str(o))[1].astype(np.float64); y = y[:, 0] if y.ndim > 1 else y; o.unlink()
            outs.append((exe, y))
        outs.append(("static EQ on " + EXES[0], eq(outs[0][1], fs)))
        t = a["time_s"]; f0 = a["f0_hz"]; ok = (a["voiced"] > 0.5) & (a["confidence"] > 0.6) & (f0 > 90) & (f0 < 700)
        for name, y in outs:
            errs = []
            for i in range(8, len(t) - 8, 8):  # every 20 ms
                if not ok[i - 8:i + 9].all() or np.std(a["cents"][i - 8:i + 9]) > 15:
                    continue
                c = int(t[i] * fs)
                if c < N or c + N > min(len(x), len(y)):
                    continue
                hs = np.arange(1, 9)
                pin = peaks(x[c - N // 2:c + N // 2].astype(np.float64), fs, hs * f0[i])
                pout = peaks(y[c - N // 2:c + N // 2], fs, hs * f0[i] * r)
                ratios = [fo / fi for (fi, si), (fo, so) in zip(pin, pout) if np.isfinite(fi) and np.isfinite(fo) and si > 20 and so > 20 and fi * r < 0.45 * fs]
                if len(ratios) >= 3:
                    errs.append(abs(1200 * np.log2(np.median(ratios) / r)))
            res[(name, shift)] = np.array(errs)
    wav.unlink()
    return res


if __name__ == "__main__":
    _ap = argparse.ArgumentParser()
    _ap.add_argument("exes", nargs="+")
    _ap.add_argument("--quality", default="live")
    _ap.add_argument("--every", type=int, default=1)
    _ap.add_argument("--workers", type=int, default=5)
    _args = _ap.parse_args()
    EVERY, EXES, QUALITY = _args.every, _args.exes, _args.quality
    files = sorted(p for p in (analysis.WORK / "vocadito" / "npz_33ced62a").glob("*.npz") if not p.name.endswith(".part.npz"))[::EVERY]
    with ProcessPoolExecutor(max_workers=_args.workers) as pool:
        res = list(pool.map(one, [(f, EXES, QUALITY) for f in files]))
    for shift in (300, -300):
        for name in [e for e in EXES] + ["static EQ on " + EXES[0]]:
            e = np.concatenate([q[(name, shift)] for q in res])
            label = (name.partition("::")[2] or Path(name.partition("::")[0]).stem) if not name.startswith("static") else "static EQ (control)"
            print(f"{shift:+4d} {label[:34]:34s} frames {len(e):5d}  median {np.median(e):5.2f}  p90 {np.percentile(e, 90):5.2f}  mean {np.mean(e):5.2f} ct", flush=True)
