"""The key of a backing track, and its changes, in C++ (Source/DSP/HarmonicContext/BackingHarmony.cpp) and in the laboratory (backing_fit.follow).

    python tests/test_harmony.py zygote_tune_render.exe          after ML/build_backing.py --learn
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import backing_fit as fit  # noqa: E402

learned, most, changed = dict(np.load(fit.HEARD / "learned.npz")), 0.0, 0
with tempfile.TemporaryDirectory() as d:
    for k, (song, _, _, a) in enumerate(fit.hear(None, "exam", 90)[:12]):
        a, late, up = a[:800].copy(), a[:800, 0] >= 20, (0, 1, 2)[k % 3]                # one that stays, one a semitone and one a tone higher at 20 s
        for part in (slice(1, 13), slice(13, 25)):
            a[late, part] = np.roll(a[late, part], up, 1)
        a.astype(np.float32).tofile(Path(d) / "x.f32")
        subprocess.run([sys.argv[1], "--harmony", str(Path(d) / "x.f32"), str(Path(d) / "y.f32")], check=True)
        got = np.fromfile(Path(d) / "y.f32", np.float32).reshape(-1, 25)
        want, moves = fit.follow(a, learned)
        heard = np.cumsum(a[:, 27] > 0.5) > 0
        off = np.abs(np.exp(got[heard, :24]) - np.exp(want[heard])).max()
        net = np.zeros(len(a), int)
        for at, by in moves:
            net[at:] += by
        assert (net % 12 == got[:, 24]).all(), (song, moves)
        most, changed = max(most, off), changed + len(moves)
        assert off < 1e-3, (song, off)
print(f"key of the backing track: probabilities differ by {most:.6f} at most, {changed} changes of key followed alike in 12 songs")
