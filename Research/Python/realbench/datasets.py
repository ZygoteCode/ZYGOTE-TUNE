"""Discovery and reference parsing for the real-recording benchmark (data in Research/Datasets).

All dataset files are untrusted data: they are only parsed here (numbers and WAV samples), never
executed. Run the benchmark with `python -I`.

References (unvoiced = 0 Hz in both datasets):
  vocadito  Annotations/F0/vocadito_<n>_f0.csv: "time_s,f0_hz", evenly spaced (256 / 44100 s), made
            with Tony (pYIN + manual correction by one annotator).
  PTDB-TUG  REF/<spk>/ref_<spk>_<sentence>.f0: four columns per 10 ms frame (RAPT on the
            laryngograph signal: F0, voicing, RMS, peak NCCF). Frame i is placed at i * 10 ms + offset;
            the offset is measured, not assumed (see run_real_pitch_benchmark.py --align).
  VocalSet  no F0 annotation: reference-free statistics only.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
DATA = ROOT / "Research" / "Datasets"

# Search ranges (Hz). "wide" is the plug-in's default voice profile "Wide (Any Voice)".
WIDE = (65.0, 1200.0)
SINGING = (60.0, 1100.0)
SPEECH = {"male": (60.0, 400.0), "female": (100.0, 600.0)}

# VocalSet readme-anon.txt (voice types as listed by the authors, "(?)" kept as uncertain).
VOCALSET_VOICE = {
    "f1": "soprano", "f2": "soprano", "f3": "soprano", "f4": "soprano", "f5": "mezzo-soprano",
    "f6": "soprano", "f7": "soprano", "f8": "mezzo-soprano", "f9": "soprano",
    "m1": "baritone", "m2": "tenor", "m3": "tenor", "m4": "bass(?)", "m5": "baritone",
    "m6": "baritone", "m7": "tenor(?)", "m8": "bass", "m9": "countertenor",
    "m10": "bass-baritone", "m11": "tenor",
}


@dataclass
class Item:
    dataset: str
    uid: str                      # unique, filesystem-safe id
    wav: Path
    rng: tuple                    # per-file search range (Hz)
    groups: dict = field(default_factory=dict)
    ref: Path | None = None       # reference file (None for VocalSet)


def vocadito_items():
    base = DATA / "vocadito" / "extracted"
    meta = {}
    with open(base / "vocadito_metadata.csv", encoding="utf-8") as f:
        next(f)
        for line in f:
            p = line.strip().split(",")
            if len(p) >= 4:
                meta[p[0]] = {"singer": p[1], "avg_midi": float(p[2]), "language": p[3]}
    items = []
    for n in range(1, 41):
        wav = base / "Audio" / f"vocadito_{n}.wav"
        ref = base / "Annotations" / "F0" / f"vocadito_{n}_f0.csv"
        if wav.exists() and ref.exists():
            m = meta.get(str(n), {})
            items.append(Item("vocadito", f"vocadito_{n}", wav, SINGING, dict(m), ref))
    return items


def ptdb_items():
    base = DATA / "PTDB-TUG" / "extracted" / "SPEECH DATA"
    items = []
    for gender, folder in (("female", "FEMALE"), ("male", "MALE")):
        for wav in sorted((base / folder / "MIC").glob("*/mic_*.wav")):
            spk, sent = wav.stem.split("_")[1], wav.stem.split("_", 2)[2]
            ref = base / folder / "REF" / spk / f"ref_{spk}_{sent}.f0"
            if ref.exists():
                items.append(Item("ptdb", f"{spk}_{sent}", wav, SPEECH[gender],
                                  {"gender": gender, "speaker": spk}, ref))
    return items


def vocalset_items(subset=True):
    """FULL/<singer>/<context>/<technique>/<file>.wav. subset=True keeps vowel 'a' takes of the
    exercises plus every excerpt: all 20 singers x all techniques, about a fifth of the audio."""
    base = DATA / "VocalSet" / "extracted" / "FULL"
    items = []
    for wav in sorted(base.glob("*/*/*/*.wav")):
        if wav.name.startswith("."):
            continue
        singer_dir, context, technique = wav.parts[-4], wav.parts[-3], wav.parts[-2]
        sid = ("f" if singer_dir.startswith("female") else "m") + re.sub(r"\D", "", singer_dir)
        vowel = wav.stem.rsplit("_", 1)[-1]
        if subset and context != "excerpts" and vowel != "a":
            continue
        items.append(Item("vocalset", wav.stem, wav, SINGING,
                          {"singer": sid, "gender": "female" if sid[0] == "f" else "male",
                           "voice": VOCALSET_VOICE.get(sid, "?"), "context": context,
                           "technique": technique, "vowel": vowel}))
    return items


def items_for(name, subset=True):
    return {"vocadito": vocadito_items, "ptdb": ptdb_items,
            "vocalset": lambda: vocalset_items(subset)}[name]()


def read_reference(item):
    """Raw reference as (times_s, f0_hz) with 0 for unvoiced frames, plus the frame hop."""
    if item.dataset == "vocadito":
        a = np.loadtxt(item.ref, delimiter=",", ndmin=2)
        t, f = a[:, 0], np.maximum(a[:, 1], 0.0)
        return t, f, float(np.median(np.diff(t)))
    if item.dataset == "ptdb":
        a = np.loadtxt(item.ref, ndmin=2)
        f = np.where((a[:, 0] > 0) & (a[:, 1] > 0.5), a[:, 0], 0.0)
        return np.arange(len(f)) * 0.010, f, 0.010
    raise ValueError("no reference for " + item.dataset)


def resample_reference(ref_t, ref_f, t, offset=0.0):
    """Reference at times t without inventing voicing: a time is voiced only if its nearest
    annotation frame is voiced; the pitch is interpolated in cents only between two voiced
    neighbours (otherwise the nearest value is used). Outside the annotated span: unvoiced."""
    rt = np.asarray(ref_t, dtype=float) + offset
    rf = np.asarray(ref_f, dtype=float)
    t = np.asarray(t, dtype=float)
    n = len(rt)
    j = np.clip(np.searchsorted(rt, t), 1, n - 1)
    i0, i1 = j - 1, j
    w = np.clip((t - rt[i0]) / np.maximum(rt[i1] - rt[i0], 1e-12), 0.0, 1.0)
    nearest = np.where(w < 0.5, i0, i1)
    hop = float(np.median(np.diff(rt))) if n > 1 else 0.01
    inside = (t >= rt[0] - 0.5 * hop) & (t <= rt[-1] + 0.5 * hop)
    voiced = (rf[nearest] > 0) & inside
    both = (rf[i0] > 0) & (rf[i1] > 0)
    c0 = np.log2(np.maximum(rf[i0], 1e-6))
    c1 = np.log2(np.maximum(rf[i1], 1e-6))
    cn = np.log2(np.maximum(rf[nearest], 1e-6))
    lc = np.where(both, (1.0 - w) * c0 + w * c1, cn)
    return np.where(voiced, 2.0 ** lc, 0.0)
