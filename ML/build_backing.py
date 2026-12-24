"""Songs with their accompaniment (zt_ml/backing.py), and what the plug-in learns from them (zt_ml/backing_fit.py). Run in isolated mode, because
it reads downloaded files:

    .venv\\Scripts\\python.exe -I ML\\build_backing.py [--workers 4]                                       Research/Datasets/PDMX -> ML/data/backing.npz
    .venv\\Scripts\\python.exe -I ML\\build_backing.py --learn <absolute path of zygote_tune_render.exe>    -> Source/DSP/HarmonicContext/BackingTables.h
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zt_ml import backing, backing_fit  # noqa: E402

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--learn", metavar="EXE")
    ap.add_argument("--again", action="store_true", help="play and hear the songs again")
    ap.add_argument("--sharp", type=float, help="how clearly triads are told apart: try, and write nothing")
    a = ap.parse_args()
    if a.learn:
        backing_fit.learn(a.learn, a.workers, a.again, a.sharp is None, a.sharp)
    else:
        backing.build(a.workers)
