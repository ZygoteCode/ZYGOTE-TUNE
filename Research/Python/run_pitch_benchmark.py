"""Pitch-detection benchmark (docs/VALIDATION.md section 4).

Compares, on the synthetic suite with exact ground truth:
  - ZVIA Multi-Estimator Pitch Consensus with decoding lag 0 (causal), 4 and 16 frames;
  - the single estimators inside it, read from the same frames (YIN first-dip rule, NCCF peak,
    spectral harmonic evidence), with the ZVIA voicing decision;
  - reference YIN and ACF trackers implemented from their papers (zt/baselines.py).
Run: .venv\\Scripts\\python.exe Research\\Python\\run_pitch_benchmark.py
"""
from __future__ import annotations

import datetime
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zt import baselines, metrics, render, signals  # noqa: E402

REPORT = render.ROOT / "Research" / "Reports" / "PITCH_BENCHMARK.md"
FS = 48000.0


def slug(s):
    return "".join(c if c.isalnum() else "_" for c in s)


def main():
    suite = signals.pitch_suite(FS)
    systems = ["ZVIA lag 0", "ZVIA lag 4", "ZVIA lag 16", "E1 YIN rule", "E2 NCCF", "E3 spectral", "YIN (ref.)", "ACF (ref.)"]
    rows = []
    for sig in suite:
        res = {}
        for lag in (0, 4, 16):
            fr = render.analyse(sig.x, FS, slug(sig.name), min_hz=sig.meta.get("min_hz", 65.0), lag=lag)
            res[f"ZVIA lag {lag}"] = metrics.pitch_metrics(fr["time_s"], fr["f0_hz"], fr["voiced"] > 0.5, sig.f0, FS, fr["confidence"])
            if lag == 0:
                v = fr["voiced"] > 0.5
                res["E1 YIN rule"] = metrics.pitch_metrics(fr["time_s"], fr["yin_hz"], v, sig.f0, FS)
                res["E2 NCCF"] = metrics.pitch_metrics(fr["time_s"], np.where(fr["nccf_hz"] > 0, fr["nccf_hz"], 0), v & (fr["nccf_hz"] > 0), sig.f0, FS)
                res["E3 spectral"] = metrics.pitch_metrics(fr["time_s"], fr["spectral_hz"], v & (fr["spectral_hz"] > 0), sig.f0, FS)
        fmin = sig.meta.get("min_hz", 65.0)
        t, f, v = baselines.yin(sig.x, FS, fmin=fmin)
        res["YIN (ref.)"] = metrics.pitch_metrics(t, f, v, sig.f0, FS)
        t, f, v = baselines.acf(sig.x, FS, fmin=fmin)
        res["ACF (ref.)"] = metrics.pitch_metrics(t, f, v, sig.f0, FS)
        rows.append((sig.name, res))
        print(f"{sig.name:28s} " + "  ".join(f"{s.split()[0]}{s.split()[-1]}={res[s]['RPA50']:.3f}" for s in systems))

    def table(metric, fmt="{:.3f}", note=""):
        lines = [f"| signal | " + " | ".join(systems) + " |", "|---|" + "---|" * len(systems)]
        for name, res in rows:
            lines.append(f"| {name} | " + " | ".join(fmt.format(res[s][metric]) for s in systems) + " |")
        mean = [np.nanmean([res[s][metric] for _, res in rows]) for s in systems]
        lines.append("| **mean** | " + " | ".join("**" + fmt.format(m) + "**" for m in mean) + " |")
        return "\n".join(lines) + ("\n\n" + note if note else "")

    zv = [res["ZVIA lag 0"] for _, res in rows]
    with open(REPORT, "w", encoding="utf-8") as f:
        f.write("# Pitch detection benchmark (generated)\n\n")
        f.write(f"Generated {datetime.date.today().isoformat()} by `Research/Python/run_pitch_benchmark.py` on the synthetic suite "
                "of `zt/signals.py` (48 kHz, search range 65-1200 Hz (50-1200 Hz for the vocal-fry case), hop 2.5 ms). Ground truth is exact by construction; "
                "frames within 30 ms of voicing edges and the first/last 50 ms are excluded from accuracy metrics. **Synthetic material only**: real "
                "recordings (with annotated F0) are still needed before claiming real-world accuracy.\n\n")
        f.write("## Raw pitch accuracy (fraction of voiced reference frames within 50 cents)\n\n" + table("RPA50") + "\n\n")
        f.write("## Octave-error rate (fraction of detected frames off by about one or two octaves)\n\n" + table("octave_err") + "\n\n")
        f.write("## Median absolute error (cents, detected voiced frames)\n\n" + table("median_abs_cents", "{:.2f}") + "\n\n")
        f.write("## Voicing decision error (all frames away from edges)\n\n" + table("VDE") + "\n\n")
        f.write("## Confidence calibration of ZVIA (lag 0)\n\n")
        f.write(f"Mean expected calibration error over the suite: {np.nanmean([z.get('ECE', np.nan) for z in zv]):.3f} "
                "(5 bins; correct = within 50 cents). The confidence is not yet calibrated against real recordings.\n")
    print(f"report written to {REPORT}")


if __name__ == "__main__":
    main()
