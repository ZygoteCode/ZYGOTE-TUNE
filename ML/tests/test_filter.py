"""The exact filter in C++ (Source/DSP/PitchCorrection/SongFilter.cpp) gives what filter.py gives.

    python tests/test_filter.py zygote_tune_render.exe
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import filter as exact  # noqa: E402
from zt_ml import songs  # noqa: E402

torch.set_num_threads(1)
x = songs.make(48, 120, torch.Generator().manual_seed(4), "cpu", tries=1)
x.pop("split")
x["steady"][[0, -1]] = x["steady"][[0, -1]].clamp(max=0.05)                       # two in which nothing ever rests, one of them with a key set
twice = lambda k: x[k].double()
whole, belief, asked, after, key, kinds, facts, calm = exact.listen(twice("y"), twice("dur"), twice("steady"), x["count"], x["mask"], x["minor"], twice("bold"), twice("heard"), twice("seconds"))
rows = []
for b in range(len(x["y"])):
    n = int(x["count"][b])
    rows += [np.array([sum(1 << k for k in range(12) if x["mask"][b, k]), float(x["minor"][b]), float(x["bold"][b]), n]),
             torch.stack([x["y"][b, :n], x["dur"][b, :n], x["steady"][b, :n], x["heard"][b, :n, 0], x["seconds"][b, :n, 0]], 1).numpy().ravel()]
with tempfile.TemporaryDirectory() as d:
    np.concatenate(rows).astype(np.float32).tofile(Path(d) / "in.f32")
    print(subprocess.run([sys.argv[1], "--song-filter", str(Path(d) / "in.f32"), str(Path(d) / "out.f32")], check=True, capture_output=True, text=True).stdout.strip())
    got = np.fromfile(Path(d) / "out.f32", np.float32).reshape(-1, 24 + 6 + 2 + 3 * 17 + exact.ROWS)
inside = torch.arange(x["y"].shape[1])[None] < x["count"][:, None]
allowed = (x["mask"][:, None].expand(-1, x["y"].shape[1], -1).gather(2, (torch.round(x["y"]).long()[..., None] + torch.arange(-8, 9)) % 12))[inside].numpy()
want = [t[inside].numpy() for t in (key, facts, torch.stack([kinds[..., 1], calm], -1), asked[:, :, 0], whole, belief, after)]
at = np.cumsum([0, 24, 6, 2, 17, 17, 17, exact.ROWS])
for name, w, a, b in zip(("keys", "singer", "kind, calm", "looks", "stretches", "beliefs", "expected"), want, at[:-1], at[1:]):
    g = got[:, a:b]
    if name == "beliefs":
        g, w = np.where(allowed, g, 0), np.where(allowed, w, 0)
    d = np.abs(g - w)
    if w.shape[1] == 17:
        other = np.mean(w.argmax(1) != g.argmax(1))
        assert other < 0.001, f"{name}: another best note in {100 * other:.2f} % of the stretches"
    if w.shape[1] == 17:                                                          # with a key, far from the best note one state of the 32 more or less shows
        d = np.where(w > w.max(1, keepdims=True) - 7, d, 0)
    print(f"  {name:10s} differ by {d.mean():.6f} on average, {np.percentile(d, 99.9):.5f} in 999 of 1000, {d.max():.4f} at most")
    assert np.percentile(d, 99.9) < 0.06, name
