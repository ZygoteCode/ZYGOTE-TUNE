"""From a score to the bank: which track is sung, its highest voice, the key, phrases that come back, the same tune in other
editions. With PyTorch also what the training draws from the bank."""
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import corpus  # noqa: E402


def number(v):
    out = [v & 0x7F]
    while v := v >> 7:
        out.insert(0, (v & 0x7F) | 0x80)
    return bytes(out)


chunk = lambda name, body: name + len(body).to_bytes(4, "big") + body
meta = lambda kind, body: bytes([0xFF, kind]) + number(len(body)) + body


def track(name, program, events):
    """events: (tick, on, pitch)"""
    body, last = b"\0" + meta(3, name.encode() + b"\0") + b"\0" + bytes([0xC0, program]), 0
    for tick, on, pitch in sorted(events):
        body += number(tick - last) + bytes([0x90, pitch, 80 if on else 0])
        last = tick
    return chunk(b"MTrk", body + b"\0" + meta(0x2F, b""))


def score(*tracks, sharps=0):
    head = b"\0" + meta(0x51, (500000).to_bytes(3, "big")) + b"\0" + meta(0x59, bytes([sharps & 255, 0])) + b"\0" + meta(0x2F, b"")
    return chunk(b"MThd", bytes([0, 1, 0, len(tracks) + 1, 1, 0xE0])) + chunk(b"MTrk", head) + b"".join(tracks)


def tune(pitches, below=None):
    out = []
    for k, p in enumerate(pitches):
        out += [(480 * k, 1, p), (480 * k + 470, 0, p)] + ([(480 * k, 1, p - below), (480 * k + 470, 0, p - below)] if below else [])
    return out


phrase = [67, 69, 71, 72, 74, 71, 67, 66, 67, 69, 62, 64, 66, 67]                        # G major
song = phrase + [74, 76, 78, 79, 78, 76, 74] + phrase
chords = [e for k in range(0, len(song), 2) for p in (43, 50, 55) for e in ((480 * k, 1, p), (480 * k + 900, 0, p))]
sung = (True, 40, "A song", "Nobody", "cc-zero")

name, why, lines = corpus.read_one(("a.mid", score(track("Piano", 0, chords), track("Tenor", 73, tune(song)), sharps=1), sung))
lead, pitch, dur, gap, place, mask, minor, inside = lines[0]
assert why == "ok" and len(lines) == 1 and lead and not minor and mask == sum(1 << d for d in (0, 2, 4, 5, 7, 9, 11)) and inside == 1.0
assert (np.diff(pitch.astype(int)) == np.diff(song)).all() and pitch[0] % 12 == 0             # the tonic is 0
assert abs(dur[3] - 0.4896) < 1e-3 and gap[0] == 1.0 and gap[1] < 0.02
assert place[2 + 21] == 2 and place[5 + 21] == 5 and place[14] == 14                          # the phrase that comes back is the same phrase

# A hymn printed on a piano staff: the top voice, only if the score has lyrics.
hymn = score(track("Grand Piano", 0, tune(song, below=4)), track("Grand Piano", 0, tune([p - 24 for p in song], below=5)), sharps=1)
_, why, lines = corpus.read_one(("b.mid", hymn, sung))
assert why == "ok" and (np.diff(lines[0][1].astype(int)) == np.diff(song)).all()
assert corpus.read_one(("b.mid", hymn, (False, 0) + sung[2:]))[1] == "nothing sung"
assert corpus.read_one(("c.mid", score(track("Tenor Sax", 66, tune(song))), (False, 0) + sung[2:]))[1] == "nothing sung"
assert corpus.read_one(("d.mid", b"MThd nonsense", sung))[1].startswith("unreadable")

# The same tune transposed and with a note split in two; another one; and an exam that must be found inside a longer song.
rng = np.random.default_rng(3)
other = [60 + int(x) for x in np.cumsum(rng.choice([-4, -2, -1, 1, 2, 3, 5], 60)) % 14]
split = [p + 5 for p in song[:9]] + [song[9] + 5] + [p + 5 for p in song[9:]]
group = corpus.clusters([[np.array(song)], [np.array(other)], [np.array(split)]])
assert group[0] == group[2] != group[1]
assert list(corpus.same_tune([[np.array(other + [p + 2 for p in song])], [np.array(other)]], [np.array(song)])) == [0, -1]

try:
    import torch
except ImportError:
    print("score to bank: all as it should be (no PyTorch here: the drawing is not tested)")
else:
    if corpus.BANK.exists():
        gen, train, exam = torch.Generator().manual_seed(1), corpus.Bank(), corpus.Bank(exam=True)
        note, dur, gap, mask, place = train.draw(512, 200, gen)
        assert note.shape == dur.shape == gap.shape == place.shape == (512, 200) and mask.shape == (512, 12)
        assert 0 <= note.min() and note.max() < 72 and dur.min() >= 0.07 and mask[:, 0].float().mean() > 0.99
        z = np.load(corpus.BANK)
        assert not set(z["tune"][z["exam"]]) & set(z["tune"][~z["exam"]])                    # no tune on both sides
        print(f"score to bank and drawing: all as it should be ({train.tunes} tunes to train on, {exam.tunes} kept aside)")
