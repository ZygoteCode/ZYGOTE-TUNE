"""Notes meant, on real melodies sung badly (the benchmark of Research/Python/run_rescue_benchmark.py) and on long songs.

    python -m zt_ml.evaluate_intent [runs/<name>/net.pt ...]

Share of the sung time on the note that was meant, and more than two semitones away from it. Segmentation given (the true
stretches), whole stretch heard: this compares decisions, not the plug-in. The benchmark singers and melodies come from
recordings and from another simulator; nothing here was used in training.
"""
from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
import torch

from . import bayes, corpus, hearing, keys, melody, motif, singer, songs as batches, tunes
from .decoder import nearest
from .intent import IntentNet

WORK = Path(__file__).resolve().parents[2] / "Research" / "Signals" / "generated" / "real" / "rescue"
SINGERS = ("in tune", "always off", "squeezed", "unsteady", "poor", "hopeless")
MAJOR, MINOR = [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10]


def songs(name, only=""):
    """Padded batch of the benchmark: y, dur, gap, note, mask, minor, valid. Pitches from the tonic."""
    rows = []
    for f in sorted((WORK / "truth").glob(f"{only}*.npz")):
        z = dict(np.load(f))
        a = np.fromfile(WORK / f"{name}_standard" / f"{f.stem}.trk", dtype=np.float32).reshape(-1, 9)
        t, v, c = a[:, 0], a[:, 1] > 0.5, a[:, 3]
        y = [c[(t >= s) & (t <= e) & v] for s, e in zip(z["start"], z["end"])]
        keep = np.array([len(k) > 4 for k in y])
        y = np.array([k.mean() if len(k) else 0.0 for k in y])[keep] / 100 - int(z["root"])
        low = 12 * max(0, int(np.floor(y.min() / 12)) - 1)                      # the lowest tonic: rows of the network
        y = y - low
        s, e = z["start"][keep], z["end"][keep]
        rows.append((y, e - s, np.maximum(0, s - np.concatenate([[s[0] - 1], e[:-1]])), z["note"][keep] - int(z["root"]) - low, bool(z["minor"])))
    J = max(len(r[0]) for r in rows)
    pad = lambda k: torch.tensor(np.stack([np.pad(r[k].astype(np.float32), (0, J - len(r[k])), mode="edge") for r in rows]))
    minor = torch.tensor([r[4] for r in rows])
    mask = torch.zeros(len(rows), 12, dtype=torch.bool)
    for i, m in enumerate(minor):
        mask[i, MINOR if m else MAJOR] = True
    valid = torch.arange(J)[None] < torch.tensor([len(r[0]) for r in rows])[:, None]
    return pad(0), pad(1), pad(2), pad(3).long(), mask, minor, valid


def hide_key(batch, seed=7):
    """The same songs when nobody has set the key: every semitone allowed, the tonic anywhere."""
    y, dur, gap, note, mask, minor, valid = batch
    turn = torch.randint(0, 12, (len(y), 1), generator=torch.Generator().manual_seed(seed))
    return y + turn, dur, gap, note + turn, torch.ones_like(mask), torch.zeros_like(minor), valid


def exact(amount=0.6, **how):
    """The plug-in 0.7.0 (memory=False, steps=False), or with the memory of the phrases (motif.py). No network."""
    def call(y, dur, gap, mask, minor):
        key = bayes.prior_of(mask, minor, ~mask.all(1), amount)
        return motif.recall(y, dur, bayes.follow(y, dur, mask, minor, ~mask.all(1), None, amount)[1], key, **how)[1].argmax(-1)
    return call


def key_and_singer(amount=0.6):
    """No key set: 24 keys and the singer, together and exactly (keys.py). Uses the key when there is one."""
    def call(y, dur, gap, mask, minor):
        return keys.follow(y, dur, amount)[0].argmax(-1)
    return call


def network(path):
    z = torch.load(path, map_location="cpu", weights_only=True)
    net = IntentNet(**z["config"])
    net.load_state_dict(z["weights"])
    net.eval()

    def call(y, dur, gap, mask, minor):
        n, p = net(**batches.inputs_of(y, dur, gap, mask, ~mask.all(1), studio=not net.causal))
        return n[:, :, 0].gather(2, p[:, :, 0].argmax(-1, keepdim=True))[..., 0]
    return f"{Path(path).parent.name} ({z['notes'] / 1e6:.1f} M notes)", call


def table(what, methods, sets, hidden=False):
    """hidden: nobody knows the key, so a song that is right but a semitone or two lower or higher throughout counts as
    right: without an accompaniment there is no telling, and what is heard is a song in tune."""
    print(what)
    for label, call in methods:
        cells = []
        for _, (y, dur, gap, note, mask, minor, valid) in sets:
            k, w = call(y, dur, gap, mask, minor), dur * valid
            shifts = range(-2, 3) if hidden else (0,)
            right, far = (torch.stack([(f(k + s - note) * w).sum(1) for s in shifts]) for f in (lambda d: d == 0, lambda d: d.abs() > 2))
            best = right.argmax(0, keepdim=True)
            cells.append(f"{right.gather(0, best).sum() / w.sum():.3f}/{far.gather(0, best).sum() / w.sum():.3f}")
        print(f"  {label:27s} " + " | ".join(f"{s} {c}" for (s, _), c in zip(sets, cells)), flush=True)


def long_songs(size=300, length=120, start=40):
    """Songs of the generator with a singer already known for `start` notes, by median error."""
    gen = torch.Generator().manual_seed(99)
    note, dur, gap, mask, place = melody.generate(size, length, gen, places=True)
    y = singer.sing(note, dur, singer.draw(size, gen), gen, place)
    miss, late, sets = (y - note).abs().median(1).values, torch.arange(length).expand(size, length) >= start, []
    for lo, hi in ((0, 0.2), (0.2, 0.4), (0.4, 0.7), (0.7, 1.1), (1.1, 3.0)):
        k = (miss >= lo) & (miss < hi)
        sets.append((f"{100 * lo:.0f}-{100 * hi:.0f} ct", (y[k], dur[k], gap[k], note[k], mask[k], batches.minor_of(mask[k]), late[k])))
    return sets


PEOPLE = {   # offset, squeeze, error of a note, share of the error that comes back with the phrase (semitones)
    "trained": (0.0, 1.0, 0.12, 0.3), "flat": (-0.55, 1.0, 0.25, 0.3), "narrow": (0.2, 0.8, 0.25, 0.3), "amateur": (-0.25, 0.95, 0.40, 0.4),
    "poor": (-0.5, 0.88, 0.60, 0.4), "lost": (0.7, 0.8, 0.95, 0.4)}


def tune_songs(copies=4, seed=5, rough=0.0):
    """The 18 traditional tunes with all their verses, sung by six kinds of people, each `copies` times. rough: the
    performance is cut into stretches as the plug-in does it (hearing.py), pieces and passing stretches included."""
    return people_sing(*(v.repeat_interleave(copies, 0) for v in tunes.songs()), torch.Generator().manual_seed(seed), rough)


def corpus_songs(size=160, length=128, seed=6, rough=1.0, once=False):
    """Real tunes kept aside (corpus.py), from their first note, sung by the same six kinds of people. A short song goes on
    with another verse; once: only the first time through counts, when a phrase can come back only if the tune repeats it."""
    gen, bank = torch.Generator().manual_seed(seed), corpus.Bank(exam=True)
    note, dur, gap, mask, place = bank.draw(size, length, gen, beginning=1.0)
    first = torch.cat([torch.zeros(size, 1, dtype=torch.bool), place[:, 1:] == 0], 1).cumsum(1) == 0
    return people_sing(note, dur, gap, place, mask, first if once else torch.ones_like(first), gen, rough)


def people_sing(note, dur, gap, place, mask, valid, gen, rough):
    """The same songs for each of PEOPLE."""
    sets, B = [], len(note)
    one = lambda v: torch.full((B, 1), float(v))
    for name, (offset, squeeze, error, habit) in PEOPLE.items():
        sign = torch.where(torch.rand(B, 1, generator=gen) < 0.7, 1.0, -1.0)
        who = {"offset": sign * offset, "squeeze": one(squeeze), "error": one(error), "habit": one(habit), "wander": one(0.03), "follow": one(0.25),
               "short": one(0.0), "flat": one(0.0), "wrong": one(0.0), "breath": one(0.10)}
        y = singer.sing(note, dur, who, gen, place)
        if rough:
            meant, y, d, g, there = hearing.hear(torch.where(valid, note, -1), y, dur, gap, who, gen, rough)
            allowed = mask.gather(1, meant.clamp(min=0) % 12)                    # an accidental is no note of the key set in the plug-in
            sets.append((name, (y, d, g, meant, mask, batches.minor_of(mask), there & (meant >= 0) & allowed)))
        else:
            sets.append((name, (y, dur, gap, note, mask, batches.minor_of(mask), valid)))
    return sets


@torch.no_grad()
def main():
    torch.set_num_threads(1)
    ap = argparse.ArgumentParser()
    ap.add_argument("nets", nargs="*")
    ap.add_argument("--sets", default="tunes,real,simulated,tunes-hidden,real-hidden")
    ap.add_argument("--exact", action="store_true", help="also the exact methods without a network")
    a = ap.parse_args()
    methods = [("nearest allowed note", lambda y, d, g, m, mi: nearest(y, m)), ("plug-in 0.7.0, amount 60", exact(memory=False, steps=False))]
    if a.exact:
        methods += [("+ steps", exact(memory=False)), ("+ steps + phrases", exact()), ("key and singer together", key_and_singer())]
    methods += [network(p) for p in a.nets]
    kinds = {"real": ("91 real melodies sung badly", lambda: [(s, songs(s)) for s in SINGERS]),
             "simulated": ("songs of 120 notes, from the 40th on, by median error", long_songs),
             "tunes": ("18 traditional tunes with their verses", tune_songs),
             "rough": ("18 traditional tunes, cut into stretches as the plug-in does it", lambda: tune_songs(rough=1.0)),
             "corpus": ("160 real tunes kept aside, 128 notes, as the plug-in cuts them", corpus_songs),
             "once": ("the same, only the first time through the tune", lambda: corpus_songs(once=True))}
    for name in a.sets.split(","):
        what, sets = kinds[name.split("-")[0]][0], kinds[name.split("-")[0]][1]()
        hidden = name.endswith("hidden")
        table(what + (", key NOT set (up to a fixed transposition)" if hidden else ", key set"), methods, [(s, hide_key(b)) for s, b in sets] if hidden else sets, hidden)


if __name__ == "__main__":
    main()
