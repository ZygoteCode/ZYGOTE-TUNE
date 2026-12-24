"""The network before any training: it must not see what it cannot know, and it must be able to learn."""
import sys
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import songs  # noqa: E402
from zt_ml.intent import IntentNet, loss_of  # noqa: E402

torch.set_num_threads(1)
gen = torch.Generator().manual_seed(5)


def scrambled(net):
    """Weights as if trained: every part says something."""
    torch.manual_seed(1)
    with torch.no_grad():
        for n, p in net.named_parameters():
            if p.dim() > 1 and "prior" not in n:
                p.normal_(0, 0.08)
    return net.double().eval()


def twice(x):
    return {k: v.double() if v.is_floating_point() else v for k, v in x.items() if k != "split"}


for studio in [k == "studio" for k in (sys.argv[1:] or ["live", "studio"])]:
    net = scrambled(IntentNet(32, 3, 4, causal=not studio))
    x = twice(songs.make(6, 40, gen, "cpu", studio=studio))
    x["steady"][[0, -1]] = x["steady"][[0, -1]].clamp(max=0.05)                   # nothing rests here: live nobody can know that nothing will
    with torch.no_grad():
        _, a, _, _ = net(**x)
        if not studio:                                                           # the live network: nothing from place k on may matter before it
            for k in (0, 1, 7, 20):
                z = dict(x)
                for name, change in (("y", 3.7), ("dur", 0.9), ("steady", 0.3), ("gap", 0.5)):
                    z[name] = x[name].clone()
                    z[name][:, k + (name == "gap"):] += change                  # the pause before a stretch is known when it begins
                _, b, _, _ = net(**z)
                assert torch.equal(a[:, :k + 1], b[:, :k + 1]), f"place {k} is seen before its time"
                assert not torch.equal(a[:, k + 1:], b[:, k + 1:])
        z = dict(x)                                                              # what lies after the end of the song is nothing
        past = torch.arange(40)[None] >= x["count"][:, None]
        for name in ("y", "dur", "steady", "gap"):
            z[name] = torch.where(past.roll(1, 1) & past if name == "gap" and not studio else past, x[name] + 5.0, x[name])
        _, b, _, _ = net(**z)
        inside = torch.arange(40)[None] <= x["count"][:, None] - (1 if studio else 0)
        assert torch.allclose(a[inside], b[inside], atol=1e-9), "the end of the song leaks"
        _, b, _, _ = net(**{k: v[2:3] for k, v in x.items()})                         # a song does not depend on the others of its batch
        assert torch.allclose(a[2:3], b, atol=1e-9)
        # The same song an octave higher: the same answers.
        z = x | {k: x[k] + 12 for k in ("y", "heard")}
        n1, p1, _, _ = net(**x)
        n2, p2, _, _ = net(**z)
        assert torch.equal(n1 + 12, n2)
    # It can learn: a handful of songs by heart.
    torch.manual_seed(2)
    net, x = IntentNet(48, 2, 4, causal=not studio), songs.make(6, 40, gen, "cpu", studio=studio)
    opt = torch.optim.AdamW(net.parameters(), lr=4e-3)
    first = None
    for _ in range(150):
        loss, ce, right = loss_of(net, x)
        opt.zero_grad()
        loss.backward()
        assert all(torch.isfinite(p.grad).all() for p in net.parameters() if p.grad is not None)
        torch.nn.utils.clip_grad_norm_(net.parameters(), 1.0)
        opt.step()
        first = first or ce.item()
    print(f"{'studio' if studio else 'live'}: sees nothing it cannot know; six songs by heart: cross-entropy {first:.3f} -> {ce.item():.3f}, right {right.item():.3f}")
    assert ce.item() < 0.45 * first


def exact():
    """What is written by hand, against the plain definition."""
    from zt_ml.intent import REACH, Mixture
    torch.manual_seed(3)
    u, v, g = (torch.randn(5, 3, dtype=torch.float64).mul(s).requires_grad_() for s in (3.0, 1.0, 2.0))
    assert torch.autograd.gradcheck(Mixture.apply, (u, v, g))
    m = torch.arange(-REACH, REACH + 1)[:, None]
    plain = torch.logsumexp(g[:, None] - 3 * torch.log1p((u[:, None] - v[:, None] * m) ** 2 / 5), -1)
    assert torch.allclose(plain, Mixture.apply(u, v, g), atol=1e-12)
    net, r, f = IntentNet(32, 1, 4).double(), torch.rand(2, 9, dtype=torch.float64), torch.rand(2, 9, 72, dtype=torch.float64)
    G = net.last(r, f)
    for b in range(2):
        for j in range(9):
            assert torch.allclose(G[b, j], sum((r[b, i] * torch.prod(1 - r[b, i + 1:j]) * f[b, i] for i in range(j)), torch.zeros(72, dtype=torch.float64)))
    r, f = torch.full((1, 60), 0.01, dtype=torch.float64), torch.rand(1, 60, 72, dtype=torch.float64)      # scraps only: outside of training it looks as far back as the plug-in
    assert torch.allclose(net.eval().last(r, f)[0, 59], sum(r[0, i] * torch.prod(1 - r[0, i + 1:59]) * f[0, i] for i in range(59)))
    print("mixture, its gradient and the chain of real notes: exact")


exact()
