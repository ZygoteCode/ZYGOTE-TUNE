"""Weights for the plug-in: runs/<name>/net.pt -> <name>.ztn, with a check the C++ side must reproduce.

    python -m zt_ml.export runs/<name>/net.pt out.ztn

The format is described in Source/DSP/Neural/IntentNet.h.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
import torch

from . import melody, singer, songs
from .intent import IntentNet


def arrays(net):
    """The weights in the order of IntentModel::load."""
    w = net.state_dict()
    out = [w["enter.weight"], w["enter.bias"], w["start.weight"], w["start.bias"], w["state.weight"]]
    for i in range(len(net.blocks)):
        b = lambda n: w[f"blocks.{i}.{n}"]
        out += [torch.cat([b("n1.weight"), b("n1.bias")]), torch.cat([b("n2.weight"), b("n2.bias")]), b("qkv.weight"), b("out.weight"),
                b("up.weight"), b("up.bias"), b("down.weight"), b("down.bias")]
    return out + [torch.cat([w["norm.weight"], w["norm.bias"]])] + [w[f"{n}.{k}"] for n in ("melody", "singer", "trust") for k in ("weight", "bias")]


@torch.no_grad()
def example(net, stretches=60, seed=17):
    """A song nobody trained on and what the network makes of it: stretches, mask, known, pitches, results."""
    gen = torch.Generator().manual_seed(seed)
    note, dur, gap, mask, place = melody.generate(1, stretches, gen, places=True)
    y = singer.sing(note, dur, singer.draw(1, gen), gen, place)
    n, logp = net(**songs.inputs_of(y, dur, gap, mask, torch.ones(1, dtype=torch.bool)))
    bits = sum(1 << k for k in range(12) if mask[0, k])
    return np.concatenate([[stretches, bits, 1.0], torch.stack([y[0], dur[0], gap[0]], 1).flatten().numpy(), logp[0, :, 0].flatten().numpy()]).astype("<f4")


def write(net, path, description):
    net = net.float().eval().cpu()
    if not net.causal:
        raise ValueError("the studio network has its own reader")
    flat = torch.cat([a.flatten() for a in arrays(net)]).numpy().astype("<f4")
    check, words = example(net), json.dumps(description, ensure_ascii=False).encode()
    c = net.config
    data = b"ZTN1" + np.array([1, c["d"], c["layers"], c["heads"], net.experts, len(words), len(flat), len(check)], "<i4").tobytes() + words + flat.tobytes() + check.tobytes()
    h = 14695981039346656037
    for byte in data:                                                            # FNV-1a, 64 bits
        h = ((h ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    Path(path).write_bytes(data + h.to_bytes(8, "little"))
    return len(data) + 8


def main():
    z = torch.load(sys.argv[1], map_location="cpu", weights_only=True)
    net = IntentNet(**z["config"])
    net.load_state_dict(z["weights"])
    size = write(net, sys.argv[2], {"name": Path(sys.argv[1]).parent.name, "notes": z["notes"], "steps": z["steps"], "minutes": z["minutes"],
                                    "data": "generated melodies and singers (ML/zt_ml), no recordings"})
    print(sys.argv[2], size, "bytes")


if __name__ == "__main__":
    main()
