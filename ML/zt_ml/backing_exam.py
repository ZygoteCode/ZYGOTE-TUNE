"""Does it help to hear the backing track? Songs with their accompaniment, played by the synthetic band and heard by the listener of the plug-in,
sung by six kinds of people of the simulator, read by the exact filter as in the plug-in.

    python -m zt_ml.backing_exam [--songs 24] [--on modern,exam] [--people ...] [--held 0.7]          after ML/build_backing.py --learn

The score is absolute: a song sung a semitone lower is not the same song when a track plays. Needs PyTorch; every kind of singer in a process of its own.
"""
from __future__ import annotations

import argparse
import multiprocessing as mp

import numpy as np
import torch

from . import backing, backing_fit, exams, filter, hearing, intent, singer

LENGTH, LAST, ARRIVES = 100, 38.0, 0.13          # stretches; seconds of a song; by how much the listener is late
COUNT = {"train": 260, "exam": 90, "modern": 60}


def leads(songs, ids, begin):
    """The sung lines as they are in the songs, in semitones from a low C: note, dur, gap, scale, second at which each begins, how many."""
    rows = []
    for k, t in zip(ids, begin):
        l = songs[k]["lead"]
        rows.append(l[(l[:, 0] >= t + 0.2) & (l[:, 1] < t + LAST)][:80])
    size, n = len(ids), max(len(r) for r in rows)
    note, dur, gap = torch.zeros(size, n, dtype=torch.long), torch.full((size, n), 0.05), torch.full((size, n), 0.5)
    mask, start = torch.zeros(size, 12, dtype=torch.bool), torch.zeros(size)
    for b, (k, l) in enumerate(zip(ids, rows)):
        p, m, s = l[:, 2].astype(int), len(l), songs[k]
        low = 12 * int(np.floor((p.min() - 12) / 12))
        first, end = l[:, 0], np.maximum(l[:, 1], l[:, 0] + 0.05)
        note[b, :m], note[b, m:] = torch.from_numpy(p - low), int(p[-1] - low)
        dur[b, :m], gap[b, 1:m] = torch.from_numpy(end - first), torch.from_numpy(np.maximum(0, first[1:] - end[:-1]))
        start[b] = float(first[0]) - 0.5
        mask[b] = torch.tensor([(s["mask"] >> ((d - s["tonic"]) % 12)) & 1 for d in range(12)], dtype=torch.bool)
    return note, dur, gap, mask, start, torch.tensor([len(r) for r in rows])


def told(heard, x, start, learned):
    """What BackingHarmony has said by the start of every stretch, log P(key); and what sounded under every stretch and under what each question had
    heard of it: chroma and triads, 36 numbers."""
    B, J, M = x["heard"].shape
    key, whole, part = np.zeros((B, J, 24), np.float32), np.zeros((B, J, 36), np.float32), np.zeros((B, J, M, 36), np.float32)
    for b, (_, begin, _, a) in enumerate(heard):
        so, seconds = backing_fit.so_far(a)
        t = a[:, 0] + begin
        ln = backing_fit.by_key(so) @ learned["key"] * (np.interp(np.log(np.maximum(seconds, 0.5)), np.log(learned["seconds"]), learned["gain"]) * np.clip(seconds, 0, 1))[:, None]
        ln -= ln.max(1, keepdims=True)
        ln -= np.log(np.exp(ln).sum(1, keepdims=True))
        total = np.concatenate([np.zeros((1, 36)), np.cumsum(np.concatenate([a[:, 1:13], backing_fit.triads(a[:, 1:13])], 1), 0)])
        mean = lambda p, q: (total[q] - total[p]) / max(1, q - p) if q > p else 0.0
        for j in range(int(x["count"][b])):
            u = float(x["at"][b, j] + start[b])
            key[b, j] = ln[max(0, np.searchsorted(t + ARRIVES, u) - 1)]
            p, q = np.searchsorted(t, u - 0.03), np.searchsorted(t, u + max(0.05, float(x["dur"][b, j])))
            whole[b, j] = mean(p, q)
            for m in range(M):
                part[b, j, m] = mean(p, min(q, np.searchsorted(t + ARRIVES, u + float(x["seconds"][b, j, m]))))
    return tuple(torch.from_numpy(v) for v in (key, whole, part))


def agree(sound, seconds, usual, learned, held):
    """log of how much more usual every pitch class is over what sounds (BackingHarmony::agree). usual: how usual without."""
    w = torch.tensor(learned["agrees"], dtype=torch.float32)
    c, major, minor = sound[..., :12], sound[..., 12:24], sound[..., 24:]
    f = c[..., torch.from_numpy(backing_fit.INTERVAL)] @ w[:12]
    root = (torch.arange(12)[:, None] - torch.arange(12)) % 12                                             # candidate note, degree -> root
    f = f + major[..., root] @ w[12:24] + minor[..., root] @ w[24:]
    f = f * (held * learned["worth"][0] * (1 - torch.exp(-seconds / learned["worth"][1])))[..., None] * (sound.abs().sum(-1, keepdim=True) > 0)
    while usual.dim() < f.dim():
        usual = usual[:, :, None]
    return f - torch.log((usual * torch.exp(f)).sum(-1, keepdim=True).clamp(min=1e-6))


def answer(x, track=None, asked_of=None):
    """The note the plug-in would play at every question."""
    _, _, asked, after, *_, calm = filter.listen(x["y"], x["dur"], x["steady"], x["count"], x["mask"], x["minor"], x["bold"], x["heard"], x["seconds"], True, track=track)
    notes = torch.round(x["heard"]).long()[..., None] + torch.arange(-filter.REACH, filter.REACH + 1)
    inside = x["mask"][:, None, None].expand(*notes.shape[:3], 12).gather(3, notes % 12) & (notes >= 0) & (notes < filter.ROWS)
    logp = asked + torch.log(after.gather(2, notes.flatten(2).clamp(0, filter.ROWS - 1)) + 1e-9).reshape(notes.shape)
    if asked_of is not None:
        logp = logp + asked_of.gather(3, notes % 12)
    return intent.choose(notes, torch.log_softmax(torch.where(inside, logp, -1e4), -1), calm, x["heard"], x["mask"], (0.0, 0.0))


@torch.no_grad()
def person(job):
    name, kinds, count, held, threads = job
    torch.set_num_threads(threads)
    songs, learned, out = backing.Songs(), dict(np.load(backing_fit.HEARD / "learned.npz")), {}
    usual = filter.profiles(torch.device("cpu"))[0]
    for kind in kinds:
        heard = backing_fit.hear(None, kind, COUNT[kind])[:count]
        ids = [h[0] for h in heard]
        note, dur, gap, mask, start, many = leads(songs, ids, [h[1] for h in heard])
        size, gen = len(ids), torch.Generator().manual_seed(77)
        who = exams.person(name, size, gen)
        y, _ = singer.sing(note, dur, gap, who, gen, torch.arange(note.shape[1]).expand(size, -1))
        x = hearing.hear(note, y, dur, gap, mask, who, gen, LENGTH, 4, False, None)
        over = (gap + dur).cumsum(1).gather(1, (many - 1)[:, None])
        x["count"] = torch.minimum(x["count"], (x["at"] < over).sum(1)).clamp(min=2)
        tonic, minor = (torch.tensor([int(songs.z[v][k]) for k in ids]) for v in ("tonic", "minor"))
        x = x | dict(mask=mask, minor=minor > 0, bold=torch.full((size,), exams.AMOUNT))
        weight = x["weight"] * (x["label"] >= 0) * (torch.arange(LENGTH) < x["count"][:, None])[..., None]
        key, whole, part = told(heard, x, start, learned)
        free = x | dict(mask=torch.ones_like(mask))
        up = (12 - tonic) % 12                                                   # with a key set pitches are counted from the tonic
        turned = lambda v: v.gather(-1, ((torch.arange(12)[None] - up[:, None]) % 12).reshape(size, *[1] * (v.dim() - 2), 12).expand_as(v))
        known = x | dict(y=x["y"] + up[:, None], heard=x["heard"] + up[:, None, None], mask=mask.gather(1, (torch.arange(12)[None] - up[:, None]) % 12))
        said = {"nobody set a key": answer(free), "the right key set": answer(known) - up[:, None, None]}
        over_key = usual[torch.where(minor > 0, 12, 0)][:, None].expand(-1, LENGTH, -1)
        for h in held:
            likely = torch.exp(key) @ usual
            c, q = agree(whole, x["dur"], likely, learned, h), agree(part, x["seconds"], likely, learned, h)
            tag = f" ({h:g})" if len(held) > 1 else ""
            said["a track, no key set" + tag] = answer(free, dict(key=key, chord=c), q)
            spin = lambda s: torch.cat([turned(s[..., i:i + 12]) for i in (0, 12, 24)], -1)
            c, q = agree(spin(whole), x["dur"], over_key, learned, h), agree(spin(part), x["seconds"], over_key, learned, h)
            said["a track, the right key set" + tag] = answer(known, dict(key=key, chord=c), q) - up[:, None, None]
        for lab, k in said.items():
            out[kind, lab] = (((k == x["label"]) * weight).sum((1, 2)) / weight.sum((1, 2)).clamp(min=1e-6)).numpy()
    return name, out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--songs", type=int, default=24)
    ap.add_argument("--on", default="exam,modern")
    ap.add_argument("--people", default=",".join(exams.PEOPLE))
    ap.add_argument("--held", default="0.7")
    ap.add_argument("--threads", type=int, default=2)
    a = ap.parse_args()
    people = a.people.split(",")
    with mp.Pool(len(people)) as pool:
        said = dict(pool.map(person, [(p, a.on.split(","), a.songs, [float(h) for h in a.held.split(",")], a.threads) for p in people]))
    print("%-44s" % "share of the time on the right note" + "".join(f"{p:>9s}" for p in people) + "     mean")
    for kind, lab in said[people[0]]:
        v = [100 * said[p][kind, lab].mean() for p in people]
        print("%-44s" % f"{kind}: {lab}" + "".join(f"{s:9.1f}" for s in v) + f"{np.mean(v):9.1f}")


if __name__ == "__main__":
    main()
