"""Ablation of the analyser's robustness rules on real recordings (vocadito singing, PTDB-TUG speech).

For every rule mask (PitchAnalyzerSettings::checks: 1 out-of-range, 2 inter-harmonic, 4 interval
patterns, 8 multi-F0 polyphony, 256 voicing context rules, 512 octave-up correction,
1024 octave hold; 1807 = plug-in) the ZVIA lag-4 analysis (Standard quality, voice-profile range) is
re-run on every cached vocadito file with Research/Tools/zygote_tune_render.exe and scored against the
reference with the benchmark's own evaluation (realbench.evaluate). Nothing is written to the caches.

    .venv\\Scripts\\python.exe -I Research\\Python\\ablate_checks.py 15 0 14 13 11 7

Environment: ZT_ABLATE_DATASET=vocadito|ptdb; ZT_ABLATE_DUMP=<json> writes per-file frame counts
(baseline and every mask); ZT_ABLATE_FILES=<txt> restricts the run to the listed cache file names;
ZT_ABLATE_EXTRA adds renderer arguments; ZT_ABLATE_LAG is the decoding lag in frames (0 Live, 4 Standard,
8 High, 16 Ultra); ZT_RENDER_EXE selects the renderer (Research/Tools/zygote_tune_render_v*.exe: old releases).
"""
from __future__ import annotations

import json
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
    os.environ["ZT_ANALYZE_ARGS"] = f"--checks {checks} " + os.environ.get("ZT_ABLATE_EXTRA", "")
    try:
        lo, hi = meta["range"]
        fr = analysis.run_zvia(wav, csv, lo, hi, int(os.environ.get("ZT_ABLATE_LAG", "4")))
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
    per_file = {}
    with ProcessPoolExecutor(max_workers=workers) as pool:
        for f, c in zip(files, pool.map(run_one, [(f, checks) for f in files])):
            per_file[f.name] = c
            for k, v in c.items():
                total[k] += v
    return evaluate.rates(dict(total)), dict(total), per_file


def line(label, r, t):
    return (f"{label}: RPA {r['RPA']:.4f} VR {r['VR']:.4f} VFA {r['VFA']:.4f} OCT {r['OCT']:.4f}"
            f"  [voiced found {t['vr']}/{t['ref_v']}, within 50 ct {t['c50']}, false alarms {t['vfa']}/{t['ref_uv']},"
            f" octave {t['oct']}]")


def main():
    masks = [int(a) for a in sys.argv[1:]] or [0x70F]  # the plug-in's rules
    files = sorted(p for p in OLD.glob("*.npz") if not p.name.endswith(".part.npz"))
    only = os.environ.get("ZT_ABLATE_FILES", "")
    if only:
        keep = set(Path(only).read_text(encoding="utf-8").split())
        files = [f for f in files if f.name in keep]
    base = defaultdict(int)
    dump = {"dataset": DATASET, "baseline": {}, "masks": {}}
    for f in files:
        d = analysis.load(f)
        g = evaluate.grid(d, evaluate.offset_for(DATASET))
        c = evaluate.counts(evaluate.frame_table(d, LABEL, g))
        dump["baseline"][f.name] = c
        for k, v in c.items():
            base[k] += v
    print(f"files {len(files)}", flush=True)
    print(line("original analyser", evaluate.rates(dict(base)), base), flush=True)
    for m in masks:
        r, t, per_file = score(m, files)
        dump["masks"][str(m)] = per_file
        print(line(f"checks {m:2d}", r, t), flush=True)
    out = os.environ.get("ZT_ABLATE_DUMP", "")
    if out:
        Path(out).write_text(json.dumps(dump), encoding="utf-8")


if __name__ == "__main__":
    main()
