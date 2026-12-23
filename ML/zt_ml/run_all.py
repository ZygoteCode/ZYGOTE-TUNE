"""The whole thing after the go-ahead: both networks, calibration, export, check in the C++ engine, the exams.

    python -m zt_ml.run_all [--minutes 45] [--wait] [--dry]

Goes on where it stopped: a finished part is not done twice. ML/runs/stop ends the part that is running.
"""
from __future__ import annotations

import argparse
import subprocess
import sys
import time
from pathlib import Path

ML = Path(__file__).resolve().parents[1]
RUNS, ROOT = ML / "runs", ML.parent
RENDER = ROOT / "build" / "release" / "Tools" / "zygote_tune_render.exe"
LIVE = 25 / 45                                                                   # share of the time for the live network


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=float, default=45, help="of training on the graphics card, for both networks together")
    ap.add_argument("--wait", action="store_true", help="start when nobody else is computing on the card")
    ap.add_argument("--dry", action="store_true", help="only say what would be done")
    a = ap.parse_args()
    train = [sys.executable, "-m", "zt_ml.train_intent"] + (["--wait"] if a.wait else [])
    nets = {n: RUNS / n / "net.pt" for n in ("intent-live", "intent-studio")}
    weights = RUNS / "intent-live.ztn"
    parts = [("the live network", train + ["--name", "intent-live", "--minutes", f"{a.minutes * LIVE:.1f}"], nets["intent-live"]),
             ("the studio network", train + ["--name", "intent-studio", "--studio", "--minutes", f"{a.minutes * (1 - LIVE):.1f}"], nets["intent-studio"]),
             ("weights for the plug-in", [sys.executable, "-m", "zt_ml.export", str(nets["intent-live"]), str(weights)], weights),
             ("the same results in the C++ engine", [str(RENDER), "--check-model", str(weights)], None),
             ("never hurting a singer in tune", [sys.executable, "-m", "zt_ml.calibrate", str(nets["intent-live"])], None)]
    parts += [(f"exam: {s}", [sys.executable, "-m", "zt_ml.evaluate_intent", *map(str, nets.values()), "--sets", s], None) for s in ("corpus", "once", "rough", "real", "tunes")]
    bench = lambda script, *more: [str(ROOT / ".venv" / "Scripts" / "python.exe"), "-I", str(ROOT / "Research" / "Python" / script), *more, f"{RENDER}::rescue=1", f"{RENDER}::rescue=1 rescueMemory=1 model={weights}"]
    parts += [(f"the real planner, whole songs, {m}", bench("run_song_benchmark.py", "--mode", m), None) for m in ("standard", "live")]
    parts += [("the real planner, 91 recorded melodies", bench("run_rescue_benchmark.py", "--modes", "standard,live"), None)]
    begin = time.time()
    for what, command, result in parts:
        if result is not None and result.exists():
            print(f"-- {what}: done before", flush=True)
            continue
        print(f"-- {what}  ({(time.time() - begin) / 60:.0f} min so far)", flush=True)
        if a.dry:
            print("   " + " ".join(command))
        elif subprocess.run(command, cwd=ML).returncode != 0:
            sys.exit(f"{what}: failed")
        if (RUNS / "stop").exists():
            sys.exit("stopped by ML/runs/stop")


if __name__ == "__main__":
    main()
