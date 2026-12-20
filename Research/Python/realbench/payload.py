"""Per-file evaluation payloads (computed in worker processes, aggregated by report.py)."""
from __future__ import annotations

import numpy as np

from . import analysis, evaluate
from .evaluate import FS_GRID, metrics

ERR_BINS = np.concatenate((np.arange(0.0, 100.0, 0.25), np.logspace(2.0, 3.8, 61)))
F0_BINS = [0, 100, 150, 200, 300, 450, 700, 5000]
ONSET_BINS = [0.0, 0.03, 0.06, 0.1, 0.2, 1e9]
LEVEL_BINS = [-1e9, -40.0, -30.0, -20.0, -10.0, 1e9]
CATS = ["correct", "miss", "octave", "other"]
DETAIL = ["ZVIA lag 0", "ZVIA lag 4", "YIN (ref.)"]


def categorise(ft):
    """Per-frame category for reference-voiced frames (correct/miss/octave/other) and false alarms."""
    rv = ft["ref"] > 0
    ae = np.abs(ft["err"])
    cat = np.full(len(rv), -1)
    cat[rv & ~ft["v"]] = 1
    det = rv & ft["v"] & np.isfinite(ae)
    cat[det & (ae <= 50)] = 0
    octv = det & ((np.abs(ae - 1200) < 150) | (np.abs(ae - 2400) < 150))
    cat[octv] = 2
    cat[det & (ae > 50) & ~octv] = 3
    cat[~rv & ft["v"]] = 4  # false alarm
    return cat


def binned(values, bins, cat, sel):
    idx = np.clip(np.digitize(values, bins) - 1, 0, len(bins) - 2)
    out = np.zeros((len(bins) - 1, 4), dtype=np.int64)
    for k in range(4):
        np.add.at(out[:, k], idx[sel & (cat == k)], 1)
    return out


def segment_position(t, g):
    """Seconds since the start and until the end of the reference voiced segment containing t."""
    v = np.concatenate(([0], (g > 0).astype(np.int8), [0]))
    starts = np.flatnonzero(np.diff(v) == 1) / FS_GRID
    ends = np.flatnonzero(np.diff(v) == -1) / FS_GRID
    if len(starts) == 0:
        return np.full(len(t), np.nan), np.full(len(t), np.nan)
    j = np.clip(np.searchsorted(starts, t, side="right") - 1, 0, len(starts) - 1)
    return t - starts[j], ends[j] - t


def runs(cat, valid, t, min_len=8):
    """Runs of >= min_len consecutive valid error frames of the same category (1..4)."""
    out = []
    c = np.where(valid, cat, -1)
    i = 0
    while i < len(c):
        if c[i] in (1, 2, 3, 4):
            j = i
            while j + 1 < len(c) and c[j + 1] == c[i]:
                j += 1
            if j - i + 1 >= min_len:
                out.append((int(c[i]), i, j))
            i = j + 1
        else:
            i += 1
    return out


def detail(d, g, lab):
    ft = evaluate.frame_table(d, lab, g)
    cat, valid, rv = categorise(ft), ft["valid"], ft["ref"] > 0
    since, until = segment_position(ft["t"], g)
    res = {"f0": binned(ft["ref"], F0_BINS, cat, valid & rv).tolist(),
           "onset": binned(np.nan_to_num(since, nan=1e9), ONSET_BINS, cat, valid & rv).tolist(),
           "release": binned(np.nan_to_num(until, nan=1e9), ONSET_BINS, cat, valid & rv).tolist(),
           "oct_up": int(np.sum(valid & (cat == 2) & (ft["err"] > 0))),
           "oct_down": int(np.sum(valid & (cat == 2) & (ft["err"] < 0)))}
    if lab == "ZVIA lag 0":
        lvl, per = d["zp0_lvl"], d["zp0_per"]
        top = np.percentile(lvl[valid & rv], 95) if np.any(valid & rv) else 0.0
        res["level"] = binned(lvl - top, LEVEL_BINS, cat, valid & rv).tolist()
        pb = np.linspace(0, 1, 11)
        res["per_miss"] = np.histogram(per[valid & (cat == 1)], pb)[0].tolist()
        res["per_hit"] = np.histogram(per[valid & rv & ft["v"]], pb)[0].tolist()
        res["per_fa"] = np.histogram(per[valid & (cat == 4)], pb)[0].tolist()
        res["per_cr"] = np.histogram(per[valid & ~rv & ~ft["v"]], pb)[0].tolist()
        yt, yf, yv = d["yin_t"], d["yin_f"], d["yin_v"]
        ex = []
        for k, i, j in runs(cat, valid, ft["t"]):
            sl = slice(i, j + 1)
            est = np.where(ft["v"][sl], ft["est"][sl], ft["cand"][sl])
            yi = np.clip(np.searchsorted(yt, ft["t"][sl]), 0, len(yt) - 1)
            ex.append({"cat": ["", "miss", "octave", "other", "false_alarm"][k], "t0": float(ft["t"][i]),
                       "t1": float(ft["t"][j]), "ref_hz": float(np.median(ft["ref"][sl])),
                       "est_hz": float(np.median(est)), "yin_hz": float(np.median(np.where(yv[yi], yf[yi], 0.0))),
                       "level_rel_db": float(np.median(lvl[sl] - top)), "periodicity": float(np.median(per[sl])),
                       "since_onset_s": float(np.nanmedian(since[sl])) if np.any(rv[sl]) else None})
        ex.sort(key=lambda e: e["t1"] - e["t0"], reverse=True)
        res["examples"] = ex[:12]
    return res


def file_payload(path):
    d = analysis.load(path)
    meta = d["meta"]
    out = {"meta": meta, "systems": {}}
    if "ref_t" not in d:
        out["free"] = reference_free(d)
        return out
    g = evaluate.grid(d, evaluate.offset_for(meta["dataset"]))
    for lab in evaluate.available(d):
        t, f, v, c, q = evaluate.arrays(d, lab)
        ft = evaluate.frame_table(d, lab, g)
        both = ft["valid"] & (ft["ref"] > 0) & ft["v"] & (ft["est"] > 0)
        ae = np.abs(ft["err"][both])
        s = {"pm0": metrics.pitch_metrics(t, f, v, g, FS_GRID, q, edge=0.0),
             "pm3": metrics.pitch_metrics(t, f, v, g, FS_GRID, q, edge=0.03),
             "c_all": evaluate.counts(ft), "c_edge": evaluate.counts(ft, True), "c_clean": evaluate.counts(ft, drop_silent=True),
             "hist": np.histogram(np.minimum(ae, ERR_BINS[-1] - 1), ERR_BINS)[0].astype(np.int32)}
        if q is not None:
            conf, ok = q[both], ae <= 50
            bi = np.clip((conf * 5).astype(int), 0, 4)
            s["ece"] = [[int(np.sum(bi == b)), int(np.sum(ok[bi == b])), float(np.sum(conf[bi == b]))] for b in range(5)]
        out["systems"][lab] = s
    out["detail"] = {lab: detail(d, g, lab) for lab in DETAIL if lab in out["systems"]}
    ft0, rf = evaluate.frame_table(d, "ZVIA lag 0", g), d["ref_f"]
    out["refq"] = {"ref_v": int((rf > 0).sum()), "ref_99_101": int(((rf >= 99) & (rf <= 101)).sum()),
                   "silent": int((ft0["silent"] & ft0["valid"]).sum()), "valid_ref_v": int(((ft0["ref"] > 0) & ft0["valid"]).sum())}
    return out


def reference_free(d):
    """VocalSet (no annotation): voiced fraction, octave jumps between consecutive voiced frames,
    large non-octave jumps, confidence histogram, and ZVIA/YIN agreement. Reference-free only."""
    dur = d["meta"]["duration"]
    res = {}
    for lab in ("ZVIA lag 0", "ZVIA lag 4", "YIN (ref.)"):
        t, f, v, c, q = evaluate.arrays(d, lab)
        m = (t >= 0.05) & (t <= dur - 0.05)
        t, f, v = t[m], f[m], v[m]
        pair = v[1:] & v[:-1]
        dc = np.abs(1200.0 * np.log2(np.maximum(f[1:], 1e-6) / np.maximum(f[:-1], 1e-6)))
        octj = pair & ((np.abs(dc - 1200) < 150) | (np.abs(dc - 2400) < 150))
        big = pair & (dc > 300) & ~octj
        hop = float(np.median(np.diff(t))) if len(t) > 1 else 0.0025
        r = {"frames": int(len(t)), "voiced": int(v.sum()), "pairs": int(pair.sum()), "oct_jumps": int(octj.sum()),
             "big_jumps": int(big.sum()), "voiced_s": float(v.sum() * hop),
             "jump_times": [float(x) for x in t[1:][octj][:3]]}
        if q is not None:
            r["conf_hist"] = np.histogram(q[m][v], np.linspace(0, 1, 11))[0].tolist()
        res[lab] = r
    zt_, zf, zv = d["zp0_t"], d["zp0_f"], d["zp0_v"].astype(bool)
    yt, yf, yv = d["yin_t"], d["yin_f"], d["yin_v"].astype(bool)
    m = (zt_ >= 0.05) & (zt_ <= dur - 0.05)
    yi = np.clip(np.searchsorted(yt, zt_[m]), 0, len(yt) - 1)
    bv = zv[m] & yv[yi]
    diff = np.abs(1200.0 * np.log2(np.maximum(zf[m][bv], 1e-6) / np.maximum(yf[yi][bv], 1e-6)))
    res["agree"] = {"frames": int(m.sum()), "voicing_same": int(np.sum(zv[m] == yv[yi])), "both_voiced": int(bv.sum()),
                    "pitch_within_50": int(np.sum(diff <= 50)), "octave_apart": int(np.sum(np.abs(diff - 1200) < 150))}
    return res
