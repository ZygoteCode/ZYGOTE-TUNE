"""The network in C++ (Source/DSP/Neural/IntentNet.cpp) answers as the one that is trained: weights at random, so that every part has
something to say, on songs of the simulator, with a key and without; live, and reading a whole take (TakeReader.cpp).

    python tests/test_parity.py zygote_tune_render.exe [net.pt]
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import export  # noqa: E402
from zt_ml.intent import IntentNet  # noqa: E402

torch.set_num_threads(1)
for d, rounds, live in ((32, 3, True), (64, 2, True), (32, 3, False)):
    torch.manual_seed(d)
    net = IntentNet(d, rounds, 4, causal=live).eval()
    with torch.no_grad():
        for name, p in net.named_parameters():
            if name not in ("prior",):
                p.add_(0.12 * torch.randn_like(p))
    with tempfile.TemporaryDirectory() as folder:
        export.write(net, Path(folder) / "try.ztn", {"what": "random"}, {"margin": [3.0, 4.0], "guard": [1.5, 0.8]})
        r = subprocess.run([sys.argv[1], "--check-model", str(Path(folder) / "try.ztn")], capture_output=True, text=True)
    print(r.stdout.strip(), r.stderr.strip())
    assert r.returncode == 0
