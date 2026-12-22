"""Pitch correctors side by side: VST3 plug-ins rendered through the same host (zygote_tune_host) on the same real
recordings, measured with the same fixed analyser as run_real_output_benchmark.py (the 0.4.1 renderer, centred).

Internal research: which plug-ins are installed, and how they are set, is up to the machine it runs on; the results are
written to Research/Reports/generated/ (gitignored) and are not published.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_host_comparison.py [--every 1] [--workers 5] [--cases natural,hard,flat]
        [--plugins zygote,autotune,metatune,xpitch]

Cases (vocadito, first 15 s of each recording):
  natural  every plug-in as it opens, all twelve notes allowed
  hard     its fastest retune, all twelve notes allowed (ZYGOTE TUNE: Retune 0, Vibrato 0 %, Micro 0 %)
  flat     the recording moved 70 cents flat (ZYGOTE TUNE's Standard engine, formants kept), the plug-in set to the
           song's key: how much of the singing lands on the note that was meant
Columns:
  hard / natural: distance from the nearest semitone on steady frames (median, p90, share over 25 cents); natural also the
  note centres (each steady stretch: its mean) and how long a note takes to come within 15 cents of its semitone after
  it starts (median and p90, ms); vibrato kept (output / input extent on vibrato stretches); periodicity change and
  voiced frames lost (artefacts).
  flat: share of steady frames within 50 cents of the note meant (the annotation), and further than 150 cents from it.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy import signal
from scipy.io import wavfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import run_real_output_benchmark as out  # noqa: E402
from realbench import analysis, datasets, evaluate  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / "build" / "release" / "Tools" / "zygote_tune_host_artefacts" / "Release" / "zygote_tune_host.exe"
RENDER = ROOT / "Research" / "Tools" / "zygote_tune_render_quality.exe"
WORK = analysis.WORK / "hostcmp"
REPORT = ROOT / "Research" / "Reports" / "generated" / "host_comparison.txt"
VST3 = Path(r"C:\Program Files\Common Files\VST3")
SECONDS = 15.0
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
MAJOR, MINOR = [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]
PROFILE = ([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88],
           [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])
META_NOTES = ["C", "C#/Db", "D", "D#", "E", "F", "F#/Gb", "G", "G#/Ab", "A", "A#/Bb", "B"]


def settings(plugin, case, key):
    """Host arguments for one plug-in and case. key: (root, minor) or None."""
    root, minor = key if key else (0, 0)
    scale = MINOR if minor else MAJOR
    inside = {(root + s) % 12 for s in scale}
    if plugin == "zygote":
        a = {"hard": ["--set", "Retune Speed=0", "--set", "Vibrato=0", "--set", "Micro Variation=0"]}.get(case, [])
        if case == "flat":
            a += ["--set", f"Key={NAMES[root]}", "--set", "Scale=" + ("Natural Minor" if minor else "Major")]
        return a
    if plugin == "zygote_rescue":
        return ["--set", f"Key={NAMES[root]}", "--set", "Scale=" + ("Natural Minor" if minor else "Major"), "--set", "Rescue=On"]
    if plugin == "autotune":
        a = {"hard": ["--set", "Retune Speed=0"]}.get(case, [])
        if case == "flat":  # its Key takes no text: twelve steps, normalised
            a += ["--norm", f"Key={root / 11.0:.6f}", "--norm", "Scale=" + ("0.035714" if minor else "0")]  # Major 0, Minor 1 of 29
        return a
    if plugin == "metatune":
        a = {"hard": ["--set", "Speed=0"]}.get(case, [])
        if case == "flat":
            for n in range(12):
                a += ["--set", f"{META_NOTES[n]}=" + ("On" if n in inside else "Off")]
        return a
    if plugin == "xpitch":
        a = {"hard": ["--set", "Transition=0"]}.get(case, [])
        if case == "flat":
            a += ["--set", f"Key={NAMES[root]}", "--set", "Scale=" + ("Minor" if minor else "Major")]
        return a
    raise ValueError(plugin)


PLUGINS = {
    "zygote": ("ZYGOTE TUNE", ROOT / "build" / "release" / "Source" / "ZygoteTune_artefacts" / "Release" / "VST3" / "ZYGOTE TUNE.vst3"),
    "zygote_rescue": ("ZYGOTE TUNE + Rescue", ROOT / "build" / "release" / "Source" / "ZygoteTune_artefacts" / "Release" / "VST3" / "ZYGOTE TUNE.vst3"),
    "autotune": ("Auto-Tune Pro", VST3 / "Antares" / "Auto-Tune Pro.vst3"),
    "metatune": ("MetaTune", VST3 / "Slate Digital" / "MetaTune.vst3"),
    "xpitch": ("Xpitch", VST3 / "Nuro Audio" / "Xpitch.vst3"),
}


def key_of(cents, weights):
    notes = np.round(cents / 100.0).astype(int)
    h = np.zeros(12)
    np.add.at(h, notes % 12, weights)
    keys = [(r, m) for r in range(12) for m in (0, 1)]
    return max(keys, key=lambda k: np.corrcoef(np.roll(PROFILE[k[1]], k[0]), h)[0, 1])


def render(plugin, src, dst, args):
    # Some plug-ins hang while the host unloads them: the host says "rendered" once the file is complete, and that is
    # enough (a process left behind uses no processor time).
    log = Path(str(dst) + ".log")
    with open(log, "w") as f:
        proc = subprocess.Popen([str(HOST), "render", str(PLUGINS[plugin][1]), str(src), str(dst)] + args, stdout=f, stderr=subprocess.STDOUT)
        t0 = time.time()
        while proc.poll() is None and "rendered" not in log.read_text(errors="ignore") and time.time() - t0 < 600:
            time.sleep(0.2)
    text = log.read_text(errors="ignore")
    if "rendered" not in text:
        proc.kill()
        raise RuntimeError(f"{plugin}: {text.strip()[:200]}")
    try:
        proc.wait(timeout=15)  # the host ends itself once the file is written
    except subprocess.TimeoutExpired:
        pass
    y = wavfile.read(str(dst))[1].astype(np.float64)
    for f in (log, dst):  # a host that has not finished ending may still hold them
        try:
            f.unlink()
        except OSError:
            pass
    return y[:, 0] if y.ndim > 1 else y


def one(job):
    path, plugins, cases = job
    d = analysis.load(path)
    x, fs = analysis.read_mono(datasets.DATA / d["meta"]["wav"])
    lo, hi = d["meta"]["range"]
    x = x[: int(SECONDS * fs)].astype(np.float32)
    WORK.mkdir(parents=True, exist_ok=True)
    stem = f"{path.stem}.{os.getpid()}"
    wav = WORK / f"{stem}.wav"
    wavfile.write(str(wav), int(fs), x)
    a = out.track(wav, WORK / f"{stem}.in.csv", lo, hi)
    t = np.arange(0.1, len(x) / fs - 0.1, 0.0025)
    cin, vin, conf, per = out.at(a, "cents", t), out.at(a, "voiced", t) > 0.5, out.at(a, "confidence", t), out.at(a, "periodicity", t)
    ref = evaluate.metrics.truth_at(t, evaluate.grid(d, evaluate.offset_for("vocadito")), evaluate.FS_GRID)
    agree = np.abs(1200 * np.log2(np.maximum(out.at(a, "f0_hz", t), 1e-9) / np.maximum(ref, 1e-9))) < 50
    base = (ref > 0) & vin & (conf > 0.6) & agree
    sd = np.full(len(t), 1e9)
    for i in range(8, len(t) - 8):
        if base[i - 8:i + 9].all():
            sd[i] = np.std(cin[i - 8:i + 9])
    steady = sd < 15.0
    rc = 1200 * np.log2(np.maximum(ref, 1e-9) / 440.0) + 6900  # the annotation in cents (MIDI x 100)
    key = key_of(rc[ref > 0], np.ones(int((ref > 0).sum())))
    # note starts: a voiced stretch of the annotation that begins after 60 ms of silence or a jump of 80+ cents
    starts = [i for i in range(1, len(t)) if ref[i] > 0 and (ref[i - 1] <= 0 or abs(rc[i] - rc[i - 1]) > 80)]
    # vibrato stretches of the input: 0.4 s or more inside one note with a 4-8 Hz swing of 25 cents or more
    sos = signal.butter(2, (4.0, 8.0), "bandpass", fs=400, output="sos")
    res = {}
    flat_wav = None
    for case in cases:
        src = wav
        if case == "flat":
            if flat_wav is None:
                flat_wav = WORK / f"{stem}.flat.wav"
                subprocess.run([str(RENDER), str(wav), str(flat_wav), "--quality", "standard", "--min", str(lo), "--max", str(hi),
                                "--set", "strength=0", "--set", "transpose=-70", "--set", "limiter=0"], check=True, capture_output=True)
            src = flat_wav
        for plugin in plugins:
            if plugin == "zygote_rescue" and case != "flat":
                continue
            try:
                y = render(plugin, src, WORK / f"{stem}.{plugin}.{case}.wav", settings(plugin, case, key))
            except Exception as e:  # noqa: BLE001
                res[(plugin, case)] = {"error": str(e)}
                continue
            n = min(len(x), len(y))
            o = WORK / f"{stem}.o.wav"
            wavfile.write(str(o), int(fs), y[:n].astype(np.float32))
            b = out.track(o, WORK / f"{stem}.o.csv", lo, hi)
            o.unlink()
            vo, co, po = out.at(b, "voiced", t) > 0.5, out.at(b, "cents", t), out.at(b, "periodicity", t)
            r = {"lost": (int((base & ~vo).sum()), int(base.sum())), "period": (po - per)[steady & vo]}
            dev = np.abs((co + 50.0) % 100.0 - 50.0)
            r["steady"] = dev[steady & vo]
            if case == "natural":
                m, i = [], 0
                while i < len(t):
                    j = i
                    while j < len(t) and steady[j] and vo[j]:
                        j += 1
                    if j - i >= 60:
                        m.append(abs((np.mean(co[i:j]) + 50.0) % 100.0 - 50.0))
                    i = max(j, i + 1)
                r["notes"] = np.array(m)
                arr = []
                for s in starts:
                    target = 100 * np.round(rc[s] / 100.0)
                    k = s
                    while k < min(len(t), s + 120) and ref[k] > 0 and not (vo[k] and abs(co[k] - target) < 15.0):
                        k += 1
                    if k < len(t) and ref[k] > 0 and k < s + 120:
                        arr.append((k - s) * 2.5)
                r["arrive"] = np.array(arr)
                kept = []
                i = 0
                while i < len(t):
                    j = i
                    while j < len(t) and base[j] and abs(rc[j] - rc[i]) < 60:
                        j += 1
                    if j - i >= 160:
                        bi = signal.sosfiltfilt(sos, cin[i:j] - cin[i:j].mean())
                        if np.sqrt(2 * np.mean(bi ** 2)) >= 25 and vo[i:j].all():
                            bo = signal.sosfiltfilt(sos, co[i:j] - co[i:j].mean())
                            kept.append(np.sqrt(np.mean(bo ** 2) / np.mean(bi ** 2)))
                    i = max(j, i + 1)
                r["kept"] = np.array(kept)
            if case == "flat":
                meant = 100 * np.round(rc / 100.0)
                ok = steady & vo & (ref > 0)
                r["on"] = np.abs(co - meant)[ok]
            res[(plugin, case)] = r
    wav.unlink()
    if flat_wav is not None:
        flat_wav.unlink()
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--workers", type=int, default=5)
    ap.add_argument("--cases", default="natural,hard,flat")
    ap.add_argument("--plugins", default="zygote,zygote_rescue,autotune,metatune,xpitch")
    a = ap.parse_args()
    plugins = [p for p in a.plugins.split(",") if PLUGINS[p][1].exists()]
    cases = a.cases.split(",")
    files = sorted(p for p in (analysis.WORK / "vocadito" / "npz_33ced62a").glob("*.npz") if not p.name.endswith(".part.npz"))[:: a.every]
    with ProcessPoolExecutor(max_workers=a.workers) as pool:
        res = list(pool.map(one, [(f, plugins, cases) for f in files]))
    lines = [f"vocadito: {len(files)} recordings, first {SECONDS:.0f} s; host {HOST.name}"]
    for case in cases:
        lines.append(f"[{case}]")
        for p in plugins:
            if case != "flat" and p == "zygote_rescue":
                continue
            rs = [r[(p, case)] for r in res if (p, case) in r]
            errs = [r["error"] for r in rs if "error" in r]
            rs = [r for r in rs if "error" not in r]
            if not rs:
                lines.append(f"  {PLUGINS[p][0]:22s} failed: {errs[:1]}")
                continue
            cat = lambda k: np.concatenate([q[k] for q in rs])
            lost = np.sum([q["lost"] for q in rs], axis=0)
            s = cat("steady")
            txt = f"  {PLUGINS[p][0]:22s} steady: median {np.median(s):5.2f} p90 {np.percentile(s, 90):5.1f} >25 ct {np.mean(s > 25):.3f}"
            if case == "natural":
                m, ar, kp = cat("notes"), cat("arrive"), cat("kept")
                txt += (f" | centres median {np.median(m):5.2f} p90 {np.percentile(m, 90):5.1f} | onset to 15 ct median {np.median(ar):4.0f} p90 {np.percentile(ar, 90):4.0f} ms"
                        f" | vibrato kept {np.median(kp):.2f} ({len(kp)})")
            if case == "flat":
                on = cat("on")
                txt += f" | on the meant note {np.mean(on < 50):.3f}, >150 ct off {np.mean(on > 150):.3f}"
            txt += f" | periodicity {np.mean(cat('period')):+.4f} lost voicing {lost[0] / max(lost[1], 1):.4f}" + (f" ({len(errs)} failed)" if errs else "")
            lines.append(txt)
    print("\n".join(lines))
    REPORT.parent.mkdir(parents=True, exist_ok=True)
    REPORT.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
