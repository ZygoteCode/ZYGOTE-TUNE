"""Correction, expression, formant, transparency, latency and CPU benchmark (docs/VALIDATION.md 5-7).

Every number in the generated report is measured by this script on synthetic material with exact
ground truth; nothing is copied from elsewhere. Run:
    .venv\\Scripts\\python.exe Research\\Python\\run_correction_benchmark.py
"""
from __future__ import annotations

import datetime
import subprocess
import sys
import time
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zt import metrics, render, signals  # noqa: E402

REPORT = render.ROOT / "Research" / "Reports" / "CORRECTION_BENCHMARK.md"
FS = 48000.0
QUAL = ("live", "standard", "high", "ultra")


def out_pitch(y, name):
    fr = render.analyse(y, FS, name + "_out", lag=4)
    return fr["time_s"], fr["f0_hz"], fr["voiced"] > 0.5


def envelope_db(x, fs, start, n=8192, lifter=40):
    seg = np.asarray(x[start:start + n], dtype=float) * np.hanning(n)
    spec = np.abs(np.fft.rfft(seg)) + 1e-9
    cep = np.fft.irfft(np.log(spec))
    cep[lifter:-lifter] = 0.0
    env = np.exp(np.fft.rfft(cep).real)
    f = np.fft.rfftfreq(n, 1 / fs)
    sel = (f > 200) & (f < 5000)
    return 20 * np.log10(env[sel]), f[sel]


def formant_peaks(env_db, freqs):
    """Frequencies of the strongest envelope peaks in the F1 (300-1000 Hz) and F2 (1000-2000 Hz) regions."""
    out = []
    for lo, hi in ((300, 1000), (1000, 2000)):
        sel = np.flatnonzero((freqs >= lo) & (freqs <= hi))
        out.append(freqs[sel[np.argmax(env_db[sel])]])
    return np.array(out)


def main():
    lines = []
    w = lines.append
    w("# Correction and quality benchmark (generated)\n")
    w(f"Generated {datetime.date.today().isoformat()} by `Research/Python/run_correction_benchmark.py` (48 kHz, synthetic "
      "voices from `zt/signals.py`, voice range 65-1200 Hz unless stated). Output pitch is measured by the ZVIA analyser "
      "itself (lag 4), which was validated separately (PITCH_BENCHMARK.md); planned trajectories come from the engine's "
      "frame log. Synthetic material only: listening tests and real recordings are still required.\n")

    # 1. Latency per quality and voice range -------------------------------------------------------
    w("## 1. Reported latency (ms at 48 kHz)\n")
    w("| voice range | Live | Standard | High | Ultra |\n|---|---|---|---|---|")
    x = signals.synth(np.full(int(0.3 * FS), 220.0), FS)
    for rng_name, lo, hi in (("Wide 65-1200 Hz", 65, 1200), ("Bass 55-350 Hz", 55, 350), ("Tenor 90-600 Hz", 90, 600), ("Soprano 180-1300 Hz", 180, 1300)):
        cells = []
        for q in QUAL:
            _, _, msg = render.process(x, FS, "lat", q, {}, lo, hi)
            cells.append(f"{float(msg.split('(')[1].split(' ms')[0]):.1f}")
        w(f"| {rng_name} | " + " | ".join(cells) + " |")
    w("")

    # 2. Detuned notes: residual error after correction --------------------------------------------
    w("## 2. Detuned sustained notes (A3 + 35 cents, 1.5 s): residual deviation after correction\n")
    w("| quality | input median dev. (ct) | output median dev. (ct) | output p95 dev. (ct) |\n|---|---|---|---|")
    f0 = np.full(int(1.5 * FS), signals.cents_to_hz(5735.0))
    x = signals.synth(f0, FS, signals.Voice(vowel="a", jitter=0.003, shimmer=0.02))
    for q in QUAL:
        y, plan, _ = render.process(x, FS, f"detuned_{q}", q, {"retune": 20})
        t, f, v = out_pitch(y, f"detuned_{q}")
        sel = v & (t > 0.3) & (t < 1.4) & (f > 0)
        dev = np.abs(metrics.deviation_from_grid(signals.hz_to_cents(f[sel])))
        w(f"| {q} | 35.0 | {np.median(dev):.2f} | {np.percentile(dev, 95):.2f} |")
    w("")

    # 3. Retune-speed semantics ----------------------------------------------------------------------
    w("## 3. Retune Speed: measured 90 % settling of the planned correction (note 40 cents sharp)\n")
    w("| retune (ms) | quality | measured 90 % time (ms) | overshoot (ct) |\n|---|---|---|---|")
    f0 = np.concatenate([np.zeros(int(0.2 * FS)), np.full(int(1.0 * FS), signals.cents_to_hz(5740.0))])
    x = signals.synth(f0, FS, signals.Voice(vowel="a"))
    for r, q in ((0, "standard"), (10, "standard"), (50, "standard"), (200, "standard"), (-20, "standard"), (-80, "high")):
        _, plan, _ = render.process(x, FS, f"retune_{r}", q, {"retune": r, "stabilizer": 0})
        t, out, voiced, tgt = plan["time_s"], plan["output_cents"], plan["voiced"] > 0.5, plan["target_cents"]
        on = t[np.argmax(voiced)]
        seg = voiced & (t >= on)
        err = out[seg] - 5700.0
        reach = np.flatnonzero(err <= 4.0)
        t90 = (t[seg][reach[0]] - on) * 1000 if len(reach) else float("nan")
        over = max(0.0, -np.min(err))
        w(f"| {r} | {q} | {t90:.1f} | {over:.2f} |")
    w("\nNegative values anticipate: the correction is already complete at the note onset (0 ms) because the "
      "target trajectory is averaged over the next |R| of the lookahead.\n")

    # 4. Flutter / unwanted switching ------------------------------------------------------------------
    w("## 4. Note Stabilizer: target switches per second on a note sung between two semitones\n")
    w("Input: A3 + 50 cents with a slow 15-cent wobble (0.7 Hz) and 2 cents of jitter, 3 s.\n")
    w("| stabilizer | target switches / s |\n|---|---|")
    tt = np.arange(int(3.0 * FS)) / FS
    f0 = signals.cents_to_hz(5750.0 + 15.0 * np.sin(2 * np.pi * 0.7 * tt))
    x = signals.synth(f0, FS, signals.Voice(vowel="a", jitter=0.002))
    for st in (0.0, 0.5, 1.0):
        _, plan, _ = render.process(x, FS, f"flutter_{st}", "standard", {"stabilizer": st, "retune": 10})
        sel = plan["voiced"] > 0.5
        w(f"| {int(st * 100)} % | {metrics.target_switch_rate(plan['target_cents'][sel], plan['time_s'][sel]):.2f} |")
    w("")

    # 5. Vibrato preservation independent of speed ---------------------------------------------------
    w("## 5. Vibrato kept or removed at Retune 0 ms (input: A3 + 25 cents, vibrato 5.8 Hz, +-80 cents)\n")
    w("| vibrato amount | output centre error (ct) | output vibrato extent (ct, half peak-to-peak) |\n|---|---|---|")
    f0 = signals.cents_to_hz(5725.0 + 80.0 * np.sin(2 * np.pi * 5.8 * tt))
    x = signals.synth(f0, FS, signals.Voice(vowel="a", jitter=0.002))
    for amt in (1.0, 0.5, 0.0):
        y, plan, _ = render.process(x, FS, f"vib_{amt}", "high", {"retune": 0, "vibrato": amt, "micro": amt})
        t, f, v = out_pitch(y, f"vib_{amt}")
        sel = v & (t > 1.0) & (t < 2.8) & (f > 0)
        c = signals.hz_to_cents(f[sel])
        ext = 0.5 * (np.percentile(c, 98) - np.percentile(c, 2))
        w(f"| {int(amt * 100)} % | {np.mean(c) - 5700.0:+.1f} | {ext:.1f} |")
    w("")

    # 6. Formant preservation --------------------------------------------------------------------------
    w("## 6. Formants when shifting: harmonic-envelope test on a synthetic /a/ at 196 Hz\n")
    w("The input's spectral envelope S(f) is known exactly. For each output harmonic k (up to 5 kHz) the measured "
      "amplitude is compared with two predictions: envelope preserved, A_k = S(k f_out), and formants following the "
      "pitch, A_k = S(k f_in). Cells: RMS error in dB against the preserved / following prediction (level-normalised). "
      "A formant-preserving engine has a small first number and a large second one.\n")
    w("| shift | Standard, preserve 100 % | Standard, preserve 0 % | Live engine |\n|---|---|---|---|")
    f_in = 196.0
    f0 = np.full(int(1.5 * FS), f_in)
    x = signals.synth(f0, FS, signals.Voice(vowel="a"))
    env = lambda f: signals.envelope(f, "a") * (np.asarray(f) / f_in) ** (-12.0 / 6.0206)
    for sh in (-500, -200, 200, 500):
        f_out = f_in * 2.0 ** (sh / 1200.0)
        cells = []
        for q, pres in (("standard", 1.0), ("standard", 0.0), ("live", 1.0)):
            y, _, _ = render.process(x, FS, f"formant_{q}_{pres}_{sh}", q, {"transpose": sh, "preserve": pres, "strength": 0})
            n = 16384
            seg = y[int(0.5 * FS):int(0.5 * FS) + n].astype(float) * np.hanning(n)
            mag = np.abs(np.fft.rfft(seg))
            ks = np.arange(1, int(5000 // f_out) + 1)
            meas = []
            for k in ks:
                b = int(round(k * f_out * n / FS))
                meas.append(np.max(mag[max(0, b - 3):b + 4]))
            meas = 20 * np.log10(np.maximum(np.array(meas), 1e-12))
            pred_keep = 20 * np.log10(env(ks * f_out))
            pred_follow = 20 * np.log10(env(ks * f_in))
            e_keep = (meas - meas.mean()) - (pred_keep - pred_keep.mean())
            e_follow = (meas - meas.mean()) - (pred_follow - pred_follow.mean())
            cells.append(f"{np.sqrt(np.mean(e_keep ** 2)):.1f} / {np.sqrt(np.mean(e_follow ** 2)):.1f} dB")
        w(f"| {sh:+d} ct | " + " | ".join(cells) + " |")
    w("")

    # 7. Transparency -------------------------------------------------------------------------------------
    w("## 7. Transparency: strength 0, no transpose (output vs latency-aligned input)\n")
    w("| quality | null SNR (dB) |\n|---|---|")
    f0 = signals.melody([(57, 0.5), (60, 0.4), (62, 0.6)], FS, detune=[20, -15, 30], vibrato=(5.5, 50, 0.3), gap=0.08)
    x = signals.add_noise(signals.synth(f0, FS, signals.Voice(vowel="e", breath=0.2)), 35)
    for q in QUAL:
        y, _, _ = render.process(x, FS, f"null_{q}", q, {"strength": 0, "vibrato": 1, "micro": 1})
        n = min(len(x), len(y))
        err = y[int(0.1 * FS):n] - x[int(0.1 * FS):n]
        snr = 10 * np.log10(np.sum(x[int(0.1 * FS):n].astype(float) ** 2) / max(np.sum(err.astype(float) ** 2), 1e-20))
        w(f"| {q} | {snr:.1f} |")
    w("\nWith strength 0 the PSOLA engine is an exact identity on voiced grains (asymmetric windows form a partition of "
      "unity); the residual comes from the analysis marks on noise and the voiced/unvoiced crossfade.\n")

    # 8. CPU -----------------------------------------------------------------------------------------------
    w("## 8. CPU (offline render, one core, includes file I/O)\n")
    w("| quality | real-time factor (x faster than real time) |\n|---|---|")
    f0 = signals.melody([(57, 1.0), (60, 1.0), (62, 1.0)] * 4, FS, vibrato=(5.5, 50, 0.3), gap=0.05)
    x = signals.synth(f0, FS, signals.Voice(vowel="a"))
    dur = len(x) / FS
    wav = render.GEN / "cpu.in.wav"
    render.write_wav(wav, np.stack([x, x], axis=1), FS)
    for q in QUAL:
        t0 = time.perf_counter()
        subprocess.run([str(render.EXE), str(wav), str(render.GEN / f"cpu.{q}.wav"), "--quality", q], check=True, capture_output=True)
        el = time.perf_counter() - t0
        w(f"| {q} (stereo) | {dur / el:.0f} |")
    w("")
    REPORT.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
