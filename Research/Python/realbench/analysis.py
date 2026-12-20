"""Per-file analysis: converts the (untrusted) WAV to mono float32 with scipy, runs the ZVIA analyser
(copied zygote_tune_render.exe, --analyze) for every configuration, runs the reference YIN/ACF
(vectorised copies of zt/baselines.py) and caches everything in one compressed .npz per file under
Research/Signals/generated/real/<dataset>/npz (gitignored). Results are reused on later runs.
"""
from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import numpy as np
from scipy.io import wavfile

from . import datasets, fastbase

ROOT = datasets.ROOT
EXE = Path(os.environ.get("ZT_RENDER_EXE", "")) if os.environ.get("ZT_RENDER_EXE") else ROOT / "Research" / "Tools" / "zygote_tune_render.exe"
WORK = ROOT / "Research" / "Signals" / "generated" / "real"
COLS = ["time_s", "voiced", "f0_hz", "cents", "confidence", "voicing", "periodicity", "harmonicity",
        "level_db", "yin_hz", "nccf_hz", "spectral_hz", "candidates"]
REF_HZ = 440.0 * 2.0 ** (-69.0 / 12.0)  # MIDI note 0, as in the analyser's "cents" column


def zvia_configs(dataset):
    """(key, range-name, lag). 'p' = per-file profile range, 'w' = wide 65-1200 Hz default."""
    if dataset == "vocalset":
        return [("zp0", "p", 0), ("zp4", "p", 4)]
    cfg = [("zp0", "p", 0), ("zp4", "p", 4), ("zp16", "p", 16), ("zw0", "w", 0), ("zw4", "w", 4)]
    return cfg + ([("zw16", "w", 16)] if dataset == "vocadito" else [])


def npz_path(item):
    return WORK / item.dataset / "npz" / f"{item.uid}.npz"


def read_mono(path):
    fs, x = wavfile.read(str(path))
    x = np.asarray(x)
    if x.dtype.kind == "i":
        x = x.astype(np.float64) / float(2 ** (8 * x.dtype.itemsize - 1))
    elif x.dtype.kind == "u":
        x = (x.astype(np.float64) - 128.0) / 128.0
    else:
        x = x.astype(np.float64)
    if x.ndim == 2:
        x = x.mean(axis=1)
    return x, float(fs)


def run_zvia(wav, csv, lo, hi, lag):
    extra = os.environ.get("ZT_ANALYZE_ARGS", "").split()  # research ablations, e.g. "--checks 7"
    subprocess.run([str(EXE), "--analyze", str(wav), str(csv), "--min", str(lo), "--max", str(hi),
                    "--lag", str(lag)] + extra, check=True, capture_output=True, timeout=600)
    a = np.loadtxt(csv, delimiter=",", skiprows=1, ndmin=2)
    return {c: a[:, i] for i, c in enumerate(COLS)}


def analyse_item(item, with_baselines=True, force=False):
    out = npz_path(item)
    if out.exists() and not force:
        return str(out), "cached"
    out.parent.mkdir(parents=True, exist_ok=True)
    tmp = WORK / item.dataset / "tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    x, fs = read_mono(item.wav)
    wav = tmp / f"{item.uid}.wav"
    wavfile.write(str(wav), int(fs), x.astype(np.float32))
    rec = {"meta": np.array(json.dumps({"dataset": item.dataset, "uid": item.uid, "fs": fs,
                                        "duration": len(x) / fs, "range": list(item.rng),
                                        "groups": item.groups,
                                        "wav": str(item.wav.relative_to(datasets.DATA))}))}
    try:
        for key, rname, lag in zvia_configs(item.dataset):
            lo, hi = item.rng if rname == "p" else datasets.WIDE
            fr = run_zvia(wav, tmp / f"{item.uid}.{key}.csv", lo, hi, lag)
            rec[f"{key}_t"] = fr["time_s"]
            rec[f"{key}_f"] = fr["f0_hz"]
            rec[f"{key}_v"] = fr["voiced"] > 0.5
            rec[f"{key}_c"] = np.where(fr["candidates"] > 0, REF_HZ * 2.0 ** (fr["cents"] / 1200.0), 0.0)
            rec[f"{key}_q"] = fr["confidence"]
            if key == "zp0":
                for c, k in (("voicing", "voi"), ("periodicity", "per"), ("harmonicity", "harm"),
                             ("level_db", "lvl"), ("yin_hz", "e1"), ("nccf_hz", "e2"),
                             ("spectral_hz", "e3"), ("candidates", "ncand")):
                    rec[f"zp0_{k}"] = fr[c]
            (tmp / f"{item.uid}.{key}.csv").unlink(missing_ok=True)
    finally:
        wav.unlink(missing_ok=True)
    if with_baselines:
        lo, hi = item.rng
        for name, fn in (("yin", fastbase.yin), ("acf", fastbase.acf)):
            t, f, v = fn(x, fs, fmin=lo, fmax=hi)
            rec[f"{name}_t"], rec[f"{name}_f"], rec[f"{name}_v"] = t, f, v
    if item.ref is not None:
        rt, rf, hop = datasets.read_reference(item)
        rec["ref_t"], rec["ref_f"] = rt, rf
    for k, v in list(rec.items()):
        if k != "meta" and v.dtype == np.float64:
            rec[k] = v.astype(np.float64 if k.endswith("_t") else np.float32)
    part = out.with_name(out.stem + ".part.npz")
    np.savez_compressed(part, **rec)
    part.replace(out)  # atomic: readers never see a half-written file
    return str(out), "done"


def load(path):
    with np.load(path, allow_pickle=False) as z:
        d = {k: z[k] for k in z.files}
    d["meta"] = json.loads(str(d["meta"]))
    return d
