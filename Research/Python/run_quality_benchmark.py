"""Audio-quality benchmark of ZYGOTE TUNE: Live (resampling engine) and Standard (PSOLA engine).

Measures, on synthetic material, by driving a private copy of the offline renderer
(Research/Tools/zygote_tune_render_quality.exe, gitignored):
  1. THD+N on pure sines (transpose 0, +-100, +-500 cents) and inter-harmonic noise on vowels
  2. IMD on two-tone inputs (a "chord" the monophonic engine is not designed for)
  3. clicks / discontinuities (high-pass residual of a local cubic prediction vs local level)
  4. transient preservation (consonant bursts before vowels: rise time, peak, pre-echo)
  5. stereo coherence (inter-channel time and level differences)
  6. noise floor (digital silence, -80 dBFS white noise; denormals, DC drift)
  7. memory and CPU (peak working set and CPU time of the render process via the Windows API)
  8. robustness (DC offset, clipped full-scale input, sudden silence, NaN/Inf input, 55/1300 Hz)

Every number written by this script comes from its own runs. Run:
    .venv\\Scripts\\python.exe Research\\Python\\run_quality_benchmark.py [--only thdn,ihn,...] [--quick]
Outputs (regenerated, gitignored): Research/Reports/generated/QUALITY_TABLES.md,
Research/Reports/generated/quality_results.json, figures in Research/Reports/generated/quality/.
The commented report is Research/Reports/QUALITY_BENCHMARK.md.
"""
from __future__ import annotations

import argparse
import ctypes
import datetime
import hashlib
import json
import re
import subprocess
import sys
import time
from ctypes import wintypes
from pathlib import Path

import numpy as np
from scipy import ndimage, signal

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zt import render, signals  # noqa: E402

ROOT = render.ROOT
EXE = ROOT / "Research" / "Tools" / "zygote_tune_render_quality.exe"
WORK = ROOT / "Research" / "Signals" / "generated" / "quality"
OUT = ROOT / "Research" / "Reports" / "generated"
FIG = OUT / "quality"
RESULTS = OUT / "quality_results.json"
TABLES = OUT / "QUALITY_TABLES.md"
SUMMARY = ROOT / "Research" / "Reports" / "QUALITY_BENCHMARK.json"   # compact summary next to the commented report

FS = 48000
WIDE = (65.0, 1200.0)                       # plug-in default voice range "Wide (Any Voice)"
BASS = (55.0, 350.0)
SOPRANO = (180.0, 1300.0)
DEFAULTS = {"curve": 1}                     # plug-in default Retune Curve = Smooth; all else = engine defaults
ENGINES = (                                  # (key, quality, extra settings, label)
    ("live", "live", {}, "Live"),
    ("std", "standard", {}, "Standard"),
)
ENGINES_P0 = ENGINES + (("std_p0", "standard", {"preserve": 0}, "Standard, preserve 0 %"),)
ML = 8                                       # half width (bins) of a Kaiser(beta 20) main lobe, with margin
SUBNORMAL = 1.17549435e-38                   # smallest normal float32

TALLY = {"renders": 0, "samples": 0, "nonfinite": 0, "subnormal": 0, "worst": ""}


# ------------------------------------------------------------------------------------------------
# Process measurement (Windows API through ctypes)
# ------------------------------------------------------------------------------------------------
class _PMC(ctypes.Structure):
    _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]


_psapi = ctypes.WinDLL("psapi", use_last_error=True)
_k32 = ctypes.WinDLL("kernel32", use_last_error=True)
_psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(_PMC), wintypes.DWORD]
_psapi.GetProcessMemoryInfo.restype = wintypes.BOOL
_k32.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
_k32.GetProcessTimes.restype = wintypes.BOOL


def _memory(handle):
    c = _PMC()
    c.cb = ctypes.sizeof(_PMC)
    if _psapi.GetProcessMemoryInfo(handle, ctypes.byref(c), c.cb):
        return int(c.PeakWorkingSetSize), int(c.PeakPagefileUsage)
    return None


def _cpu_seconds(handle):
    t = [wintypes.FILETIME() for _ in range(4)]
    if _k32.GetProcessTimes(handle, *[ctypes.byref(x) for x in t]):
        sec = lambda f: ((f.dwHighDateTime << 32) | f.dwLowDateTime) * 1e-7
        return sec(t[2]) + sec(t[3])  # kernel + user
    return float("nan")


def run_process(cmd, poll=False):
    """Runs cmd; returns (returncode, stdout, stderr, wall s, cpu s, peak working set B, peak private B)."""
    t0 = time.perf_counter()
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    handle = int(p._handle)
    polled = 0
    if poll:
        while p.poll() is None:
            m = _memory(handle)
            if m:
                polled = max(polled, m[0])
            time.sleep(0.001)
    out, err = p.communicate()
    wall = time.perf_counter() - t0
    m = _memory(handle)  # the process object keeps its peak counters until the last handle closes
    peak_ws, peak_priv = (max(m[0], polled), m[1]) if m else (polled, 0)
    return p.returncode, out, err, wall, _cpu_seconds(handle), peak_ws, peak_priv


# ------------------------------------------------------------------------------------------------
# Rendering
# ------------------------------------------------------------------------------------------------
def tally(y, name):
    y = np.asarray(y)
    nf = int(np.count_nonzero(~np.isfinite(y)))
    sub = int(np.count_nonzero((y != 0) & (np.abs(y) < SUBNORMAL)))
    TALLY["renders"] += 1
    TALLY["samples"] += int(y.size)
    TALLY["nonfinite"] += nf
    TALLY["subnormal"] += sub
    if nf or sub:
        TALLY["worst"] += f"{name}: {nf} non-finite, {sub} subnormal; "
    return nf, sub


def slug(s):
    return re.sub(r"[^A-Za-z0-9.+-]+", "_", str(s)).strip("_")


def run_render(x, name, quality, settings=None, rng=WIDE, frames=True, poll=False):
    """Renders x (n,) or (n, 2) float32 at 48 kHz. Returns dict(y, frames, latency, wall, cpu, ws, priv)."""
    WORK.mkdir(parents=True, exist_ok=True)
    name = slug(name)
    wav_in = WORK / f"{name}.in.wav"
    wav_out = WORK / f"{name}.{quality}.out.wav"
    csv = WORK / f"{name}.{quality}.plan.csv"
    render.write_wav(wav_in, np.asarray(x, dtype=np.float32), FS)
    s = dict(DEFAULTS)
    s.update(settings or {})
    cmd = [str(EXE), str(wav_in), str(wav_out), "--quality", quality, "--min", f"{rng[0]:g}", "--max", f"{rng[1]:g}"]
    if frames:
        cmd += ["--frames", str(csv)]
    for k, v in s.items():
        cmd += ["--set", f"{k}={v:g}" if isinstance(v, (int, float)) else f"{k}={v}"]
    rc, out, err, wall, cpu, ws, priv = run_process(cmd, poll)
    if rc != 0:
        raise RuntimeError(f"render failed ({rc}): {' '.join(cmd)}\n{out}\n{err}")
    y, _ = render.read_wav(wav_out)
    m = re.search(r"latency (\d+) samples", out)
    tally(y, f"{name}.{quality}")
    return {"y": y, "frames": render.read_csv(csv) if frames else None, "latency": int(m.group(1)) if m else -1,
            "wall": wall, "cpu": cpu, "ws": ws, "priv": priv}


# ------------------------------------------------------------------------------------------------
# Signal helpers
# ------------------------------------------------------------------------------------------------
def note_hz(midi_cents):
    return float(signals.cents_to_hz(midi_cents))


def fades(n, ms=20.0):
    w = np.ones(n)
    m = int(ms * 1e-3 * FS)
    r = 0.5 - 0.5 * np.cos(np.pi * (np.arange(m) + 0.5) / m)
    w[:m] = r
    w[-m:] = r[::-1]
    return w


def sine(f, dur, amp, phase=0.0):
    t = np.arange(int(dur * FS)) / FS
    return amp * np.sin(2 * np.pi * f * t + phase) * fades(len(t))


def vowel(f0, dur, vw="a", gain=0.1, **voice):
    return signals.synth(np.full(int(dur * FS), f0), FS, signals.Voice(vowel=vw, **voice), gain=gain).astype(np.float64)


def phrase(gain=0.1, noise_db=None, seed=1, shimmer=0.03):
    """Sung phrase with gaps (as the pitch suite's), returning (x, note segments as (i0, i1) sample ranges)."""
    notes = [(57, 0.5), (59, 0.3), (60, 0.3), (62, 0.7), (60, 0.4), (57, 0.8)]
    gap = 0.12
    f0 = signals.melody(notes, FS, detune=[20, -25, 10, -15, 30, -5], vibrato=(5.5, 60, 0.3), gap=gap)
    x = signals.synth(f0, FS, signals.Voice(vowel="a", jitter=0.004, shimmer=shimmer, seed=seed), gain=gain).astype(np.float64)
    if noise_db is not None:
        x = signals.add_noise(x, noise_db).astype(np.float64)
    seg, pos = [], 0
    for _, d in notes:
        n = int(d * FS)
        seg.append((pos, pos + n))
        pos += n + int(gap * FS)
    return x, seg


def db(p, floor=-300.0):
    return float(10 * np.log10(p)) if p > 0 else floor


def rms_db(x):
    x = np.asarray(x, dtype=np.float64)
    return db(np.mean(x ** 2)) if len(x) else -300.0


def a_weight_power(f):
    f2 = np.asarray(f, dtype=np.float64) ** 2
    ra = (12194.0 ** 2 * f2 ** 2) / ((f2 + 20.6 ** 2) * np.sqrt((f2 + 107.7 ** 2) * (f2 + 737.9 ** 2)) * (f2 + 12194.0 ** 2))
    return (ra * 10 ** (2.0 / 20)) ** 2


def power_spectrum(x, t0, dur, beta=20.0):
    """One-sided power per bin (sine of amplitude A sums to A^2/2 over its main lobe)."""
    i0, n = int(round(t0 * FS)), int(round(dur * FS))
    seg = np.asarray(x[i0:i0 + n], dtype=np.float64)
    w = np.kaiser(n, beta)
    p = np.abs(np.fft.rfft(seg * w)) ** 2 / (n * np.sum(w ** 2))
    p[1:-1] *= 2.0
    return np.fft.rfftfreq(n, 1.0 / FS), p


def peak_near(f, p, f_exp, cents=60.0):
    sel = np.flatnonzero((f >= f_exp * 2 ** (-cents / 1200)) & (f <= f_exp * 2 ** (cents / 1200)))
    k = int(sel[np.argmax(p[sel])])
    band = slice(max(0, k - ML), k + ML + 1)
    pw = float(np.sum(p[band]))
    fc = float(np.sum(f[band] * p[band]) / max(pw, 1e-300))
    return k, band, pw, fc


# ------------------------------------------------------------------------------------------------
# 1a. THD+N on pure sines
# ------------------------------------------------------------------------------------------------
def thdn_measure(y, f_exp, amp_in, t0=0.6, dur=2.0):
    f, p = power_spectrum(y, t0, dur)
    df = f[1]
    band = (f >= 20.0) & (f <= 20000.0)
    k, fb, p_f, fc = peak_near(f, p, f_exp)
    res = band.copy()
    res[fb] = False
    p_tot = float(np.sum(p[band]))
    p_res = float(np.sum(p[res]))
    p_res_a = float(np.sum((p * a_weight_power(f))[res]))
    p_h = 0.0
    worst = (-300.0, 0.0)
    for h in range(2, 11):
        if h * fc > 20000.0:
            break
        kk = int(round(h * fc / df))
        ph = float(np.sum(p[max(0, kk - ML):kk + ML + 1]))
        p_h += ph
    # strongest residual component (frequency, dB re fundamental)
    pr = np.where(res, p, 0.0)
    kw = int(np.argmax(pr))
    worst = (db(pr[kw] / p_f), float(f[kw]))
    return {"thdn_db": db(p_res / p_tot), "thdn_a_db": db(p_res_a / p_tot), "thd_db": db(p_h / p_f),
            "noise_db": db(max(p_res - p_h, 0.0) / p_f), "f_meas": fc, "cents_err": 1200 * np.log2(fc / f_exp),
            "level_db": db(p_f / (amp_in ** 2 / 2)), "worst_db": worst[0], "worst_hz": worst[1]}


def sec_thdn(R, md):
    amp = 10 ** (-12 / 20)
    res = {"floor": {}, "rows": []}
    for f in (220.0, 440.0):
        x = sine(f, 3.0, amp)
        res["floor"][f"{f:g}"] = thdn_measure(x.astype(np.float32), f, amp)
        for tr in (0, 100, -100, 500, -500):
            f_exp = f * 2 ** (tr / 1200)
            for strength in (1.0, 0.0):
                for key, q, extra, _ in ENGINES_P0:
                    s = dict(extra, transpose=tr, strength=strength)
                    r = run_render(x, f"thdn_{f:g}_{tr}_{strength:g}_{key}", q, s)
                    m = thdn_measure(r["y"], f_exp, amp)
                    fr = r["frames"]
                    sel = (fr["time_s"] > 0.6) & (fr["time_s"] < 2.6)
                    m.update({"f_in": f, "transpose": tr, "strength": strength, "engine": key,
                              "voiced": float(np.mean(fr["voiced"][sel] > 0.5)),
                              "shift_med": float(np.median(fr["shift_cents"][sel]))})
                    res["rows"].append(m)
    R["thdn"] = res
    md.append("## 1a. THD+N on pure sines (peak -12 dBFS, steady 2 s window, Kaiser beta 20, 20 Hz-20 kHz)\n")
    md.append("THD+N = residual power (everything except the output fundamental main lobe) relative to the total, "
              "dB. Measurement floor on the float32 input: "
              + ", ".join(f"{k} Hz {v['thdn_db']:.1f} dB" for k, v in res["floor"].items()) + ".\n")
    for strength, title in ((1.0, "default correction (strength 100 %, retune 20 ms, Smooth)"),
                            (0.0, "engine only (strength 0 %: shift = transpose exactly)")):
        md.append(f"### THD+N, {title}\n")
        md.append("| input | transpose | " + " | ".join(e[3] for e in ENGINES_P0) + " |")
        md.append("|---|---|" + "---|" * len(ENGINES_P0))
        for f in (220.0, 440.0):
            for tr in (0, 100, -100, 500, -500):
                cells = []
                for key, *_ in ENGINES_P0:
                    m = next(r for r in res["rows"] if r["f_in"] == f and r["transpose"] == tr and r["strength"] == strength and r["engine"] == key)
                    cells.append(f"{m['thdn_db']:.1f}")
                md.append(f"| {f:g} Hz | {tr:+d} ct | " + " | ".join(cells) + " |")
        md.append("")
    md.append("### Detail, default correction: THD (harmonics 2-10) / non-harmonic part / A-weighted THD+N (dB), "
              "pitch error (cents), fundamental level change (dB), strongest residual component\n")
    md.append("| input | transpose | engine | THD | noise | THD+N(A) | pitch err | level | strongest residual |")
    md.append("|---|---|---|---|---|---|---|---|---|")
    for r in res["rows"]:
        if r["strength"] != 1.0:
            continue
        lab = next(e[3] for e in ENGINES_P0 if e[0] == r["engine"])
        md.append(f"| {r['f_in']:g} Hz | {r['transpose']:+d} ct | {lab} | {r['thd_db']:.1f} | {r['noise_db']:.1f} | "
                  f"{r['thdn_a_db']:.1f} | {r['cents_err']:+.2f} | {r['level_db']:+.2f} | {r['worst_db']:.1f} dB at {r['worst_hz']:.0f} Hz |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 1b. Inter-harmonic noise on vowels
# ------------------------------------------------------------------------------------------------
def interharmonic(y, f0_exp, t0=0.6, dur=2.0, fmax=10000.0):
    """Energy in the middle half between harmonics relative to the energy within +-f0/4 of them (dB)."""
    f, p = power_spectrum(y, t0, dur)
    best = None
    for k in range(1, 9):
        _, _, pw, fc = peak_near(f, p, k * f0_exp, 40.0)
        if best is None or pw > best[0]:
            best = (pw, fc / k)
    f0 = best[1]
    h = f / f0
    frac = np.abs(h - np.round(h))
    rng = (f >= 0.5 * f0) & (f <= fmax)
    p_h = float(np.sum(p[rng & (frac <= 0.25)]))
    p_i = float(np.sum(p[rng & (frac > 0.25)]))
    p_hf = float(np.sum(p[f >= 18000.0]))  # imaging / aliasing indicator of a resampling reader
    return {"ihn_db": db(p_i / p_h), "f0": f0, "cents_err": 1200 * np.log2(f0 / f0_exp), "level_db": db(p_h),
            "hf_db": db(p_hf / float(np.sum(p)))}


def sec_ihn(R, md):
    cases = [("male /a/ A2 110 Hz", note_hz(4500), "a", {}),
             ("/a/ G3 196 Hz", note_hz(5500), "a", {}),
             ("female /e/ E4 330 Hz", note_hz(6400), "e", {}),
             ("/a/ G3, jitter 0.4 % shimmer 3 %", note_hz(5500), "a", {"jitter": 0.004, "shimmer": 0.03})]
    res = []
    for label, f0, vw, voice in cases:
        x = vowel(f0, 3.0, vw, **voice)
        m_in = interharmonic(x.astype(np.float32), f0)
        for tr in (0, 100, -100, 500, -500):
            for key, q, extra, _ in ENGINES_P0:
                r = run_render(x, f"ihn_{f0:.0f}_{len(voice)}_{tr}_{key}", q, dict(extra, transpose=tr))
                m = interharmonic(r["y"], f0 * 2 ** (tr / 1200))
                m_lvl_in = m_in["level_db"]
                res.append({"case": label, "transpose": tr, "engine": key, "in_db": m_in["ihn_db"], "out_db": m["ihn_db"],
                            "cents_err": m["cents_err"], "level_db": m["level_db"] - m_lvl_in,
                            "hf_in_db": m_in["hf_db"], "hf_out_db": m["hf_db"]})
    R["ihn"] = res
    md.append("## 1b. Inter-harmonic noise on synthetic vowels (default correction)\n")
    md.append("Energy in the middle half between harmonics ((k+1/4) f0 .. (k+3/4) f0) relative to the energy within "
              "+-f0/4 of the harmonics, f0/2-10 kHz, 2 s steady window. Cells: output dB (input dB in the first column).\n")
    md.append("| vowel | input | transpose | " + " | ".join(e[3] for e in ENGINES_P0) + " |")
    md.append("|---|---|---|" + "---|" * len(ENGINES_P0))
    for label, *_ in cases:
        for tr in (0, 100, -100, 500, -500):
            rows = [r for r in res if r["case"] == label and r["transpose"] == tr]
            cells = [f"{next(r for r in rows if r['engine'] == e[0])['out_db']:.1f}" for e in ENGINES_P0]
            md.append(f"| {label} | {rows[0]['in_db']:.1f} | {tr:+d} ct | " + " | ".join(cells) + " |")
    md.append("")
    md.append("Harmonic-energy level change output vs input (dB) and output pitch error (cents), default correction:\n")
    md.append("| vowel | transpose | " + " | ".join(e[3] for e in ENGINES_P0) + " |")
    md.append("|---|---|" + "---|" * len(ENGINES_P0))
    for label, *_ in cases:
        for tr in (0, 500, -500):
            rows = [r for r in res if r["case"] == label and r["transpose"] == tr]
            cells = []
            for e in ENGINES_P0:
                r = next(r for r in rows if r["engine"] == e[0])
                cells.append(f"{r['level_db']:+.2f} dB / {r['cents_err']:+.2f} ct")
            md.append(f"| {label} | {tr:+d} ct | " + " | ".join(cells) + " |")
    md.append("")
    # F0 sweep: where does the Live splice noise come from?
    sweep = []
    for midi in (40, 45, 50, 55, 60, 67):
        f0 = note_hz(100 * midi)
        x = vowel(f0, 3.0, "a")
        m_in = interharmonic(x.astype(np.float32), f0)
        for tr in (100, 500):
            for key, q, extra, _ in ENGINES:
                r = run_render(x, f"ihnsweep_{midi}_{tr}_{key}", q, dict(extra, transpose=tr))
                m = interharmonic(r["y"], f0 * 2 ** (tr / 1200))
                sweep.append({"f0": f0, "transpose": tr, "engine": key, "in_db": m_in["ihn_db"], "out_db": m["ihn_db"]})
    R["ihn_sweep"] = sweep
    md.append("Inter-harmonic noise versus F0 (/a/, default correction), output dB, Live / Standard:\n")
    md.append("| F0 (Hz) | input | +100 ct Live / Standard | +500 ct Live / Standard |")
    md.append("|---|---|---|---|")
    for f0 in sorted({s["f0"] for s in sweep}):
        g = {(s["transpose"], s["engine"]): s["out_db"] for s in sweep if s["f0"] == f0}
        md.append(f"| {f0:.1f} | {next(s['in_db'] for s in sweep if s['f0'] == f0):.1f} | {g[(100, 'live')]:.1f} / {g[(100, 'std')]:.1f} | "
                  f"{g[(500, 'live')]:.1f} / {g[(500, 'std')]:.1f} |")
    md.append("")
    md.append("Energy above 18 kHz relative to the total (dB; input / output): imaging and aliasing of a resampling reader.\n")
    md.append("| vowel | transpose | " + " | ".join(e[3] for e in ENGINES_P0) + " |")
    md.append("|---|---|" + "---|" * len(ENGINES_P0))
    for label, *_ in cases[:3]:
        for tr in (500, -500):
            rows = [r for r in res if r["case"] == label and r["transpose"] == tr]
            cells = [f"{r['hf_in_db']:.1f} / {r['hf_out_db']:.1f}" for e in ENGINES_P0 for r in rows if r["engine"] == e[0]]
            md.append(f"| {label} | {tr:+d} ct | " + " | ".join(cells) + " |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 2. IMD on two-tone inputs
# ------------------------------------------------------------------------------------------------
def imd_measure(y, f1, f2, amp, t0=0.6, dur=2.0):
    f, p = power_spectrum(y, t0, dur)
    band = (f >= 20.0) & (f <= 20000.0)
    k1, b1, p1, fc1 = peak_near(f, p, f1, 60.0)
    k2, b2, p2, fc2 = peak_near(f, p, f2, 60.0)
    res = band.copy()
    res[b1] = False
    res[b2] = False
    p_tot = float(np.sum(p[band]))
    p_res = float(np.sum(p[res]))
    ref = 0.5 * (p1 + p2)
    prods = {}
    for name, fr in (("f2-f1", fc2 - fc1), ("2f1-f2", 2 * fc1 - fc2), ("2f2-f1", 2 * fc2 - fc1), ("f1+f2", fc1 + fc2),
                     ("2f1", 2 * fc1), ("2f2", 2 * fc2)):
        if 20.0 <= fr <= 20000.0:
            kk = int(round(fr / f[1]))
            prods[name] = db(float(np.sum(p[max(0, kk - ML):kk + ML + 1])) / ref)
    # strongest residual components
    # (masked spectrum, peaks at least two main lobes away from either tone)
    pr = np.where(res, p, 0.0)
    pk, _ = signal.find_peaks(pr, distance=2 * ML)
    pk = [i for i in pk if abs(i - k1) > 2 * ML and abs(i - k2) > 2 * ML]
    top = sorted(pk, key=lambda i: -pr[i])[:3]
    tops = [(float(f[i]), db(float(np.sum(pr[max(0, i - ML):i + ML + 1])) / ref)) for i in top]
    return {"imdn_db": db(p_res / p_tot), "tone1_db": db(p1 / (amp ** 2 / 2)), "tone2_db": db(p2 / (amp ** 2 / 2)),
            "f1_out": fc1, "f2_out": fc2, "f1_err": 1200 * np.log2(fc1 / f1), "f2_err": 1200 * np.log2(fc2 / f2),
            "products": prods, "top": tops}


def sec_imd(R, md):
    amp = 10 ** (-18 / 20)
    g2 = note_hz(4300)
    cases = [("200 + 300 Hz", 200.0, 300.0),
             ("2:3 on G2 (196.0 + 294.0 Hz)", 2 * g2, 3 * g2),
             ("C4 + E4 (261.6 + 329.6 Hz)", note_hz(6000), note_hz(6400))]
    res = []
    for label, f1, f2 in cases:
        x = sine(f1, 3.0, amp) + sine(f2, 3.0, amp)
        m_in = imd_measure(x.astype(np.float32), f1, f2, amp)
        res.append(dict(m_in, case=label, engine="input", strength=None))
        for strength in (1.0, 0.0):
            for key, q, extra, _ in ENGINES:
                r = run_render(x, f"imd_{f1:.0f}_{f2:.0f}_{strength:g}_{key}", q, dict(extra, strength=strength))
                m = imd_measure(r["y"], f1, f2, amp)
                fr = r["frames"]
                sel = (fr["time_s"] > 0.6) & (fr["time_s"] < 2.6)
                v = fr["voiced"][sel] > 0.5
                f_dec = signals.cents_to_hz(np.median(fr["input_cents"][sel][v])) if np.any(v) else 0.0
                m.update({"case": label, "engine": key, "strength": strength, "voiced": float(np.mean(v)),
                          "f0_decided": float(f_dec), "shift_med": float(np.median(fr["shift_cents"][sel])),
                          "shift_p2p": float(np.percentile(fr["shift_cents"][sel], 99) - np.percentile(fr["shift_cents"][sel], 1)),
                          "confidence": float(np.median(fr["confidence"][sel]))})
                res.append(m)
    R["imd"] = res
    md.append("## 2. Intermodulation: two equal tones (each peak -18 dBFS), transpose 0\n")
    md.append("IMD+N = everything except the two output tones relative to the total (dB). Products in dB relative to "
              "the mean tone power (dBc). Analyser decision from the engine frame log.\n")
    md.append("| input | engine | strength | analyser F0 (voiced %) | planned shift (median / p1-p99 span, ct) | tone levels (dB) | tone pitch (ct) | IMD+N | f2-f1 | 2f1-f2 | 2f2-f1 | f1+f2 | strongest residual |")
    md.append("|---|---|---|---|---|---|---|---|---|---|---|---|---|")
    for r in res:
        p = r["products"]
        g = lambda k: f"{p[k]:.1f}" if k in p else "-"
        top = f"{r['top'][0][1]:.1f} dBc at {r['top'][0][0]:.0f} Hz" if r["top"] else "-"
        if r["engine"] == "input":
            md.append(f"| {r['case']} | input | - | - | - | - | - | {r['imdn_db']:.1f} | {g('f2-f1')} | {g('2f1-f2')} | {g('2f2-f1')} | {g('f1+f2')} | {top} |")
        else:
            lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
            md.append(f"| {r['case']} | {lab} | {r['strength'] * 100:.0f} % | {r['f0_decided']:.1f} Hz ({r['voiced'] * 100:.0f} %, conf. {r['confidence']:.2f}) | "
                      f"{r['shift_med']:+.1f} / {r['shift_p2p']:.1f} | {r['tone1_db']:+.1f} / {r['tone2_db']:+.1f} | "
                      f"{r['f1_err']:+.1f} / {r['f2_err']:+.1f} | {r['imdn_db']:.1f} | {g('f2-f1')} | {g('2f1-f2')} | {g('2f2-f1')} | {g('f1+f2')} | {top} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 3. Clicks / discontinuities
# ------------------------------------------------------------------------------------------------
CLICK = {"k_db": 10.0, "pct": 90, "block": 120, "span": 21, "rel_db": -70.0, "abs_db": -100.0}


def click_events(x):
    """Isolated-discontinuity detector. Residual of a symmetric 4-point cubic prediction
    e[n] = x[n] - (-x[n-2] + 4x[n-1] + 4x[n+1] - x[n+2]) / 6 (a 4th-order difference: -86 dB at 1 kHz).
    Voiced sounds give pitch-synchronous residual peaks (crest ~20 dB on the synthetic vowels), so the
    reference is the local peak structure: the 90th percentile of the 2.5 ms block maxima over +-25 ms.
    A block is flagged when its maximum exceeds the reference by k_db and also exceeds rel_db re the local
    signal RMS and abs_db. Adjacent flagged blocks form one event. Periodic artefacts (one per period or
    splice) raise the reference and are deliberately left to the inter-harmonic metric (section 1b).
    Returns (event times s, peak excess dB over the threshold)."""
    x = np.asarray(x, dtype=np.float64)
    e = np.zeros_like(x)
    e[2:-2] = x[2:-2] - (-x[:-4] + 4 * x[1:-3] + 4 * x[3:-1] - x[4:]) / 6.0
    b = CLICK["block"]
    nb = len(x) // b
    if nb < CLICK["span"]:
        return np.array([]), np.array([])
    ae = np.abs(e[:nb * b]).reshape(nb, b)
    m = ae.max(axis=1)
    ref = ndimage.percentile_filter(m, CLICK["pct"], size=CLICK["span"], mode="nearest")
    lvl = np.sqrt(np.maximum(ndimage.uniform_filter1d(np.mean(x[:nb * b].reshape(nb, b) ** 2, axis=1), CLICK["span"], mode="nearest"), 0.0))
    thr = np.maximum.reduce([10 ** (CLICK["k_db"] / 20) * ref, 10 ** (CLICK["rel_db"] / 20) * lvl,
                             np.full(nb, 10 ** (CLICK["abs_db"] / 20))])
    flag = np.flatnonzero(m > thr)
    if len(flag) == 0:
        return np.array([]), np.array([])
    groups = np.split(flag, np.flatnonzero(np.diff(flag) > 1) + 1)
    times, peaks = [], []
    for g in groups:
        j = g[np.argmax(m[g] / thr[g])]
        times.append((j * b + int(np.argmax(ae[j]))) / FS)
        peaks.append(20 * np.log10(m[j] / thr[j]))
    return np.array(times), np.array(peaks)


def click_validation(x, seg):
    """Detection rate of known artefacts injected into the clean phrase (inside notes, 120 ms apart)."""
    rng = np.random.default_rng(7)
    out = {}
    lvl = np.sqrt(np.maximum(ndimage.uniform_filter1d(x ** 2, int(0.02 * FS)), 0.0))
    pos = []
    for i0, i1 in seg:
        pos += list(range(i0 + int(0.06 * FS), i1 - int(0.06 * FS), int(0.12 * FS)))
    pos = np.array(pos)
    for kind, val in (("impulse -40 dB", -40.0), ("impulse -50 dB", -50.0), ("impulse -60 dB", -60.0),
                      ("1-sample skip", None), ("10-sample jump", None)):
        y = x.copy()
        if kind.startswith("impulse"):
            y[pos] += 10 ** (val / 20) * lvl[pos] * rng.choice([-1.0, 1.0], len(pos))
        else:
            jump = 1 if kind.startswith("1-") else 10
            # time discontinuity: from each position on, read the waveform `jump` samples later (no crossfade)
            for p in pos:
                y[p:p + int(0.05 * FS)] = x[p + jump:p + jump + int(0.05 * FS)]
        t, _ = click_events(y)
        hit = sum(np.any(np.abs(t - p / FS) < 0.003) for p in pos)
        out[kind] = (int(hit), int(len(pos)))
    return out


def sec_clicks(R, md):
    # The generator's shimmer is piecewise linear (64-sample knots), whose kinks the residual sees;
    # the click phrase therefore keeps the jitter but not the shimmer. Every signal is faded out.
    x_mel, seg = phrase(shimmer=0.0)
    t = np.arange(int(3.0 * FS)) / FS
    f0 = signals.cents_to_hz(5700 + 100 * np.sin(2 * np.pi * 7.5 * t))
    x_vib = signals.synth(f0, FS, signals.Voice(vowel="a", jitter=0.002), gain=0.1).astype(np.float64) * fades(len(t))
    cases = [("phrase with gaps", x_mel, "default (retune 20 ms)", {}),
             ("phrase with gaps", x_mel, "hard tune (retune 0 ms)", {"retune": 0}),
             ("phrase with gaps", x_mel, "transpose +500 ct", {"transpose": 500}),
             ("vowel, vibrato 7.5 Hz +-100 ct", x_vib, "default (vibrato kept)", {}),
             ("vowel, vibrato 7.5 Hz +-100 ct", x_vib, "vibrato removed (retune 0, vibrato 0, micro 0)", {"retune": 0, "vibrato": 0, "micro": 0}),
             ("vowel, vibrato 7.5 Hz +-100 ct", x_vib, "transpose +500 ct", {"transpose": 500})]
    res = {"validation": click_validation(x_mel, seg), "rows": [], "params": dict(CLICK)}
    examples = {}
    for sig, x, label, s in cases:
        dur = len(x) / FS
        t_in, p_in = click_events(x.astype(np.float32))
        row = {"signal": sig, "settings": label, "in_per_s": len(t_in) / dur, "in_max_db": float(np.max(p_in)) if len(p_in) else None}
        for key, q, extra, _ in ENGINES:
            r = run_render(x, f"click_{sig[:6]}_{label[:24]}_{key}", q, dict(extra, **s))
            t_o, p_o = click_events(r["y"])
            # events of the output with no input event within 5 ms (note onsets/offsets flag in both)
            extra = np.array([abs(t_in - v).min() > 0.005 if len(t_in) else True for v in t_o], dtype=bool)
            row[key] = {"per_s": len(t_o) / dur, "count": int(len(t_o)), "max_db": float(np.max(p_o)) if len(p_o) else None,
                        "extra": int(np.count_nonzero(extra)), "extra_per_s": float(np.count_nonzero(extra)) / dur,
                        "extra_max_db": float(np.max(p_o[extra])) if np.any(extra) else None,
                        "times": [round(float(v), 4) for v in t_o[:40]], "extra_times": [round(float(v), 4) for v in t_o[extra][:40]]}
            examples[(sig, label, key)] = (x, r["y"], t_o)
        res["rows"].append(row)
    R["clicks"] = res
    R["_click_examples"] = examples
    v = res["validation"]
    md.append("## 3. Clicks and discontinuities\n")
    md.append("Detector: residual of a symmetric 4-point cubic prediction (4th-order difference, -86 dB at 1 kHz); "
              f"a 2.5 ms block is flagged when its residual maximum exceeds the {CLICK['pct']}th percentile of the block "
              f"maxima within +-25 ms by {CLICK['k_db']:g} dB (and {CLICK['rel_db']:g} dB re local signal RMS, "
              f"{CLICK['abs_db']:g} dBFS); adjacent flagged blocks form one event. It targets isolated discontinuities; "
              "periodic artefacts are measured by the inter-harmonic metric (1b). "
              "Validation on the clean phrase (artefacts injected inside notes, then detected): "
              + ", ".join(f"{k}: {h}/{n}" for k, (h, n) in v.items()) + ".\n")
    md.append("| signal | settings | input events/s | Live events/s | Live events absent from the input (/s, max excess dB) | Standard events/s | Standard events absent from the input (/s, max excess dB) |")
    md.append("|---|---|---|---|---|---|---|")
    for r in res["rows"]:
        c = lambda e: f"{r[e]['extra_per_s']:.2f} ({r[e]['extra_max_db']:+.1f})" if r[e]["extra_max_db"] is not None else f"{r[e]['extra_per_s']:.2f}"
        md.append(f"| {r['signal']} | {r['settings']} | {r['in_per_s']:.2f} | {r['live']['per_s']:.2f} | {c('live')} | {r['std']['per_s']:.2f} | {c('std')} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 4. Transient preservation
# ------------------------------------------------------------------------------------------------
def consonant(kind, rng):
    spec = {"click": (0.003, 0.00004, 0.0004, None), "p": (0.025, 0.0003, 0.004, ("bandpass", (200.0, 2500.0))),
            "t": (0.030, 0.0003, 0.006, ("highpass", 2500.0)), "burst": (0.015, 0.0005, None, None)}[kind]
    length, rise, tau, filt = spec
    n = int(length * FS)
    z = rng.standard_normal(n + 512)
    if filt is not None:
        sos = signal.butter(2, filt[1], btype=filt[0], fs=FS, output="sos")
        z = signal.sosfilt(sos, z)
    z = z[512:]
    t = np.arange(n) / FS
    env = np.clip(t / max(rise, 1.0 / FS), 0.0, 1.0)
    if tau is not None:
        env *= np.exp(-np.maximum(t - rise, 0.0) / tau)
    else:
        env *= np.clip((length - t) / 0.001, 0.0, 1.0)
    c = z * env
    return 0.3 * c / np.max(np.abs(c))


def transient_signal():
    rng = np.random.default_rng(11)
    events, pos = [], int(0.3 * FS)
    f_v = note_hz(5730)  # A3 + 30 cents: the correction is active on every vowel
    segs = []
    for kind in ("click", "p", "t", "burst"):
        for vot in (0.015, 0.040):
            c = consonant(kind, rng)
            events.append({"kind": kind, "vot_ms": vot * 1000, "i_on": pos, "n": len(c), "c": c})
            v0 = pos + len(c) + int(vot * FS)
            segs.append((v0, v0 + int(0.3 * FS)))
            pos = v0 + int(0.3 * FS) + int(0.25 * FS)
    f0 = np.zeros(pos + int(0.2 * FS))
    for v0, v1 in segs:
        f0[v0:v1] = f_v
    x = signals.synth(f0, FS, signals.Voice(vowel="a"), gain=0.1).astype(np.float64)
    for e in events:
        x[e["i_on"]:e["i_on"] + e["n"]] += e["c"]
    return x, events


def envelope(x, smooth_ms=0.25):
    a = np.abs(signal.hilbert(np.asarray(x, dtype=np.float64)))
    return ndimage.uniform_filter1d(a, max(1, int(smooth_ms * 1e-3 * FS)))


def burst_metrics(x, i_on, n):
    """Onset (10 % of peak), rise 10-90 % (ms), peak (dBFS) and pre-echo energy 25..1 ms before the onset
    relative to the burst energy (dB) of the event starting near i_on with length n."""
    w0, w1 = i_on - int(0.006 * FS), i_on + n
    env = envelope(x[w0 - 2048:w1 + 2048])[2048:2048 + (w1 - w0)]
    pk = float(np.max(env))
    i10 = int(np.argmax(env >= 0.1 * pk))
    i90 = int(np.argmax(env >= 0.9 * pk))
    on = w0 + i10
    burst = float(np.sum(np.asarray(x[on:on + n], dtype=np.float64) ** 2))
    pre = float(np.sum(np.asarray(x[on - int(0.025 * FS):on - int(0.001 * FS)], dtype=np.float64) ** 2))
    return {"onset": on, "rise_ms": (i90 - i10) * 1000.0 / FS, "peak_db": 20 * np.log10(max(np.max(np.abs(x[w0:w1])), 1e-15)),
            "pre_db": db(pre / max(burst, 1e-30), -200.0)}


def sec_transients(R, md):
    x, events = transient_signal()
    res = []
    examples = {}
    for label, s in (("default", {}), ("transpose +500 ct", {"transpose": 500})):
        for key, q, extra, _ in ENGINES:
            r = run_render(x, f"trans_{label}_{key}", q, dict(extra, **s))
            y = r["y"]
            examples[(label, key)] = (x, y, events)
            for e in events:
                mi = burst_metrics(x, e["i_on"], e["n"])
                mo = burst_metrics(y, e["i_on"], e["n"])
                # waveform similarity of the burst (max normalised cross-correlation within +-2 ms)
                a = x[mi["onset"]:mi["onset"] + e["n"]]
                lag = int(0.002 * FS)
                b = np.asarray(y[mi["onset"] - lag:mi["onset"] + e["n"] + lag], dtype=np.float64)
                cc = signal.correlate(b, a, mode="valid") / (np.linalg.norm(a) * np.array(
                    [np.linalg.norm(b[i:i + len(a)]) for i in range(len(b) - len(a) + 1)]) + 1e-20)
                res.append({"settings": label, "engine": key, "kind": e["kind"], "vot_ms": e["vot_ms"],
                            "rise_in": mi["rise_ms"], "rise_out": mo["rise_ms"], "peak_in": mi["peak_db"], "peak_out": mo["peak_db"],
                            "pre_in": mi["pre_db"], "pre_out": mo["pre_db"], "shift_ms": (mo["onset"] - mi["onset"]) * 1000.0 / FS,
                            "similarity": float(np.max(cc)), "sim_lag_ms": (int(np.argmax(cc)) - lag) * 1000.0 / FS})
    R["transients"] = res
    R["_transient_examples"] = examples
    md.append("## 4. Transient preservation: consonant bursts (peak -10.5 dBFS) before vowels (A3 + 30 ct)\n")
    md.append("Per burst: 10-90 % rise time of the Hilbert envelope (0.25 ms smoothing), sample peak, pre-echo = energy "
              "25..1 ms before the (own) onset relative to the burst energy, onset shift vs input, waveform similarity "
              "(max normalised cross-correlation within +-2 ms; 1 = identical).\n")
    md.append("| settings | engine | burst | VOT | rise in/out (ms) | peak change (dB) | pre-echo in/out (dB) | onset shift (ms) | similarity |")
    md.append("|---|---|---|---|---|---|---|---|---|")
    for r in res:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        pre_in = "silent" if r["pre_in"] <= -199 else f"{r['pre_in']:.1f}"
        pre_out = "silent" if r["pre_out"] <= -199 else f"{r['pre_out']:.1f}"
        md.append(f"| {r['settings']} | {lab} | {r['kind']} | {r['vot_ms']:.0f} ms | {r['rise_in']:.2f} / {r['rise_out']:.2f} | "
                  f"{r['peak_out'] - r['peak_in']:+.2f} | {pre_in} / {pre_out} | {r['shift_ms']:+.2f} | {r['similarity']:.3f} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 5. Stereo coherence
# ------------------------------------------------------------------------------------------------
def itd_ild(l, r, max_lag=96):
    l = np.asarray(l, dtype=np.float64)
    r = np.asarray(r, dtype=np.float64)
    n = len(l) - 2 * max_lag
    a = l[max_lag:max_lag + n]
    cc = np.array([np.dot(a, r[max_lag + k:max_lag + k + n]) for k in range(-max_lag, max_lag + 1)])
    norm = np.sqrt(np.dot(a, a) * np.array([np.dot(r[max_lag + k:max_lag + k + n], r[max_lag + k:max_lag + k + n]) for k in range(-max_lag, max_lag + 1)]))
    c = cc / np.maximum(norm, 1e-30)
    i = int(np.argmax(c))
    frac = 0.0
    if 0 < i < len(c) - 1:
        den = c[i - 1] - 2 * c[i] + c[i + 1]
        frac = 0.5 * (c[i - 1] - c[i + 1]) / den if abs(den) > 1e-15 else 0.0
    return {"itd_ms": (i - max_lag + frac) * 1000.0 / FS, "ild_db": 20 * np.log10(np.sqrt(np.mean(r ** 2) / max(np.mean(l ** 2), 1e-30))),
            "coh": float(c[i])}


def sec_stereo(R, md):
    x, seg = phrase()
    cases = [("ITD 0.50 ms, ILD -3 dB", 24, -3.0), ("ITD 0, ILD -6 dB", 0, -6.0)]
    res = []
    for label, d, g in cases:
        L = x
        Rch = np.concatenate([np.zeros(d), x[:len(x) - d]]) * 10 ** (g / 20)
        st = np.stack([L, Rch], axis=1)
        def per_note(y):
            vals = [itd_ild(y[i0 + int(0.06 * FS):i1 - int(0.06 * FS), 0], y[i0 + int(0.06 * FS):i1 - int(0.06 * FS), 1]) for i0, i1 in seg]
            return vals
        ref = per_note(st)
        for slabel, s in (("default", {}), ("transpose +500 ct", {"transpose": 500}), ("transpose -500 ct", {"transpose": -500})):
            for key, q, extra, _ in ENGINES_P0:
                r = run_render(st, f"stereo_{d}_{slabel}_{key}", q, dict(extra, **s))
                vals = per_note(r["y"])
                res.append({"case": label, "settings": slabel, "engine": key,
                            "itd_in": float(np.median([v["itd_ms"] for v in ref])), "ild_in": float(np.median([v["ild_db"] for v in ref])),
                            "itd_med": float(np.median([v["itd_ms"] for v in vals])), "itd_min": float(np.min([v["itd_ms"] for v in vals])),
                            "itd_max": float(np.max([v["itd_ms"] for v in vals])),
                            "ild_med": float(np.median([v["ild_db"] for v in vals])),
                            "ild_dev": float(np.max([abs(v["ild_db"] - w["ild_db"]) for v, w in zip(vals, ref)])),
                            "coh_min": float(np.min([v["coh"] for v in vals]))})
    R["stereo"] = res
    md.append("## 5. Stereo coherence (phrase with gaps; per-note steady segments, analysis on mid, shared resynthesis)\n")
    md.append("| input | settings | engine | ITD in -> out median [min, max] (ms) | ILD in -> out median (dB), max per-note deviation | min coherence |")
    md.append("|---|---|---|---|---|---|")
    for r in res:
        lab = next(e[3] for e in ENGINES_P0 if e[0] == r["engine"])
        md.append(f"| {r['case']} | {r['settings']} | {lab} | {r['itd_in']:.3f} -> {r['itd_med']:.3f} [{r['itd_min']:.3f}, {r['itd_max']:.3f}] | "
                  f"{r['ild_in']:.2f} -> {r['ild_med']:.2f}, {r['ild_dev']:.2f} | {r['coh_min']:.4f} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 6. Noise floor
# ------------------------------------------------------------------------------------------------
def sec_noise(R, md):
    n = int(3.0 * FS)
    rng = np.random.default_rng(5)
    wn = rng.standard_normal(n)
    wn *= 10 ** (-80 / 20) / np.sqrt(np.mean(wn ** 2))
    inputs = [("digital silence", np.zeros(n)), ("white noise -80 dBFS RMS", wn)]
    res = []
    for label, x in inputs:
        for slabel, s in (("default", {}), ("transpose +500 ct", {"transpose": 500}), ("transpose -500 ct", {"transpose": -500})):
            for key, q, extra, _ in ENGINES:
                r = run_render(x, f"noise_{label[:5]}_{slabel}_{key}", q, dict(extra, **s))
                y = np.asarray(r["y"], dtype=np.float64)
                st = y[int(0.5 * FS):int(2.5 * FS)]
                w = int(0.25 * FS)
                means = [float(np.mean(y[i:i + w])) for i in range(0, len(y) - w + 1, w)]
                res.append({"input": label, "settings": slabel, "engine": key, "in_db": rms_db(x[int(0.5 * FS):int(2.5 * FS)]),
                            "out_db": rms_db(st), "peak_db": 20 * np.log10(max(np.max(np.abs(y)), 1e-300)),
                            "dc": float(np.mean(y)), "dc_drift": float(max(means) - min(means)),
                            "nonfinite": int(np.count_nonzero(~np.isfinite(r["y"]))),
                            "subnormal": int(np.count_nonzero((r["y"] != 0) & (np.abs(r["y"]) < SUBNORMAL))),
                            "exact_zero": bool(np.all(r["y"] == 0)),
                            "max_abs_diff_db": 20 * np.log10(max(float(np.max(np.abs(y - x.astype(np.float32)))), 1e-300))})
    R["noise"] = res
    md.append("## 6. Noise floor (3 s inputs, steady part 0.5-2.5 s)\n")
    md.append("| input | settings | engine | input RMS (dBFS) | output RMS (dBFS) | output peak (dBFS) | DC mean | DC spread (0.25 s means, max-min) | non-finite | subnormal | output exactly 0 | max abs(out - in) (dBFS) |")
    md.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for r in res:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        fmt = lambda v: "-inf" if v <= -299 else f"{v:.1f}"
        md.append(f"| {r['input']} | {r['settings']} | {lab} | {fmt(r['in_db'])} | {fmt(r['out_db'])} | {fmt(r['peak_db'])} | "
                  f"{r['dc']:.2e} | {r['dc_drift']:.2e} | {r['nonfinite']} | {r['subnormal']} | {'yes' if r['exact_zero'] else 'no'} | "
                  f"{fmt(r['max_abs_diff_db'])} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 7. Memory and CPU
# ------------------------------------------------------------------------------------------------
def sec_cpu(R, md, quick=False):
    base, _ = phrase()
    reps = 2 if quick else 5
    durs = (2.0, 5.0, 10.0, 20.0)
    long = np.tile(base, int(np.ceil(max(durs) * FS / len(base))) + 1)
    res = {"rows": [], "fits": {}, "reps": reps}
    for key, q, extra, label in ENGINES:
        pts = []
        for d in durs:
            x = long[:int(d * FS)]
            st = np.stack([x, x], axis=1)
            walls, cpus, wss, privs = [], [], [], []
            for i in range(reps):
                r = run_render(st, f"cpu_{d:g}_{key}", q, extra, frames=False, poll=True)
                walls.append(r["wall"])
                cpus.append(r["cpu"])
                wss.append(r["ws"])
                privs.append(r["priv"])
            row = {"engine": key, "dur": d, "wall": float(np.median(walls)), "cpu": float(np.median(cpus)),
                   "ws_mb": float(np.median(wss)) / 2 ** 20, "priv_mb": float(np.median(privs)) / 2 ** 20}
            res["rows"].append(row)
            pts.append(row)
        # silence of the longest duration: denormal / idle cost check
        st = np.zeros((int(max(durs) * FS), 2))
        walls, cpus = [], []
        for i in range(reps):
            r = run_render(st, f"cpu_silence_{key}", q, extra, frames=False, poll=True)
            walls.append(r["wall"])
            cpus.append(r["cpu"])
        d = np.array([p["dur"] for p in pts])
        fit = lambda v: np.polyfit(d, np.array([p[v] for p in pts]), 1)
        sw, iw = fit("wall")
        sc, ic = fit("cpu")
        sm, im = fit("ws_mb")
        res["fits"][key] = {"wall_per_s": float(sw), "wall_icpt": float(iw), "cpu_per_s": float(sc), "cpu_icpt": float(ic),
                            "ws_mb_per_s": float(sm), "ws_icpt_mb": float(im),
                            "silence_cpu_per_s": float(np.median(cpus) - ic) / max(durs),
                            "silence_wall": float(np.median(walls))}
    R["cpu"] = res
    md.append(f"## 7. Memory and CPU (stereo phrase, {reps} runs per point, medians; AMD Ryzen 5 3600, one process)\n")
    md.append("| engine | duration (s) | wall (s) | CPU user+kernel (s) | peak working set (MB) | peak private (MB) |")
    md.append("|---|---|---|---|---|---|")
    for r in res["rows"]:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        md.append(f"| {lab} | {r['dur']:g} | {r['wall']:.3f} | {r['cpu']:.3f} | {r['ws_mb']:.1f} | {r['priv_mb']:.1f} |")
    md.append("")
    md.append("Linear fits over the durations (slope = incremental cost per second of stereo audio; intercept = process "
              "start-up, file I/O constant part and engine allocation):\n")
    md.append("| engine | wall per s of audio (ms) | CPU per s of audio (ms) | real-time factor (wall) | % of one core | working set slope (MB per min of audio) | working set intercept (MB) | silence: CPU per s (ms) |")
    md.append("|---|---|---|---|---|---|---|---|")
    for key, f in res["fits"].items():
        lab = next(e[3] for e in ENGINES if e[0] == key)
        md.append(f"| {lab} | {f['wall_per_s'] * 1000:.1f} | {f['cpu_per_s'] * 1000:.1f} | {1 / f['wall_per_s']:.1f}x | "
                  f"{f['cpu_per_s'] * 100:.2f} % | {f['ws_mb_per_s'] * 60:.1f} | {f['ws_icpt_mb']:.1f} | {f['silence_cpu_per_s'] * 1000:.1f} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
# 8. Robustness
# ------------------------------------------------------------------------------------------------
def true_peak_db(y, os=4):
    y = np.asarray(y, dtype=np.float64)
    if y.ndim > 1:
        return max(true_peak_db(y[:, c], os) for c in range(y.shape[1]))
    return 20 * np.log10(max(np.max(np.abs(signal.resample_poly(y, os, 1))), 1e-300))


def sec_robust(R, md):
    res = {}
    g3 = note_hz(5500)
    # (a) DC offset ------------------------------------------------------------------------------
    # Stereo trick: L = vowel, R = vowel + DC. Both channels share the analysis, marks and grains, so
    # R_out - L_out is exactly the DC as processed by the engine (its AC part is the artefact).
    clean = vowel(g3, 3.0, "a", gain=0.1)
    dc = 0.05
    rows = []
    for tr in (0, 500, -500):
        for key, q, extra, _ in ENGINES:
            s = dict(extra, transpose=tr)
            r = run_render(np.stack([clean, clean + dc], axis=1), f"dc_stereo_{tr}_{key}", q, s)
            y = r["y"].astype(np.float64)
            st = slice(int(0.6 * FS), int(2.6 * FS))
            diff = (y[:, 1] - y[:, 0])[st]
            ac = diff - np.mean(diff)
            f, p = power_spectrum(y[:, 1] - y[:, 0], 0.6, 2.0)
            k = int(np.argmax(np.where(f > 20, p, 0)))
            mono = run_render(clean + dc, f"dc_mono_{tr}_{key}", q, s)
            v_dc = float(np.mean(mono["frames"]["voiced"][(mono["frames"]["time_s"] > 0.6) & (mono["frames"]["time_s"] < 2.6)] > 0.5))
            rows.append({"transpose": tr, "engine": key, "dc_in": dc, "dc_out": float(np.mean(diff)),
                         "artefact_db": rms_db(ac), "artefact_re_dc_db": rms_db(ac) - 20 * np.log10(dc),
                         "artefact_rel_db": rms_db(ac) - rms_db(y[st, 0]), "artefact_peak_hz": float(f[k]),
                         "voiced_with_dc": v_dc})
    pure_dc = np.full(int(2.0 * FS), 0.25)
    dc_only = []
    for key, q, extra, _ in ENGINES:
        r = run_render(pure_dc, f"dc_pure_{key}", q, extra)
        y = r["y"].astype(np.float64)[int(0.3 * FS):int(1.8 * FS)]
        dc_only.append({"engine": key, "mean": float(np.mean(y)), "ac_db": rms_db(y - np.mean(y)),
                        "voiced": float(np.mean(r["frames"]["voiced"] > 0.5))})
    res["dc"] = {"rows": rows, "pure": dc_only}
    # (b) clipped full-scale input ---------------------------------------------------------------
    hot = np.clip(vowel(note_hz(5730), 3.0, "a", gain=0.1) * 4.0, -1.0, 1.0)
    clip_rows = []
    for tr in (0, 500, -500):
        for key, q, extra, _ in ENGINES:
            r = run_render(hot, f"clip_{tr}_{key}", q, dict(extra, transpose=tr))
            y = r["y"]
            clip_rows.append({"transpose": tr, "engine": key, "in_peak": 20 * np.log10(np.max(np.abs(hot))),
                              "out_peak": 20 * np.log10(max(np.max(np.abs(y)), 1e-300)), "true_peak": true_peak_db(y),
                              "over_pct": 100.0 * float(np.mean(np.abs(y) > 1.0)),
                              "level_change": rms_db(y[int(0.5 * FS):int(2.5 * FS)]) - rms_db(hot[int(0.5 * FS):int(2.5 * FS)]),
                              "nonfinite": int(np.count_nonzero(~np.isfinite(y)))})
    res["clip"] = clip_rows
    # (c) sudden silence --------------------------------------------------------------------------
    cut = int(1.2 * FS)
    v = vowel(note_hz(6900), 2.4, "a", gain=0.2)  # A4, peak -4.4 dBFS
    v[cut:] = 0.0
    sil_rows = []
    for tr in (0, 500, -500):
        for key, q, extra, _ in ENGINES:
            r = run_render(v, f"cut_{tr}_{key}", q, dict(extra, transpose=tr))
            y = np.asarray(r["y"], dtype=np.float64)
            after = np.abs(y[cut:])
            above = np.flatnonzero(after > 10 ** (-100 / 20))
            tail_ms = (above[-1] + 1) * 1000.0 / FS if len(above) else 0.0
            sil_rows.append({"transpose": tr, "engine": key, "tail_ms": tail_ms,
                             "energy_after_20ms_db": rms_db(y[cut + int(0.02 * FS):]) if len(y) > cut + int(0.02 * FS) else -300.0,
                             "peak_after_db": 20 * np.log10(max(np.max(after[:int(0.05 * FS)]), 1e-300)),
                             "last_nonzero_ms": (np.flatnonzero(y[cut:] != 0)[-1] + 1) * 1000.0 / FS if np.any(y[cut:] != 0) else 0.0})
    res["cut"] = sil_rows
    # (d) NaN / Inf in the input ------------------------------------------------------------------
    rng = np.random.default_rng(3)
    base = vowel(note_hz(5730), 3.0, "a", gain=0.1).astype(np.float32)
    bad = base.copy()
    pos = np.sort(rng.choice(np.arange(int(0.4 * FS), int(2.6 * FS)), 15, replace=False))
    bad[pos[:5]] = np.nan
    bad[pos[5:10]] = np.inf
    bad[pos[10:]] = -np.inf
    nan_rows = []
    for tr in (0, 500):
        for key, q, extra, _ in ENGINES:
            yc = run_render(base, f"nan_clean_{tr}_{key}", q, dict(extra, transpose=tr))["y"].astype(np.float64)
            r = run_render(bad, f"nan_bad_{tr}_{key}", q, dict(extra, transpose=tr))
            y = r["y"].astype(np.float64)
            fin = np.isfinite(y)
            d = np.where(fin, y - yc, 0.0)
            w = int(0.1 * FS)
            worst = max(rms_db(d[i:i + w]) - rms_db(yc[i:i + w]) for i in range(int(0.5 * FS), int(2.5 * FS), w))
            # a changed splice / grain phase shows as a time shift: best match within +-5 ms after the bad samples
            a = yc[int(2.65 * FS):int(2.9 * FS)]
            lag = int(0.005 * FS)
            b = np.where(fin, y, 0.0)[int(2.65 * FS) - lag:int(2.9 * FS) + lag]
            cc = signal.correlate(b, a, mode="valid") / (np.linalg.norm(a) * np.sqrt(np.convolve(b ** 2, np.ones(len(a)), "valid")) + 1e-30)
            k = int(np.argmax(cc))
            nan_rows.append({"transpose": tr, "engine": key, "nonfinite": int(np.count_nonzero(~fin)),
                             "max_dev_db": float(worst), "dev_after_db": rms_db(d[int(2.7 * FS):]) - rms_db(yc[int(2.7 * FS):]),
                             "sim_after": float(cc[k]), "shift_after_ms": (k - lag) * 1000.0 / FS})
    res["nan"] = nan_rows
    # (e) very low and very high notes --------------------------------------------------------------
    ext_rows = []
    for label, f0, vw, tilt, ranges in (("55 Hz (A1) /o/", 55.0, "o", -12.0, (("Bass 55-350", BASS), ("Wide 65-1200", WIDE))),
                                          ("1300 Hz /i/", 1300.0, "i", -15.0, (("Soprano 180-1300", SOPRANO), ("Wide 65-1200", WIDE)))):
        x = vowel(f0, 3.0, vw, gain=0.1, tilt_db_per_oct=tilt)
        m_in = interharmonic(x.astype(np.float32), f0)
        for rlabel, rg in ranges:
            for tr in (0, 500):
                for key, q, extra, _ in ENGINES:
                    r = run_render(x, f"ext_{f0:.0f}_{rlabel[:4]}_{tr}_{key}", q, dict(extra, transpose=tr), rng=rg)
                    fr = r["frames"]
                    sel = (fr["time_s"] > 0.6) & (fr["time_s"] < 2.6)
                    vm = fr["voiced"][sel] > 0.5
                    voiced = float(np.mean(vm))
                    # expected output = input note moved by the planned shift (what the engine intends to apply)
                    shift = float(np.median(fr["shift_cents"][sel][vm])) if voiced > 0.5 else 0.0
                    f_an = float(signals.cents_to_hz(np.median(fr["input_cents"][sel][vm]))) if voiced > 0 else 0.0
                    f_exp = f0 * 2 ** (shift / 1200)
                    m = interharmonic(r["y"], f_exp)
                    ext_rows.append({"note": label, "range": rlabel, "transpose": tr, "engine": key, "voiced": voiced,
                                     "f_analyser": f_an, "shift": shift,
                                     "f_exp": float(f_exp), "f_out": m["f0"], "cents_err": m["cents_err"],
                                     "ihn_in": m_in["ihn_db"], "ihn_out": m["ihn_db"], "level_db": m["level_db"] - m_in["level_db"],
                                     "nonfinite": int(np.count_nonzero(~np.isfinite(r["y"])))})
    res["extreme"] = ext_rows
    R["robust"] = res

    md.append("## 8. Robustness\n")
    md.append(f"### 8a. DC offset (+{dc:g} = {20 * np.log10(dc):.1f} dBFS) on a G3 /a/ vowel (peak -10.5 dBFS)\n")
    md.append("Stereo input L = vowel, R = vowel + DC: R_out - L_out is the DC as processed with identical marks and grains. "
              "Voiced frames: mono vowel + DC through the same settings.\n")
    md.append("| transpose | engine | DC in | DC out | AC artefact RMS (dBFS) | artefact re DC level (dB) | artefact re vowel output (dB) | strongest artefact frequency (Hz) | voiced frames with DC |")
    md.append("|---|---|---|---|---|---|---|---|---|")
    for r in rows:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        md.append(f"| {r['transpose']:+d} ct | {lab} | {r['dc_in']:.4f} | {r['dc_out']:.4f} | {r['artefact_db']:.1f} | "
                  f"{r['artefact_re_dc_db']:.1f} | {r['artefact_rel_db']:.1f} | {r['artefact_peak_hz']:.1f} | {r['voiced_with_dc'] * 100:.0f} % |")
    md.append("")
    md.append("Pure DC input (0.25, 2 s): " + "; ".join(
        f"{next(e[3] for e in ENGINES if e[0] == r['engine'])}: output mean {r['mean']:.4f}, AC {r['ac_db']:.1f} dBFS, voiced frames {r['voiced'] * 100:.0f} %"
        for r in dc_only) + ".\n")
    md.append("### 8b. Full-scale clipped input (vowel x4 hard-clipped at +-1.0)\n")
    md.append("| transpose | engine | input peak (dBFS) | output sample peak (dBFS) | output true peak x4 (dBFS) | samples > 1.0 (%) | RMS change (dB) | non-finite |")
    md.append("|---|---|---|---|---|---|---|---|")
    for r in clip_rows:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        md.append(f"| {r['transpose']:+d} ct | {lab} | {r['in_peak']:.2f} | {r['out_peak']:+.2f} | {r['true_peak']:+.2f} | {r['over_pct']:.3f} | {r['level_change']:+.2f} | {r['nonfinite']} |")
    md.append("")
    md.append("### 8c. Sudden silence (A4 vowel cut to digital zero mid-cycle at 1.2 s)\n")
    md.append("| transpose | engine | output above -100 dBFS after the cut (ms) | last non-zero sample after the cut (ms) | peak in the 50 ms after the cut (dBFS) | RMS from 20 ms after the cut (dBFS) |")
    md.append("|---|---|---|---|---|---|")
    for r in sil_rows:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        e20 = "-inf" if r["energy_after_20ms_db"] <= -299 else f"{r['energy_after_20ms_db']:.1f}"
        pk = "-inf" if r["peak_after_db"] <= -299 else f"{r['peak_after_db']:.1f}"
        md.append(f"| {r['transpose']:+d} ct | {lab} | {r['tail_ms']:.2f} | {r['last_nonzero_ms']:.2f} | {pk} | {e20} |")
    md.append("")
    md.append("### 8d. Non-finite input samples (5 NaN, 5 +Inf, 5 -Inf inside a vowel)\n")
    md.append("| transpose | engine | non-finite output samples | worst 100 ms deviation from the clean render (dB re signal) | deviation after the last bad sample (dB) | after: best similarity to the clean render within +-5 ms (time shift) |")
    md.append("|---|---|---|---|---|---|")
    for r in nan_rows:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        md.append(f"| {r['transpose']:+d} ct | {lab} | {r['nonfinite']} | {r['max_dev_db']:.1f} | {r['dev_after_db']:.1f} | "
                  f"{r['sim_after']:.5f} ({r['shift_after_ms']:+.2f} ms) |")
    md.append("")
    md.append("### 8e. Very low and very high notes (3 s vowels)\n")
    md.append("Expected output = input note moved by the median planned shift (engine frame log); analyser F0 = median "
              "decided F0 on voiced frames (an octave error shows here).\n")
    md.append("| note | voice range | transpose | engine | voiced frames | analyser F0 (Hz) | planned shift (ct) | expected out (Hz) | measured (Hz) | error (ct) | inter-harmonic in/out (dB) | level change (dB) |")
    md.append("|---|---|---|---|---|---|---|---|---|---|---|---|")
    for r in ext_rows:
        lab = next(e[3] for e in ENGINES if e[0] == r["engine"])
        fa = f"{r['f_analyser']:.1f}" if r["f_analyser"] > 0 else "-"
        md.append(f"| {r['note']} | {r['range']} | {r['transpose']:+d} ct | {lab} | {r['voiced'] * 100:.0f} % | {fa} | {r['shift']:+.1f} | "
                  f"{r['f_exp']:.1f} | {r['f_out']:.1f} | {r['cents_err']:+.1f} | {r['ihn_in']:.1f} / {r['ihn_out']:.1f} | {r['level_db']:+.2f} |")
    md.append("")


# ------------------------------------------------------------------------------------------------
SECTIONS = {"thdn": sec_thdn, "ihn": sec_ihn, "imd": sec_imd, "clicks": sec_clicks, "transients": sec_transients,
            "stereo": sec_stereo, "noise": sec_noise, "cpu": sec_cpu, "robust": sec_robust}


COLORS = {"input": "#666666", "live": "#257de0", "std": "#f47230", "std_p0": "#00b894"}
LABELS = {"input": "input", "live": "Live", "std": "Standard", "std_p0": "Standard, preserve 0 %"}


def _wav(name, quality=None):
    p = WORK / (f"{slug(name)}.in.wav" if quality is None else f"{slug(name)}.{quality}.out.wav")
    return render.read_wav(p)[0].astype(np.float64) if p.exists() else None


def _style(ax, title):
    ax.set_title(title, fontsize=9, color="#191919", loc="left")
    ax.tick_params(labelsize=8, colors="#666666")
    for s in ("top", "right"):
        ax.spines[s].set_visible(False)
    for s in ("left", "bottom"):
        ax.spines[s].set_color("#bbbbbb")
    ax.grid(True, color="#eeeeee", linewidth=0.6)


def make_figures(R, name):
    """Static PNG figures (one light mode; axis labels and titles carry identity) for finished sections."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    FIG.mkdir(parents=True, exist_ok=True)
    if name == "thdn":
        for f, tr in ((220, 500), (220, -500), (440, 100)):
            series = [("input", _wav(f"thdn_{f}_{tr}_1_live"))] + [(k, _wav(f"thdn_{f}_{tr}_1_{k}", q)) for k, q, *_ in ENGINES_P0]
            series = [(k, y) for k, y in series if y is not None]
            fig, axs = plt.subplots(len(series), 1, figsize=(7.5, 1.6 * len(series)), sharex=True)
            for ax, (k, y) in zip(axs, series):
                fr, p = power_spectrum(y, 0.6, 2.0)
                ax.plot(fr, 10 * np.log10(np.maximum(p, 1e-30)), color=COLORS[k], linewidth=1.0)
                ax.set_xscale("log")
                ax.set_xlim(50, 20000)
                ax.set_ylim(-180, 0)
                _style(ax, f"{LABELS[k]}" + ("" if k == "input" else f", {f} Hz sine, transpose {tr:+d} ct"))
                ax.set_ylabel("dB", fontsize=8, color="#666666")
            axs[-1].set_xlabel("frequency (Hz)", fontsize=8, color="#666666")
            fig.tight_layout()
            fig.savefig(FIG / f"thdn_spectra_{f}Hz_{tr:+d}ct.png", dpi=130)
            plt.close(fig)
    if name == "robust":
        fig, axs = plt.subplots(2, 1, figsize=(7.5, 3.4), sharex=True)
        for ax, (k, q) in zip(axs, (("live", "live"), ("std", "standard"))):
            y = _wav(f"dc_stereo_-500_{k}", q)
            if y is None:
                continue
            d = y[:, 1] - y[:, 0]
            t = np.arange(len(d)) / FS
            sel = (t > 1.0) & (t < 1.03)
            ax.plot(t[sel] * 1000, d[sel], color=COLORS[k], linewidth=1.0)
            ax.set_ylim(0.0, 0.075)  # same scale in both panels: a flat line at 0.05 is a preserved DC
            _style(ax, f"{LABELS[k]}: DC 0.05 as processed (R - L), G3 vowel, transpose -500 ct")
            ax.set_ylabel("amplitude", fontsize=8, color="#666666")
        axs[-1].set_xlabel("time (ms)", fontsize=8, color="#666666")
        fig.tight_layout()
        fig.savefig(FIG / "dc_offset_processed.png", dpi=130)
        plt.close(fig)
    if name == "transients" and "_transient_examples" in R:
        x, _, events = R["_transient_examples"][("transpose +500 ct", "live")]
        ev = [e for e in events if e["kind"] in ("p", "burst")][:2]
        fig, axs = plt.subplots(len(ev), 1, figsize=(7.5, 1.8 * len(ev)))
        for ax, e in zip(np.atleast_1d(axs), ev):
            i0, i1 = e["i_on"] - int(0.03 * FS), e["i_on"] + e["n"] + int(0.06 * FS)
            t = (np.arange(i0, i1) - e["i_on"]) * 1000.0 / FS
            ax.plot(t, x[i0:i1], color=COLORS["input"], linewidth=0.9, label="input")
            for k in ("live", "std"):
                y = R["_transient_examples"][("transpose +500 ct", k)][1]
                ax.plot(t, y[i0:i1], color=COLORS[k], linewidth=0.8, label=LABELS[k], alpha=0.9)
            _style(ax, f"burst '{e['kind']}', VOT {e['vot_ms']:.0f} ms, vowel transposed +500 ct")
            ax.legend(fontsize=7, frameon=False, loc="upper right")
            ax.set_xlabel("time from burst onset (ms)", fontsize=8, color="#666666")
        fig.tight_layout()
        fig.savefig(FIG / "transients_example.png", dpi=130)
        plt.close(fig)


def summary(R):
    """Compact headline numbers per section (all taken from the results of this script)."""
    s = {"meta": {k: R["meta"][k] for k in ("date", "exe", "exe_sha256", "fs", "tally")}}
    if "thdn" in R:
        s["thdn_db"] = {f"{r['f_in']:g}Hz {r['transpose']:+d}ct {r['engine']} strength{r['strength']:g}": round(r["thdn_db"], 1)
                        for r in R["thdn"]["rows"]}
    if "ihn" in R:
        s["interharmonic_db"] = {f"{r['case']} {r['transpose']:+d}ct {r['engine']}": [round(r["in_db"], 1), round(r["out_db"], 1)]
                                 for r in R["ihn"]}
    if "imd" in R:
        s["imd_n_db"] = {f"{r['case']} {r['engine']} strength{r['strength']}": round(r["imdn_db"], 1) for r in R["imd"]}
    if "clicks" in R:
        s["clicks_per_s"] = {f"{r['signal']} / {r['settings']}": {"input": round(r["in_per_s"], 2), "live": round(r["live"]["per_s"], 2),
                                                                   "live_extra": round(r["live"]["extra_per_s"], 2), "std": round(r["std"]["per_s"], 2),
                                                                   "std_extra": round(r["std"]["extra_per_s"], 2)} for r in R["clicks"]["rows"]}
        s["click_detector_validation"] = R["clicks"]["validation"]
    if "transients" in R:
        s["transients"] = [{k: (round(v, 3) if isinstance(v, float) else v) for k, v in r.items()} for r in R["transients"]]
    if "stereo" in R:
        s["stereo"] = [{k: (round(v, 3) if isinstance(v, float) else v) for k, v in r.items()} for r in R["stereo"]]
    if "noise" in R:
        s["noise"] = R["noise"]
    if "cpu" in R:
        s["cpu"] = R["cpu"]["fits"]
    if "robust" in R:
        s["robust"] = R["robust"]
    return jsonable(s)


def jsonable(o):
    if isinstance(o, dict):
        return {str(k): jsonable(v) for k, v in o.items() if not str(k).startswith("_")}
    if isinstance(o, (list, tuple)):
        return [jsonable(v) for v in o]
    if isinstance(o, (np.floating, np.integer)):
        return o.item()
    if isinstance(o, np.ndarray):
        return o.tolist()
    return o


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--only", default="", help="comma-separated sections: " + ",".join(SECTIONS))
    ap.add_argument("--quick", action="store_true", help="fewer CPU repetitions")
    ap.add_argument("--no-figures", action="store_true")
    args = ap.parse_args()
    if not EXE.exists():
        sys.exit(f"missing {EXE}: copy build/release/Tools/zygote_tune_render.exe there first")
    only = [s for s in args.only.split(",") if s] or list(SECTIONS)
    OUT.mkdir(parents=True, exist_ok=True)
    # Sections accumulate in the results file, so the benchmark can be run one section at a time.
    R = json.loads(RESULTS.read_text(encoding="utf-8")) if RESULTS.exists() and args.only else {}
    md_parts = R.pop("_md", {})
    tallies = R.pop("_tally", {})
    sha = hashlib.sha256(EXE.read_bytes()).hexdigest()
    for name in only:
        t0 = time.perf_counter()
        for k in ("renders", "samples", "nonfinite", "subnormal"):
            TALLY[k] = 0
        TALLY["worst"] = ""
        md = []
        if name == "cpu":
            sec_cpu(R, md, args.quick)
        else:
            SECTIONS[name](R, md)
        md_parts[name] = md
        tallies[name] = dict(TALLY, sha=sha[:16], seconds=round(time.perf_counter() - t0, 1))
        print(f"[{name}] {time.perf_counter() - t0:.1f} s, {TALLY['renders']} renders", flush=True)
        if not args.no_figures:
            make_figures(R, name)
    tot = {k: sum(t[k] for t in tallies.values()) for k in ("renders", "samples", "nonfinite", "subnormal")}
    shas = sorted({t["sha"] for t in tallies.values()})
    R["meta"] = {"date": datetime.datetime.now().isoformat(timespec="seconds"), "exe": str(EXE.relative_to(ROOT)),
                 "exe_sha256": sha, "fs": FS, "tally": tot, "sections": tallies}
    lines = ["# Quality benchmark tables (generated)\n",
             f"Generated {R['meta']['date']} by `Research/Python/run_quality_benchmark.py`, renderer "
             f"`{R['meta']['exe']}` (SHA-256 prefix {', '.join(shas)}), 48 kHz, voice range Wide 65-1200 Hz unless stated, "
             "plug-in default settings (strength 100 %, retune 20 ms Smooth, formant preserve 100 %, mix 100 %) unless stated. "
             "Synthetic material only. Commented report: `Research/Reports/QUALITY_BENCHMARK.md`.\n"]
    for name in SECTIONS:
        if name in md_parts:
            lines += md_parts[name]
    lines.append(f"Non-finite scan over every output of the sections above: {tot['renders']} renders, {tot['samples']} samples, "
                 f"{tot['nonfinite']} non-finite, {tot['subnormal']} subnormal.\n")
    TABLES.write_text("\n".join(lines) + "\n", encoding="utf-8")
    full = jsonable(R)
    full["_md"] = md_parts
    full["_tally"] = tallies
    RESULTS.write_text(json.dumps(full, indent=1), encoding="utf-8")
    SUMMARY.write_text(json.dumps(summary(R), indent=1), encoding="utf-8")
    print(f"wrote {TABLES}, {RESULTS} and {SUMMARY}")


if __name__ == "__main__":
    main()
