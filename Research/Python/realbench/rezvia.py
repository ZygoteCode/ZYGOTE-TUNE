"""Re-runs only the ZVIA rows of the cached analyses with the current analyser copy
(Research/Tools/zygote_tune_render.exe), keeping reference and YIN/ACF arrays. Old caches stay in
WORK/<dataset>/npz; the updated ones are written to WORK/<dataset>/npz_new and swapped in by
`swap()` (the old directory is kept as npz_<old-hash-prefix> for the before/after comparison).
"""
from __future__ import annotations

import json

import numpy as np
from scipy.io import wavfile

from . import analysis, datasets

ZVIA_PREFIXES = ("zp0_", "zp4_", "zp16_", "zw0_", "zw4_", "zw16_")
# PTDB-TUG re-run limited to the rows that differed before (lag 16 = lag 0 and wide lag 4 = wide lag 0 with the
# previous analyser: 0.798 / 0.798 and 0.813 / 0.813 RPA), to keep the re-run short.
PTDB_KEYS = ("zp0", "zp4", "zw0")


def new_dir(ds):
    return analysis.WORK / ds / "npz_new"


def rezvia_file(path):
    path = analysis.Path(path)
    out = new_dir(path.parent.parent.name) / path.name
    if out.exists():
        return str(out), "cached"
    with np.load(path, allow_pickle=False) as z:
        rec = {k: z[k] for k in z.files if not k.startswith(ZVIA_PREFIXES)}
    meta = json.loads(str(rec["meta"]))
    ds = meta["dataset"]
    x, fs = analysis.read_mono(datasets.DATA / meta["wav"])
    tmp = analysis.WORK / ds / "tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    wav = tmp / f"{meta['uid']}.new.wav"
    wavfile.write(str(wav), int(fs), x.astype(np.float32))
    try:
        for key, rname, lag in [c for c in analysis.zvia_configs(ds) if ds != "ptdb" or c[0] in PTDB_KEYS]:
            lo, hi = meta["range"] if rname == "p" else datasets.WIDE
            csv = tmp / f"{meta['uid']}.{key}.new.csv"
            fr = analysis.run_zvia(wav, csv, lo, hi, lag)
            rec[f"{key}_t"] = fr["time_s"]
            rec[f"{key}_f"] = fr["f0_hz"].astype(np.float32)
            rec[f"{key}_v"] = fr["voiced"] > 0.5
            rec[f"{key}_c"] = np.where(fr["candidates"] > 0, analysis.REF_HZ * 2.0 ** (fr["cents"] / 1200.0), 0.0).astype(np.float32)
            rec[f"{key}_q"] = fr["confidence"].astype(np.float32)
            if key == "zp0":
                for c, k in (("voicing", "voi"), ("periodicity", "per"), ("harmonicity", "harm"), ("level_db", "lvl"),
                             ("yin_hz", "e1"), ("nccf_hz", "e2"), ("spectral_hz", "e3"), ("candidates", "ncand")):
                    rec[f"zp0_{k}"] = fr[c].astype(np.float32)
            csv.unlink(missing_ok=True)
    finally:
        wav.unlink(missing_ok=True)
    out.parent.mkdir(parents=True, exist_ok=True)
    part = out.with_name(out.stem + ".part.npz")
    np.savez_compressed(part, **rec)
    part.replace(out)
    return str(out), "done"


def old_paths(ds):
    return sorted(p for p in (analysis.WORK / ds / "npz").glob("*.npz") if not p.name.endswith(".part.npz"))


def swap(ds, old_tag):
    """npz -> npz_<old_tag>, npz_new -> npz (only when every file has been redone)."""
    old, new = analysis.WORK / ds / "npz", new_dir(ds)
    n_old = len(old_paths(ds))
    n_new = len([p for p in new.glob("*.npz") if not p.name.endswith(".part.npz")])
    if n_new != n_old:
        raise SystemExit(f"{ds}: {n_new}/{n_old} files redone, not swapping")
    old.rename(analysis.WORK / ds / f"npz_{old_tag}")
    new.rename(old)
    print(f"{ds}: swapped ({n_new} files); previous analyser kept in npz_{old_tag}", flush=True)
