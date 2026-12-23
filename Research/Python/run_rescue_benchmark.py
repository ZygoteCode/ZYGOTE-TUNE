"""Does the target match the melody that was MEANT? Off-key singers made from real ones whose melody is known.

There is no free corpus of off-key singing with the intended melody annotated, so real recordings (vocadito songs,
VocalSet scales, arpeggios and arias) are analysed, moved in tune and then sung badly: a constant offset, squeezed
intervals, an error per note, a slow wander inside the notes, a drift over the take. The original notes are the truth,
the key is the one that fits them best. Real in the voice, simulated in the errors: good for comparing methods, not for
promising a result on a person.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_rescue_benchmark.py [--modes live,standard,high] [--workers 6]
        renderer.exe ["renderer.exe::rescue=1" "renderer.exe::rescue=1 rescueGuide=1" ...]

The first run analyses the recordings with the LAST renderer given and caches the tracks (Research/Signals/generated/real/rescue,
gitignored; --fresh to redo it); the planner alone is then run on them
(--plan), a few seconds for each configuration. With rescueGuide=1 the guide is the same melody sung in tune, up to 40 ms early
or late and possibly an octave away. model=<file.ztn> gives the planner a network (with rescueMemory=1).

Columns, for every kind of singer: share of the sung time spent on the note that was meant, share of time more than two semitones
away from it, changes of target inside a note per second.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.ndimage import uniform_filter1d

sys.path.insert(0, str(Path(__file__).resolve().parent))
from realbench import analysis, datasets  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
WORK = analysis.WORK / "rescue"
HOP = 0.0025
MODES = {"live": (["--lag", "0", "--track", "live"], 0), "standard": (["--lag", "4"], 8), "high": (["--lag", "8"], 40)}
COLUMNS = ["time_s", "voiced", "f0_hz", "cents", "confidence", "voicing", "periodicity", "level_db", "voice_state"]
PIECES = ("scales", "arpeggios", "row", "caro", "dona")
# offset (cents), interval factor, error per note (sd), wander inside the notes (rms), drift over the take
SINGERS = {"in tune": (0, 1.0, 0, 0, 0), "always off": (70, 1.0, 25, 10, 10), "squeezed": (25, 0.75, 25, 10, 10),
           "unsteady": (25, 0.95, 75, 35, 20), "poor": (60, 0.8, 60, 30, 30), "hopeless": (95, 0.7, 105, 50, 50)}
MAJOR, MINOR = [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]
PROFILE = ([6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88],   # Krumhansl & Kessler 1982
           [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17])
GROUPS = 6


def notes_of(a):
    """(start, end, centre) of the steady notes of a centred track (offline, zero-phase smoothing)."""
    t, v, c = a[:, 0], (a[:, 1] > 0.5) & (a[:, 4] > 0.4), a[:, 3].astype(float)
    res, i, n = [], 0, len(t)
    while i < n:
        j = i
        while j < n and v[j] and (j == i or abs(c[j] - c[j - 1]) < 100):
            j += 1
        if j - i >= 60:
            m = uniform_filter1d(uniform_filter1d(c[i:j], 71, mode="nearest"), 15, mode="nearest")
            flat, k = np.abs(np.gradient(m)) / HOP < 260, 0
            while k < j - i:
                e = k
                while e < j - i and flat[e] and abs(m[e] - m[k]) < 80:
                    e += 1
                if e - k >= 48:
                    res.append((t[i + k], t[i + e - 1], float(np.mean(m[k:e]))))
                k = max(e, k + 1)
        i = max(j, i + 1)
    return res


def key_of(notes, durations):
    """The major or minor key whose scale holds (nearly) all the notes and whose profile fits them best."""
    h = np.zeros(12)
    np.add.at(h, notes % 12, durations)
    keys = [(r, m) for r in range(12) for m in (0, 1)]
    inside = {k: sum(h[(k[0] + s) % 12] for s in (MINOR if k[1] else MAJOR)) for k in keys}
    top = max(inside.values())
    if top < 0.9 * h.sum():
        return None
    fits = [k for k in keys if inside[k] >= top - 0.02 * h.sum()]
    return max(fits, key=lambda k: np.corrcoef(np.roll(PROFILE[k[1]], k[0]), h)[0, 1] + (0.15 if notes[-1] % 12 == k[0] else 0.0))


def make(job):
    """One recording -> its melody and its badly sung versions, for every mode."""
    exe, uid, wav, lo, hi, seconds = job
    x, fs = analysis.read_mono(wav)
    tmp = WORK / f"{uid}.wav"
    wavfile.write(str(tmp), int(fs), x[: int(seconds * fs)].astype(np.float32))
    tracks = {}
    for mode, (args, _) in MODES.items():
        csv = WORK / f"{uid}.{mode}.csv"
        subprocess.run([exe, "--analyze", str(tmp), str(csv), "--min", str(lo), "--max", str(hi)] + args, check=True, capture_output=True)
        with open(csv, encoding="utf-8") as f:
            head = f.readline().strip().split(",")
        tracks[mode] = np.loadtxt(csv, delimiter=",", skiprows=1, usecols=[head.index(c) for c in COLUMNS], dtype=np.float32)
        csv.unlink()
    tmp.unlink()
    notes = notes_of(tracks["standard"])
    if len(notes) < 7:
        return 0
    c, d = np.array([n[2] for n in notes]), np.array([n[1] - n[0] for n in notes])
    tuning = np.angle(np.sum(d * np.exp(2j * np.pi * c / 100))) / (2 * np.pi) * 100
    tuned = np.round((c - tuning) / 100).astype(int)
    key = key_of(tuned, d)
    if key is None:
        return 0
    seed = zlib.crc32(uid.encode())
    rng = np.random.default_rng(seed)
    error, sign, mean = rng.standard_normal(len(notes)), rng.choice([-1, 1]), np.average(c - tuning, weights=d)
    np.savez(WORK / "truth" / f"{uid}.npz", start=[n[0] for n in notes], end=[n[1] for n in notes], note=tuned, root=key[0], minor=key[1])
    border = [0.5 * (notes[k][1] + notes[k + 1][0]) for k in range(len(notes) - 1)]
    for mode, a in tracks.items():
        t, x = a[:, 0].astype(float), a[:, 3].astype(float) - tuning
        w = np.cumsum(np.random.default_rng(seed + 1).standard_normal(len(t)))
        w = uniform_filter1d(w, 60) - uniform_filter1d(w, 400)
        w /= np.std(w) + 1e-9
        for name, (offset, factor, sd, wander, drift) in SINGERS.items():
            y = (mean + factor * (x - mean) + sign * offset * (0.6 + 0.2 * abs(error[0])) + uniform_filter1d(error[np.searchsorted(border, t)] * sd, 16)
                 + wander * w + drift * np.linspace(-1, 1, len(t)) * sign)
            b = a.copy()
            b[:, 3], b[:, 2] = y, np.where(a[:, 2] > 0, 8.1758 * 2 ** (y / 1200), 0)
            b.tofile(WORK / f"{name}_{mode}" / f"{uid}.trk")
            if name == "in tune":  # the guide: this one, early or late, possibly an octave away
                late, octave = int(seed % 33) - 16, [-12, 0, 0, 12][(seed >> 8) % 4]
                g = np.roll(b, late, axis=0)
                g[:, 0] = b[:, 0]
                g[:, 3] += 100 * octave
                g[:, 2] *= 2 ** (octave / 12)
                g.tofile(WORK / f"guide_{mode}" / f"{uid}.trk")
    return 1


def score(job):
    exe, settings, singer, mode, tag, group = job
    files = sorted((WORK / f"{singer}_{mode}").glob("*.trk"))[group::GROUPS]
    keys = {}
    for f in files:
        z = dict(np.load(WORK / "truth" / f"{f.stem}.npz"))
        keys.setdefault((int(z["root"]), int(z["minor"])), []).append((f, z))
    rows = []
    for (root, minor), items in keys.items():
        i, o = (WORK / "out" / f"{singer}_{mode}_{tag}_{group}_{root}_{minor}_{s}" for s in ("in", "out"))
        for p in (i, o):
            shutil.rmtree(p, ignore_errors=True)
        i.mkdir(parents=True)
        for f, _ in items:
            shutil.copy(f, i / f.name)
        guide = ["--guide", str(WORK / f"guide_{mode}")] if "rescueGuide=1" in settings else []
        guide += [a for s in settings.split() if s.startswith("model=") for a in ("--model", s[6:])]
        subprocess.run([exe, "--plan", str(i), str(o), "--lookahead", str(MODES[mode][1])] + guide
                       + [a for s in ["retune=15", f"key={root}", f"scale={1 + minor}"] + [s for s in settings.split() if not s.startswith("model=")]
                          for a in ("--set", s)], check=True, capture_output=True)
        for f, z in items:
            b = np.fromfile(o / f"{f.stem}.f32", dtype=np.float32).reshape(-1, 8).astype(float)
            t, v, target = b[:, 0], b[:, 1] > 0.5, b[:, 4]
            good = far = total = flips = 0
            for s, e, n in zip(z["start"], z["end"], z["note"]):
                k = np.round(target[(t >= s + 0.03) & (t <= e) & v] / 100).astype(int)
                total += len(k)
                good += int(np.sum(k == n))
                far += int(np.sum(np.abs(k - n) > 2))
                flips += int(np.sum(np.diff(k) != 0))
            rows.append((good, far, flips, total))
        shutil.rmtree(i)
        shutil.rmtree(o)
    return singer, mode, tag, rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exes", nargs="+")
    ap.add_argument("--modes", default="standard")
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--fresh", action="store_true", help="analyse the recordings again")
    a = ap.parse_args()
    exes = [(str(Path(e.partition("::")[0]).resolve()), e.partition("::")[2]) for e in a.exes]
    if a.fresh or not (WORK / "ready").exists():
        shutil.rmtree(WORK, ignore_errors=True)
        for d in ["truth", "out"] + [f"{s}_{m}" for m in MODES for s in list(SINGERS) + ["guide"]]:
            (WORK / d).mkdir(parents=True, exist_ok=True)
        jobs = [(exes[-1][0], i.uid, i.wav, *i.rng, 20.0) for i in datasets.vocadito_items()]
        jobs += [(exes[-1][0], i.uid, i.wav, *i.rng, 12.0) for i in datasets.vocalset_items(True) if any(p in i.uid for p in PIECES) and "vibrato" in i.uid]
        jobs = list({j[1]: j for j in jobs}.values())  # one recording for each name
        with ProcessPoolExecutor(max_workers=a.workers) as pool:
            print(sum(pool.map(make, jobs, chunksize=2)), "melodies from", len(jobs), "recordings")
        (WORK / "ready").touch()
    modes = a.modes.split(",")
    jobs = [(exe, s, singer, m, k, g) for m in modes for k, (exe, s) in enumerate(exes) for singer in SINGERS for g in range(GROUPS)]
    res = {}
    with ProcessPoolExecutor(max_workers=a.workers) as pool:
        for singer, mode, tag, rows in pool.map(score, jobs, chunksize=2):
            res.setdefault((mode, tag, singer), []).extend(rows)
    for m in modes:
        print(f"{m}: right note / more than two semitones away / changes inside a note per second")
        for k, (exe, s) in enumerate(exes):
            text = f"  {Path(exe).stem.replace('zygote_tune_render', '').strip('_') or 'current':8s} {s:26s}"
            for singer in SINGERS:
                r = np.array(res[(m, k, singer)], dtype=float).sum(axis=0)
                text += f" | {singer} {r[0] / r[3]:.3f} / {r[1] / r[3]:.3f} / {r[2] / (r[3] * HOP):4.2f}"
            print(text)


if __name__ == "__main__":
    main()
