"""The exact filter of the plug-in says what the laboratory's says: with a backing track live and of a whole take, of a take without one, and
of a song sung again by somebody it remembers.

    python tests/test_track.py <absolute path of zygote_tune_render.exe>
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

torch.set_num_threads(2)
gen = torch.Generator().manual_seed(9)
for studio, alone, again in ((False, False, False), (True, False, False), (True, True, False), (False, True, True)):
    x = songs.make(32, 90, gen, "cpu", studio=studio, tries=1)
    x.pop("split")
    B, J = x["y"].shape
    # A key that is nearly sure, doubtful or wrong, another one after the middle of the song (not in a take, where it is known at once), and chords.
    said = 6.0 * torch.rand(B, 1, 24, generator=gen).expand(-1, J, -1).clone()
    if not studio:
        said[:, J // 2:] = 6.0 * torch.rand(B, 1, 24, generator=gen)
    track = dict(key=torch.log_softmax(said, -1).double(), chord=(torch.randn(B, J, 12, generator=gen) * 0.5).double())
    twice = lambda k: x[k].double()
    known = None
    if again:
        about = []
        exact.listen(twice("y"), twice("dur"), twice("steady"), x["count"], x["mask"], x["minor"], twice("bold"), twice("heard"), twice("seconds"), about=about)
        known = about[0]
    whole, belief, asked, after, key, kinds, facts, calm = exact.listen(twice("y"), twice("dur"), twice("steady"), x["count"], x["mask"], x["minor"], twice("bold"), twice("heard"), twice("seconds"),
                                                                       not studio, track=None if alone else track, known=known)
    rows = []
    for b in range(B):
        n = int(x["count"][b])
        rows += [np.array([sum(1 << k for k in range(12) if x["mask"][b, k]), float(x["minor"][b]), float(x["bold"][b]), n]), *([] if known is None else [known[k][b].numpy() for k in ("offset", "habit", "key")]),
                 torch.cat([torch.stack([x["y"][b, :n], x["dur"][b, :n], x["steady"][b, :n], x["heard"][b, :n, 0], x["seconds"][b, :n, 0]], 1)] + ([] if alone else [track["key"][b, :n], track["chord"][b, :n], track["chord"][b, :n]]), 1).numpy().ravel()]
    with tempfile.TemporaryDirectory() as d:
        np.concatenate(rows).astype(np.float32).tofile(Path(d) / "in.f32")
        print(subprocess.run([sys.argv[1], "--song-filter", str(Path(d) / "in.f32"), str(Path(d) / "out.f32"), "again" if again else "alone" if alone else "take" if studio else "track"], check=True, capture_output=True, text=True).stdout.strip())
        got = np.fromfile(Path(d) / "out.f32", np.float32).reshape(-1, 24 + 6 + 2 + 3 * 17 + exact.ROWS)
    inside = torch.arange(J)[None] < x["count"][:, None]
    allowed = (x["mask"][:, None].expand(-1, J, -1).gather(2, (torch.round(x["y"]).long()[..., None] + torch.arange(-8, 9)) % 12))[inside].numpy()
    want = [t[inside].numpy() for t in (key, facts, torch.stack([kinds[..., 1], calm], -1), whole if studio else asked[:, :, 0], whole, belief, after)]
    at = np.cumsum([0, 24, 6, 2, 17, 17, 17, exact.ROWS])
    for name, w, a, b in zip(("keys", "singer", "kind, calm", "looks", "stretches", "beliefs", "expected"), want, at[:-1], at[1:]):
        g = got[:, a:b]
        if name == "beliefs":
            g, w = np.where(allowed, g, 0), np.where(allowed, w, 0)
        d = np.abs(g - w)
        if w.shape[1] == 17:
            other = np.mean(w.argmax(1) != g.argmax(1))
            assert other < 0.002, f"{name}: another best note in {100 * other:.2f} % of the stretches"
            d = np.where(w > w.max(1, keepdims=True) - 7, d, 0)
        print(f"  {'again' if again else 'take alone' if alone else 'take' if studio else 'live'} {name:10s} differ by {d.mean():.6f} on average, {np.percentile(d, 99.9):.5f} in 999 of 1000, {d.max():.4f} at most")
        assert np.percentile(d, 99.9) < 0.08, name
