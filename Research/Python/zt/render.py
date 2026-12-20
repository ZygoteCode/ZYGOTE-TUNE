"""Thin wrappers around the zygote_tune_render command-line tool."""
from __future__ import annotations

import csv
import subprocess
from pathlib import Path

import numpy as np
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[3]
EXE = ROOT / "build" / "release" / "Tools" / "zygote_tune_render.exe"
GEN = ROOT / "Research" / "Signals" / "generated"


def write_wav(path: Path, x, fs):
    path.parent.mkdir(parents=True, exist_ok=True)
    wavfile.write(str(path), int(fs), np.asarray(x, dtype=np.float32))


def read_wav(path: Path):
    fs, x = wavfile.read(str(path))
    return x.astype(np.float32), float(fs)


def read_csv(path: Path):
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    if not rows:
        return {}
    return {k: np.array([float(r[k]) for r in rows]) for k in rows[0]}


def analyse(x, fs, name, min_hz=65.0, max_hz=1200.0, lag=0):
    wav = GEN / f"{name}.wav"
    out = GEN / f"{name}.lag{lag}.frames.csv"
    write_wav(wav, x, fs)
    subprocess.run([str(EXE), "--analyze", str(wav), str(out), "--min", str(min_hz), "--max", str(max_hz), "--lag", str(lag)],
                   check=True, capture_output=True)
    return read_csv(out)


def process(x, fs, name, quality="standard", settings=None, min_hz=65.0, max_hz=1200.0, midi=None):
    wav = GEN / f"{name}.in.wav"
    out = GEN / f"{name}.{quality}.out.wav"
    frames = GEN / f"{name}.{quality}.plan.csv"
    write_wav(wav, x, fs)
    cmd = [str(EXE), str(wav), str(out), "--quality", quality, "--min", str(min_hz), "--max", str(max_hz), "--frames", str(frames)]
    for k, v in (settings or {}).items():
        cmd += ["--set", f"{k}={v}"]
    if midi:
        cmd += ["--midi", ",".join(str(m) for m in midi)]
    r = subprocess.run(cmd, check=True, capture_output=True, text=True)
    y, _ = read_wav(out)
    return y, read_csv(frames), r.stdout.strip()
