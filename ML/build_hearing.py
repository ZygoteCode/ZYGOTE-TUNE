"""What the planner makes of real voices, note by note, for the simulator (zt_ml/hearing.py) to copy: ML/data/hearing.npz.

    .venv\\Scripts\\python.exe -I ML\\build_hearing.py renderer.exe

Twenty songs of vocadito (Bittner et al. 2021, CC BY 4.0) that are in none of the exams, with the notes written by two
musicians. The C++ planner reads each of them in its own key and in none, sung as it is and up to 90 cents higher or lower, in Live and in Standard; it writes
every stretch it told the network and every moment it asked (--plan with rescueMemory=1). For every note we keep the stretch
that carried it (a "main") and, between two of them, the scraps the network was told on the way ("edges"): lengths, how much of
them rested, pitch relative to the two notes, and the pitch heard so far at eight moments, with the note sung at that moment.
"""
from __future__ import annotations

import importlib.util
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Research" / "Python"))
from realbench import analysis, datasets  # noqa: E402

NOTES = ROOT / "Research" / "Datasets" / "vocadito" / "extracted" / "Annotations" / "Notes"
EXAM = ROOT / "Research" / "Signals" / "generated" / "real" / "rescue" / "truth"
WORK = ROOT / "Research" / "Signals" / "generated" / "hearing"
SHIFTS = (-87.5, -62.5, -37.5, -12.5, 12.5, 37.5, 62.5, 87.5)                    # cents
LOOKS, SCRAPS, NONE = 8, 3, 9
ARRIVING = 0.03                                                                  # seconds in which nobody can say which of two notes is sung, as in the exams
COLUMNS = ["time_s", "voiced", "f0_hz", "cents", "confidence", "voicing", "periodicity", "level_db", "voice_state"]
ANALYSIS = {"live": ["--lag", "0", "--track", "live"], "standard": ["--lag", "4"]}
SCALES = ([0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], list(range(12)))        # the third: nobody set a key


def analyse(job):
    """The pitch track the plug-in makes of a recording (--analyze), in the columns --plan reads."""
    from scipy.io import wavfile
    exe, item, mode, track = job
    if track.exists():
        return
    x, rate = analysis.read_mono(item.wav)
    wav, csv = track.with_suffix(".wav"), track.with_suffix(".csv")
    wavfile.write(str(wav), int(rate), x.astype(np.float32))
    subprocess.run([exe, "--analyze", str(wav), str(csv), "--min", str(item.rng[0]), "--max", str(item.rng[1])] + ANALYSIS[mode], check=True, capture_output=True)
    names = csv.open(encoding="utf-8").readline().strip().split(",")
    np.loadtxt(csv, delimiter=",", skiprows=1, usecols=[names.index(k) for k in COLUMNS], dtype=np.float32).tofile(track)
    wav.unlink()
    csv.unlink()


def degrees():
    s = importlib.util.spec_from_file_location("steps", ROOT / "ML" / "zt_ml" / "steps.py")
    m = importlib.util.module_from_spec(s)
    s.loader.exec_module(m)
    return np.log(np.array(m.DEGREES) + 0.004)


def written(song, who):
    z = np.loadtxt(NOTES / f"{song}_notes{who}.csv", delimiter=",", ndmin=2)
    return z[:, 0], z[:, 0] + z[:, 2], 12 * np.log2(z[:, 1] / 440) + 69


def key_of(song, table):
    """root (0 = C), minor and tuning of the singer, from the notes the musicians wrote."""
    n = np.concatenate([written(song, w)[2] for w in ("A1", "A2")])
    tune = np.angle(np.exp(2j * np.pi * n).mean()) / (2 * np.pi)
    score = [[table[m, (np.round(n - tune).astype(int) - r) % 12].sum() for r in range(12)] for m in (0, 1)]
    m, r = np.unravel_index(np.argmax(score), (2, 12))
    return int(r), int(m), tune


def plan(exe, folder, out, ahead, root, minor):
    done = out / "done"                                                           # by this very program
    if not done.exists() or done.stat().st_mtime < Path(exe).stat().st_mtime:
        shutil.rmtree(out, ignore_errors=True)
        subprocess.run([exe, "--plan", str(folder), str(out), "--lookahead", str(ahead), "--set", f"key={root}", "--set", f"scale={(1, 2, 0)[minor]}", "--set", "rescue=1",
                        "--set", "rescueMemory=1"], check=True, capture_output=True)
        done.touch()
    return {f.stem: (np.fromfile(f, np.float32).reshape(-1, 5).astype(float), np.fromfile(f.with_suffix(".look"), np.float32).reshape(-1, 6).astype(float)) for f in out.glob("*.str")}


def spans(told):
    """Start and end of every stretch: it is told when the next one begins."""
    end = told[:, 0].copy()
    start = end - told[:, 2]
    for j in range(len(told) - 1, 0, -1):
        if told[j, 3] < 9.9:
            end[j - 1] = min(end[j - 1], start[j] - told[j, 3])
        start[j - 1] = end[j - 1] - told[j - 1, 2]
    return start, end


def border(y, root, minor):
    """Distance from the nearest place where the tracker changes its mind, half-way between two notes of the key."""
    notes = np.array([12 * o + root + d for o in range(-1, 11) for d in SCALES[minor]])
    half = np.sort(0.5 * (np.sort(notes)[1:] + np.sort(notes)[:-1]))
    return np.abs(half[None] - np.atleast_1d(y)[:, None]).min(1)


def moments(j, told, looks, start, end, own, rng):
    """Eight moments of stretch j, spread over its time: seconds and rest heard, pitch heard so far minus the final one, note."""
    k = np.flatnonzero((looks[:, 0] == j) & (looks[:, 1] >= start[j] - 0.004) & (looks[:, 1] <= end[j] + 0.004) & (looks[:, 3] <= told[j, 2] + 0.03))
    if len(k) == 0:
        return np.tile([told[j, 2], told[j, 4], 0.0, NONE], (LOOKS, 1))
    t = start[j] + (np.arange(LOOKS) + rng.random(LOOKS)) / LOOKS * (end[j] - start[j])
    k = k[np.clip(np.searchsorted(looks[k, 1], t, side="right") - 1, 0, len(k) - 1)]
    return np.stack([looks[k, 3], looks[k, 5], (looks[k, 2] - told[j, 1]) / 100, own(t)], 1)


def copy(song, who, told, looks, shift, root, minor, rng, mains, edges, count):
    s, e, n = written(song, who)
    n = n + shift / 100
    start, end = spans(told)
    over = np.minimum(end[:, None], e) - np.maximum(start[:, None], s)
    carried = [int(over[:, i].argmax()) if over[:, i].max() > max(0.02, 0.4 * min(e[i] - s[i], told[over[:, i].argmax(), 2])) else -1 for i in range(len(n))]
    groups = []                                                                   # notes carried by the same stretch: first, last, stretch
    for i, j in enumerate(carried):
        L, near = e[i] - s[i], i > 0 and s[i] - e[i - 1] < 0.1
        count["lost"].append((L, j < 0))
        if near and carried[i - 1] >= 0 and j >= 0:
            count["joined"].append((abs(n[i] - n[i - 1]), s[i] - e[i - 1], j == carried[i - 1], min(L, e[i - 1] - s[i - 1])))
        if j < 0:
            groups.append(None)
        elif groups and groups[-1] and groups[-1][2] == j:
            groups[-1][1] = i
        elif not (groups and groups[-1] and j < groups[-1][2]):
            groups.append([i, i, j])
    voice = lambda g: float(np.average(n[g[0]:g[1] + 1], weights=e[g[0]:g[1] + 1] - s[g[0]:g[1] + 1]))
    for a, g in enumerate(groups):
        if not g:
            continue
        first, last, j = g
        before, after = (groups[a - 1] if a else None), (groups[a + 1] if a + 1 < len(groups) else None)

        def own(t, first=first, last=last):
            i = np.searchsorted(s + 0.0, t, side="right") - 1
            sung = (i >= 0) & (t >= s[np.clip(i, 0, None)] + ARRIVING) & (t <= e[np.clip(i, 0, None)] + 0.02)
            return np.where(sung & (i >= first) & (i <= last), 0, NONE)           # the musicians write a border some hundredths of a second off
        L, y = e[last] - s[first], voice(g)
        mains.append(np.r_[L, border(y, root, minor), told[j, 2] / L, told[j, 4] / told[j, 2], told[j, 1] / 100 - y, np.ptp(n[first:last + 1]), moments(j, told, looks, start, end, own, rng).ravel()])
        if not after:
            continue
        y = n[last]                                                              # the way goes from the last note of this stretch to the first of the next
        i2, k = after[0], after[2]
        between = [q for q in range(j + 1, k)]
        if len(between) > SCRAPS or i2 != last + 1:
            count["many"].append(1)
            continue
        y2 = n[i2]
        row = [y2 - y, max(0.0, s[i2] - e[last]), L, e[after[1]] - s[i2], border(y, root, minor)[0], border(y2, root, minor)[0], told[k, 3] if told[k, 3] < 9.9 else 0.0]
        for q in between:
            p = told[q, 1] / 100
            x = (p - y) / (y2 - y) if abs(y2 - y) >= 0.7 else -1.0
            how, value = (0, x) if 0 <= x <= 1 else ((1, p - y) if abs(p - y) <= abs(p - y2) else (2, p - y2))

            def own2(t, last=last, i2=i2):
                i = np.searchsorted(s, t, side="right") - 1
                sung = (i >= 0) & (t >= s[np.clip(i, 0, None)] + ARRIVING) & (t <= e[np.clip(i, 0, None)] + 0.02)
                return np.where(sung & (i == last), 0, np.where(sung & (i == i2), 1, NONE))
            m = moments(q, told, looks, start, end, own2, rng)
            row += [1.0, told[q, 2], told[q, 4], told[q, 3], how, value, *m.ravel()]
        row += [0.0] * ((SCRAPS - len(between)) * (6 + 4 * LOOKS))
        edges.append(np.array(row))
        count["many"].append(0)


def main():
    exe, tracks = str(Path(sys.argv[1]).resolve()), WORK / "tracks"
    exam = {f.stem for f in EXAM.glob("*.npz")}
    items = [i for i in datasets.vocadito_items() if i.uid not in exam]
    songs = sorted(i.uid for i in items)
    for mode in ANALYSIS:
        (tracks / mode).mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(analyse, [(exe, i, m, tracks / m / f"{i.uid}.trk") for i in items for m in ANALYSIS]))
    table, rng, out = degrees(), np.random.default_rng(1), {}
    keys = {k: key_of(k, table) for k in songs}
    for mode, ahead, free in (("standard", 8, False), ("live", 0, False), ("standard_free", 8, True), ("live_free", 0, True)):
        scale = {k: (r, 2 if free else m) for k, (r, m, _) in keys.items()}

        def one(job, mode=mode, ahead=ahead, scale=scale):
            song, shift = job
            root, minor = scale[song]
            d = WORK / f"{song}_{mode}_{shift:+.0f}"
            d.mkdir(parents=True, exist_ok=True)
            z = np.fromfile(tracks / mode.split("_")[0] / f"{song}.trk", np.float32).reshape(-1, 9)
            z[:, 3] += np.where(z[:, 1] > 0.5, shift, 0)
            z[:, 2] *= np.where(z[:, 1] > 0.5, 2 ** (shift / 1200), 1).astype(np.float32)
            z.tofile(d / f"{song}.trk")
            return job, plan(exe, d, d / "out", ahead, root, minor)[song]
        with ThreadPoolExecutor(3) as pool:
            done = list(pool.map(one, [(k, c) for k in songs for c in SHIFTS]))
        mains, edges, count = [], [], dict(lost=[], joined=[], many=[])
        for (song, shift), (told, looks) in done:
            for who in ("A1", "A2"):
                copy(song, who, told, looks, shift, *scale[song], rng, mains, edges, count)
        mains, edges = np.array(mains, np.float32), np.array(edges, np.float32)
        # An octave error or a note the musician heard elsewhere teaches nothing. Nor does a stretch that carried two different notes say how
        # one note is heard: the simulator joins notes itself.
        good = (np.abs(mains[:, 4]) < 1.0) & (mains[:, 5] < 0.5)
        out[f"{mode}_mains"], out[f"{mode}_edges"] = mains[good], edges
        lost, joined = np.array(count["lost"], float), np.array(count["joined"], float)
        cut = lambda x, lo, hi: (x >= lo) & (x < hi)
        print(f"{mode}: {len(songs)} songs, {len(mains)} mains ({(~good).mean():.1%} thrown away), {len(edges)} edges ({np.mean(count['many']):.1%} too long), scraps in each {edges[:, 7::6 + 4 * LOOKS].sum(1).mean():.2f}")
        print("  never told, by length:", [f"<{hi}: {lost[cut(lost[:, 0], lo, hi), 1].mean():.2f}" for lo, hi in ((0, .08), (.08, .12), (.12, .2), (.2, .4), (.4, 9))])
        for name, lo, hi in (("same", 0, .5), ("semitone", .5, 1.5), ("tone", 1.5, 2.5), ("wider", 2.5, 99)):
            print(f"  joined, {name:9s} by length of the shorter one, pause < 20 ms | 20-100 ms:", " | ".join(" ".join(
                f"<{h}: {joined[k, 2].mean():.3f} ({k.sum()})" for l, h in ((0, .08), (.08, .12), (.12, .2), (.2, .4), (.4, 9))
                for k in [cut(joined[:, 0], lo, hi) & cut(joined[:, 1], a, b) & cut(joined[:, 3], l, h)]) for a, b in ((-9, .02), (.02, .1))))
    np.savez_compressed(ROOT / "ML" / "data" / "hearing.npz", **out)
    print("written ML/data/hearing.npz")


if __name__ == "__main__":
    main()
