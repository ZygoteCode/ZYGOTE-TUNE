"""Traditional tunes in the public domain, written by hand from common knowledge, to test on real melodies with real
repeats. Never used in training: they are the examination.

Notation: note names in C major or A minor, "," an octave down, "'" an octave up, then the length in beats if it is not
the one before. "|: ... :|" is sung twice.
"""
from __future__ import annotations

import re

import numpy as np

NAMES = {"c": 0, "d": 2, "e": 4, "f": 5, "g": 7, "a": 9, "b": 11}
TUNES = {   # name: (minor, seconds per beat, verses, notes)
    "Twinkle, twinkle (Ah! vous dirai-je, maman)": (0, 0.50, 2, "c1 c g g a a g2 f1 f e e d d c2 |: g1 g f f e e d2 :| c1 c g g a a g2 f1 f e e d d c2"),
    "Ode to Joy (Beethoven)": (0, 0.45, 2, "|: e1 e f g g f e d c c d e e1.5 d.5 d2 e1 e f g g f e d c c d e d1.5 c.5 c2 :| d1 d e c d e.5 f e1 c d e.5 f e1 d c d g,2 e1 e f g g f e d c c d e d1.5 c.5 c2"),
    "Frere Jacques": (0, 0.50, 2, "|: c1 d e c :| |: e1 f g2 :| |: g.5 a g f e1 c :| |: c1 g, c2 :|"),
    "Row, row, row your boat": (0, 0.55, 3, "c1 c c.67 d.33 e1 e.67 d.33 e.67 f.33 g2 c'.33 c' c' g g g e e e c c c g.67 f.33 e.67 d.33 c2"),
    "Silent night (Gruber)": (0, 0.75, 2, "|: g.75 a.25 g.5 e1.5 :| d'1 d'.5 b1.5 c'1 c'.5 g1.5 |: a1 a.5 c'.75 b.25 a.5 g.75 a.25 g.5 e1.5 :| d'1 d'.5 f'.75 d'.25 b.5 c'1.5 e'1.5 c'.5 g e g.75 f.25 d.5 c3"),
    "Jingle bells (Pierpont), chorus": (0, 0.40, 2, "e1 e e2 e1 e e2 e1 g c1.5 d.5 e4 f1 f f1.5 f.5 f1 e e e.5 e e1 d d e d2 g e1 e e2 e1 e e2 e1 g c1.5 d.5 e4 f1 f f1.5 f.5 f1 e e e.5 e g1 g f d c4"),
    "Auld lang syne": (0, 0.55, 2, "g,1 c1.5 c.5 c1 e d1.5 c.5 d1 e c1.5 c.5 e1 g a3 a1 g1.5 e.5 e1 c d1.5 c.5 d1 e c1.5 a,.5 a,1 g, c3 a1 g1.5 e.5 e1 c d1.5 c.5 d1 a g1.5 e.5 e1 g a3 c'1 g1.5 e.5 e1 c d1.5 c.5 d1 e c1.5 a,.5 a,1 g, c3"),
    "Amazing grace": (0, 0.70, 2, "g,1 c2 e.5 c e2 d1 c2 a,1 g,2 g,1 c2 e.5 c e2 d1 g5 e1 g2 e.5 c e2 d1 c2 a,1 g,2 g,1 c2 e.5 c e2 d1 c5"),
    "When the saints go marching in": (0, 0.42, 2, "|: c1 e f g5 :| c1 e f g2 e c e d5 e1 e d c3 c1 e2 g g1 f4 e1 f g2 e c d c5"),
    "Mary had a little lamb": (0, 0.45, 3, "e1 d c d e e e2 d1 d d2 e1 g g2 e1 d c d e e e e d d e d c4"),
    "London bridge": (0, 0.45, 3, "g1.5 a.5 g1 f e f g2 d1 e f2 e1 f g2 g1.5 a.5 g1 f e f g2 d2 g e1 c3"),
    "Au clair de la lune": (0, 0.50, 2, "|: c1 c c d e2 d c1 e d d c4 :| d1 d d d a,2 a, d1 c b, a, g,4 c1 c c d e2 d c1 e d d c4"),
    "Lullaby (Brahms)": (0, 0.60, 2, "|: e.5 e g1.5 e.5 e1 g2 :| e.5 g c'1 b1.5 a.5 a1 g d.5 e f1 d d.5 e f1 d.5 f b a g1 b c'2 |: c.5 c c'2 a.5 f g2 e.5 c f1 g a g2 :|"),
    "Oh! Susanna (Foster)": (0, 0.36, 2, "|: c.5 d e1 g g1.5 a.5 g1 e c1.5 d.5 e1 e d c d3 c.5 d e1 g g1.5 a.5 g1 e c1.5 d.5 e1 e d d c3 :| f2 f a1 a2 a1 g g e c d3 c.5 d e1 g g1.5 a.5 g1 e c1.5 d.5 e1 e d d c3"),
    "Happy birthday": (0, 0.55, 3, "g,.75 g,.25 a,1 g, c b,2 g,.75 g,.25 a,1 g, d c2 g,.75 g,.25 g1 e c b, a, f.75 f.25 e1 c d c2"),
    "Greensleeves": (1, 0.45, 2, "|: a1 c'2 d'1 e'1.5 f'.5 e'1 d'2 b1 g1.5 a.5 b1 c'2 a1 a1.5 g#.5 a1 b2 g#1 e2 a1 c'2 d'1 e'1.5 f'.5 e'1 d'2 b1 g1.5 a.5 b1 c'1.5 b.5 a1 g#1.5 f#.5 g#1 a3 :| g'3 g'1.5 f#'.5 e'1 d'2 b1 g1.5 a.5 b1 c'2 a1 a1.5 g#.5 a1 b g# e2 g'3 g'1.5 f#'.5 e'1 d'2 b1 g1.5 a.5 b1 c'1.5 b.5 a1 g#1.5 f#.5 g#1 a3"),
    "God rest ye merry, gentlemen": (1, 0.45, 2, "|: a1 a e' e' d' c' b a g a b c' d' e'3 :| e'1 f' d' e' f' g' a' e' d' c' a b c' d'2 c'1 d' e'2 f'1 e' e' d' c' b a2 c'.5 b a1 d'2 c'1 d' e' f' g' a' e' d' c' b a3"),
    "Johnny comes marching home": (1, 0.34, 3, "e1 a2 a1 a2 b1 c'2 b1 c'2 a1 g3 e2 e1 a2 a1 a2 b1 c'2 b1 c'2 d'1 e'3 c'2 d'1 e'2 e'1 e'2 d'1 c'3 d'2 d'1 d'2 c'1 b3 c'2 c'1 c'2 b1 a2 g#1 a2 b1 c'2 b1 a2 g1 a5"),
}


def parse(text):
    """[(semitones above middle C, beats)] with the repeats written out."""
    while (m := re.search(r"\|:(.*?):\|", text)):
        text = text[:m.start()] + m.group(1) + m.group(1) + text[m.end():]
    out, beats = [], 1.0
    for word in text.split():
        name, sharp, high, low, length = re.fullmatch(r"([a-g])(#?)('*)(,*)([\d.]*)", word.replace("#'", "#'")).groups()
        beats = float(length) if length else beats
        out.append((NAMES[name] + len(sharp) + 12 * (len(high) - len(low)), beats))
    return out


def songs(length=200):
    """note, dur, gap, place, mask, valid: padded batch, every tune sung as many times as its verses. Pitches from the tonic."""
    import torch                                                                 # the corpus reader needs the notation only
    rows = []
    for minor, beat, verses, text in TUNES.values():
        one = parse(text)
        pitch = np.array([p for p, _ in one] * verses)[:length] - (9 if minor else 0)
        beats = np.array([b for _, b in one] * verses)[:length] * beat
        rows.append((pitch - 12 * int(np.floor(pitch.min() / 12)) + 12, 0.92 * beats, np.where(beats >= 2 * beat, 0.25, 0.08 * beats), np.tile(np.arange(len(one)), verses)[:length], minor))
    J = max(len(r[0]) for r in rows)
    pad = lambda k, t: torch.tensor(np.stack([np.pad(r[k], (0, J - len(r[k])), mode="edge") for r in rows])).to(t)
    mask = torch.zeros(len(rows), 12, dtype=torch.bool)
    for i, r in enumerate(rows):
        mask[i, [0, 2, 3, 5, 7, 8, 10, 11] if r[4] else [0, 2, 4, 5, 7, 9, 11]] = True
        mask[i, r[0] % 12] = True                                                # accidentals of the tune are allowed notes
    valid = torch.arange(J)[None] < torch.tensor([len(r[0]) for r in rows])[:, None]
    return pad(0, torch.long), pad(1, torch.float32), pad(2, torch.float32), pad(3, torch.long), mask, valid


if __name__ == "__main__":
    note, dur, _, place, mask, valid = songs()
    for (name, v), n, w in zip(TUNES.items(), note, valid):
        print(f"{name:46s} {int(w.sum()):4d} stretches, range {int(n[w].max() - n[w].min()):2d}, beats in a verse {sum(b for _, b in parse(v[3])):.2f}")
