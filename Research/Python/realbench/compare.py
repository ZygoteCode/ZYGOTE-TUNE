"""Before/after comparison of the ZVIA rows (previous analyser cache vs current cache)."""
from __future__ import annotations

from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from . import analysis, evaluate, payload, report

LABELS = ["ZVIA lag 0", "ZVIA lag 4", "ZVIA wide lag 0"]
OLD_TAG = "33ced62a"


def dirs(ds):
    """(old_dir, new_dir) before or after the swap."""
    w = analysis.WORK / ds
    if (w / f"npz_{OLD_TAG}").exists():
        return w / f"npz_{OLD_TAG}", w / "npz"
    return w / "npz", w / "npz_new"


def worst_run(cat_old, cat_new, valid, t):
    """Longest run of frames that were correct (0) or correctly unvoiced (-1) before and are wrong now."""
    bad = valid & np.isin(cat_old, (0, -1)) & np.isin(cat_new, (1, 2, 3, 4))
    best, i = None, 0
    while i < len(bad):
        if bad[i]:
            j = i
            while j + 1 < len(bad) and bad[j + 1]:
                j += 1
            if best is None or j - i > best[1] - best[0]:
                best = (i, j)
            i = j + 1
        else:
            i += 1
    return best


def file_delta(pair):
    po, pn = pair
    do, dn = analysis.load(po), analysis.load(pn)
    ds = dn["meta"]["dataset"]
    g = evaluate.grid(dn, evaluate.offset_for(ds))
    out = {"uid": dn["meta"]["uid"], "wav": dn["meta"]["wav"], "ds": ds, "sys": {}}
    for lab in LABELS:
        if f"{evaluate.SYSTEMS[lab][0]}_t" not in dn:
            continue
        r = {}
        for tag, d in (("old", do), ("new", dn)):
            ft = evaluate.frame_table(d, lab, g)
            both = ft["valid"] & (ft["ref"] > 0) & ft["v"] & (ft["est"] > 0)
            r[tag] = {"c": evaluate.counts(ft), "hist": np.histogram(np.minimum(np.abs(ft["err"][both]), payload.ERR_BINS[-1] - 1),
                                                                    payload.ERR_BINS)[0], "ft": ft, "cat": payload.categorise(ft)}
        fo, fn = r["old"]["ft"], r["new"]["ft"]
        run = None
        idx = np.clip(np.searchsorted(fo["t"], fn["t"]), 0, len(fo["t"]) - 1)  # old frame nearest in time
        cat_old = r["old"]["cat"][idx]
        lost = int(np.sum(fn["valid"] & np.isin(cat_old, (0, -1)) & np.isin(r["new"]["cat"], (1, 2, 3, 4))))
        if True:
            k = worst_run(cat_old, r["new"]["cat"], fn["valid"], fn["t"])
            fo = {key: (v[idx] if isinstance(v, np.ndarray) and len(v) == len(r["old"]["ft"]["t"]) else v) for key, v in fo.items()}
            if k:
                i, j = k
                sl = slice(i, j + 1)
                est = lambda ft: float(np.median(np.where(ft["v"][sl], ft["est"][sl], 0.0)))  # noqa: E731
                run = {"t0": float(fn["t"][i]), "t1": float(fn["t"][j]), "ref": float(np.median(fn["ref"][sl])),
                       "old": est(fo), "new": est(fn), "cat": ["", "mancato", "ottava", "altro", "falso allarme"][int(np.max(r["new"]["cat"][sl]))],
                       "lost": lost}
        out["sys"][lab] = {"old": r["old"]["c"], "new": r["new"]["c"], "hold": r["old"]["hist"], "hnew": r["new"]["hist"], "run": run}
    return out


def collect(workers=8):
    res = []
    for ds in ("vocadito", "ptdb"):
        old, new = dirs(ds)
        names = sorted(p.name for p in new.glob("*.npz") if not p.name.endswith(".part.npz"))
        pairs = [(old / n, new / n) for n in names if (old / n).exists()]
        with ProcessPoolExecutor(max_workers=workers) as pool:
            res += list(pool.map(file_delta, pairs, chunksize=8))
    return res


def tables(res, threshold=0.005):
    agg = defaultdict(lambda: {"old": defaultdict(int), "new": defaultdict(int), "hold": 0, "hnew": 0})
    for r in res:
        for lab, s in r["sys"].items():
            a = agg[(r["ds"], lab)]
            for tag in ("old", "new"):
                for k, v in s[tag].items():
                    a[tag][k] += v
            a["hold"] = a["hold"] + s["hold"]
            a["hnew"] = a["hnew"] + s["hnew"]
    lines = ["| dataset | sistema | RPA prima / dopo | RCA prima / dopo | VR prima / dopo | VFA prima / dopo | ottava prima / dopo | mediana \\|err\\| (cent) prima / dopo |",
             "|---|---|---|---|---|---|---|---|"]
    worse, summary = [], {}
    for (ds, lab), a in sorted(agg.items()):
        o, n = evaluate.rates(dict(a["old"])), evaluate.rates(dict(a["new"]))
        mo, mn = report.median_from_hist(a["hold"]), report.median_from_hist(a["hnew"])
        lines.append(f"| {ds} | {lab} | {o['RPA']:.3f} / {n['RPA']:.3f} | {o['RCA']:.3f} / {n['RCA']:.3f} | {o['VR']:.3f} / {n['VR']:.3f} | "
                     f"{o['VFA']:.3f} / {n['VFA']:.3f} | {o['OCT']:.3f} / {n['OCT']:.3f} | {mo:.2f} / {mn:.2f} |")
        summary.setdefault(ds, {})[lab] = {"before": {k: o[k] for k in ("RPA", "RCA", "VR", "VFA", "OCT")} | {"median_cents": mo},
                                           "after": {k: n[k] for k in ("RPA", "RCA", "VR", "VFA", "OCT")} | {"median_cents": mn}}
        for m, sign in (("RPA", -1), ("RCA", -1), ("VR", -1), ("VFA", 1), ("OCT", 1)):
            if sign * (n[m] - o[m]) > threshold:
                worse.append((ds, lab, m, o[m], n[m]))
    return "\n".join(lines), worse, summary


def worse_files(res, ds, lab, metric, n=8):
    sign = 1 if metric in ("VFA", "OCT") else -1
    rows = []
    for r in res:
        if r["ds"] != ds or lab not in r["sys"]:
            continue
        s = r["sys"][lab]
        d = sign * (evaluate.rates(s["new"])[metric] - evaluate.rates(s["old"])[metric])
        if np.isfinite(d) and d > 0:
            rows.append((d, r, s))
    rows.sort(key=lambda x: -x[0])
    lines = [f"| file | {metric} prima / dopo | frame peggiorati | tratto peggiorato più lungo (s) | rif. (Hz) | ZVIA prima / dopo (Hz) | esito dopo |", "|---|---|---|---|---|---|---|"]
    for d, r, s in rows[:n]:
        o, nn, run = evaluate.rates(s["old"])[metric], evaluate.rates(s["new"])[metric], s["run"]
        rr = (f"{run['lost']} | {run['t0']:.3f}-{run['t1']:.3f} | {run['ref']:.1f} | {run['old']:.1f} / {run['new']:.1f} | {run['cat']}" if run else "0 | - | - | - | -")
        lines.append(f"| `{r['wav']}` | {o:.3f} / {nn:.3f} | {rr} |")
    return "\n".join(lines)


def stage_compare(workers=8):
    import json
    res = collect(workers)
    table, worse, summary = tables(res)
    md = ["Stessi file, stesso riferimento (offset invariati), solo le righe ZVIA rieseguite con l'analizzatore ricompilato "
          "dopo il commit f987cf8 (frame sopra il range marcati unvoiced, decisioni con energia interarmonica pari a quella "
          "armonica senza voicing se F0 >= 2 x minimo, decisioni da accordo unvoiced). Tutti i frame, aggregati per dataset:\n", table, ""]
    if worse:
        md.append("Metriche peggiorate di oltre 0.005, con i file che peggiorano di più e il tratto peggiorato più lungo "
                  "(frame corretti prima e sbagliati dopo):\n")
        seen = set()
        for ds, lab, m, o, n in worse:
            if (ds, lab, m) in seen:
                continue
            seen.add((ds, lab, m))
            md += [f"**{ds}, {lab}, {m}: {o:.3f} -> {n:.3f}**\n", worse_files(res, ds, lab, m), ""]
    else:
        md.append("Nessuna metrica è peggiorata di oltre 0.005.")
    (analysis.WORK / "compare.md").write_text("\n".join(md) + "\n", encoding="utf-8")
    (analysis.WORK / "compare.json").write_text(json.dumps({"worse_than_0.005": worse, "pooled": summary}, indent=1), encoding="utf-8")
    print("\n".join(md[:2]), flush=True)
