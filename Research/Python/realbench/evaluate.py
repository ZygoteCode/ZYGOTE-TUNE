"""Metrics on the cached analyses: zt/metrics.py pitch_metrics per file (imported, unchanged) and
pooled frame counts with the same definitions, so that results can be summed over files and groups.

Reference on a 0.5 ms grid (fs 2000 Hz) built by datasets.resample_reference; pitch_metrics looks it
up at each system's own frame times. Frames in the first/last 50 ms are excluded (as in
pitch_metrics); "all frames" uses edge = 0, "edge-excluded" drops frames within 30 ms of a
reference voicing boundary (the synthetic benchmark's convention).
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt import metrics  # noqa: E402

from . import analysis, datasets  # noqa: E402

FS_GRID = 2000.0
PTDB_OFFSET_DEFAULT = 0.0  # replaced by the measured value (stage align) when available
ALIGN_JSON = analysis.WORK / "align.json"

SYSTEMS = {  # label: (key, kind)
    "ZVIA lag 0": ("zp0", "zvia"), "ZVIA lag 4": ("zp4", "zvia"), "ZVIA lag 16": ("zp16", "zvia"),
    "ZVIA wide lag 0": ("zw0", "zvia"), "ZVIA wide lag 4": ("zw4", "zvia"), "ZVIA wide lag 16": ("zw16", "zvia"),
    "E1 YIN rule": ("e1", "single"), "E2 NCCF": ("e2", "single"), "E3 spectral": ("e3", "single"),
    "YIN (ref.)": ("yin", "base"), "ACF (ref.)": ("acf", "base"),
}


def offset_for(dataset):
    """Reference time offset (s) chosen by stage align (0 until it has run)."""
    if dataset == "vocalset" or not ALIGN_JSON.exists():
        return PTDB_OFFSET_DEFAULT if dataset == "ptdb" else 0.0
    return float(json.loads(ALIGN_JSON.read_text()).get(dataset, {}).get("chosen_offset_s", 0.0))


def available(d):
    skip = ("ZVIA lag 16", "ZVIA wide lag 4") if d["meta"]["dataset"] == "ptdb" else ()  # not re-run on PTDB-TUG
    return [s for s, (k, kind) in SYSTEMS.items() if (f"zp0_{k}" if kind == "single" else f"{k}_t") in d and s not in skip]


def arrays(d, label):
    """(times, est_hz, est_voiced, candidate_hz, confidence-or-None) of one system."""
    k, kind = SYSTEMS[label]
    if kind == "zvia":
        return d[f"{k}_t"], d[f"{k}_f"], d[f"{k}_v"].astype(bool), d[f"{k}_c"], d[f"{k}_q"]
    if kind == "single":
        c = d[f"zp0_{k}"]
        v = d["zp0_v"].astype(bool) & ((c > 0) if k != "e1" else True)
        return d["zp0_t"], np.where(v, c, 0.0), v, c, None
    f, v = d[f"{k}_f"], d[f"{k}_v"].astype(bool)
    return d[f"{k}_t"], np.where(v, f, 0.0), v, f, None


def grid(d, offset):
    dur = d["meta"]["duration"]
    g = np.arange(int(np.ceil(dur * FS_GRID))) / FS_GRID
    return datasets.resample_reference(d["ref_t"], d["ref_f"], g, offset)


def masks(t, g, edge):
    """(valid, near_edge) masks with pitch_metrics' conventions."""
    t = np.asarray(t, dtype=float)
    valid = (t >= 0.05) & (t <= len(g) / FS_GRID - 0.05)
    edges = np.flatnonzero(np.diff((g > 0).astype(np.int8))) / FS_GRID
    near = np.zeros(len(t), dtype=bool)
    if edge > 0 and len(edges):
        j = np.clip(np.searchsorted(edges, t), 1, len(edges)) if len(edges) > 1 else np.zeros(len(t), int)
        dist = np.abs(t - edges[np.clip(j, 0, len(edges) - 1)])
        if len(edges) > 1:
            dist = np.minimum(dist, np.abs(t - edges[j - 1]))
        near = dist < edge
    return valid, near


def frame_table(d, label, g):
    """Per-frame record used by the pooled metrics and the failure analysis."""
    t, f, v, c, q = arrays(d, label)
    ref = metrics.truth_at(t, g, FS_GRID)
    valid, near = masks(t, g, 0.03)
    both = (ref > 0) & v & (f > 0)
    err = np.full(len(t), np.nan)
    err[both] = 1200.0 * np.log2(f[both] / ref[both])
    cerr = np.full(len(t), np.nan)
    ok = (ref > 0) & (c > 0)
    cerr[ok] = 1200.0 * np.log2(c[ok] / ref[ok])
    # microphone level of the nearest ZVIA frame relative to the 95th percentile of the file's reference-voiced
    # frames: reference-voiced frames below -40 dB are acoustically silent (reference artefacts, see report)
    zt_, lvl = d["zp0_t"], d["zp0_lvl"]
    if "_top" not in d:
        zr = metrics.truth_at(zt_, g, FS_GRID)
        d["_top"] = float(np.percentile(lvl[zr > 0], 95)) if np.any(zr > 0) else float(np.max(lvl))
    li = np.clip(np.searchsorted(zt_, t), 0, len(zt_) - 1)
    silent = (ref > 0) & (lvl[li] - d["_top"] < -40.0)
    return {"t": t, "ref": ref, "est": f, "v": v, "cand": c, "conf": q, "valid": valid, "near": near,
            "err": err, "cerr": cerr, "silent": silent}


COUNT_KEYS = ["n", "ref_v", "ref_uv", "vr", "vfa", "both", "c50", "chroma50", "gross20", "oct",
              "vde", "oracle50", "oracle_n"]


def counts(ft, edge_excluded=False, drop_silent=False):
    m = ft["valid"] & (~ft["near"] if edge_excluded else True) & (~ft["silent"] if drop_silent else True)
    rv, ev = ft["ref"] > 0, ft["v"]
    both = m & rv & ev & (ft["est"] > 0)
    e = ft["err"][both]
    ae = np.abs(e)
    chroma = np.abs((e + 600.0) % 1200.0 - 600.0)
    ratio = ft["est"][both] / ft["ref"][both]
    oc = m & rv & np.isfinite(ft["cerr"])
    return {"n": int(m.sum()), "ref_v": int((m & rv).sum()), "ref_uv": int((m & ~rv).sum()),
            "vr": int((m & rv & ev).sum()), "vfa": int((m & ~rv & ev).sum()), "both": int(both.sum()),
            "c50": int((ae <= 50).sum()), "chroma50": int((chroma <= 50).sum()),
            "gross20": int((np.abs(ratio - 1.0) > 0.2).sum()),
            "oct": int(((np.abs(ae - 1200) < 150) | (np.abs(ae - 2400) < 150)).sum()),
            "vde": int((m & (ev != rv)).sum()),
            "oracle50": int((np.abs(ft["cerr"][oc]) <= 50).sum()), "oracle_n": int((m & rv).sum())}


def rates(c):
    div = lambda a, b: a / b if b else float("nan")  # noqa: E731
    return {"RPA": div(c["c50"], c["ref_v"]), "RCA": div(c["chroma50"], c["ref_v"]),
            "VR": div(c["vr"], c["ref_v"]), "VFA": div(c["vfa"], c["ref_uv"]),
            "GPE": div(c["gross20"], c["both"]), "OCT": div(c["oct"], c["both"]),
            "VDE": div(c["vde"], c["n"]), "RPA_oracle": div(c["oracle50"], c["oracle_n"]),
            "OA": div(c["c50"] + (c["ref_uv"] - c["vfa"]), c["n"])}


def load_all(dataset, every=1):
    paths = sorted(p for p in (analysis.WORK / dataset / "npz").glob("*.npz") if not p.name.endswith(".part.npz"))[::every]
    return [analysis.load(p) for p in paths]


def stage_align(max_files=400):
    """Pooled RPA and VDE (all frames) versus a shift of the reference time axis, per dataset, for
    three independent trackers. The documented convention is offset 0 for vocadito (Tony export)
    and frame i at i * 10 ms for PTDB-TUG; the chosen offset is the shift maximising the mean RPA
    of the three trackers (written to align.json and used by the report)."""
    shifts = np.round(np.arange(-0.030, 0.0426, 0.0025), 4)
    labels = ["ZVIA lag 0", "YIN (ref.)", "E2 NCCF"]
    out = {}
    for ds in ("vocadito", "ptdb"):
        n = len([p for p in (analysis.WORK / ds / "npz").glob("*.npz") if not p.name.endswith(".part.npz")])
        if n == 0:
            continue
        files = load_all(ds, every=max(1, n // max_files))
        table = {}
        for s in shifts:
            row = {}
            for lab in labels:
                tot = {k: 0 for k in COUNT_KEYS}
                for d in files:
                    c = counts(frame_table(d, lab, grid(d, float(s))))
                    for k in COUNT_KEYS:
                        tot[k] += c[k]
                r = rates(tot)
                row[lab] = {"RPA": r["RPA"], "VDE": r["VDE"], "RPA_oracle": r["RPA_oracle"]}
            table[f"{s:+.4f}"] = row
            print(ds, f"{s * 1000:+6.1f} ms", "  ".join(f"{lab}: RPA {row[lab]['RPA']:.4f} VDE {row[lab]['VDE']:.4f}"
                                                         for lab in labels), flush=True)
        best = max(table, key=lambda k: np.mean([table[k][lab]["RPA"] for lab in labels]))
        out[ds] = {"files": len(files), "table": table, "best_shift_s": float(best),
                   "chosen_offset_s": float(best)}
        print(ds, "best shift", best, flush=True)
    ALIGN_JSON.parent.mkdir(parents=True, exist_ok=True)
    ALIGN_JSON.write_text(json.dumps(out, indent=1))
