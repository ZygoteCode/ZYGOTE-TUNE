"""The MIDI reader: a file written here is read back, and damaged ones are refused or read, never anything else."""
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import midi  # noqa: E402


def number(v):
    out = [v & 0x7F]
    while v := v >> 7:
        out.insert(0, (v & 0x7F) | 0x80)
    return bytes(out)


def chunk(name, body):
    return name + len(body).to_bytes(4, "big") + body


meta = lambda kind, body: bytes([0xFF, kind]) + number(len(body)) + body
conductor = b"\0" + meta(0x51, (400000).to_bytes(3, "big")) + b"\0" + meta(0x59, bytes([254, 1])) + number(960) + meta(0x51, (800000).to_bytes(3, "big")) + b"\0" + meta(0x2F, b"")
voice = b"\0" + meta(3, "Voce".encode()) + b"\0" + bytes([0xC0, 52])
for k, p in enumerate((60, 62, 64, 64)):                                           # running status, note-on with velocity 0 as note-off
    voice += b"\0" + meta(5, f"la{k}".encode()) + (b"\0" + bytes([0x90, p, 80]) if k == 0 else b"\0" + bytes([0x90, p, 80])) + number(480) + bytes([p, 0])
voice += b"\0" + bytes([0xF0]) + number(3) + b"abc" + b"\0" + meta(0x2F, b"")
good = chunk(b"MThd", bytes([0, 1, 0, 2, 1, 0xE0])) + chunk(b"MTrk", conductor) + chunk(b"XXXX", b"junk") + chunk(b"MTrk", voice)

s = midi.read(good)
t = s.tracks[1]
assert s.division == 480 and t.name == "Voce" and t.programs == {52} and not t.drums
assert [n[2] for n in t.notes] == [60, 62, 64, 64] and [n[0] for n in t.notes] == [0, 480, 960, 1440]
assert [w for _, w in t.lyrics] == ["la0", "la1", "la2", "la3"] and s.keys == [(0, -2, True)]
at = midi.clock(s)
assert [round(at(k), 6) for k in (0, 480, 960, 1440)] == [0.0, 0.4, 0.8, 1.6]

rng, read, refused = random.Random(5), 0, 0
for k in range(20000):
    bad = bytearray(good)
    for _ in range(rng.randint(1, 6)):
        bad[rng.randrange(len(bad))] = rng.randrange(256)
    bad = bytes(bad[:rng.randrange(len(bad) + 1)]) if k % 3 == 0 else bytes(bad)
    try:
        midi.clock(midi.read(bad))(1000)
        read += 1
    except midi.Bad:
        refused += 1
print(f"read back; 20000 damaged files: {refused} refused, {read} still readable, no other error")
