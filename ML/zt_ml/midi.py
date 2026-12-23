"""A small reader of Standard MIDI Files for files nobody vouches for.

Reads notes, tempo, key signature, names and where the lyrics are. Every length is checked against what is there, running
status and system messages are handled, and anything odd raises Bad: a file is either read or refused, never guessed. Nothing
in a file is executed, no path is taken from it, and the work is bounded by its size.
"""
from __future__ import annotations

from dataclasses import dataclass, field

LARGEST = 4 << 20      # bytes


class Bad(ValueError):
    """Not a file this reader understands."""


@dataclass
class Track:
    name: str = ""
    programs: set = field(default_factory=set)
    drums: bool = False
    notes: list = field(default_factory=list)       # (start, end, pitch, channel) in ticks
    lyrics: list = field(default_factory=list)      # (tick, text)


@dataclass
class Song:
    division: int                                   # ticks in a quarter note
    tracks: list
    tempos: list                                    # (tick, microseconds in a quarter note)
    keys: list                                      # (tick, sharps - flats, minor)


def _number(data, at, end):
    """A variable-length number and where it ends."""
    value = 0
    for _ in range(4):
        if at >= end:
            raise Bad("cut in a number")
        b = data[at]
        at += 1
        value = (value << 7) | (b & 0x7F)
        if b < 0x80:
            return value, at
    raise Bad("number too long")


def _track(data, at, end, song):
    t, tick, status, sounding = Track(), 0, 0, {}
    while at < end:
        delta, at = _number(data, at, end)
        tick += delta
        if tick > 1 << 31:
            raise Bad("time runs away")
        if at >= end:
            raise Bad("cut before an event")
        b = data[at]
        if b >= 0x80:
            at += 1
        elif status == 0:
            raise Bad("data without a status")
        else:
            b = status                                                           # running status
        if b == 0xFF:                                                            # meta event
            if at >= end:
                raise Bad("cut in a meta event")
            kind = data[at]
            size, at = _number(data, at + 1, end)
            if at + size > end:
                raise Bad("meta event longer than the track")
            body = data[at:at + size]
            at += size
            if kind == 0x2F:
                break
            if kind == 0x03 and not t.name:
                t.name = body[:80].decode("utf-8", "replace").strip()
            elif kind == 0x05:
                t.lyrics.append((tick, body[:40].decode("utf-8", "replace")))
            elif kind == 0x51 and size == 3:
                song.tempos.append((tick, int.from_bytes(body, "big")))
            elif kind == 0x59 and size == 2:
                song.keys.append((tick, body[0] - 256 if body[0] > 127 else body[0], body[1] == 1))
        elif b in (0xF0, 0xF7):                                                  # system exclusive: skipped
            size, at = _number(data, at, end)
            at += size
        elif b >= 0xF0:
            raise Bad("system message in a file")
        else:
            status, kind, channel = b, b & 0xF0, b & 0x0F
            size = 1 if kind in (0xC0, 0xD0) else 2
            if at + size > end:
                raise Bad("cut in a message")
            first, second = data[at], data[at + 1] if size == 2 else 0
            at += size
            if first > 127 or second > 127:
                raise Bad("status inside a message")
            if kind == 0xC0:
                t.programs.add(first)
            elif kind in (0x80, 0x90):
                key = (channel, first)
                if kind == 0x90 and second > 0:
                    sounding.setdefault(key, []).append(tick)
                    t.drums |= channel == 9
                elif sounding.get(key):
                    start = sounding[key].pop(0)
                    if tick > start:
                        t.notes.append((start, tick, first, channel))
    t.notes.sort()
    song.tracks.append(t)


def read(data: bytes) -> Song:
    if len(data) > LARGEST:
        raise Bad("too large")
    if len(data) < 14 or data[:4] != b"MThd" or int.from_bytes(data[4:8], "big") != 6:
        raise Bad("no MIDI header")
    division = int.from_bytes(data[12:14], "big")
    if division == 0 or division & 0x8000:
        raise Bad("time in frames")
    song, at = Song(division, [], [], []), 14
    while at + 8 <= len(data):
        size = int.from_bytes(data[at + 4:at + 8], "big")
        end = at + 8 + size
        if end > len(data):
            raise Bad("track longer than the file")
        if data[at:at + 4] == b"MTrk":
            _track(data, at + 8, end, song)
        at = end
    song.tempos.sort()
    song.keys.sort()
    return song


def clock(song):
    """A function from ticks to seconds."""
    marks, seconds, last, rate = [], 0.0, 0, 500000 / 1e6 / song.division
    for tick, micro in song.tempos:
        seconds += (tick - last) * rate
        rate = min(max(micro, 100000), 4000000) / 1e6 / song.division            # 15 to 600 quarters a minute
        marks.append((tick, seconds, rate))
        last = tick
    if not marks or marks[0][0] > 0:
        marks.insert(0, (0, 0.0, 500000 / 1e6 / song.division))

    def at(tick):
        lo, hi = 0, len(marks)
        while hi - lo > 1:
            mid = (lo + hi) // 2
            lo, hi = (mid, hi) if marks[mid][0] <= tick else (lo, mid)
        t, s, r = marks[lo]
        return s + (tick - t) * r
    return at
