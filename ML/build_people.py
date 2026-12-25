"""Real people who sing two whole songs as they can, as an exam: Research/Signals/generated/people.

    .venv\\Scripts\\python.exe -I ML\\build_people.py <absolute path of zygote_tune_render.exe> [--workers 9]          (needs ffmpeg; 4 minutes)

39 singers, trained and not, three songs each (Dai, Mauch, Dixon 2015, scripts/fetch_datasets.ps1 -Only dai). The page of the collection states no licence: it is
measured here, nothing of it is redistributed and nothing is trained on it. It has no score. The melody is what the singers agree on:

  1. the pitch track of the plug-in, cut into held notes;
  2. a draft from the steadiest singer; every recording is aligned to it (one pass over notes, each singer's reference followed), notes most singers have and the
     draft has not are put in, notes few have are taken out;
  3. the intervals of the draft are replaced by the median interval of all singers, so that no singer's drift stays in the melody, and all is aligned again.

Two of the three songs come out beyond doubt: 97 and 93 % of the singers have every note, 1 and 4 % of the intervals are more than 0.3 semitones from a whole
number, verses are the same, and all singers together drift by less than 0.15 semitones from beginning to end. The third, sung fast, does not, and is left out.
For the planner every recording is in the key nearest to where the singer is on average: the note meant is that of the melody in that key, however far the singer
drifts from it.
"""
from __future__ import annotations

import argparse
import subprocess
import sys
import warnings
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "Research" / "Datasets" / "Dai2015"
WORK = ROOT / "Research" / "Signals" / "generated" / "people-work"
OUT = ROOT / "Research" / "Signals" / "generated" / "people"
COLUMNS = ("time_s", "voiced", "f0_hz", "cents", "confidence", "voicing", "periodicity", "level_db", "voice_state")
SONGS = {1: ("singer18song01", 4, 5, 0), 3: ("singer29song03", 10, -2, 1)}       # the draft; its first note that is of the song; tonic, minor
MISSED, EXTRA = 1.3, 0.9                                                         # what a note of the melody nobody sang costs, and one that is not in it


def analyse(job):
    exe, f = job
    wav, csv, npy = (WORK / f"{f.stem}.{e}" for e in ("wav", "csv", "npy"))
    if not npy.exists():
        subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-y", "-i", str(f), "-ac", "1", "-ar", "44100", "-c:a", "pcm_s16le", str(wav)], check=True)
        subprocess.run([exe, "--analyze", str(wav), str(csv)], check=True, capture_output=True)
        with open(csv, encoding="utf-8") as c:
            names = c.readline().strip().split(",")
            np.save(npy, np.loadtxt(c, delimiter=",", usecols=[names.index(k) for k in COLUMNS], dtype=np.float32))
        wav.unlink()
        csv.unlink()


def held(stem, jump=0.7, least=0.09):
    """What is held between two moves of the pitch: start, end, pitch in semitones."""
    a = np.load(WORK / f"{stem}.npy")
    t, voiced, pitch = a[:, 0], a[:, 1] > 0.5, a[:, 3] / 100
    hop, out, i = float(np.median(np.diff(t))), [], 0
    w = max(1, int(0.03 / hop))
    while i < len(t):
        if not voiced[i]:
            i += 1
            continue
        j = i
        while j < len(t) and voiced[j]:
            j += 1
        if j - i >= least / hop:
            x = pitch[i:j]
            smooth = np.convolve(np.pad(x, w, mode="edge"), np.ones(2 * w + 1) / (2 * w + 1), "valid")
            cuts, mean, count = [0], smooth[0], 1
            for q in range(1, len(smooth)):
                if abs(smooth[q] - mean) > jump:
                    cuts.append(q)
                    mean, count = smooth[q], 1
                else:
                    count += 1
                    mean += (smooth[q] - mean) / min(count, int(0.25 / hop))
            for p, q in zip(cuts, cuts[1:] + [len(smooth)]):
                if q - p >= least / hop:
                    out.append((t[i + p], t[i + q - 1], float(np.median(x[p + (q - p) // 5:q]))))
        i = j
    return np.array(out)


def pair(notes, tune, off):
    """The cheapest way to pair held notes with the melody (pitch, length), in order. off: how far from it each held note is expected."""
    I, K = len(notes), len(tune)
    length = notes[:, 1] - notes[:, 0]
    far = (notes[:, 2] - off)[:, None] - tune[None, :, 0]
    cost = np.minimum(0.5 * (far / 0.7) ** 2, 3.0) + 0.25 * np.minimum(np.abs(np.log(np.maximum(length[:, None], 0.05) / tune[None, :, 1])), 2.0) - 0.6
    extra = EXTRA * np.minimum(1.0, length / 0.3)
    C, way = np.zeros((I + 1, K + 1)), np.zeros((I + 1, K + 1), np.int8)
    C[1:, 0], C[0, 1:], way[1:, 0], way[0, 1:] = np.cumsum(np.minimum(extra, 0.15)), 0.6 * MISSED * np.arange(1, K + 1), 1, 2
    for i in range(1, I + 1):
        a, b = C[i - 1, :-1] + cost[i - 1], C[i - 1, 1:] + extra[i - 1]
        best, how, row = np.minimum(a, b), np.where(a <= b, 0, 1), C[i]
        for k in range(1, K + 1):
            skip = row[k - 1] + MISSED
            row[k], way[i, k] = (skip, 2) if skip < best[k - 1] else (best[k - 1], how[k - 1])
    i, k, out = I, K, []
    if C[C[:, K].argmin(), K] + 0.15 * (I - C[:, K].argmin()) < C[I, K]:          # what comes after the end of the song is free
        i = int(C[:, K].argmin())
    total = C[i, K]
    while i > 0 and k > 0:
        if way[i, k] == 0:
            i, k = i - 1, k - 1
            out.append((i, k))
        elif way[i, k] == 1:
            i -= 1
        else:
            k -= 1
    return np.array(out[::-1]).reshape(-1, 2), total


def follow(job):
    """Pairs of one recording, its reference followed over the 17 notes around: tried from the five likeliest transpositions."""
    notes, tune = job

    def spread(p, d):
        h = np.zeros(320)
        np.add.at(h, np.clip(((p - 20) * 4).round().astype(int), 0, 319), np.minimum(d, 1.0))
        return np.convolve(h, [0.25, 0.5, 1, 0.5, 0.25], "same")
    sung, asked, best, tried = spread(notes[:, 2], notes[:, 1] - notes[:, 0]), spread(tune[:, 0] + 60, tune[:, 1]), None, []
    for s in np.argsort([-np.dot(sung, np.roll(asked, s)) for s in range(-100, 101)]):
        if len(tried) == 5 or any(abs(s - q) <= 2 for q in tried):
            continue
        tried.append(s)
        off = np.full(len(notes), 60 + (s - 100) / 4.0)
        for _ in range(3):
            pairs, cost = pair(notes, tune, off)
            if len(pairs) < 10:
                break
            i, k = pairs.T
            e = notes[i, 2] - tune[k, 0]
            off = np.interp(np.arange(len(notes)), i, [np.median(e[max(0, q - 8):q + 9]) for q in range(len(e))])
        if best is None or cost < best[0]:
            best = (cost, pairs, off)
    return best


def agree(notes, aligned, tune, prune):
    """The melody most singers have: notes put in and taken out."""
    here, extra, off_ = [[] for _ in tune], [[] for _ in range(len(tune) + 1)], len(notes)
    for x, (_, pairs, off) in zip(notes, aligned):
        at, last = dict(map(tuple, pairs)), 0
        for i in range(len(x)):
            row = (x[i, 2] - off[i], x[i, 1] - x[i, 0])
            if i in at:
                last = at[i] + 1
                here[at[i]].append(row)
            elif row[1] > 0.15:
                extra[last].append(row)
    out = []
    for k in range(len(tune) + 1):
        if len(extra[k]) > 0.55 * off_:
            e = np.array(extra[k])
            q = np.round(np.median(e[:, 0]))
            near = np.abs(e[:, 0] - q) < 0.7
            if near.sum() > 0.45 * off_:
                out.append((q, np.median(e[near, 1])))
        if k < len(tune) and (not prune or len(here[k]) >= 0.45 * off_):
            out.append((np.round(np.median(here[k], 0)[0]), np.median(here[k], 0)[1]) if here[k] else tuple(tune[k]))
    return np.array(out)


def intervals(notes, aligned, tune):
    """The same melody with the median interval of all singers from every note to the next, and what tells how sure it is."""
    sung = np.full((len(notes), len(tune)), np.nan)
    for a, (x, (_, pairs, _)) in enumerate(zip(notes, aligned)):
        sung[a, pairs[:, 1]] = x[pairs[:, 0], 2]
    step, many = np.nanmedian(np.diff(sung, axis=1), 0), np.isfinite(np.diff(sung, axis=1)).sum(0)
    step = np.where(many >= 6, step, np.diff(tune[:, 0]))
    new = np.concatenate([[0], np.cumsum(np.round(step))])
    tune = np.column_stack([new + np.round(np.median(tune[:, 0]) - np.median(new)), tune[:, 1]])
    apart = sung - tune[:, 0]
    drift = np.nanmedian(apart - np.nanmedian(apart, 1)[:, None], 0)
    return tune, float(np.isfinite(sung).mean()), float(np.mean(np.abs(step - np.round(step)) > 0.3)), float(np.abs([np.nanmedian(d) for d in np.array_split(drift, 10)]).max())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("--workers", type=int, default=9)
    a = ap.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    warnings.filterwarnings("ignore", category=RuntimeWarning)                    # notes nobody sang
    files = sorted(f for f in SOURCE.iterdir() if f.suffix in (".mp3", ".wav") and int(f.stem[-1]) in SONGS)
    with ThreadPoolExecutor(a.workers) as pool:
        list(pool.map(analyse, [(a.exe, f) for f in files]))
    told = []
    with ProcessPoolExecutor(a.workers) as pool:
        for song, (draft, first, tonic, minor) in SONGS.items():
            stems = [f.stem for f in files if f.stem.endswith(f"song0{song}")]
            notes = list(pool.map(held, stems))
            x = notes[stems.index(draft)]
            tune = np.column_stack([np.round(x[:, 2] - np.median(x[:, 2])), x[:, 1] - x[:, 0]])
            for turn in range(7):
                aligned = list(pool.map(follow, [(x, tune) for x in notes]))
                if turn < 4:
                    tune = agree(notes, aligned, tune, turn < 3)
                else:
                    tune, share, unclear, drift = intervals(notes, aligned, tune)
            print(f"song {song}: {len(tune)} notes, each sung by {100 * share:.0f} % of {len(stems)} singers; {100 * unclear:.0f} % of the intervals unclear; all singers together drift by "
                  f"{drift:.2f} semitones at most", flush=True)
            for stem, x, (_, pairs, _) in zip(stems, notes, aligned):
                i, k = pairs[pairs[:, 1] >= first].T
                e = x[i, 2] - tune[k, 0]
                up = int(np.round(np.median(e)))                                  # the key nearest to this singer
                track, begin = np.load(WORK / f"{stem}.npy"), x[i[0], 0] - 0.3
                track = track[(track[:, 0] >= begin) & (track[:, 0] <= x[i[-1], 1] + 0.3)]
                track[:, 0] -= begin
                d = OUT / f"{(tonic + up) % 12}_{minor}"
                d.mkdir(parents=True, exist_ok=True)
                track.astype(np.float32).tofile(d / f"{stem}.trk")
                np.savez(d / f"{stem}.npz", start=x[i, 0] - begin, end=x[i, 1] - begin, note=(tune[k, 0] + up).astype(int), root=(tonic + up) % 12, minor=minor)
                near = np.array([np.median(e[max(0, q - 8):q + 9]) for q in range(len(e))])
                told.append((np.ptp(near), 1.4826 * np.median(np.abs(e - near)), np.average(np.abs(e - up) < 0.5, weights=x[i, 1] - x[i, 0])))
    for name, v in zip(("their reference moves by (semitones)", "error of a note around it", "time within a quarter tone of the note"), np.array(told).T):
        print(f"  {name:42s}", "  ".join(f"{q} %: {np.percentile(v, q):.2f}" for q in (10, 25, 50, 75, 90)))


if __name__ == "__main__":
    sys.exit(main())
