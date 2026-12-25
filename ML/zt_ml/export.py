"""Writes a trained network for the plug-in (.ztn; Source/DSP/Neural/IntentNet.h describes the file).

    python -m zt_ml.export runs/intent-live/net.pt runs/intent-live.ztn

Inside go a description (data, licences, training) and songs with the answers of this environment, which the plug-in's tests and
`zygote_tune_render --check-model` compare with their own.
"""
from __future__ import annotations

import copy
import json
import struct
import sys
from pathlib import Path

import numpy as np
import torch

from . import exams, songs
from .intent import NEVER, ROWS, IntentNet, nearest

ABOUT = {
    "what": "ZYGOTE TUNE: which note was meant, read from the melody sung so far",
    "melodies": "PDMX (Long, Novack, Berg-Kirkpatrick, McAuley 2024), CC BY 4.0, scores in the public domain or under free licences; and generated ones",
    "hearing": "vocadito (Bittner et al. 2021), CC BY 4.0: how the plug-in cuts twenty real songs into stretches",
    "singers": "simulated after published measurements; no recording was used as a target",
}


def ordered(net):
    """The weights in the order of IntentModel::load()."""
    yield net.set
    yield net.tonal
    yield net.prior
    both = lambda m: [m.weight] + ([m.bias] if m.bias is not None else [])
    for m in (net.enter, net.start, net.pause, net.exact, net.head, net.ask, net.key, net.note[0], net.note[2], net.sure[0], net.sure[2]):
        yield from both(m)
    for l, b in enumerate(net.blocks):
        for m in (b.n1, b.n2, net.norms[l], b.qkv, b.out, b.up, b.down, net.habits[l]):
            yield from both(m)
        if l + 1 < len(net.blocks):
            yield from both(net.told[l])


def read(path, device="cpu"):
    """The network of a file for the plug-in, to begin a training from (train_intent.py --start)."""
    data = Path(path).read_bytes()
    if data[:4] != b"ZTN3":
        raise SystemExit(f"{path}: not a network of this version")
    d, layers, heads, whole, words, count, _ = struct.unpack("<7i", data[4:32])
    net = IntentNet(d, layers, heads, causal=not whole)
    values, at = np.frombuffer(data, "<f4", count, 48 + words), 0
    with torch.no_grad():
        for p in ordered(net):
            p.copy_(torch.as_tensor(values[at:at + p.numel()].copy()).reshape(p.shape))
            at += p.numel()
    if at != count:
        raise SystemExit(f"{path}: another kind of network")
    return net.to(device)


@torch.no_grad()
def checks(net, guard, use, count=6, length=120, seed=9):
    """Songs, one question at every stretch, and what the plug-in must answer: log p with the guard (intent.choose). In 64 bits: of the 32 states
    that stand for all a rounding could put another in place of one. One scrap is higher than any voice: that must not upset what follows."""
    x = songs.make(count, length, torch.Generator().manual_seed(seed), "cpu", tries=1, live=True, studio=not net.causal, unset=0.0 if not use[1] else 1.0 if not use[0] else 0.35)
    x.pop("split")
    high = int(x["count"][0]) // 2
    x["y"][0, high] = 85.7
    if not net.causal:
        x["heard"][0, high] = 85.7                                               # in the studio the question is the stretch itself
    notes, logp, calm = exams.ask(copy.deepcopy(net).double(), {k: v.double() if v.is_floating_point() else v for k, v in x.items()})
    if net.causal:
        bonus = torch.where(x["mask"].all(1), guard[1], guard[0])[:, None] * calm
        logp = torch.log_softmax(logp + bonus[..., None, None] * (notes == nearest(x["heard"], x["mask"])[..., None]), -1)
    logp = torch.where(((notes >= 0) & (notes < ROWS)).any(-1, keepdim=True), logp, NEVER)     # no note there: no answer to compare
    out = []
    for b in range(count):
        n = int(x["count"][b])
        rows = torch.cat([torch.stack([x["y"][b, :n], x["dur"][b, :n], x["steady"][b, :n], x["gap"][b, :n], x["heard"][b, :n, 0], x["seconds"][b, :n, 0], x["rested"][b, :n, 0]], 1), logp[b, :n, 0]], 1)
        out += [np.array([n, sum(1 << k for k in range(12) if x["mask"][b, k]), float(x["minor"][b]), float(x["bold"][b])]), rows.numpy().ravel()]
    return np.concatenate(out).astype("<f4")


def write(net, path, about, safety=None, use=(True, True)):
    guard = safety["guard"] if safety else [0.0, 0.0]
    text = json.dumps(ABOUT | about, ensure_ascii=False).encode("utf-8")
    weights = np.concatenate([p.detach().cpu().numpy().ravel() for p in ordered(net)]).astype("<f4")
    if len(weights) != sum(p.numel() for p in net.parameters()):
        raise SystemExit("a part of the network has no place in the file")
    proof = checks(net, guard, use)
    c = net.config
    data = b"ZTN3" + struct.pack("<7i4f", c["d"], c["layers"], c["heads"], int(not net.causal), len(text), len(weights), len(proof), *guard, *map(float, use)) + text + weights.tobytes() + proof.tobytes()
    h = 14695981039346656037
    for b in data:
        h = ((h ^ b) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    Path(path).write_bytes(data + struct.pack("<Q", h))
    print(f"{path}: {len(weights)} weights, {len(data) / 1024:.0f} KB")


def main():
    torch.set_num_threads(1)
    z = torch.load(sys.argv[1], map_location="cpu", weights_only=True)
    net = IntentNet(**z["config"])
    net.load_state_dict(z["weights"])
    safety = Path(sys.argv[1]).parent / "safety.json"
    if not safety.exists() and net.causal:
        raise SystemExit("calibrate it first: python -m zt_ml.calibrate " + sys.argv[1])
    write(net.eval(), sys.argv[2], {"stretches": z["notes"], "minutes": round(z["minutes"], 1), "steps": z["steps"]}, json.loads(safety.read_text(encoding="utf-8")) if safety.exists() else None,
          z.get("use", (True, True)))


if __name__ == "__main__":
    main()
