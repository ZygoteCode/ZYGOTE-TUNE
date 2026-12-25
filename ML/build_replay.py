"""The exams as the plug-in would set them: what the C++ planner told and asked the network on real voices and whole songs.

    .venv\\Scripts\\python.exe -I ML\\build_replay.py renderer.exe[sets] [modes]        -> ML/data/replay-<set>-<mode>.npz

The planner runs on the pitch tracks of two benchmarks (the 91 recorded melodies sung badly of run_rescue_benchmark.py, the
18 whole songs of run_song_benchmark.py, which must have been made before), and of 78 recordings of 39 people who sing two whole songs as they
can (build_people.py), and writes every stretch it told the network and
every moment it asked (--plan with rescueMemory=1). Each question gets the note that was meant at that time. A network is then
examined in Python on exactly the questions it will meet, without having to be in C++ first.
"""
from __future__ import annotations

import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
REAL = ROOT / "Research" / "Signals" / "generated" / "real" / "rescue"
SONGS = ROOT / "Research" / "Signals" / "generated" / "songs"
PEOPLE = ROOT / "Research" / "Signals" / "generated" / "people"
WORK = ROOT / "Research" / "Signals" / "generated" / "replay"
AHEAD = {"live": 0, "standard": 8, "live-free": 0, "standard-free": 8}                  # free: nobody set a key (Chromatic)
SETS = {"voices": ("in tune", "always off", "squeezed", "unsteady", "poor", "hopeless"), "songs": ("trained", "flat", "narrow", "amateur", "poor", "lost"),
        "people": ("major", "minor")}
MOST = 12          # questions kept for each place, spread over the time it was sung
MAJOR, MINOR = [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]


def groups(name, singer, mode):
    """Folders of tracks in one key: folder with .trk files, root, minor, where the truth is."""
    if name == "songs":
        for d in sorted((SONGS / singer).iterdir()):
            root, minor = map(int, d.name.split("_"))
            yield d, root, minor, d
        return
    if name == "people":
        for d in sorted(PEOPLE.glob(f"*_{SETS[name].index(singer)}")):
            yield d, *map(int, d.name.split("_")), d
        return
    keys = {}
    for f in sorted((REAL / f"{singer}_{mode.split('-')[0]}").glob("*.trk")):
        z = np.load(REAL / "truth" / f"{f.stem}.npz")
        keys.setdefault((int(z["root"]), int(z["minor"])), []).append(f)
    for (root, minor), files in keys.items():
        d = WORK / "in" / f"{singer}_{mode}_{root}_{minor}"
        shutil.rmtree(d, ignore_errors=True)
        d.mkdir(parents=True)
        for f in files:
            shutil.copy(f, d / f.name)
        yield d, root, minor, REAL / "truth"


def play(exe, name, singer, mode):
    rows, free = [], mode.endswith("free")
    for d, root, minor, truth in groups(name, singer, mode):
        if free:
            root = 0
        out = WORK / "out" / f"{name}_{singer}_{mode}_{d.name}"
        shutil.rmtree(out, ignore_errors=True)
        subprocess.run([exe, "--plan", str(d), str(out), "--lookahead", str(AHEAD[mode]), "--set", "retune=15", "--set", f"key={root}", "--set", f"scale={0 if free else 1 + minor}",
                        "--set", "rescue=1", "--set", "rescueMemory=1"], check=True, capture_output=True)
        for f in sorted(out.glob("*.str")):
            told = np.fromfile(f, np.float32).reshape(-1, 5)
            looks = np.fromfile(f.with_suffix(".look"), np.float32).reshape(-1, 6)
            z = np.load(truth / f"{f.stem}.npz")
            meant = np.full(len(looks), -1)
            for s, e, n in zip(z["start"], z["end"], z["note"]):
                meant[(looks[:, 1] >= s + 0.03) & (looks[:, 1] <= e)] = n
            low = root + 12 * ((int(np.floor(told[:, 1].min() / 100)) - root) // 12 - 1)   # the lowest tonic of the network's rows
            J = len(told) + 1
            label, heard, seconds, rested, weight, gap = np.full((J, MOST), -1), np.zeros((J, MOST)), np.ones((J, MOST)), np.ones((J, MOST)), np.zeros((J, MOST)), np.r_[told[:, 3], 1.0]
            for j in range(J):
                k = np.flatnonzero((looks[:, 0] == j) & (meant >= 0))
                if j == J - 1 and (looks[:, 0] == j).any():
                    gap[j] = looks[looks[:, 0] == j][-1, 4]
                if len(k):
                    p = k[np.unique(np.linspace(0, len(k) - 1, min(len(k), MOST)).round().astype(int))]
                    m = len(p)
                    label[j, :m], heard[j, :m], seconds[j, :m], rested[j, :m], weight[j, :m] = meant[p] - low, looks[p, 2] / 100 - low, looks[p, 3], looks[p, 5], 0.01 * len(k) / m
            rows.append(dict(y=np.r_[told[:, 1] / 100 - low, 0], dur=np.r_[told[:, 2], 0], steady=np.r_[told[:, 4], 0], gap=gap, label=label, heard=heard, seconds=seconds, rested=rested, weight=weight,
                             minor=minor and not free, free=free, singer=SETS[name].index(singer), file=f.stem))
    return rows


def main():
    exe = str(Path(sys.argv[1]).resolve())
    only = [a for a in sys.argv[2:] if a in SETS] or [n for n in SETS if n != "people" or PEOPLE.exists()]
    for name, singers in ((n, SETS[n]) for n in only):
        for mode in [a for a in sys.argv[2:] if a in AHEAD] or AHEAD:
            with ThreadPoolExecutor(3) as pool:
                rows = [r for part in pool.map(lambda s: play(exe, name, s, mode), singers) for r in part]
            J = max(len(r["y"]) for r in rows)
            pack = lambda k, fill, t: np.stack([np.concatenate([r[k], np.full((J - len(r[k]),) + np.shape(r[k])[1:], fill)]) for r in rows]).astype(t)
            mask = np.zeros((len(rows), 12), bool)
            for i, r in enumerate(rows):
                mask[i, slice(None) if r["free"] else MINOR if r["minor"] else MAJOR] = True
            path = ROOT / "ML" / "data" / f"replay-{name}-{mode}.npz"
            np.savez_compressed(path, y=pack("y", 0, np.float32), dur=pack("dur", 0, np.float32), steady=pack("steady", 0, np.float32), gap=pack("gap", 0, np.float32), count=np.array([len(r["y"]) - 1 for r in rows]),
                                label=pack("label", -1, np.int64), heard=pack("heard", 0, np.float32), seconds=pack("seconds", 1, np.float32), rested=pack("rested", 1, np.float32), weight=pack("weight", 0, np.float32),
                                mask=mask, minor=np.array([bool(r["minor"]) for r in rows]), singer=np.array([r["singer"] for r in rows]), names=np.array(singers), song=np.array([r["file"] for r in rows]))
            print(path.name, len(rows), "performances,", int(sum(len(r["y"]) - 1 for r in rows)), "stretches told,", int(sum((r["weight"] > 0).sum() for r in rows)), "questions", flush=True)


if __name__ == "__main__":
    main()
