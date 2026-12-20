"""Ablation of the analyser's robustness rules on real singing (vocadito).

For every rule mask (PitchAnalyzerSettings::checks: 1 out-of-range, 2 inter-harmonic, 4 interval
patterns, 8 multi-F0 polyphony) the ZVIA lag-4 analysis (Standard quality, voice-profile range) is
re-run on every cached vocadito file with Research/Tools/zygote_tune_render.exe and scored against the
reference with the benchmark's own evaluation (realbench.evaluate). Nothing is written to the caches.

    .venv\\Scripts\\python.exe -I Research\\Python\\ablate_checks.py 15 0 14 13 11 7
"""
from __future__ import annotations

import os
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.io import wavfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from realbench import analysis, datasets, evaluate  # noqa: E402

LABEL = "ZVIA lag 4"
DATASET = os.environ.get("ZT_ABLATE_DATASET", "vocadito")  # vocadito or ptdb
OLD = analysis.WORK / DATASET / "npz_33ced62a"


def run_one(job):
    path, checks = job
    d = analysis.load(path)
    meta = d["meta"]
    x, fs = analysis.read_mono(datasets.DATA / meta["wav"])
    tmp = analysis.WORK / DATASET / "tmp_ablate"
    tmp.mkdir(parents=True, exist_ok=True)
    wav = tmp / f"{meta['uid']}.{checks}.wav"
    csv = tmp / f"{meta['uid']}.{checks}.csv"
    wavfile.write(str(wav), int(fs), x.astype(np.float32))
    os.environ["ZT_ANALYZE_ARGS"] = f"--checks {checks}"
    try:
        lo, hi = meta["range"]
        fr = analysis.run_zvia(wav, csv, lo, hi, 4)
    finally:
        wav.unlink(missing_ok=True)
        csv.unlink(missing_ok=True)
    d["zp4_t"] = fr["time_s"]
    d["zp4_f"] = fr["f0_hz"].astype(np.float32)
    d["zp4_v"] = fr["voiced"] > 0.5
    d["zp4_c"] = np.where(fr["candidates"] > 0, analysis.REF_HZ * 2.0 ** (fr["cents"] / 1200.0), 0.0).astype(np.float32)
    d["zp4_q"] = fr["confidence"].astype(np.float32)
    g = evaluate.grid(d, evaluate.offset_for(DATASET))
    return evaluate.counts(evaluate.frame_table(d, LABEL, g))


def score(checks, files, workers=6):
    total = defaultdict(int)
    with ProcessPoolExecutor(max_workers=workers) as pool:
        for c in pool.map(run_one, [(f, checks) for f in files]):
            for k, v in c.items():
                total[k] += v
    return evaluate.rates(dict(total))


def main():
    masks = [int(a) for a in sys.argv[1:]] or [15]
    files = sorted(p for p in OLD.glob("*.npz") if not p.name.endswith(".part.npz"))
    base = defaultdict(int)
    for f in files:
        d = analysis.load(f)
        g = evaluate.grid(d, evaluate.offset_for(DATASET))
        for k, v in evaluate.counts(evaluate.frame_table(d, LABEL, g)).items():
            base[k] += v
    b = evaluate.rates(dict(base))
    print(f"files {len(files)}; original analyser: RPA {b['RPA']:.4f} VR {b['VR']:.4f} VFA {b['VFA']:.4f} OCT {b['OCT']:.4f}", flush=True)
    for m in masks:
        r = score(m, files)
        print(f"checks {m:2d}: RPA {r['RPA']:.4f} VR {r['VR']:.4f} VFA {r['VFA']:.4f} OCT {r['OCT']:.4f}", flush=True)


if __name__ == "__main__":
    main()
