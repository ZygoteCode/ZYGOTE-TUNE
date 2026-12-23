"""The whole thing after the go-ahead: both networks, calibration, export, check in the C++ engine, the exams.

    python -m zt_ml.run_all [--minutes 45] [--wait] [--dry]

Goes on where it stopped: a finished part is not done twice, unless something it is made from is newer. ML/runs/stop ends the part
that is running; the same command goes on from there. The exams run on the processor, a few at a time.
"""
from __future__ import annotations

import argparse
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ML = Path(__file__).resolve().parents[1]
RUNS, ROOT = ML / "runs", ML.parent
RENDER = ROOT / "build" / "release" / "Tools" / "zygote_tune_render.exe"
LIVE = 25 / 45                                                                   # share of the time for the live network
NEEDED = [ML / "data" / n for n in ("melodies.npz", "hearing.npz", "replay-voices-live.npz", "replay-songs-live.npz")] + [RENDER]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=float, default=45, help="of training on the graphics card, for both networks together")
    ap.add_argument("--wait", action="store_true", help="start when nobody else is computing on the card")
    ap.add_argument("--dry", action="store_true", help="only say what would be done")
    a = ap.parse_args()
    if lost := [str(p) for p in NEEDED if not p.exists()]:
        sys.exit("missing: " + ", ".join(lost))                                  # now, not after an hour
    py = [sys.executable, "-m"]
    train = py + ["zt_ml.train_intent"] + (["--wait"] if a.wait else [])
    live, studio, weights, whole = RUNS / "intent-live" / "net.pt", RUNS / "intent-studio" / "net.pt", RUNS / "intent-live.ztn", RUNS / "intent-studio.ztn"
    exam = lambda net, s: (f"exam: {s}", py + ["zt_ml.exams", str(net), "--sets", s])
    bench = lambda script, *more: [str(ROOT / ".venv" / "Scripts" / "python.exe"), "-I", str(ROOT / "Research" / "Python" / script), *more]
    engines = [f"{RENDER}::rescue=1", f"{RENDER}::rescue=1 rescueMemory=1", f"{RENDER}::rescue=1 rescueMemory=1 model={weights}"]
    free = [e + " scale=0" for e in engines]
    # name, commands that may run side by side, what they make, what it is made from
    parts = [("the live network", [("", train + ["--name", "intent-live", "--minutes", f"{a.minutes * LIVE:.1f}"])], live, []),
             ("the studio network", [("", train + ["--name", "intent-studio", "--studio", "--minutes", f"{a.minutes * (1 - LIVE):.1f}"])], studio, []),
             ("never hurting a singer in tune", [("", py + ["zt_ml.calibrate", str(live)])], live.with_name("safety.json"), [live]),
             ("weights for the plug-in", [("", py + ["zt_ml.export", str(live), str(weights)])], weights, [live, live.with_name("safety.json")]),
             ("weights for the studio", [("", py + ["zt_ml.export", str(studio), str(whole)])], whole, [studio]),
             ("the same answers in the C++ engine", [("", [str(RENDER), "--check-model", str(w)]) for w in (weights, whole)], None, []),
             ("exams", [exam(live, s) for s in ("voices-live", "voices-live-free", "songs-live", "songs-live-free", "corpus", "corpus-free")]
              + [exam(studio, s) for s in ("voices-studio", "voices-studio-free", "songs-studio", "songs-studio-free", "corpus-studio")], None, []),
             ("the real planner", [(f"whole songs, {m}", bench("run_song_benchmark.py", "--mode", m, "--workers", "2", *engines, *free)) for m in ("live", "standard")]
              + [("91 recorded melodies", bench("run_rescue_benchmark.py", "--modes", "standard,live", "--workers", "2", *engines))], None, [])]
    begin = time.time()
    for what, commands, result, sources in parts:
        if result is not None and result.exists() and all(s.exists() and s.stat().st_mtime <= result.stat().st_mtime for s in sources):
            print(f"-- {what}: done before", flush=True)
            continue
        print(f"-- {what}  ({(time.time() - begin) / 60:.0f} min so far)", flush=True)
        if a.dry:
            for _, c in commands:
                print("   " + " ".join(c))
            continue
        if len(commands) == 1:
            bad = subprocess.run(commands[0][1], cwd=ML).returncode != 0
        else:
            with ThreadPoolExecutor(3) as pool:
                done = list(pool.map(lambda c: subprocess.run(c[1], cwd=ML, capture_output=True, text=True, encoding="utf-8", errors="replace"), commands))
            for (name, _), r in zip(commands, done):
                print(f"   {name}\n{r.stdout.rstrip()}" + (f"\n{r.stderr.rstrip()}" if r.returncode else ""), flush=True)
            bad = any(r.returncode for r in done)
        if (RUNS / "stop").exists():
            sys.exit("stopped by ML/runs/stop")
        if bad or (result is not None and not result.exists()):
            sys.exit(f"{what}: failed")


if __name__ == "__main__":
    main()
