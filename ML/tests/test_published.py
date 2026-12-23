"""The filter of 0.7.0 in batches (the baseline of the exams) against the plain port of the plug-in's decoder."""
import sys
import time
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import decoder, melody, published, singer  # noqa: E402

torch.set_num_threads(1)
g = torch.Generator().manual_seed(3)
note, dur, gap, mask = melody.generate(64, 60, g)
y, _ = singer.sing(note, dur, gap, singer.draw(64, g), g)
minor = mask[:, 3] & ~mask[:, 4]
for amount in (0.6, 1.0):
    a = decoder.run(y, dur, mask, minor, amount)
    t = time.time()
    yes = torch.ones(64, dtype=torch.bool)
    _, now, who, missed = published.follow(y, dur, mask, minor, yes, amount=amount)
    spent = time.time() - t
    logp = now + torch.log(published.prior_of(mask, minor, yes, amount) + 1e-12)[:, None]
    b = logp.argmax(-1)
    # Where they choose differently the two notes must be as good as tied (the plain port has no floor under the densities).
    apart = (logp.gather(2, b[..., None]) - logp.gather(2, a.clamp(0, published.ROWS - 1)[..., None])).max().item()
    print(f"amount {amount}: same note {(a == b).float().mean():.5f}, elsewhere at most {apart:.3f} nats apart, {1000 * spent:.0f} ms")
    assert (a == b).float().mean() > 0.998 and apart < 0.25
