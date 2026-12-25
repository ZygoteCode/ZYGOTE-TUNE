"""The examination of the note-intent networks, in the questions the plug-in asks.

    python -m zt_ml.exams [runs/<name>/net.pt ...] [--sets voices-live,songs-standard,corpus] [--device cuda] [--normal]     (--normal: the
                                                                                    normal mode too, where no network is asked)

voices, songs   what the C++ planner told and asked on 91 real recordings and 18 whole songs (build_replay.py), Live and Standard
corpus          887 real tunes kept aside, sung by six kinds of people of the simulator (hearing.py for what is told and asked)

live-free, corpus-free: nobody set a key (Chromatic, as the plug-in comes). A melody sung in one key throughout is right then, whatever
the key: a song sung a semitone low is the same song.

Share of the sung time in which the most likely note is the one that was meant, short notes and first moments included. The
published plug-in (0.7.0, Rescue) answers the same questions with its own filter (published.py); neither has the hysteresis
of the planner here. Nothing of this was used in training.
"""
from __future__ import annotations

import argparse
import functools
import json
import zlib
from pathlib import Path

import numpy as np
import torch

from . import corpus, filter, hearing, intent, published, singer, songs

AMOUNT = 0.6      # Rescue Amount, as the plug-in comes; the normal mode is 0
MARGIN = 3.5, 3.25 # how sure the filter must be in the normal mode, with a key set and with none (calibrate.py none; IntentDecoder::kMargin)
SHORT = 0.1       # seconds: in a whole take what is shorter is hardly ever a note of its own, and the exact filter reads it (TakeReader::kShort)
DATA = Path(__file__).resolve().parents[1] / "data"
PEOPLE = {   # offset, intervals, error on a note of 0.45 s, share of it that comes back with the phrase, wander for each note (semitones)
    "trained": (0.0, 1.0, 0.08, 0.3, 0.010), "flat": (-0.55, 1.0, 0.18, 0.3, 0.02), "narrow": (0.2, 0.8, 0.18, 0.3, 0.02), "amateur": (-0.25, 0.95, 0.30, 0.4, 0.03),
    "poor": (-0.5, 0.88, 0.45, 0.4, 0.03), "lost": (0.7, 0.8, 0.75, 0.4, 0.04)}


def person(name, size, gen):
    offset, squeeze, error, habit, wander = PEOPLE[name]
    one = lambda v: torch.full((size, 1), float(v))
    sign = torch.where(torch.rand(size, 1, generator=gen) < 0.7, 1.0, -1.0)
    return {"offset": sign * offset, "squeeze": one(squeeze), "error": one(error), "habit": one(habit), "power": one(0.45), "wander": one(wander), "follow": one(0.0),
            "blur": one(0.12), "short": one(0.0), "middle": one(0.0), "wrong": one(0.0), "low": one(0.6), "lean": one(0.0)}


def corpus_set(size=120, length=120, seed=6, studio=False, live=None, free=False, modern=False):
    """(name of the person, batch) for each of PEOPLE: the same tunes, sung quickly and slowly. free: nobody set the key. modern: only modern music."""
    gen, bank, out = torch.Generator().manual_seed(seed), corpus.Bank(exam=True, share=1.0 if modern else None), []
    note, dur, gap, mask, place = bank.draw(size, round(0.8 * length), gen, beginning=1.0)
    if free:
        note, mask = note + (torch.rand(size, 1, generator=gen) * 12).long(), torch.ones_like(mask)
    pace = torch.exp(-0.25 + 0.40 * torch.randn(size, 1, generator=gen)).clamp(0.3, 1.6)
    dur, gap = hearing.breathe(note, (dur * pace).clamp(0.05, 6), gap * pace.clamp(min=0.6), gen)
    for name in PEOPLE:
        who = person(name, size, gen)
        y, _ = singer.sing(note, dur, gap, who, gen, place)
        meant = note + torch.round(who["offset"]).long() if free else note       # see songs.make
        x = hearing.hear(meant, y, dur, gap, mask, who, gen, length, 6, studio, live)
        out.append((name, x | dict(mask=mask, minor=songs.minor_of(mask), bold=torch.full((size,), AMOUNT))))
    return out


def replay_set(name):
    z = dict(np.load(DATA / f"replay-{name}.npz"))
    names = [str(n) for n in z.pop("names")]
    who = z.pop("singer")
    z.pop("song", None)
    t = {k: torch.as_tensor(v) for k, v in z.items()}
    t["whole"], t["bold"] = torch.full(t["y"].shape, -1), torch.full((len(t["y"]),), AMOUNT)
    return [(n, {k: v[torch.as_tensor(who == i)] for k, v in t.items()}) for i, n in enumerate(names)]


SETS = {f"{s}-{m}": functools.partial(replay_set, f"{s}-{m}") for s in ("voices", "songs", "people") for m in ("live", "standard", "live-free", "standard-free")}
SETS |= {f"{s}-studio{f}": functools.partial(lambda k: whole_take(replay_set(k)), f"{s}-live{f}") for s in ("voices", "songs", "people") for f in ("", "-free")}
SETS |= {f"{n}{'-studio' * s}{'-free' * f}": functools.partial(corpus_set, studio=s, free=f, modern=n == "modern") for n in ("corpus", "modern") for s in (False, True) for f in (False, True)}


def whole_take(sets):
    """The same performances read again when they are over, a decision for every stretch (the studio): one question each, about all of it."""
    out = []
    for name, x in sets:
        sung = x["weight"] * (x["label"] >= 0)
        best = sung.argmax(-1, keepdim=True)
        one = lambda v: v[..., None]
        # The note that was sung for most of it.
        votes = torch.stack([(sung * (x["label"] == x["label"].gather(-1, torch.full_like(best, m)))).sum(-1) for m in range(sung.shape[-1])], -1)
        label = torch.where(sung.sum(-1) > 0, x["label"].gather(-1, votes.argmax(-1, keepdim=True))[..., 0], -1)
        inside = torch.arange(x["y"].shape[1])[None] < x["count"][:, None]
        out.append((name, x | dict(label=one(torch.where(inside, label, -1)), heard=one(x["y"]), seconds=one(x["dur"]), rested=one(x["steady"]), weight=one(sung.sum(-1) * inside))))
    return out


def nearest(x):
    return intent.nearest(x["heard"], x["mask"])


def remembered(call):
    """Slow answers that never change are kept in ML/runs/exams."""
    def ask(x):
        path = DATA.parent / "runs" / "exams" / f"{call.__name__}-{zlib.crc32(b''.join(x[k].numpy().tobytes() for k in ('y', 'steady', 'heard', 'mask'))):08x}.pt"
        if not path.exists():
            path.parent.mkdir(parents=True, exist_ok=True)
            torch.save(call(x), path)
        return torch.load(path, weights_only=True)
    return ask


@remembered
def released(x, amount=0.6):
    """Rescue of 0.7.0: it learns only from what rested for more than 60 ms, and by how long it rested."""
    known = ~x["mask"].all(1)
    now, _, _, _ = published.follow(x["y"], x["steady"], x["mask"], x["minor"], known, x["heard"], amount, x["steady"] > 0.06)
    return (now + torch.log(published.prior_of(x["mask"], x["minor"], known, amount) + 1e-12)[:, None, None]).argmax(-1)


ASKED = ("y", "dur", "steady", "count", "mask", "minor", "bold", "heard", "seconds")
ENGINE = zlib.crc32(b"".join((Path(__file__).parent / f).read_bytes() for f in ("filter.py", "steps.py")))


def listened(x, causal, keep=False):
    """What the exact filter says of these songs. keep: in ML/runs/exams, for the next network: with no key set it takes a minute or two for every exam, and it
    changes only when the filter does."""
    if not keep:
        return filter.listen(*(x[k] for k in ASKED), causal)
    device = x["y"].device
    mark = zlib.crc32(b"".join(x[k].cpu().numpy().tobytes() for k in ASKED), ENGINE + causal)
    path = DATA.parent / "runs" / "exams" / f"listened-{mark:08x}-{len(x['y'])}-{device.type}.pt"
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        torch.save(tuple(v.cpu() for v in filter.listen(*(x[k] for k in ASKED), causal)), path)
    return tuple(v.to(device) for v in torch.load(path, weights_only=True))


class Exact(torch.nn.Module):
    """The plug-in without a network: what the exact filter says (SongFilter::look). Asked like a network."""

    def __init__(self, causal=True):
        super().__init__()
        self.causal, self.guard = causal, (0.0, 0.0)
        self.register_parameter("nothing", torch.nn.Parameter(torch.zeros(())))    # where to compute

    def forward(self, y, dur, steady, count, mask, minor, bold, heard, seconds, exact=None, **_):
        filter.HALF = set()
        _, _, asked, after, *_, calm = exact or filter.listen(y, dur, steady, count, mask, minor, bold, heard, seconds, self.causal)
        notes = torch.round(heard).long()[..., None] + torch.arange(-filter.REACH, filter.REACH + 1, device=y.device)
        flat = notes.flatten(2)
        inside = mask[:, None].expand(*flat.shape[:2], 12).gather(2, flat % 12) & (flat >= 0) & (flat < filter.ROWS)
        logp = asked.flatten(2) + torch.log(after.gather(2, flat.clamp(0, filter.ROWS - 1)) + 1e-9)
        return notes, torch.log_softmax(torch.where(inside, logp, -1e4).reshape(notes.shape), -1), [], calm


def network(path, device="cpu"):
    """A trained network, with the guard calibrate.py found for it (0 before). On the card everything is computed in 32 bits, as in the
    plug-in."""
    filter.HALF = set()
    z = torch.load(path, map_location=device, weights_only=True)
    net = intent.IntentNet(**z["config"]).to(device)
    net.load_state_dict(z["weights"])
    net.eval()
    net.use = z.get("use", [True, True])                                          # with a key set, with none
    safety = Path(path).parent / "safety.json"
    net.guard = json.loads(safety.read_text(encoding="utf-8"))["guard"] if safety.exists() else (0.0, 0.0)
    return net


def ask(net, x, keep=False):
    """Notes, their log p, and how sure it is of a singer in tune: what a network says, and in a whole take the exact filter of the scraps between the notes, of
    which a network knows no more; for the rest a mixture of the two (intent.together)."""
    filter.HALF = set()
    known = listened(x, net.causal, keep)
    if isinstance(net, Exact):
        notes, logp, _, calm = net(**x, exact=known)
        return notes, logp, calm
    exact = Exact(net.causal).to(next(net.parameters()).device)
    notes, logp, _, calm = net(**x, exact=known)
    alone = exact(**x, exact=known)[1]
    both = intent.together(alone, logp, calm)
    return notes, both if net.causal else torch.where((x["dur"] < SHORT)[..., None, None], alone, both), calm


@torch.no_grad()
def read(net, x, keep=False):
    """The same for all questions, a part at a time. Songs a network was not made for are read without it, as in the plug-in; a batch is all of
    one case."""
    device, out = next(net.parameters()).device, []
    if not getattr(net, "use", (True, True))[bool(x["mask"].all())]:
        net = Exact(net.causal).to(device)
    part = 32 if device.type == "cpu" else 256
    for i in range(0, len(x["y"]), part):
        out.append(tuple(v.cpu() for v in ask(net, {k: v[i:i + part].to(device) for k, v in x.items()}, keep)))
    return tuple(torch.cat(p) for p in zip(*out))


def answers(net, x):
    """What the plug-in would play in Rescue."""
    return intent.choose(*read(net, x, keep=True), x["heard"], x["mask"], net.guard)


def careful(net, x):
    """What it would play in the normal mode, where nobody said anything of the singer."""
    notes, logp, _ = read(net, x | dict(bold=torch.zeros_like(x["bold"])), keep=True)
    return intent.overrule(notes, logp, x["seconds"], x["heard"], x["mask"], MARGIN[bool(x["mask"].all())])


def difference(x_all, songs_, a, b, draws=2000):
    """How much better a is than b, in points of the sung time, paired by song: mean and 95 % interval of a bootstrap over the songs.
    x_all: the batches of a set, songs_: the name of the song of every performance; a, b: what each method said."""
    names, rng = sorted({n for s in songs_ for n in s}), np.random.default_rng(0)

    def table(said):
        t = np.zeros((len(x_all), len(names), 2))
        for i, (x, s, k) in enumerate(zip(x_all, songs_, said)):
            w = x["weight"] * (x["label"] >= 0)
            up = [((k == x["label"] + u) * w).sum((1, 2)) for u in ((0,) if not bool(x["mask"].all()) else range(-3, 4))]
            right, asked = torch.stack(up).amax(0).numpy(), w.sum((1, 2)).numpy()
            for n, r, q in zip(s, right, asked):
                t[i, names.index(n)] += (r, q)
        return t
    score = lambda t, k: (t[:, k, 0].sum(1) / np.maximum(t[:, k, 1].sum(1), 1e-9)).mean()
    ta, tb, every = table(a), table(b), np.arange(len(names))
    d = [100 * (score(ta, k) - score(tb, k)) for k in (rng.integers(0, len(names), len(names)) for _ in range(draws))]
    return 100 * (score(ta, every) - score(tb, every)), *np.percentile(d, [2.5, 97.5])


def share(x, said, since=0.0, until=99.0):
    allowed = x["mask"][:, None, None].expand(*x["label"].shape, 12).gather(-1, x["label"].clamp(min=0)[..., None] % 12)[..., 0]
    w = x["weight"] * (x["label"] >= 0) * allowed
    # No key set: the whole song a few semitones higher or lower is right too, but the same for all of its notes.
    up = torch.stack([((said == x["label"] + u) * w).sum((1, 2)) for u in range(-3, 4)]).argmax(0) - 3 if bool(x["mask"].all()) else torch.zeros(len(said), dtype=torch.long)
    w = w * (x["seconds"] >= since) * (x["seconds"] < until)
    return ((said == x["label"] + up[:, None, None]) * w).sum().item() / max(w.sum().item(), 1e-9)


@torch.no_grad()
def report(methods, sets, early=False, answered=None):
    """Prints a table for every set and returns {method: mean over the sets of the mean over the singers}. answered: a dictionary that gets
    what every method said, set by set."""
    total = {m: [] for m, _ in methods}
    for s in sets:
        batches = SETS[s]()
        print(f"{s}: " + " | ".join(n for n, _ in batches) + " | mean" + ("   (first 0.1 s of what is heard | later)" if early else ""))
        for m, call in methods:
            said = [call(x) for _, x in batches]
            if answered is not None:
                answered[s, m] = said
            a = [share(x, k) for (_, x), k in zip(batches, said)]
            total[m].append(sum(a) / len(a))
            more = "   (%.3f | %.3f)" % tuple(sum(share(x, k, *w) for (_, x), k in zip(batches, said)) / len(a) for w in ((0, 0.1), (0.1, 99))) if early else ""
            print(f"  {m:26s} " + " | ".join(f"{v:.3f}" for v in a) + f" | {total[m][-1]:.4f}{more}", flush=True)
    return {m: sum(v) / len(v) for m, v in total.items()}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("nets", nargs="*")
    ap.add_argument("--sets", default="voices-live,voices-live-free,songs-live,songs-live-free,corpus,corpus-free")
    ap.add_argument("--device", default="cpu")
    ap.add_argument("--normal", action="store_true", help="the normal mode too, where the nearest note is left only when the filter is sure")
    a = ap.parse_args()
    torch.set_num_threads(1)
    methods = [("nearest note", nearest), ("0.7.0, Rescue", released)]
    alone = {causal: Exact(causal).to(a.device) for causal in (True, False)}
    methods.append(("no network", lambda x: answers(alone[x["heard"].shape[-1] > 1], x)))          # the studio asks once
    for p in a.nets:
        methods.append((Path(p).parent.name, functools.partial(answers, network(p, a.device))))
    if a.normal:
        methods.append(("normal mode", lambda x: careful(alone[True], x)))
    for s in a.sets.split(","):
        said, here = {}, [m for m in methods if m[0] != "normal mode" or "studio" not in s]
        report(here, [s], early=True, answered=said)
        file = DATA / f"replay-{s.replace('studio', 'live')}.npz"
        if file.exists():
            z, sets = np.load(file), [x for _, x in SETS[s]()]
            names = [list(z["song"][z["singer"] == i]) for i in range(len(sets))]
            for m, _ in here[2:]:
                for other in ("0.7.0, Rescue", "no network")[:1 if m == "no network" else 2]:
                    print("  %s against %s: %+.1f points of the time, 95 %% between %+.1f and %+.1f" % (m.strip(), other, *difference(sets, names, said[s, m], said[s, other])), flush=True)


if __name__ == "__main__":
    main()
