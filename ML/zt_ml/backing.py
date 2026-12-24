"""Songs with their accompaniment, to learn what a backing track says of the melody and to try the listener of the plug-in on.

    .venv\\Scripts\\python.exe -I ML\\build_backing.py          Research/Datasets/PDMX -> ML/data/backing.npz

From the same public-domain scores as the bank of melodies (corpus.py), read in place: the leading sung line, and every other note that is
played with it. Songs of the exams stay on their side: `exam` marks the tunes no network was trained on.
"""
from __future__ import annotations

import csv
import json
import tarfile
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np

from . import corpus, midi

DATA = Path(__file__).resolve().parents[1] / "data"
BACKING = DATA / "backing.npz"
MODERN = {"pop", "rock", "soundtrack", "jazz", "electronic", "rbfunksoul", "hiphop", "metal", "country", "disco", "blues", "reggaeska", "newage", "folk", "worldmusic"}
LEAST = 60                       # notes of accompaniment


def genres():
    """path in the archive -> its genres"""
    csv.field_size_limit(1 << 24)
    with open(corpus.SOURCE / "PDMX.csv", encoding="utf-8", newline="") as f:
        return {r["mid"].removeprefix("./"): {g.strip() for g in (r["genres"] or "").split("-")} & (MODERN | {"classical", "religiousmusic"}) for r in csv.DictReader(f)}


def one(job):
    """A file -> the lead (start, end, pitch), what goes with it (start, end, pitch, program), beats of the drums, tonic, minor, scale."""
    name, data, info = job
    try:
        song = midi.read(data)
    except midi.Bad:
        return name, None
    tracks = corpus.lines_of(song, *info[:2])
    if not tracks:
        return name, None
    at = midi.clock(song)
    lines = [(t, l) for t, l in ((t, corpus.line_of(t.notes, at)) for t in tracks[:12]) if len(l) >= corpus.SHORTEST]
    if not lines:
        return name, None
    lead = max(range(len(lines)), key=lambda k: np.mean([p for _, _, p in lines[k][1]]) - 2.0 * k)
    track, line = lines[lead][0], lines[lead][1][:corpus.LONGEST]
    tonic, minor, mask, inside = corpus.key_of(song, line)
    if inside < 0.85:
        return name, None
    mine = {(round(s, 4), p) for s, _, p in line}
    rest = [(at(s), at(e), p, min(t.programs) if t.programs else 0) for t in song.tracks if not t.drums for s, e, p, _ in t.notes if t is not track or (round(at(s), 4), p) not in mine]
    rest = sorted(n for n in rest if n[1] > n[0] and n[0] < line[-1][1])
    if len(rest) < LEAST:
        return name, None
    drums = sorted({round(at(s), 3) for t in song.tracks if t.drums for s, _, _, _ in t.notes if at(s) < line[-1][1]})
    return name, (np.array(line, np.float32), np.array(rest[:20000], np.float32), np.array(drums[:20000], np.float32), tonic, minor, mask)


def build(workers=4, train=4000, seed=20261225):
    begin = time.time()
    bank, sources = np.load(corpus.BANK), json.loads(corpus.BANK.with_suffix(".sources.json").read_text(encoding="utf-8"))
    kind, info = genres(), corpus.table()
    exam = {s["file"]: int(t) for s, e, l, t in zip(sources, bank["exam"], bank["lead"], bank["tune"]) if e and l}
    other = {}
    for s, e, l, t in zip(sources, bank["exam"], bank["lead"], bank["tune"]):
        if not e and l:
            other.setdefault(int(t), []).append(s["file"])
    rng = np.random.default_rng(seed)
    names = [v[rng.integers(len(v))] for v in other.values()]
    modern = [n for n in names if kind.get(n, set()) & MODERN]
    plain = [n for n in names if not kind.get(n, set()) & MODERN]
    chosen = set(modern) | set(rng.permutation(plain)[:max(0, train - len(modern))].tolist())
    print(f"{len(exam)} songs of the exams, {len(modern)} modern and {len(chosen) - len(modern)} other ones to learn from", flush=True)

    def files():
        with tarfile.open(corpus.SOURCE / "mid.tar.gz", "r|gz") as tar:
            for m in tar:
                name = m.name.removeprefix("./")
                if m.isfile() and (name in exam or name in chosen) and m.size <= midi.LARGEST:
                    yield name, tar.extractfile(m).read(), info[name]
    out = []
    with Pool(workers) as pool:
        for name, r in pool.imap(one, files(), chunksize=16):
            if r is not None:
                out.append((name, r))
    join = lambda i: np.concatenate([r[i] for _, r in out]) if out else np.zeros(0)
    starts = lambda i: np.concatenate([[0], np.cumsum([len(r[i]) for _, r in out])])
    np.savez_compressed(BACKING, lead=join(0), lead_at=starts(0), rest=join(1), rest_at=starts(1), drums=join(2), drums_at=starts(2), tonic=np.array([r[3] for _, r in out]), minor=np.array([r[4] for _, r in out]),
                        mask=np.array([r[5] for _, r in out]), exam=np.array([n in exam for n, _ in out]), modern=np.array([bool(kind.get(n, set()) & MODERN) for n, _ in out]))
    BACKING.with_suffix(".names.json").write_text(json.dumps([n for n, _ in out]), encoding="utf-8")
    print(f"{BACKING.name}: {len(out)} songs with an accompaniment, {sum(n in exam for n, _ in out)} of the exams, {BACKING.stat().st_size / 1e6:.1f} MB, {time.time() - begin:.0f} s", flush=True)


class Songs:
    def __init__(self, path=BACKING):
        self.z = dict(np.load(path))

    def __len__(self):
        return len(self.z["tonic"])

    def __getitem__(self, k):
        z, cut = self.z, lambda n: self.z[n][self.z[n + "_at"][k]:self.z[n + "_at"][k + 1]]
        return dict(lead=cut("lead"), rest=cut("rest"), drums=cut("drums"), tonic=int(z["tonic"][k]), minor=int(z["minor"][k]), mask=int(z["mask"][k]), exam=bool(z["exam"][k]), modern=bool(z["modern"][k]))
