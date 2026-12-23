"""Whole songs in the real planner: does it know which note was meant when the phrases come back?

18 traditional tunes in the public domain (ML/zt_ml/tunes.py, never used in training) with all their verses, sung by six kinds
of people. The pitch contour is drawn, not recorded: glides between tied notes, scoops after a breath, vibrato on long
notes, jitter, a slow wander, consonants, dips between syllables. The planner of the plug-in runs on it as in a session
(--plan). Good for comparing methods on long songs; the 91 recorded melodies of run_rescue_benchmark.py are short.

    .venv\\Scripts\\python.exe -I Research\\Python\\run_song_benchmark.py [--mode standard] [--copies 1] [--workers 4]
        renderer.exe ["renderer.exe::rescue=1" "renderer.exe::rescue=1 rescueMemory=1 model=<file.ztn>" ...]

Columns, for every kind of singer: share of the sung time on the note that was meant (all of the song / from the second
verse on), changes of target inside a note per second.
"""
from __future__ import annotations

import argparse
import ast
import os
import re
import shutil
import subprocess
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.ndimage import uniform_filter1d

ROOT = Path(__file__).resolve().parents[2]
WORK = ROOT / "Research" / "Signals" / "generated" / "songs"
HOP = 0.0025
LOOKAHEAD = {"live": 0, "standard": 8, "high": 40}
# offset, intervals, error of a note, share of the error that comes back with the phrase (semitones), as in evaluate_intent.py
PEOPLE = {"trained": (0.0, 1.0, 0.12, 0.3), "flat": (-0.55, 1.0, 0.25, 0.3), "narrow": (0.2, 0.8, 0.25, 0.3), "amateur": (-0.25, 0.95, 0.40, 0.4),
          "poor": (-0.5, 0.88, 0.60, 0.4), "lost": (0.7, 0.8, 0.95, 0.4)}
NAMES = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}


def tunes():
    """The table of ML/zt_ml/tunes.py, read without importing it (it needs PyTorch)."""
    tree = ast.parse((ROOT / "ML" / "zt_ml" / "tunes.py").read_text(encoding="utf-8"))
    return next(ast.literal_eval(n.value) for n in tree.body if isinstance(n, ast.Assign) and getattr(n.targets[0], "id", "") == "TUNES")


def parse(text):
    while (m := re.search(r"\|:(.*?):\|", text)):
        text = text[:m.start()] + m.group(1) + m.group(1) + text[m.end():]
    out, beats = [], 1.0
    for word in text.split():
        name, sharp, high, low, length = re.fullmatch(r"([a-g])(#?)('*)(,*)([\d.]*)", word).groups()
        beats = float(length) if length else beats
        out.append((NAMES[name] + len(sharp) + 12 * (len(high) - len(low)), beats))
    return out


def smooth(x):
    x = np.clip(x, 0, 1)
    return x * x * (3 - 2 * x)


def sing(tune, person, seed):
    """Frames of a .trk file, and start, end, note, verse of what was meant."""
    minor, beat, verses, text = tune
    rng = np.random.default_rng(seed)
    one = parse(text)
    note = np.array([p for p, _ in one] * verses) + 57 + 3 * int(rng.integers(0, 3))
    beats, place = np.array([b for _, b in one] * verses) * beat, np.tile(np.arange(len(one)), verses)
    root = (int(note[0] - (one[0][0])) + (9 if minor else 0)) % 12
    offset, squeeze, error, habit = PEOPLE[person]
    J, offset = len(note), offset * (1 if rng.random() < 0.7 else -1)
    mean = np.average(note, weights=beats)
    e = np.sqrt(1 - habit) * rng.standard_t(5, J) + np.sqrt(habit) * rng.standard_normal(len(one))[place]
    for j in range(1, J):
        e[j] = 0.25 * e[j - 1] + np.sqrt(1 - 0.0625) * e[j]
    sung = mean + squeeze * (note - mean) + offset + error * e + 0.02 * np.cumsum(rng.standard_normal(J))
    start = 0.3 + np.concatenate([[0], np.cumsum(beats)[:-1]])
    n = int((start[-1] + beats[-1] + 0.4) / HOP)
    t = np.arange(n) * HOP
    pitch, voiced, level = np.zeros(n), np.zeros(n, bool), np.full(n, -90.0)
    ends = []
    for j in range(J):
        long = beats[j] >= 2 * beat
        gap = 0.25 if long else rng.uniform(0.03, 0.08) if rng.random() < 0.55 else 0.0   # a breath, a consonant or nothing
        a, b = start[j], start[j] + beats[j] - gap
        i = (t >= a) & (t < b)
        s = t[i] - a
        p = np.full(s.shape, sung[j])
        if j and ends[-1] >= a - 1e-6:                                            # tied: a glide that began a little before
            glide = rng.uniform(0.05, 0.11)
            p += (sung[j - 1] - sung[j]) * (1 - smooth(s / glide))
        else:
            p -= rng.uniform(0.2, 1.2) * np.exp(-s / rng.uniform(0.02, 0.045))
        if beats[j] > 0.55:
            p += rng.uniform(0.2, 0.55) * smooth((s - 0.25) / 0.3) * np.sin(2 * np.pi * rng.uniform(5.0, 6.2) * s)
        pitch[i], voiced[i] = p, True
        level[i] = -20 - 8 * np.exp(-s / 0.02) - (9 * np.exp(-((s - 0.0) / 0.02) ** 2) if rng.random() < 0.5 else 0)
        ends.append(b)
    w = rng.standard_normal(n)
    slow = uniform_filter1d(w, 60) - uniform_filter1d(w, 400)
    pitch += 0.30 * error * slow / slow.std() + 0.05 * uniform_filter1d(rng.standard_normal(n), 5) * np.sqrt(5)
    cents = 100 * pitch
    rows = np.stack([t, voiced, np.where(voiced, 8.1758 * 2 ** (cents / 1200), 0), np.where(voiced, cents, 0), np.where(voiced, 0.9, 0), np.where(voiced, 1, 0.05),
                     np.where(voiced, 0.95, 0.1), level, voiced], 1).astype(np.float32)
    return rows, dict(start=start, end=np.array(ends), note=note, verse=np.repeat(np.arange(verses), len(one)), root=root, minor=minor)


def make(job):
    k, person, copy = job
    name, tune = list(tunes().items())[k]
    rows, truth = sing(tune, person, 1000 * k + 10 * copy + list(PEOPLE).index(person))
    d = WORK / person / f"{truth['root']}_{truth['minor']}"
    d.mkdir(parents=True, exist_ok=True)
    rows.tofile(d / f"{k:02d}_{copy}.trk")
    np.savez(d / f"{k:02d}_{copy}.npz", **truth)


def score(job):
    exe, settings, person, mode, tag, folder = job
    root, minor = folder.name.split("_")
    out = WORK / "out" / f"{os.getpid()}_{tag}_{person}_{folder.name}"
    shutil.rmtree(out, ignore_errors=True)
    words = settings.split()
    take = "take=1" in words                                                     # the studio: the take read again when it is over
    args = [a for s in words if s.startswith("model=") for a in ("--model", s[6:])] + (["--take", "1"] if take else [])
    args += [a for s in ["retune=15", f"key={root}", f"scale={1 + int(minor)}"] + [s for s in words if not s.startswith(("model=", "take="))] for a in ("--set", s)]
    subprocess.run([exe, "--plan", str(folder), str(out), "--lookahead", str(LOOKAHEAD[mode])] + args, check=True, capture_output=True)
    good = total = late = later = flips = 0
    for f in folder.glob("*.npz"):
        z = np.load(f)
        b = np.fromfile(out / f"{f.stem}.f32", dtype=np.float32).reshape(-1, 8)
        t, v, target = b[:, 0], b[:, 1] > 0.5, b[:, 4]
        if take:                                                                 # the note of the stretch every frame is in
            r = np.fromfile(out / f"{f.stem}.take", dtype=np.float32).reshape(-1, 4).astype(float)
            end = r[:, 0].copy()
            for j in range(len(r) - 1, 0, -1):
                end[j - 1] = min(end[j - 1], end[j] - r[j, 1] - r[j, 2]) if r[j, 2] < 9.9 else end[j - 1]
            target = 100 * r[np.clip(np.searchsorted(end - r[:, 1], t, side="right") - 1, 0, None), 3]
        spans = [(np.round(target[(t >= s + 0.03) & (t <= e) & v] / 100).astype(int), n, r) for s, e, n, r in zip(z["start"], z["end"], z["note"], z["verse"])]
        # With no key set a song a semitone lower is the same song: what counts is that the whole of it stays in one key.
        up = max(range(-3, 4), key=lambda u: sum(int(np.sum(k == n + u)) for k, n, _ in spans)) if "scale=0" in words else 0
        for k, n, r in spans:
            n = n + up
            right = int(np.sum(k == n))
            good, total, flips = good + right, total + len(k), flips + int(np.sum(np.diff(k) != 0))
            if r:
                late, later = late + right, later + len(k)
    shutil.rmtree(out)
    return tag, person, np.array([good, total, late, later, flips], dtype=float)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exes", nargs="+")
    ap.add_argument("--mode", default="standard", choices=list(LOOKAHEAD))
    ap.add_argument("--copies", type=int, default=1)
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--fresh", action="store_true", help="draw the songs again")
    a = ap.parse_args()
    exes = [(str(Path(e.partition("::")[0]).resolve()), e.partition("::")[2]) for e in a.exes]
    ready = not a.fresh and len(list(WORK.glob("*/*/*.trk"))) == len(tunes()) * len(PEOPLE) * a.copies      # always the same songs
    if not ready:
        shutil.rmtree(WORK, ignore_errors=True)
        WORK.mkdir(parents=True)
    with ProcessPoolExecutor(max_workers=a.workers) as pool:
        if not ready:
            list(pool.map(make, [(k, p, c) for k in range(len(tunes())) for p in PEOPLE for c in range(a.copies)], chunksize=4))
        jobs = [(exe, s, p, a.mode, k, d) for k, (exe, s) in enumerate(exes) for p in PEOPLE for d in sorted((WORK / p).iterdir())]
        res = {}
        for tag, person, r in pool.map(score, jobs, chunksize=4):
            res[(tag, person)] = res.get((tag, person), 0) + r
    print(f"{a.mode}: right note, whole song / from the second verse on / changes inside a note per second")
    for k, (exe, s) in enumerate(exes):
        label = " ".join(w if not w.startswith("model=") else Path(w[6:]).stem for w in s.split()) or "as it is"
        print(f"  {label:44s}" + " | ".join(f"{p} {r[0] / r[1]:.3f} / {r[2] / r[3]:.3f} / {r[4] / (r[1] * HOP):.2f}" for p in PEOPLE for r in [res[(k, p)]]))


if __name__ == "__main__":
    main()
