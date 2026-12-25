"""The whole thing after the go-ahead: both networks, calibration, export, check in the C++ engine, the exams.

    python -m zt_ml.run_all [--wait] [--dry]
    python -m zt_ml.run_all --rehearse          everything but the training: the same two networks for half a minute each on the card (with
                                                --rehearse cpu tiny ones for a minute, without it), then every part that follows for
                                                real, so that nothing goes wrong for the first time after the training

Two networks (docs/NEURAL_DESIGN.md section 7): one for live singing with no key set, the only live case in which a network adds to the exact
filter, and one that reads whole takes. Both begin from the weights the plug-in has now (ML/weights): what was learned is not thrown away. How much they
train is counted in stretches, not in minutes: whoever else uses the card makes it longer, not worse. What there is to compare with is always the plug-in
without a network, not only 0.7.0.

Goes on where it stopped: a finished part is not done twice, unless something it is made from is newer. ML/runs/stop ends the part
that is running; the same command goes on from there. Calibration and exams use the card too (seconds instead of minutes), in 32 bits;
what the C++ planner does runs on the processor. How long every part took is written in ML/runs/<live network>.times.json.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ML = Path(__file__).resolve().parents[1]
RUNS, ROOT = ML / "runs", ML.parent
RENDER = ROOT / "build" / "release" / "Tools" / "zygote_tune_render.exe"
STRETCHES = 20, 45                                                               # millions, for the live network and for the other one
WEIGHTS = ML / "weights"
NEEDED = [ML / "data" / n for n in ("melodies.npz", "hearing.npz", "replay-voices-live.npz", "replay-voices-live-free.npz", "replay-songs-live.npz", "replay-songs-live-free.npz", "replay-people-live.npz", "replay-people-live-free.npz")] + [
    WEIGHTS / "intent-live.ztn", WEIGHTS / "intent-studio.ztn", RENDER]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--wait", action="store_true", help="start when nobody else is computing on the card")
    ap.add_argument("--dry", action="store_true", help="only say what would be done")
    ap.add_argument("--rehearse", nargs="?", const="cuda", choices=("cuda", "cpu"), help="next to no training, then every other part for real")
    a = ap.parse_args()
    if lost := [str(p) for p in NEEDED if not p.exists()]:
        sys.exit("missing: " + ", ".join(lost))                                  # now, not after an hour
    names = ("rehearsal-live", "rehearsal-studio") if a.rehearse else ("song-live", "song-studio")
    if a.rehearse and not a.dry:
        for n in names:
            shutil.rmtree(RUNS / n, ignore_errors=True)
            (RUNS / f"{n}.ztn").unlink(missing_ok=True)
    render = RENDER if a.dry else Path(shutil.copy2(RENDER, RUNS / "render.exe"))  # building the plug-in meanwhile changes nothing here
    py = [sys.executable, "-m"]
    processor = a.rehearse == "cpu"
    train = py + ["zt_ml.train_intent"] + (["--device", "cpu", "--d", "32", "--layers", "2"] if processor else []) + (["--fresh"] if a.rehearse else []) + (["--wait"] if a.wait else [])
    much = lambda k, name: ["--minutes", "1"] if processor else (["--minutes", "0.5"] if a.rehearse else ["--stretches", str(STRETCHES[k])]) + ["--start", str(WEIGHTS / name), "--rate", "1.5e-3"]
    live, studio = (RUNS / n / "net.pt" for n in names)
    weights, whole = (RUNS / f"{n}.ztn" for n in names)
    where = ["--device", "cpu" if processor else "cuda"]
    exam = lambda net, *sets: [(f"exam: {s}", py + ["zt_ml.exams", str(net), "--normal", "--sets", s] + where) for s in (sets if processor else [",".join(sets)])]
    bench = lambda script, *more: [str(ROOT / ".venv" / "Scripts" / "python.exe"), "-I", str(ROOT / "Research" / "Python" / script), *more]
    # 0.7.0, the exact filter, and the network where it is used; with the key of the song set, and with none.
    old, exact = f"{render}::rescue=1", f"{render}::rescue=1 rescueMemory=1 smartNotes=1"
    normal, sure = f"{render}::rescue=0", f"{render}::smartNotes=1"
    free = lambda *engines: [e + " scale=0" for e in engines]
    song = lambda what, mode, *engines: (f"whole songs, {what}, {mode}", bench("run_song_benchmark.py", "--mode", mode, "--workers", "2", *engines))
    # name, commands that may run side by side, what they make, what it is made from
    parts = [("the live network", [("", train + ["--name", names[0], "--unset", "1"] + much(0, "intent-live.ztn"))], live, []),
             ("the studio network", [("", train + ["--name", names[1], "--studio", "--unset", "0.5"] + much(1, "intent-studio.ztn"))], studio, []),
             ("never hurting a singer in tune", [("", py + ["zt_ml.calibrate", str(live)] + where)], live.with_name("safety.json"), [live]),
             ("weights for the plug-in", [("", py + ["zt_ml.export", str(live), str(weights)])], weights, [live, live.with_name("safety.json")]),
             ("weights for the studio", [("", py + ["zt_ml.export", str(studio), str(whole)])], whole, [studio]),
             ("the same answers in the C++ engine", [(w.stem, [str(render), "--check-model", str(w)]) for w in (weights, whole)], None, []),
             ("exams", exam(live, *(f"{s}-live-free" for s in ("people", "songs", "voices")), "corpus-free", "modern-free")
              + exam(studio, *(f"{s}-studio{f}" for s in ("people", "songs", "voices", "corpus", "modern") for f in ("", "-free"))), None, []),
             ("the real planner", [song("Rescue", m, old, exact, *free(old, exact, f"{exact} model={weights}")) for m in ("live", "standard")]
              + [song("normal mode", "live", normal, sure, *free(normal, sure))]
              + [song("the take read again", "standard", f"{exact} take=1", f"{exact} take=1 model={whole}", *free(f"{exact} take=1", f"{exact} take=1 model={whole}"))]
              + [("91 recorded melodies", bench("run_rescue_benchmark.py", "--modes", "standard,live", "--workers", "2", old, exact, normal, sure))], None, [])]
    begin, took = time.time(), {}
    for what, commands, result, sources in parts:
        if result is not None and result.exists() and all(s.exists() and s.stat().st_mtime <= result.stat().st_mtime for s in sources):
            print(f"-- {what}: done before", flush=True)
            continue
        print(f"-- {what}  ({(time.time() - begin) / 60:.1f} min so far)", flush=True)
        if a.dry:
            for _, c in commands:
                print("   " + " ".join(c))
            continue
        since = time.time()
        if len(commands) == 1:
            bad = subprocess.run(commands[0][1], cwd=ML).returncode != 0
        else:
            with ThreadPoolExecutor(3) as pool:
                done = list(pool.map(lambda c: subprocess.run(c[1], cwd=ML, capture_output=True, text=True, encoding="utf-8", errors="replace"), commands))
            for (name, _), r in zip(commands, done):
                print(f"   {name}\n{r.stdout.rstrip()}" + (f"\n{r.stderr.rstrip()}" if r.returncode else ""), flush=True)
            bad = any(r.returncode for r in done)
        took[what] = round((time.time() - since) / 60, 2)
        if (RUNS / "stop").exists():
            sys.exit("stopped by ML/runs/stop")
        if bad or (result is not None and not result.exists()):
            sys.exit(f"{what}: failed")
    if not a.dry:
        (RUNS / f"{names[0]}.times.json").write_text(json.dumps(took, indent=1), encoding="utf-8")
        print("minutes: " + ", ".join(f"{k} {v}" for k, v in took.items()) + f"; all {(time.time() - begin) / 60:.1f}")


if __name__ == "__main__":
    main()
