"""The trainer in trouble, on the processor: stopped half-way it goes on and finishes; a weight that stops being a number sends it back
to the last good state."""
import sys
import tempfile
import threading
import time
from pathlib import Path

import torch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from zt_ml import train_intent as T  # noqa: E402


def run(*more):
    sys.argv = ["train", "--name", "try", "--device", "cpu", "--d", "16", "--layers", "2", "--heads", "2", "--notes", "256", "--tries", "2", *more]
    T.main()


with tempfile.TemporaryDirectory() as folder:
    T.RUNS = Path(folder)
    state, net = T.RUNS / "try" / "state.pt", T.RUNS / "try" / "net.pt"
    steps = lambda: torch.load(state, weights_only=True)["step"]

    def stop_soon():
        while not state.exists():
            time.sleep(0.05)
        time.sleep(4)
        (T.RUNS / "stop").touch()
    threading.Thread(target=stop_soon).start()
    run("--steps", "120")
    half = steps()
    assert 0 < half < 120 and not net.exists(), "a stopped run must not look finished"
    (T.RUNS / "stop").unlink()
    run("--steps", "120")
    assert net.exists() and steps() == 120
    print(f"stopped after {half} steps, went on to {torch.load(net, weights_only=True)['steps']}")

    # Something breaks the weights once, just after step 50.
    good, broken = T.sound, []

    def sound(n):
        if not broken:
            broken.append(1)
            with torch.no_grad():
                next(n.parameters()).fill_(float("nan"))
        return good(n)
    T.sound = sound
    run("--steps", "70", "--fresh")
    log = (T.RUNS / "try" / "log.txt").read_text(encoding="utf-8")
    assert "back to step 0, learning half as fast" in log
    assert all(torch.isfinite(p).all() for p in torch.load(net, weights_only=True)["weights"].values())
    print("a weight that was not a number: back to the last good state, and finished")
