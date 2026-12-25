"""What the plug-in makes of a backing track, learned from songs of the training side: Source/DSP/HarmonicContext/BackingTables.h.

    .venv\\Scripts\\python.exe -I ML\\build_backing.py --learn <absolute path of zygote_tune_render.exe>

The accompaniments (backing.py) are played by a band of synthetic instruments (synth.py), heard by the listener of the plug-in (--listen), and
two things are fitted on what it heard, both by maximum likelihood:

  the key: a softmax over the 24 keys of 96 numbers, how much every degree sounds, sounds in the bass, carries a major or a minor triad, the mean of
      everything heard so far; with one gain by the seconds heard, because the mean of two seconds says less than that of thirty;
  the notes: log P(sung note | key, note before, what sounds) = log P(sung note | key, note before) + 36 numbers, by the interval from the note up to
      what sounds and by its degree over the root of the triad; with one gain by how long the note has lasted, half of it as each note is
      asked of again and again.

Judged on songs of the exams, which nothing was fitted on.
"""
from __future__ import annotations

import collections
import subprocess
import tempfile
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.io import wavfile
from scipy.optimize import minimize, minimize_scalar

from . import backing, synth

HEARD = backing.DATA / "heard"
TABLES = Path(__file__).resolve().parents[2] / "Source" / "DSP" / "HarmonicContext" / "BackingTables.h"
SECONDS = (2, 4, 8, 16, 30, 40)
MEMORY, SHARP, COLUMNS = 90.0, 8.0, 28                    # as in BackingHarmony.cpp; what --listen writes for every frame
TRIADS = np.zeros((24, 12))
for _r in range(12):
    TRIADS[_r, [_r, (_r + 4) % 12, (_r + 7) % 12]] = 1
    TRIADS[12 + _r, [_r, (_r + 3) % 12, (_r + 7) % 12]] = 1
FORMS = (TRIADS - 0.25) / np.sqrt(3 / 16) / 12
INTERVAL = np.array([[(n + i) % 12 for i in range(12)] for n in range(12)])                                # candidate note, interval up -> what sounds there
DEGREE = np.array([[(n - r) % 12 for r in range(12)] for n in range(12)])                                  # candidate note, root -> its degree


def triads(chroma):
    """P(triad): major on the twelve roots, then minor."""
    q = (chroma - chroma.mean(1, keepdims=True)) / (chroma.std(1, keepdims=True) + 1e-6) @ FORMS.T
    p = np.exp(SHARP * (q - q.max(1, keepdims=True)))
    return p / p.sum(1, keepdims=True)


def _one(job):
    exe, song, seconds = job
    s, rng = backing.Songs()[song], np.random.default_rng(1000 + song)
    begin = max(0.0, float(s["lead"][0, 0]) - 2.0)
    tuning = float(rng.normal(0, 12) if rng.random() < 0.8 else rng.uniform(-50, 50))
    rest = s["rest"][s["rest"][:, 1] > begin].copy()
    rest[:, 0], rest[:, 1] = np.maximum(rest[:, 0] - begin, 0), rest[:, 1] - begin
    with tempfile.TemporaryDirectory() as d:
        wavfile.write(Path(d) / "x.wav", synth.FS, synth.render(rest, s["drums"][s["drums"] >= begin] - begin, seconds, 7000 + song, tuning).T)
        subprocess.run([exe, "--listen", str(Path(d) / "x.wav"), str(Path(d) / "x.f32")], check=True, capture_output=True)
        return song, begin, tuning, np.fromfile(Path(d) / "x.f32", np.float32).reshape(-1, COLUMNS)


def hear(exe, what, count, seconds=40.0, workers=8, again=False):
    """What the listener hears in so many songs: [(song, second of the song at which it begins, tuning in cents, frames)]. Kept in ML/data/heard."""
    path = HEARD / f"{what}-{count}.npz"
    if again or not path.exists():
        z = backing.Songs().z
        songs = np.random.default_rng(5).permutation(np.flatnonzero({"train": ~z["exam"], "exam": z["exam"], "modern": z["exam"] & z["modern"]}[what]))[:count]
        with ProcessPoolExecutor(workers) as pool:
            got = list(pool.map(_one, [(exe, int(k), seconds) for k in songs]))
        HEARD.mkdir(parents=True, exist_ok=True)
        np.savez(path, song=[g[0] for g in got], begin=[g[1] for g in got], tuning=[g[2] for g in got], at=np.concatenate([[0], np.cumsum([len(g[3]) for g in got])]), frames=np.concatenate([g[3] for g in got]))
    z = dict(np.load(path))
    return [(int(s), float(b), float(t), z["frames"][z["at"][k]:z["at"][k + 1]]) for k, (s, b, t) in enumerate(zip(z["song"], z["begin"], z["tuning"]))]


def so_far(frames, hop=0.05):
    """For every frame the mean of chroma, bass and triads until then, and the seconds of sound it stands for (BackingHarmony::push)."""
    on = frames[:, 27] > 0.5
    x = np.concatenate([frames[:, 1:25], triads(frames[:, 1:13])], 1) * on[:, None]
    keep, out, seconds, s, w = np.exp(-hop / MEMORY), np.zeros((len(x), 48)), np.zeros(len(x)), np.zeros(48), 0.0
    for k in range(len(x)):
        s, w = keep * s + x[k], keep * w + on[k]
        out[k], seconds[k] = s / max(w, 1e-9), w * hop
    return out, seconds


# A song may change key: the last seconds then sound like the song so far, moved by some semitones.
UP = {1: 0.36, 2: 0.32, 3: 0.08, 4: 0.03, 5: 0.05, 7: 0.03, -1: 0.04, -2: 0.05, -3: 0.04}                      # how usual every move is (filter.UP)
BLOCK = 10                                                  # frames in a block of half a second
LATELY = {6: 6.7, 10: 7.5, 20: 9.0}                         # so many of them are the last seconds; what a difference of resemblance is worth then, in nats
PART = (0.20, 0.53, 0.10, 0.17)                             # of chroma, bass, major and minor triads (learned on 260 songs, like the numbers before)
RECENT, SURE = 0.004, 0.8                                   # how likely a change is, by the second; how sure of it one must be to follow, after five of them


def alike(now, past):
    """How much `now` (48) sounds like `past` moved by 0 to 11 semitones: correlation, part by part."""
    z = lambda v: (v.reshape(4, 12) - v.reshape(4, 12).mean(1, keepdims=True)) / (v.reshape(4, 12).std(1, keepdims=True) + 1e-6)
    a, b = z(now), z(past)
    return np.array([(np.roll(b, d, 1) * a).mean(1) for d in range(12)]) @ np.array(PART)


def key_of(total, frames, learned, hop=0.05):
    """log P(key) from sums of the 48 numbers over so many frames (BackingHarmony::conclude)."""
    s = frames * hop
    g = np.interp(np.log(max(s, 0.5)), np.log(learned["seconds"]), learned["gain"]) * min(s, 1.0)
    ln = g * (by_key((total / max(frames, 1e-9))[None])[0] @ learned["key"])
    return ln - ln.max() - np.log(np.exp(ln - ln.max()).sum())


def follow(frames, learned, hop=0.05):
    """log P(key) at every frame, of a track that may change key (BackingHarmony::push), and the changes it followed (frame, semitones)."""
    on = frames[:, 27] > 0.5
    x = np.concatenate([frames[:, 1:25], triads(frames[:, 1:13])], 1) * on[:, None]
    keep = np.exp(-hop / MEMORY)
    old, many = np.zeros(48), 0.0                                                # everything before the last blocks
    blocks, inside, out, moves, maybe = [], 0, np.zeros((len(x), 24)), [], {}
    now, count = np.zeros(48), 0.0                                               # the block going on
    for k in range(len(x)):
        old, many = old * keep, many * keep
        now, count, inside = now + x[k], count + on[k], inside + 1
        if inside == BLOCK:
            blocks.append((now, count))
            now, count, inside = np.zeros(48), 0.0, 0
            if len(blocks) > max(LATELY):
                old, many = old + blocks[0][0], many + blocks[0][1]
                blocks.pop(0)
            maybe, best = {}, None
            for last, worth in LATELY.items():
                if len(blocks) < last:
                    continue
                a, n = sum(b[0] for b in blocks[-last:]), sum(b[1] for b in blocks[-last:])
                p, m = old + sum(b[0] for b in blocks[:-last]), many + sum(b[1] for b in blocks[:-last])
                if n < 0.6 * last * BLOCK or m * hop < 5.0:                      # hardly anything, or nothing to compare it with
                    continue
                like = alike(a / n, p / m)
                recent = RECENT * last * BLOCK * hop
                z = {d: np.log(recent * q) + worth * (like[d % 12] - like[0]) for d, q in UP.items()}
                total = np.logaddexp.reduce([np.log(1 - recent), *z.values()])
                now_ = {d: np.exp(v - total) for d, v in z.items()}
                if sum(now_.values()) > sum(maybe.values()):
                    maybe = now_
                d = max(now_, key=now_.get)
                if last >= 10 and best is None and now_[d] > SURE:
                    best = d, last
            if best is not None:                                                 # what was before them is the same song, moved
                d, last = best
                turned = lambda v: np.roll(v.reshape(4, 12), d, 1).ravel()
                old, maybe = turned(old), {}
                blocks[:-last] = [(turned(s), n) for s, n in blocks[:-last]]
                moves.append((k, d))
        total, frames_ = old + sum((b[0] for b in blocks), np.zeros(48)) + now, many + sum(b[1] for b in blocks) + count
        if frames_ > 0:
            stays = np.exp(key_of(total, frames_, learned))
            p = (1 - sum(maybe.values())) * stays
            for d, c in maybe.items():                                           # not sure yet: both
                p = p + c * np.concatenate([np.roll(stays[:12], d), np.roll(stays[12:], d)])
            out[k] = np.log(p + 1e-12)
    return out, moves


def by_key(x):
    """n, 48 -> n, 24 keys, 96: the numbers of so_far() turned to every tonic, major and minor apart."""
    k = (np.arange(12)[None] + np.arange(12)[:, None]) % 12
    x = np.concatenate([x[:, 12 * p + k] for p in range(4)], 2)
    return np.concatenate([np.concatenate([x, 0 * x], 2), np.concatenate([0 * x, x], 2)], 1).astype(np.float32)


def written(song, seconds, step=0.1):
    """The same numbers from the notes themselves, as an ear would get them: for the thousands of songs that are not played."""
    r = song["rest"]
    n = int(seconds / step)
    c, b = np.zeros((n, 12)), np.zeros((n, 12))
    for start, end, pitch, _ in r:
        u, v, p = int((start - r[0, 0]) / step), int(np.ceil((min(end, start + 3) - r[0, 0]) / step)), int(pitch)
        if u >= n:
            break
        for up, how in ((0, 1.0), (7, 0.3), (4, 0.1)):                             # its second and third overtone
            c[u:v, (p + up) % 12] += how
        if p <= 55:
            b[u:v, p % 12] += 1
    c, b = (x / np.maximum(x.max(1, keepdims=True), 1e-9) for x in (c, b))
    on = c.max(1) > 0
    return np.concatenate([c[on], b[on], triads(c[on])], 1).mean(0) if on.sum() > 2 else None


def nll(w, x, before, y):
    """-log P(y) of a softmax over what `before` said plus x w."""
    q = before + x @ w
    q = q - q.max(1, keepdims=True)
    return np.log(np.exp(q).sum(1)) - q[np.arange(len(y)), y]


def fit(x, before, y, ridge):
    rows = np.arange(len(y))

    def f(w):
        q = before + x @ w
        p = np.exp(q - q.max(1, keepdims=True))
        p /= p.sum(1, keepdims=True)
        return -np.log(p[rows, y] + 1e-12).mean() + ridge * w @ w, np.einsum("nk,nkf->f", p, x) / len(y) - x[rows, y].mean(0) + 2 * ridge * w
    return minimize(f, np.zeros(x.shape[2]), jac=True, method="L-BFGS-B", options=dict(maxiter=400)).x


def melodies(songs):
    """How usual every degree is in a melody, and after every other one, by mode: what is known of a note before anything is heard."""
    usual, step = np.ones((2, 12)), np.zeros((2, 12, 12))
    for s in songs:
        d = (s["lead"][:, 2].astype(int) - s["tonic"]) % 12
        np.add.at(usual[s["minor"]], d, 1)
        np.add.at(step[s["minor"]], (d[:-1], d[1:]), 1)
    usual /= usual.sum(1, keepdims=True)
    step += 5 * usual[:, None]
    return usual, step / step.sum(2, keepdims=True)


def under(x, songs, usual, step, lasted=None):
    """The sung notes of what was heard: note, log P(note | key, note before), what sounds under it by interval and degree (n, 12, 36), its length. lasted: only that much of
    it, and only what had arrived by then."""
    out = [], [], [], []
    for k, begin, _, a in x:
        s, t, one = songs[k], a[:, 0] + begin, np.eye(12)
        c, p, l = np.roll(a[:, 1:13], -s["tonic"], 1), None, s["lead"]
        p = triads(c)
        for j, (start, end, pitch) in enumerate(l):
            if end > t[-1] or start < t[0] + 0.3 or (lasted and end - start < lasted):
                continue
            on = (t >= start - 0.03) & (t <= (min(end, start + lasted - 0.13) if lasted else end))
            if not on.any():
                if lasted:
                    continue
                on = np.arange(len(t)) == np.argmin(np.abs(t - start))
            h, g, m, d = c[on].mean(0), p[on].mean(0), s["minor"], (int(pitch) - s["tonic"]) % 12
            out[0].append(d)
            out[1].append(np.log(0.5 * usual[m] + 0.5 * step[m, (int(l[j - 1, 2]) - s["tonic"]) % 12] if j else usual[m]))
            out[2].append(np.concatenate([h[INTERVAL], np.einsum("r,nrd->nd", g[:12], one[DEGREE]), np.einsum("r,nrd->nd", g[12:], one[DEGREE])], 1))
            out[3].append(end - start)
    return np.array(out[0]), np.array(out[1]), np.array(out[2], np.float32), np.array(out[3])


def learn(exe, workers=8, again=False, write=True, sharp=None):
    global SHARP
    begin, SHARP = time.time(), sharp or SHARP
    songs, rng = backing.Songs(), np.random.default_rng(0)
    z = songs.z
    truth = lambda k: int(z["tonic"][k] + 12 * z["minor"][k])
    train, exam, modern = hear(exe, "train", 260, workers=workers, again=again), hear(exe, "exam", 90, workers=workers, again=again), hear(exe, "modern", 60, workers=workers, again=again)
    print(f"heard {time.time() - begin:.0f} s", flush=True)
    others = rng.permutation(np.flatnonzero(~z["exam"]))[:2400]

    def at(x):
        f = [so_far(a)[0][[min(len(a) - 1, int(s / 0.05) - 1) for s in SECONDS]] for *_, a in x]
        return np.array([by_key(v) for v in f]), np.array([[truth(k)] * len(SECONDS) for k, *_ in x])
    xh, yh = at(train)
    notes = [(written(songs[k], s), truth(k)) for s in (8, 30) for k in others]
    notes = [n for n in notes if n[0] is not None]
    x = np.concatenate([by_key(np.array([n[0] for n in notes]))] + 3 * [xh[:, 2:].reshape(-1, 24, 96)])
    y = np.concatenate([[n[1] for n in notes]] + 3 * [yh[:, 2:].ravel()])
    key = fit(x, 0.0, y, 3e-4)
    gain = [minimize_scalar(lambda g: nll(g * key, xh[:, s], 0.0, yh[:, s]).mean(), bounds=(0.02, 3), method="bounded").x for s in range(len(SECONDS))]
    scale = lambda k: (k % 12 + 3 * (k >= 12)) % 12
    for name, x in (("exam", exam), ("modern", modern)):
        xe, ye = at(x)
        best = (xe @ key).argmax(2)
        print(f"key, {name}: " + "  ".join(f"{s} s {np.mean(best[:, i] == ye[:, i]):.2f}/{np.mean(scale(best[:, i]) == scale(ye[:, i])):.2f}" for i, s in enumerate(SECONDS)) + "   (the key / its notes)", flush=True)
    usual, step = melodies([songs[k] for k in others])
    n, before, x, _ = under(train, songs, usual, step)
    agrees = fit(x, before, n, 3e-3)
    for name, h in (("exam", exam), ("modern", modern)):
        n2, b2, x2, d2 = under(h, songs, usual, step)
        g = nll(0 * agrees, x2, b2, n2) - nll(agrees, x2, b2, n2)
        print(f"notes, {name}: {g.mean():.3f} nats a note less (under 0.2 s {g[d2 < 0.2].mean():.3f}, over 0.5 s {g[d2 >= 0.5].mean():.3f})", flush=True)
    worth = []
    for s in (0.13, 0.18, 0.25, 0.35, 0.5, 0.8, 1.2):
        n, before, x, _ = under(train, songs, usual, step, s)
        worth.append((s, minimize_scalar(lambda g: nll(g * agrees, x, before, n).mean(), bounds=(0, 3), method="bounded").x))
    curve = minimize(lambda p: sum((g - p[0] * (1 - np.exp(-s / p[1]))) ** 2 for s, g in worth), (1.4, 0.3), method="Nelder-Mead").x
    print("a chord counts, by the seconds a note has lasted: " + "  ".join(f"{s:g} {g:.2f}" for s, g in worth) + f" = {curve[0]:.2f} (1 - exp (-s / {curve[1]:.2f}))   {time.time() - begin:.0f} s", flush=True)
    if write:
        row = lambda v: ", ".join(f"{a:.4f}f" for a in v)
        block = lambda v: ",\n          ".join(row(v[i:i + 12]) for i in range(0, len(v), 12))
        TABLES.write_text(f"""#pragma once

namespace zygote::tune
{{
// Written by ML/build_backing.py --learn, from songs of the training side only (ML/zt_ml/backing_fit.py).

/** What tells the key of an accompaniment, major and minor: how much every degree sounds, how much in the bass, major and minor triads on it. */
inline constexpr float kBackingKey[2][48] {{
        {{ {block(key[:48])} }},
        {{ {block(key[48:])} }}
}};
/** How far that is to be believed after so many seconds. */
inline constexpr float kBackingSeconds[] {{ {", ".join(f"{s:.1f}f" for s in SECONDS)} }}, kBackingGain[] {{ {row(gain)} }};
/** How a sung note agrees with what sounds under it: by the interval from the note up to that (0 the same, 7 a fifth above it), and by its degree
    over the root of a major and of a minor triad. */
inline constexpr float kBackingAgrees[3][12] {{ {{ {row(agrees[:12])} }},
        {{ {row(agrees[12:24])} }},
        {{ {row(agrees[24:])} }} }};
/** How much that counts for a long note, and in how many seconds it comes to it. */
inline constexpr double kBackingWorth = {curve[0]:.3f}, kBackingSoon = {curve[1]:.3f};
}} // namespace zygote::tune
""", encoding="utf-8", newline="\n")
        np.savez(HEARD / "learned.npz", key=key, gain=np.array(gain), seconds=np.array(SECONDS, float), agrees=agrees, worth=curve)
    return dict(key=key, gain=gain, agrees=agrees, worth=curve)
