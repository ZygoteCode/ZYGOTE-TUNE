"""Real melodies for the training: the sung lines of PDMX as one bank of notes.

    .venv\\Scripts\\python.exe -I ML\\build_corpus.py            Research/Datasets/PDMX -> ML/data/melodies.npz

PDMX (Long, Novack, Berg-Kirkpatrick, McAuley 2025, CC BY 4.0) is a collection of scores whose authors put them in the
public domain. Only those without a licence conflict are read. The MIDI files do not hold the lyrics, so a sung line is
recognised by its name (soprano, voice, canto ...), by its instrument (choir, voices) or, in a song that has lyrics
according to the table of the collection, by its place (the top line of the first staff: how hymns are printed).

What makes the bank honest: the same tune in several arrangements stays on one side of the split between training and
examination, and every tune of the exams (tunes.py, the 91 recorded melodies) is taken out. Pitches are semitones above
the lowest tonic; the archive is read in place, nothing is extracted from it.
"""
from __future__ import annotations

import collections
import csv
import itertools
import json
import re
import tarfile
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np

from . import midi, tunes

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Research" / "Datasets" / "PDMX"
RAW, BANK = ROOT / "ML" / "data" / "sung-lines.npz", ROOT / "ML" / "data" / "melodies.npz"
TRUTH = ROOT / "Research" / "Signals" / "generated" / "real" / "rescue" / "truth"

SUNG = re.compile(r"\b(voices?|voc|vocals?|vox|voix|voz|voci|voce|sopran\w*|mezzo\w*|alt(o|os|us)|contralto|contratenor\w*|tenor\w*|bariton\w*|bass(o|us|i)?|basis|treble|"
                  r"counter(tenor)?|cant(us|o|or|ores)|superius|quint(o|us)|sext(o|us)|discant\w*|descant\w*|choir|chorus|chor|coro|choral|singers?|solo|melod\w+|"
                  r"lead|gesang|singstimme|stimme|chant|women|men|girls|boys|satb|ssa+|ttbb|[satb][12]?)\b", re.I)
PLAYED = re.compile(r"sax|guitar|clarinet|trombone|flute|recorder|drum|viol|cello|trumpet|horn|clef|tuba|banjo|ukulele|fiddle|string|euphon|piano|organ|double bass|"
                    r"contrabass|bass(oon| line)|electric|synth bass|harp|bell|percuss|accomp|lute|vihuela|continuo", re.I)
VOICES = {52, 53, 54}                       # General MIDI, from 0: choir "aah", voice "ooh", synthetic voice
PROFILE = np.array([[6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88],   # Krumhansl & Kessler 1982
                    [6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17]])
# Scales a singer would choose in the plug-in, most usual first: a later one must fit clearly better.
SCALES = {0: [[0, 2, 4, 5, 7, 9, 11], [0, 2, 4, 5, 7, 9, 10], [0, 2, 4, 6, 7, 9, 11]],
          1: [[0, 2, 3, 5, 7, 8, 10], [0, 2, 3, 5, 7, 8, 11], [0, 2, 3, 5, 7, 9, 10], [0, 1, 3, 5, 7, 8, 10]]}
# Songs of the exams by name, for the editions too simple or too ornamented to be recognised by their notes.
EXAMS = re.compile(r"twinkle|vous dirai|morgen kommt der weih|ode to joy|ode an die freude|himno a la alegr|inno alla gioia|joyful,? joyful|fr[eè]re jacques|fra martino|bruder jakob|"
                   r"are you sleeping|row,? row|silent night|stille nacht|astro del ciel|noche de paz|douce nuit|jingle bells|auld lang|amazing grace|new britain|saints go|go marchin|"
                   r"mary had a little|london bridge|clair de la lune|wiegenlied|brahms.*(lullaby|cradle)|(lullaby|cradle).*brahms|oh!? susanna|happy birthday|tanti auguri|greensleeves|"
                   r"what child is this|god rest (ye|you)|johnny comes|marching home|caro mio ben|dona nobis pacem", re.I)
SHORTEST, LONGEST = 20, 600                 # notes in a line
# What people sing today, by the genres of the collection: one line in thirty of what it holds, far more of what a pitch corrector hears (Bank, share).
MODERN = {"pop", "rock", "soundtrack", "jazz", "electronic", "rbfunksoul", "hiphop", "metal", "country", "disco", "blues", "reggaeska"}


def modern(files):
    """Of every file of the collection, whether its music is of a modern genre."""
    csv.field_size_limit(1 << 24)
    with open(SOURCE / "PDMX.csv", encoding="utf-8", newline="") as f:
        kind = {r["mid"].removeprefix("./"): bool({g.strip() for g in (r["genres"] or "").split("-")} & MODERN) for r in csv.DictReader(f)}
    return np.array([kind.get(f, False) for f in files])


def table():
    """path in the archive -> has lyrics, number of syllables, title, composer, licence. Only scores without a licence
    conflict that say something about a voice: they have lyrics, or a track played by a choir or a voice."""
    csv.field_size_limit(1 << 24)
    out = {}
    with open(SOURCE / "PDMX.csv", encoding="utf-8", newline="") as f:
        for r in csv.DictReader(f):
            sung = r["has_lyrics"] == "True" or any(p.isdigit() and int(p) in VOICES for p in r["tracks"].split("-"))
            if sung and r["subset:no_license_conflict"] == "True" and r["license_conflict"] == "False" and r["license"] in ("publicdomain", "cc-zero"):
                out[r["mid"].removeprefix("./")] = (r["has_lyrics"] == "True", int(float(r["n_lyrics"] or 0)), r["title"], r["composer_name"], r["license"])
    return out


def line_of(notes, at):
    """The highest voice of a track, in seconds: start, end, pitch. Ties to the next note are cut, ornaments dropped."""
    top, seen = [], {}
    for start, end, pitch, _ in notes:
        if start not in seen or pitch > seen[start][1]:
            seen[start] = (end, pitch)
    for start in sorted(seen):
        end, pitch = seen[start]
        if top and start < top[-1][1]:
            if pitch < top[-1][2] and top[-1][1] - start > 0.5 * (end - start):
                continue                                                         # a lower voice that moves under a held note
            top[-1][1] = start
        top.append([start, end, pitch])
    out = [(at(s), at(e), p) for s, e, p in top if e > s]
    return [n for n in out if n[1] - n[0] >= 0.06]


def lines_of(song, lyrics, syllables):
    """The sung tracks of a song, the leading one first."""
    parts = [t for t in song.tracks if len(t.notes) >= SHORTEST and not t.drums]
    if not parts:
        return []
    named = [t for t in parts if (SUNG.search(t.name.replace("\0", " ").replace("[", " ").replace("]", " ")) and not PLAYED.search(t.name)) or t.programs & VOICES]
    if named:
        return named
    if lyrics and (len(parts) <= 3 or syllables >= 0.5 * len(parts[0].notes)) and not PLAYED.search(parts[0].name.replace("Grand Piano", "").replace("Piano", "").replace("Organ", "")):
        return parts[:1]
    return []


def key_of(song, line):
    """Tonic, minor, scale (12 bits from the tonic) and how much of the line lies in it."""
    weight = np.zeros(12)
    for s, e, p in line:
        weight[p % 12] += e - s
    everything = np.zeros(12)
    ends = []
    for t in song.tracks:
        if not t.drums and t.notes:
            for s, e, p, _ in t.notes:
                everything[p % 12] += e - s
            ends.append(max(t.notes, key=lambda n: (n[1], -n[2])))
    last = min((n for n in ends if n[1] >= max(m[1] for m in ends) - song.division), key=lambda n: n[2])[2] % 12   # the bass at the end
    signature = song.keys[0][1] if song.keys and -7 <= song.keys[0][1] <= 7 else None
    best = None
    for tonic, minor in itertools.product(range(12), (0, 1)):
        fit = np.corrcoef(np.roll(PROFILE[minor], tonic), everything)[0, 1] if everything.std() > 0 else 0.0
        fit += 0.25 * (last == tonic) + 0.10 * (line[-1][2] % 12 == tonic)
        if signature is not None:
            fit += 0.20 * ((7 * signature + (9 if minor else 0)) % 12 == tonic)
        if best is None or fit > best[0]:
            best = (fit, tonic, minor)
    _, tonic, minor = best
    here = np.roll(weight, -tonic) / weight.sum()
    cover = [here[s].sum() - 0.03 * (k > 0) - 0.01 * k for k, s in enumerate(SCALES[minor])]
    k = int(np.argmax(cover))
    return tonic, minor, sum(1 << d for d in SCALES[minor][k]), float(here[SCALES[minor][k]].sum())


def places(pitch, beats):
    """Which note of which phrase each one is: the same number where the same five notes come back around it."""
    first, out = {}, np.zeros(len(pitch), np.int32)
    around = np.concatenate([[-1, -1], pitch, [-2, -2]])
    for j in range(len(pitch)):
        out[j] = first.setdefault(tuple(around[j:j + 5]), j)
    return out


def read_one(job):
    """One file -> its sung lines, or the reason why there is none."""
    name, data, (lyrics, syllables, _, _, _) = job
    try:
        song = midi.read(data)
    except midi.Bad as e:
        return name, f"unreadable: {e}", []
    tracks = lines_of(song, lyrics, syllables)
    if not tracks:
        return name, "nothing sung", []
    at, out = midi.clock(song), []
    lines = [l for l in (line_of(t.notes, at) for t in tracks[:12]) if len(l) >= SHORTEST]
    if not lines:
        return name, "too short", []
    lead = max(range(len(lines)), key=lambda k: np.mean([p for _, _, p in lines[k]]) - 2.0 * k)
    for k, line in enumerate(lines):
        if k != lead and k % 3 != len(name) % 3:                                  # one other voice in three: enough of altos and basses
            continue
        line = line[:LONGEST]
        pitch = np.array([p for _, _, p in line])
        start, end = np.array([s for s, _, _ in line]), np.array([e for _, e, _ in line])
        dur = end - start
        lo, hi = np.percentile(pitch, [2, 98])
        if lo < 36 or hi > 88 or not 4 <= hi - lo <= 27 or len(set(pitch.tolist())) < 4 or not 0.12 <= np.median(dur) <= 1.6 or np.mean(np.abs(np.diff(pitch)) > 12) > 0.03:
            continue
        tonic, minor, mask, inside = key_of(song, line)
        if inside < 0.85:
            continue
        gap = np.concatenate([[1.0], np.maximum(0, start[1:] - end[:-1])])
        rest = np.minimum(gap, 2.0)
        low = 12 * int(np.floor((pitch.min() - tonic) / 12)) + tonic
        out.append((k == lead, (pitch - low + 12).astype(np.uint8), np.minimum(dur, 6.0).astype(np.float32), rest.astype(np.float32), places(pitch, dur), mask, minor, inside))
    return name, "ok" if out else "not a melody for a voice", out


def skeleton(pitch):
    """Intervals of the melody with repeated notes taken once: what two editions of a tune have in common."""
    p = np.asarray(pitch, int)
    p = p[np.concatenate([[True], p[1:] != p[:-1]])]
    return np.diff(p)


def grams(pitch, n):
    s = skeleton(pitch)
    return {bytes((s[k:k + n] + 64).astype(np.uint8)) for k in range(len(s) - n + 1)}


def plain(gram):
    """A run up or down by steps: every melody has some, they do not identify a tune."""
    s = np.frombuffer(gram, np.uint8).astype(int) - 64
    return bool(np.all(np.abs(s) <= 2) and np.sum(np.sign(s[1:]) != np.sign(s[:-1])) <= 2)


def same_tune(songs, exam, n=6, share=0.35, least=3):
    """Which songs contain an exam melody: a good share of its stretches of n intervals, not a formula they happen to have in common."""
    where, wanted = collections.defaultdict(list), []
    for k, p in enumerate(exam):
        g = {x for x in grams(p, n) if not plain(x)}
        wanted.append(max(least, share * len(g)))
        for x in g:
            where[x].append(k)
    out = []
    for ps in songs:
        hits = collections.Counter(k for x in set().union(*(grams(p, n) for p in ps)) for k in where.get(x, ()))
        out.append(max((k for k, c in hits.items() if c >= wanted[k]), key=lambda k: hits[k] / wanted[k], default=-1))
    return np.array(out)


def exam_melodies():
    """Everything the networks are examined on."""
    out = [np.array([p for p, _ in tunes.parse(text)]) for _, _, _, text in tunes.TUNES.values()]
    for f in sorted(TRUTH.glob("*.npz")):
        if not re.search("scales|arpeggios", f.stem):                             # exercises are not tunes
            out.append(np.load(f)["note"].astype(int))
    return out


def clusters(songs, n=8, share=0.35, least=5, common=40):
    """A number for every tune: two songs are the same tune when they share a good part of the shorter one's stretches of n
    intervals. One stretch in common proves nothing (hymns are made of formulas), and joining on it chains everything."""
    parent = list(range(len(songs)))

    def root(k):
        while parent[k] != k:
            parent[k] = parent[parent[k]]
            k = parent[k]
        return k
    own = [{x for x in set().union(*(grams(p, n) for p in ps)) if not plain(x)} for ps in songs]
    where = collections.defaultdict(list)
    for k, g in enumerate(own):
        for x in g:
            where[x].append(k)
    for k, g in enumerate(own):
        hits = collections.Counter(j for x in g if len(where[x]) <= common for j in where[x] if j > k)
        for j, c in hits.items():
            if c >= max(least, share * min(len(g), len(own[j]))):
                parent[root(j)] = root(k)
    return np.array([root(k) for k in range(len(songs))])


def known_already(lines, exam, n=8, share=0.4, least=3):
    """Exam lines (exam: which) that a single training line knows by a good part of their stretches of n intervals, formulas everybody
    prints included: clusters() leaves those out, and pools the voices of a song."""
    where, own = collections.defaultdict(list), {k: {x for x in grams(lines[k], n) if not plain(x)} for k in np.flatnonzero(exam)}
    for k, g in own.items():
        for x in g:
            where[x].append(k)
    best = collections.Counter()
    for k in np.flatnonzero(~exam):
        for j, c in collections.Counter(j for x in grams(lines[k], n) for j in where.get(x, ())).items():
            best[j] = max(best[j], c)
    return {j for j, c in best.items() if c >= max(least, share * len(own[j]))}


def read_all(workers, limit=0):
    """Every sung line of the collection -> RAW (numbers) and the titles beside it. The slow part, done once."""
    begin, info = time.time(), table()
    print(f"{len(info)} scores with a voice and without a licence conflict, {sum(i[0] for i in info.values())} with lyrics", flush=True)
    why, lines, titles = collections.Counter(), [], []

    def files():
        with tarfile.open(SOURCE / "mid.tar.gz", "r|gz") as tar:
            for m in tar:
                name = m.name.removeprefix("./")
                if m.isfile() and name in info and m.size <= midi.LARGEST:
                    yield name, tar.extractfile(m).read(), info[name]
    with Pool(workers) as pool:
        for k, (name, reason, out) in enumerate(pool.imap(read_one, itertools.islice(files(), limit or None), chunksize=32)):
            why[reason if not reason.startswith("unreadable") else "unreadable"] += 1
            lines += [(len(titles),) + line for line in out]
            if out:
                titles.append((name, *info[name][2:]))
            if k % 5000 == 4999:
                print(f"  {k + 1} files, {len(titles)} songs, {len(lines)} lines, {time.time() - begin:.0f} s", flush=True)
    print(dict(why), f"{time.time() - begin:.0f} s", flush=True)
    RAW.parent.mkdir(parents=True, exist_ok=True)
    join = lambda i, t: np.concatenate([l[i] for l in lines]).astype(t)
    np.savez(RAW, song=np.array([l[0] for l in lines], np.int32), lead=np.array([l[1] for l in lines], bool), start=np.concatenate([[0], np.cumsum([len(l[2]) for l in lines])]),
             note=join(2, np.uint8), dur=join(3, np.float16), gap=join(4, np.float16), place=join(5, np.uint16), mask=np.array([l[6] for l in lines], np.uint16),
             minor=np.array([l[7] for l in lines], bool), inside=np.array([l[8] for l in lines], np.float32))
    RAW.with_suffix(".titles.json").write_text(json.dumps(titles, ensure_ascii=False), encoding="utf-8")


def arrange():
    """RAW -> BANK: one side of the split for every tune, no melody of the exams, no line twice."""
    begin = time.time()
    raw, titles = dict(np.load(RAW)), json.loads(RAW.with_suffix(".titles.json").read_text(encoding="utf-8"))
    at, song = raw["start"], raw["song"]
    note = [raw["note"][at[k]:at[k + 1]] for k in range(len(song))]
    of_song = [[] for _ in titles]
    for k, i in enumerate(song):
        of_song[i].append(note[k])
    group = clusters(of_song)
    sizes = collections.Counter(group.tolist())
    print(f"{len(titles)} songs, {len(note)} lines, {len(sizes)} different tunes; the most printed: " + "; ".join(f"{titles[g][1][:40]} ({c})" for g, c in sizes.most_common(8)), flush=True)
    examined = same_tune(of_song, exam_melodies()) >= 0
    named = np.array([bool(EXAMS.search(t[1])) for t in titles])
    touched = {group[k] for k in np.flatnonzero(examined | named)}
    keep = np.array([g not in touched for g in group])
    print(f"{int(examined.sum())} songs contain a melody of the exams, {int((named & ~examined).sum())} more have the name of one; {int((~keep).sum())} taken out with their other editions, "
          "for example: " + "; ".join(titles[k][1][:36] for k in np.flatnonzero(examined & named)[:8]), flush=True)
    seen, chosen = set(), []                                                     # a line that is the same note for note counts once
    for k in range(len(note)):
        mark = (note[k] - note[k][0].astype(np.int16)).astype(np.int16).tobytes()
        if keep[song[k]] and mark not in seen:
            seen.add(mark)
            chosen.append(k)
    rng = np.random.default_rng(20261223)
    exam = {g for g in sorted({int(group[song[k]]) for k in chosen}) if rng.random() < 0.04}
    leaks = known_already([note[k] for k in chosen], np.array([int(group[song[k]]) in exam for k in chosen]))
    gone = {int(group[song[chosen[j]]]) for j in leaks}
    print(f"{len(leaks)} exam lines are half known from a training line: their {len(gone)} tunes go to the training side, for example: " + "; ".join(sorted({titles[song[chosen[j]]][1][:36] for j in leaks})[:8]), flush=True)
    exam -= gone
    join = lambda name: np.concatenate([raw[name][at[k]:at[k + 1]] for k in chosen])
    size = np.array([len(note[k]) for k in chosen])
    np.savez_compressed(BANK, modern=modern([titles[song[k]][0] for k in chosen]), start=np.concatenate([[0], np.cumsum(size)]), **{n: join(n) for n in ("note", "dur", "gap", "place")}, **{n: raw[n][chosen] for n in ("mask", "minor", "inside", "lead")},
                        tune=group[song[chosen]].astype(np.int32), exam=np.array([int(group[song[k]]) in exam for k in chosen]))
    BANK.with_suffix(".sources.json").write_text(json.dumps([dict(zip(("file", "title", "composer", "licence"), titles[song[k]])) for k in chosen], ensure_ascii=False), encoding="utf-8")
    print(f"{BANK.name}: {len(chosen)} lines of {len({int(group[song[k]]) for k in chosen})} tunes ({len(exam)} kept for the exams), {size.sum()} notes, "
          f"{BANK.stat().st_size / 1e6:.1f} MB, {time.time() - begin:.0f} s", flush=True)


class Bank:
    """The bank on the training device, with the interface of melody.generate(places=True). A song shorter than what is asked
    starts again: another verse. exam: the tunes kept aside, never drawn otherwise. share: how much of what is drawn is modern music (None: as much as there is)."""

    def __init__(self, device="cpu", exam=False, path=None, share=None):
        import torch                                                             # the builder runs without it
        if not Path(path or BANK).exists():
            raise SystemExit("no bank of melodies: scripts\\fetch_datasets.ps1 -Only pdmx, then .venv\\Scripts\\python.exe -I ML\\build_corpus.py")
        z = dict(np.load(path or BANK))
        lines = np.flatnonzero(z["exam"] == exam)
        size = np.diff(z["start"])[lines]
        _, tune, count = np.unique(z["tune"][lines], return_inverse=True, return_counts=True)
        weight = np.sqrt(np.minimum(size, 300)) * np.where(z["lead"][lines], 1.0, 0.5) / count[tune]   # every tune counts once, however often it was printed
        if share is not None:
            new = z["modern"][lines]
            weight = weight * np.where(new, share / weight[new].sum(), (1 - share) / weight[~new].sum())
        t = lambda x, kind: torch.as_tensor(x.astype(kind), device=device)
        self.start, self.size, self.weight = t(z["start"][lines], np.int64), t(size, np.int64), t(weight, np.float32)
        self.note, self.place = t(z["note"], np.uint8), t(z["place"], np.int32)
        self.dur, self.gap = t(z["dur"], np.float32), t(z["gap"], np.float32)
        self.mask = t((z["mask"][lines][:, None] >> np.arange(12)) & 1, bool)
        self.tunes, self.device, self.torch = len(count), device, torch

    def draw(self, batch, length, gen, beginning=0.5):
        """note, dur, gap (B, J), mask (B, 12), place (B, J). beginning: share of the songs taken from their first note."""
        torch, device = self.torch, self.device
        r = lambda *shape: torch.rand(shape, generator=gen, device=device)
        k = torch.multinomial(self.weight, batch, replacement=True, generator=gen)
        size = self.size[k][:, None]
        first = torch.where(r(batch, 1) < beginning, 0, (r(batch, 1) * size).long())
        at = self.start[k][:, None] + (first + torch.arange(length, device=device)) % size
        pace = torch.exp(0.13 * torch.randn(batch, 1, generator=gen, device=device))
        dur = (self.dur[at] * pace * torch.exp(0.08 * torch.randn(batch, length, generator=gen, device=device))).clamp(0.07, 6.0)
        return self.note[at].long(), dur, (self.gap[at] * pace).clamp(0, 2.0), self.mask[k], self.place[at].long()
