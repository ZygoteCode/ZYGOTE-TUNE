"""Aggregation and report writing (stage report)."""
from __future__ import annotations

import json
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor

import numpy as np

from . import analysis, evaluate, payload

REPORTS = analysis.ROOT / "Research" / "Reports"


def group_keys(meta):
    g, ds = meta["groups"], meta["dataset"]
    keys = [("all", "all")]
    if ds == "vocadito":
        keys.append(("register", "low (avg < G3)" if g.get("avg_midi", 60) < 55 else "high (avg >= G3)"))
    elif ds == "ptdb":
        keys += [("gender", g["gender"]), ("speaker", g["speaker"]), ("subset", "senza F08" if g["speaker"] != "F08" else "solo F08")]
    elif ds == "vocalset":
        for k in ("technique", "voice", "gender", "context"):
            keys.append((k, g[k]))
    return keys


def new_sys():
    return {"c_all": defaultdict(int), "c_edge": defaultdict(int), "c_clean": defaultdict(int), "hist": np.zeros(len(payload.ERR_BINS) - 1, np.int64),
            "ece": np.zeros((5, 3)), "files": 0, "pm0": defaultdict(list), "pm3": defaultdict(list)}


class Acc:
    def __init__(self):
        self.sys = defaultdict(lambda: defaultdict(new_sys))   # (ds, gk, gv) -> label -> stats
        self.det = defaultdict(dict)                           # (ds, gk, gv) -> label -> summed detail
        self.free = defaultdict(lambda: defaultdict(lambda: defaultdict(float)))
        self.conf = defaultdict(lambda: defaultdict(lambda: np.zeros(10)))
        self.refq = defaultdict(lambda: defaultdict(int))     # reference sanity counts
        self.files = []                                        # light per-file records
        self.examples = []

    def add(self, p):
        meta = p["meta"]
        ds = meta["dataset"]
        keys = [(ds,) + k for k in group_keys(meta)]
        rec = {"uid": meta["uid"], "wav": meta["wav"], "dataset": ds, "groups": meta["groups"], "systems": {},
               "duration": meta["duration"]}
        for lab, s in p["systems"].items():
            for key in keys:
                a = self.sys[key][lab]
                for c in ("c_all", "c_edge", "c_clean"):
                    for k, v in s[c].items():
                        a[c][k] += v
                a["hist"] += s["hist"]
                if "ece" in s:
                    a["ece"] += np.asarray(s["ece"], dtype=float)
                a["files"] += 1
                for pm in ("pm0", "pm3"):
                    for k, v in s[pm].items():
                        a[pm][k].append(v)
            rec["systems"][lab] = evaluate.rates(s["c_all"])
        for lab, det in p.get("detail", {}).items():
            for key in keys:
                tgt = self.det[key].setdefault(lab, {})
                for k, v in det.items():
                    if k == "examples":
                        continue
                    tgt[k] = (np.asarray(tgt[k]) + np.asarray(v)) if k in tgt else np.asarray(v)
            for e in det.get("examples", []) if lab == "ZVIA lag 0" else []:
                self.examples.append(dict(e, uid=meta["uid"], wav=meta["wav"], dataset=ds, groups=meta["groups"]))
        for key in keys:
            for k, v in p.get("refq", {}).items():
                self.refq[key][k] += v
        if "free" in p:
            for key in keys:
                for lab, r in p["free"].items():
                    for k, v in r.items():
                        if k == "conf_hist":
                            self.conf[key][lab] += np.asarray(v)
                        elif k != "jump_times":
                            self.free[key][lab][k] += v
                    self.free[key][lab]["files"] += 1 if lab != "agree" else 0
            rec["free"] = {lab: {k: v for k, v in r.items() if k != "conf_hist"} for lab, r in p["free"].items()}
        self.files.append(rec)


def collect(datasets_, workers=6):
    acc = Acc()
    for ds in datasets_:
        paths = sorted(p for p in (analysis.WORK / ds / "npz").glob("*.npz") if not p.name.endswith(".part.npz"))
        if not paths:
            continue
        with ProcessPoolExecutor(max_workers=workers) as pool:
            for i, p in enumerate(pool.map(payload.file_payload, paths, chunksize=8)):
                acc.add(p)
                if (i + 1) % 500 == 0:
                    print(f"  {ds}: {i + 1}/{len(paths)} files evaluated", flush=True)
        print(f"{ds}: {len(paths)} files evaluated", flush=True)
    return acc


def median_from_hist(h):
    n = h.sum()
    if n == 0:
        return float("nan")
    c = np.cumsum(h)
    i = int(np.searchsorted(c, 0.5 * n))
    lo, hi = payload.ERR_BINS[i], payload.ERR_BINS[i + 1]
    prev = c[i - 1] if i > 0 else 0
    return float(lo + (hi - lo) * (0.5 * n - prev) / max(1, h[i]))


def ece_pooled(e):
    n = e[:, 0].sum()
    if n == 0:
        return float("nan")
    ok = e[:, 0] > 0
    return float(np.sum(e[ok, 0] / n * np.abs(e[ok, 1] / e[ok, 0] - e[ok, 2] / e[ok, 0])))


def summary_row(a, edge=False, variant=None):
    r = evaluate.rates(dict(a[variant or ("c_edge" if edge else "c_all")]))
    r["median_cents"] = median_from_hist(a["hist"])
    r["ECE"] = ece_pooled(a["ece"]) if a["ece"][:, 0].sum() else None
    r["files"] = a["files"]
    r["file_mean_RPA"] = float(np.nanmean(a["pm0"]["RPA50"])) if a["pm0"]["RPA50"] else float("nan")
    r["file_mean_VDE"] = float(np.nanmean(a["pm0"]["VDE"])) if a["pm0"]["VDE"] else float("nan")
    r["frames_ref_voiced"] = int(a["c_all"]["ref_v"])
    return r


DS_NAME = {"vocadito": "vocadito (canto)", "ptdb": "PTDB-TUG (parlato, microfono)", "vocalset": "VocalSet (canto, senza riferimento)"}
MAIN_SYSTEMS = ["ZVIA lag 0", "ZVIA lag 4", "ZVIA lag 16", "ZVIA wide lag 0", "ZVIA wide lag 4", "ZVIA wide lag 16",
                "E1 YIN rule", "E2 NCCF", "E3 spectral", "YIN (ref.)", "ACF (ref.)"]


def fmt(v, nd=3):
    if v is None or (isinstance(v, float) and not np.isfinite(v)):
        return "n/d"
    return f"{v:.{nd}f}"


def main_table(acc, ds, gk="all", gv="all", edge=False, variant=None):
    rows = acc.sys.get((ds, gk, gv), {})
    head = "| sistema | RPA | RCA | VR | VFA | GPE (>20 %) | errori d'ottava | VDE | OA | RPA voicing-oracolo | mediana \\|err\\| (cent) | ECE |"
    lines = [head, "|---|" + "---|" * 11]
    for lab in MAIN_SYSTEMS:
        if lab not in rows:
            continue
        r = summary_row(rows[lab], edge, variant)
        lines.append(f"| {lab} | {fmt(r['RPA'])} | {fmt(r['RCA'])} | {fmt(r['VR'])} | {fmt(r['VFA'])} | {fmt(r['GPE'])} | "
                     f"{fmt(r['OCT'])} | {fmt(r['VDE'])} | {fmt(r['OA'])} | {fmt(r['RPA_oracle'])} | {fmt(r['median_cents'], 2)} | "
                     f"{fmt(r['ECE']) if r['ECE'] is not None else '-'} |")
    return "\n".join(lines)


def group_table(acc, ds, gk, systems=("ZVIA lag 0", "ZVIA lag 4", "ZVIA wide lag 0", "YIN (ref.)", "ACF (ref.)")):
    vals = sorted({k[2] for k in acc.sys if k[0] == ds and k[1] == gk})
    lines = [f"| {gk} | file | frame voiced (rif.) | " + " | ".join(f"{s} RPA / VR / VFA / ottava" for s in systems) + " |",
             "|---|---|---|" + "---|" * len(systems)]
    for v in vals:
        rows = acc.sys[(ds, gk, v)]
        cells = []
        for s in systems:
            if s in rows:
                r = summary_row(rows[s])
                cells.append(f"{fmt(r['RPA'])} / {fmt(r['VR'])} / {fmt(r['VFA'])} / {fmt(r['OCT'])}")
            else:
                cells.append("-")
        any_s = next(iter(rows.values()))
        lines.append(f"| {v} | {any_s['files']} | {int(any_s['c_all']['ref_v'])} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


def decomposition_table(acc, ds, systems=("ZVIA lag 0", "ZVIA lag 4", "ZVIA lag 16", "YIN (ref.)", "ACF (ref.)")):
    """Where the reference-voiced frames go: correct / voicing miss / octave / other gross error; plus false alarms."""
    rows = acc.sys.get((ds, "all", "all"), {})
    lines = ["| sistema | corretti (<=50 c) | mancati (dichiarati unvoiced) | errore d'ottava | altro errore >50 c | falsi allarmi (su frame unvoiced) |",
             "|---|---|---|---|---|---|"]
    for s in systems:
        if s not in rows:
            continue
        c = rows[s]["c_all"]
        n = max(1, c["ref_v"])
        miss = c["ref_v"] - c["vr"]
        other = c["both"] - c["c50"] - c["oct"]
        lines.append(f"| {s} | {c['c50'] / n:.3f} | {miss / n:.3f} | {c['oct'] / n:.3f} | {other / n:.3f} | "
                     f"{c['vfa'] / max(1, c['ref_uv']):.3f} |")
    return "\n".join(lines)


def binned_table(acc, ds, what, labels, systems=("ZVIA lag 0", "ZVIA lag 4", "YIN (ref.)")):
    lines = [f"| intervallo | frame (rif. voiced) | " + " | ".join(f"{s} corretti / mancati / ottava / altro" for s in systems) + " |",
             "|---|---|" + "---|" * len(systems)]
    det = acc.det.get((ds, "all", "all"), {})
    if not det:
        return "(nessun dato)"
    for i, name in enumerate(labels):
        cells, n0 = [], 0
        for s in systems:
            if s not in det or what not in det[s]:
                cells.append("-")
                continue
            row = np.asarray(det[s][what])[i]
            n = row.sum()
            n0 = max(n0, int(n))
            cells.append(" / ".join(f"{x / max(1, n):.3f}" for x in row) if n else "-")
        lines.append(f"| {name} | {n0} | " + " | ".join(cells) + " |")
    return "\n".join(lines)


CAT_IT = {"miss": "mancato (unvoiced)", "octave": "errore d'ottava", "other": "altro errore", "false_alarm": "falso allarme"}


def examples_table(acc, ds, per_cat=4):
    ex = [e for e in acc.examples if e["dataset"] == ds]
    lines = ["| file | intervallo (s) | tipo | rif. (Hz) | ZVIA (Hz) | YIN rif. (Hz) | livello rel. (dB) | periodicita | dall'attacco (s) |",
             "|---|---|---|---|---|---|---|---|---|"]
    for cat in ("octave", "miss", "other", "false_alarm"):
        sel = sorted((e for e in ex if e["cat"] == cat), key=lambda e: e["t1"] - e["t0"], reverse=True)[:per_cat]
        for e in sel:
            so = "-" if e["since_onset_s"] is None else f"{e['since_onset_s']:.3f}"
            lines.append(f"| `{e['wav']}` | {e['t0']:.3f}-{e['t1']:.3f} | {CAT_IT[cat]} | {e['ref_hz']:.1f} | {e['est_hz']:.1f} | "
                         f"{e['yin_hz']:.1f} | {e['level_rel_db']:.1f} | {e['periodicity']:.2f} | {so} |")
    return "\n".join(lines)


def worst_files(acc, ds, n=6):
    recs = [r for r in acc.files if r["dataset"] == ds and "ZVIA lag 0" in r["systems"]]
    recs.sort(key=lambda r: r["systems"]["ZVIA lag 0"]["RPA"])
    lines = ["| file | gruppo | ZVIA lag 0 RPA / VR / VFA / ottava | YIN rif. RPA |", "|---|---|---|---|"]
    for r in recs[:n]:
        z, y = r["systems"]["ZVIA lag 0"], r["systems"].get("YIN (ref.)", {})
        grp = ", ".join(f"{k}={v}" for k, v in r["groups"].items() if k in ("gender", "speaker", "singer", "avg_midi"))
        lines.append(f"| `{r['wav']}` | {grp} | {fmt(z['RPA'])} / {fmt(z['VR'])} / {fmt(z['VFA'])} / {fmt(z['OCT'])} | {fmt(y.get('RPA'))} |")
    return "\n".join(lines)


def conf_median(h):
    h = np.asarray(h, dtype=float)
    if h.sum() == 0:
        return float("nan")
    c = np.cumsum(h)
    i = int(np.searchsorted(c, 0.5 * h.sum()))
    prev = c[i - 1] if i > 0 else 0.0
    return 0.1 * i + 0.1 * (0.5 * h.sum() - prev) / max(1.0, h[i])


def free_table(acc, gk):
    vals = sorted({k[2] for k in acc.free if k[0] == "vocalset" and k[1] == gk})
    lines = [f"| {gk} | file | s voiced (ZVIA 0) | frazione voiced ZVIA 0 / ZVIA 4 / YIN | salti d'ottava al s ZVIA 0 / ZVIA 4 / YIN | "
             "salti >300 c (non d'ottava) al s ZVIA 0 / YIN | confidenza mediana ZVIA 0 | accordo ZVIA-YIN entro 50 c | ZVIA-YIN a un'ottava |",
             "|---|---|---|---|---|---|---|---|---|"]
    for v in vals:
        f = acc.free[("vocalset", gk, v)]
        z0, z4, y, ag = f["ZVIA lag 0"], f["ZVIA lag 4"], f["YIN (ref.)"], f["agree"]
        vf = lambda r: r["voiced"] / max(1, r["frames"])  # noqa: E731
        jr = lambda r, k: r[k] / max(1e-9, r["voiced_s"])  # noqa: E731
        lines.append(f"| {v} | {int(z0['files'])} | {z0['voiced_s']:.0f} | {vf(z0):.3f} / {vf(z4):.3f} / {vf(y):.3f} | "
                     f"{jr(z0, 'oct_jumps'):.2f} / {jr(z4, 'oct_jumps'):.2f} / {jr(y, 'oct_jumps'):.2f} | "
                     f"{jr(z0, 'big_jumps'):.2f} / {jr(y, 'big_jumps'):.2f} | {conf_median(acc.conf[('vocalset', gk, v)]['ZVIA lag 0']):.2f} | "
                     f"{ag['pitch_within_50'] / max(1, ag['both_voiced']):.3f} | {ag['octave_apart'] / max(1, ag['both_voiced']):.3f} |")
    return "\n".join(lines)


def free_worst(acc, n=6):
    recs = [r for r in acc.files if r["dataset"] == "vocalset" and "free" in r]
    rate = lambda r: r["free"]["ZVIA lag 0"]["oct_jumps"] / max(1e-9, r["free"]["ZVIA lag 0"]["voiced_s"])  # noqa: E731
    recs.sort(key=rate, reverse=True)
    lines = ["| file | tecnica / voce | salti d'ottava al s (ZVIA 0) | primi istanti (s) | YIN salti al s |", "|---|---|---|---|---|"]
    for r in recs[:n]:
        z, y = r["free"]["ZVIA lag 0"], r["free"]["YIN (ref.)"]
        lines.append(f"| `{r['wav']}` | {r['groups']['technique']} / {r['groups']['voice']} | {rate(r):.2f} | "
                     f"{', '.join(f'{t:.3f}' for t in z['jump_times'])} | {y['oct_jumps'] / max(1e-9, y['voiced_s']):.2f} |")
    return "\n".join(lines)


def summary_json(acc, offsets, exe_hash):
    out = {"generated_by": "Research/Python/run_real_pitch_benchmark.py", "analyser_sha256": exe_hash,
           "metric_notes": "pooled over all frames (first/last 50 ms excluded); RPA/RCA within 50 cents counting voicing misses; "
                           "octave_error and GPE over frames voiced in both; median_cents over frames voiced in both; ECE 5 bins",
           "datasets": {}}
    for ds in ("vocadito", "ptdb"):
        rows = acc.sys.get((ds, "all", "all"))
        if not rows:
            continue
        sysd = {}
        for lab, a in rows.items():
            r = summary_row(a)
            sysd[lab] = {"RPA": r["RPA"], "RCA": r["RCA"], "VR": r["VR"], "VFA": r["VFA"], "GPE": r["GPE"],
                         "octave_error": r["OCT"], "VDE": r["VDE"], "OA": r["OA"], "RPA_voicing_oracle": r["RPA_oracle"],
                         "median_cents": r["median_cents"], "ECE": r["ECE"]}
        out["datasets"][ds] = {"files": next(iter(rows.values()))["files"], "reference_offset_s": offsets.get(ds, 0.0), "systems": sysd}
    if acc.free:
        tech = {}
        for (ds, gk, gv), f in acc.free.items():
            if ds == "vocalset" and gk == "technique":
                z = f["ZVIA lag 0"]
                tech[gv] = {"voiced_fraction": z["voiced"] / max(1, z["frames"]), "octave_jumps_per_voiced_s": z["oct_jumps"] / max(1e-9, z["voiced_s"]),
                            "median_confidence": conf_median(acc.conf[(ds, gk, gv)]["ZVIA lag 0"])}
        out["vocalset_reference_free_zvia_lag0"] = tech
    return out


SOURCES = {
    "vocadito": ("https://zenodo.org/records/5578807 (vocadito.zip)", "CC BY 4.0", "40 brani di canto solista, 7 lingue, F0 a frame (Tony/pYIN corretto a mano), 44.1 kHz"),
    "ptdb": ("https://www2.spsc.tugraz.at/databases/PTDB-TUG/ (SPEECH_DATA_ZIPPED.zip + DOCUMENTATION)", "ODbL 1.0 (database) + DbCL 1.0 (contenuti)",
             "20 parlanti inglesi (10 F, 10 M), frasi TIMIT, 48 kHz; riferimento RAPT sul laringografo, passo 10 ms"),
    "vocalset": ("https://zenodo.org/records/1442513 (VocalSet11.zip, archivio v1.1)", "CC BY 4.0",
                 "20 cantanti professionisti (9 F, 11 M), 17 tecniche, nessuna annotazione F0"),
}
FOLDER = {"vocadito": "vocadito", "ptdb": "PTDB-TUG", "vocalset": "VocalSet"}
F0_LABELS = ["< 100 Hz", "100-150", "150-200", "200-300", "300-450", "450-700", ">= 700"]
POS_LABELS = ["0-30 ms", "30-60 ms", "60-100 ms", "100-200 ms", ">= 200 ms"]
LEVEL_LABELS = ["< -40 dB", "-40..-30", "-30..-20", "-20..-10", ">= -10 dB"]


def sha_of(ds):
    p = analysis.ROOT / "Research" / "Datasets" / FOLDER[ds] / "SHA256SUMS.txt"
    return p.read_text().split()[0] if p.exists() else "?"


def per_hist_line(det, key):
    h = np.asarray(det.get(key, np.zeros(10)), dtype=float)
    return " ".join(f"{x / max(1.0, h.sum()):.2f}" for x in h)


def stage_report(args):
    import datetime
    import hashlib
    dsets = [d for d in args.only.split(",") if (analysis.WORK / d / "npz").exists()]
    acc = collect(dsets, workers=args.workers)
    exe_hash = hashlib.sha256(analysis.EXE.read_bytes()).hexdigest()
    offsets = {d: evaluate.offset_for(d) for d in dsets}
    align = json.loads(evaluate.ALIGN_JSON.read_text()) if evaluate.ALIGN_JSON.exists() else {}
    notes = (analysis.ROOT / "Research" / "Python" / "realbench" / "notes_it.md")
    W = []
    W.append("# Benchmark del pitch su registrazioni reali (generato)\n")
    W.append(f"Generato il {datetime.date.today().isoformat()} da `Research/Python/run_real_pitch_benchmark.py` "
             f"(analizzatore `Research/Tools/zygote_tune_render.exe --analyze`, SHA-256 `{exe_hash[:16]}...`, copia della build release). "
             "Ogni numero di questo documento proviene da quella esecuzione; nessun valore è stimato a mano.\n")
    W.append("## 1. Dati e licenze\n")
    W.append("| dataset | fonte | licenza | contenuto | file valutati | durata valutata | SHA-256 archivio |\n|---|---|---|---|---|---|---|")
    for d in dsets:
        recs = [r for r in acc.files if r["dataset"] == d]
        W.append(f"| {d} | {SOURCES[d][0]} | {SOURCES[d][1]} | {SOURCES[d][2]} | {len(recs)} | "
                 f"{sum(r['duration'] for r in recs) / 60:.1f} min | `{sha_of(d)[:16]}...` |")
    W.append("\nI file scaricati sono trattati come dati non fidati: nessun contenuto viene eseguito, gli script stanno fuori dalle "
             "cartelle dei dataset e Python gira in modalità isolata (`-I`). Download e verifica: `scripts/fetch_datasets.ps1`.\n")
    W.append("## 2. Metodo\n")
    W.append(open(analysis.ROOT / "Research" / "Python" / "realbench" / "method_it.md", encoding="utf-8").read()
             if (analysis.ROOT / "Research" / "Python" / "realbench" / "method_it.md").exists() else "(metodo: vedi lo script)\n")
    for d in ("vocadito", "ptdb"):
        if d in align:
            tab = align[d]["table"]
            W.append(f"\nAllineamento temporale del riferimento, {d} ({align[d]['files']} file): RPA aggregata al variare dello "
                     "spostamento dell'asse dei tempi del riferimento (ZVIA lag 0 / YIN rif. / NCCF). Offset scelto: "
                     f"**{1000 * align[d]['chosen_offset_s']:+.1f} ms**.\n")
            W.append("| spostamento | " + " | ".join(tab.keys()) + " |\n|---|" + "---|" * len(tab))
            for lab in ("ZVIA lag 0", "YIN (ref.)", "E2 NCCF"):
                W.append(f"| {lab} | " + " | ".join(f"{tab[k][lab]['RPA']:.3f}" for k in tab) + " |")
    W.append("\n## 3. Risultati per dataset\n")
    for d in ("vocadito", "ptdb"):
        if (d, "all", "all") not in acc.sys:
            continue
        W.append(f"### {DS_NAME[d]}\n\nTutti i frame (esclusi solo i primi/ultimi 50 ms), offset del riferimento {1000 * offsets[d]:+.1f} ms:\n")
        W.append(main_table(acc, d) + "\n")
        W.append("Stessa tabella escludendo i frame entro 30 ms da un bordo di voicing del riferimento (convenzione del benchmark sintetico):\n")
        W.append(main_table(acc, d, edge=True) + "\n")
        gk = "register" if d == "vocadito" else "gender"
        W.append(f"Per gruppo ({gk}; valori RPA / VR / VFA / tasso d'ottava):\n\n" + group_table(acc, d, gk) + "\n")
        if d == "ptdb":
            W.append("Per parlante (RPA / VR / VFA / tasso d'ottava; controllo del riferimento nella tabella successiva):\n\n"
                     + group_table(acc, d, "speaker") + "\n")
            W.append("Controllo del riferimento per parlante: frazione dei frame voiced del riferimento con F0 tra 99 e 101 Hz e frazione "
                     "dei frame voiced del riferimento acusticamente silenziosi (microfono oltre 40 dB sotto il 95° percentile dei frame voiced del file):\n\n"
                     + refq_table(acc, d, "speaker") + "\n")
            W.append("Variante **pulita**: senza la parlante F08 e senza i frame che il riferimento dichiara voiced mentre il microfono "
                     "è a oltre 40 dB sotto il 95° percentile dei frame voiced del file (silenzio acustico: artefatti del riferimento):\n\n"
                     + main_table(acc, d, "subset", "senza F08", variant="c_clean") + "\n")
    W.append("## 4. Dove sbaglia ZVIA\n")
    for d in ("vocadito", "ptdb"):
        if (d, "all", "all") not in acc.det:
            continue
        det0 = acc.det[(d, "all", "all")].get("ZVIA lag 0", {})
        W.append(f"### {DS_NAME[d]}\n\nDestino dei frame voiced del riferimento (frazioni) e falsi allarmi:\n\n" + decomposition_table(acc, d) + "\n")
        W.append(f"Errori d'ottava di ZVIA lag 0: {int(det0.get('oct_up', 0))} verso l'alto (armonica), {int(det0.get('oct_down', 0))} verso il basso (subarmonica).\n")
        W.append("Per F0 del riferimento (frazioni corretti / mancati / ottava / altro):\n\n" + binned_table(acc, d, "f0", F0_LABELS) + "\n")
        W.append("Per distanza dall'attacco del segmento voiced del riferimento:\n\n" + binned_table(acc, d, "onset", POS_LABELS) + "\n")
        W.append("Per distanza dalla fine del segmento voiced (rilascio):\n\n" + binned_table(acc, d, "release", POS_LABELS) + "\n")
        W.append("Per livello del frame rispetto al 95° percentile dei frame voiced del file (solo ZVIA lag 0):\n\n"
                 + binned_table(acc, d, "level", LEVEL_LABELS, systems=("ZVIA lag 0",)) + "\n")
        W.append("Distribuzione della periodicità (1 - CMNDF minima, 10 classi da 0 a 1) di ZVIA lag 0: frame voiced mancati `"
                 + per_hist_line(det0, "per_miss") + "`; frame voiced rilevati `" + per_hist_line(det0, "per_hit")
                 + "`; falsi allarmi `" + per_hist_line(det0, "per_fa") + "`; unvoiced rifiutati `" + per_hist_line(det0, "per_cr") + "`.\n")
        W.append("File peggiori per ZVIA lag 0:\n\n" + worst_files(acc, d) + "\n")
        W.append("Esempi concreti (segmenti di errore più lunghi, >= 20 ms consecutivi):\n\n" + examples_table(acc, d) + "\n")
        W.append("Spettro dei segmenti d'errore di pitch più lunghi (chi ha ragione, il riferimento o il tracker?):\n\n" + spectral_evidence_table(acc, d) + "\n")
    if acc.free:
        W.append("## 5. VocalSet: statistiche senza riferimento\n\n**Nessuna annotazione F0**: queste cifre descrivono il comportamento "
                 "(voicing, salti d'ottava tra frame consecutivi, confidenza, accordo con YIN), non l'accuratezza.\n")
        for gk in ("technique", "voice", "context"):
            W.append(free_table(acc, gk) + "\n")
        W.append("File con più salti d'ottava (ZVIA lag 0):\n\n" + free_worst(acc) + "\n")
    cmp_md = analysis.WORK / "compare.md"
    if cmp_md.exists():
        W.append("## 5b. ZVIA prima e dopo il commit f987cf8\n")
        W.append(f"Analizzatore precedente SHA-256 `33ced62a...`, attuale `{exe_hash[:8]}...`; le sezioni 3-5 usano l'attuale.\n")
        W.append(cmp_md.read_text(encoding="utf-8"))
    W.append("## 6. Analisi dei guasti e proposte DSP\n")
    W.append(notes.read_text(encoding="utf-8") if notes.exists() else "(da scrivere dopo l'esecuzione)\n")
    out = REPORTS / "REAL_PITCH_BENCHMARK.md"
    out.write_text("\n".join(W) + "\n", encoding="utf-8")
    summ = summary_json(acc, offsets, exe_hash)
    cmp_js = analysis.WORK / "compare.json"
    if cmp_js.exists():
        summ["zvia_before_after_f987cf8"] = {"before_sha256_prefix": "33ced62a", **json.loads(cmp_js.read_text(encoding="utf-8"))}
    (REPORTS / "real_pitch_summary.json").write_text(json.dumps(summ, indent=1), encoding="utf-8")
    print(f"report written to {out}", flush=True)


def partial_levels(ex, mults=(0.5, 1.0, 1.5, 2.0, 3.0)):
    """Spectrum of an error segment (Hann window over the whole segment): level in dB, relative to the
    strongest partial below 2 kHz, at multiples of the reference F0. Reads the WAV only (data)."""
    x, fs = analysis.read_mono(analysis.datasets.DATA / ex["wav"])
    seg = x[int(ex["t0"] * fs): int(ex["t1"] * fs) + 1]
    if len(seg) < 64 or ex["ref_hz"] <= 0:
        return None
    n = 1 << 15
    mag = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), n))
    f = np.arange(len(mag)) * fs / n
    top = mag[f < 2000].max() + 1e-12
    out = {}
    for m in mults:
        i = int(round(ex["ref_hz"] * m * n / fs))
        out[m] = float(20 * np.log10(mag[max(0, i - 3): i + 4].max() / top + 1e-12))
    return out


def spectral_evidence_table(acc, ds, n=6):
    ex = [e for e in acc.examples if e["dataset"] == ds and e["cat"] in ("octave", "other")]
    ex.sort(key=lambda e: e["t1"] - e["t0"], reverse=True)
    lines = ["| file | intervallo (s) | rif. (Hz) | ZVIA (Hz) | livello a 0.5 / 1 / 1.5 / 2 / 3 x rif. (dB rispetto alla parziale più forte) |",
             "|---|---|---|---|---|"]
    for e in ex[:n]:
        lv = partial_levels(e)
        if lv:
            lines.append(f"| `{e['wav']}` | {e['t0']:.3f}-{e['t1']:.3f} | {e['ref_hz']:.1f} | {e['est_hz']:.1f} | "
                         + " / ".join(f"{lv[m]:.1f}" for m in sorted(lv)) + " |")
    return "\n".join(lines)


def refq_table(acc, ds, gk):
    vals = sorted({k[2] for k in acc.refq if k[0] == ds and k[1] == gk})
    lines = [f"| {gk} | frame voiced (rif.) | F0 rif. 99-101 Hz | voiced ma silenziosi |", "|---|---|---|---|"]
    for v in vals:
        q = acc.refq[(ds, gk, v)]
        lines.append(f"| {v} | {q['ref_v']} | {q['ref_99_101'] / max(1, q['ref_v']):.3f} | {q['silent'] / max(1, q['valid_ref_v']):.3f} |")
    return "\n".join(lines)