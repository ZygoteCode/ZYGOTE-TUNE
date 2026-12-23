"""Builds the bank of real melodies (zt_ml/corpus.py). Run in isolated mode, because it reads downloaded files:

    .venv\\Scripts\\python.exe -I ML\\build_corpus.py [--workers 4] [--limit files] [--again]
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zt_ml import corpus  # noqa: E402

sys.stdout.reconfigure(encoding="utf-8", errors="replace")                         # titles in every alphabet

if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--workers", type=int, default=4)
    ap.add_argument("--limit", type=int, default=0, help="read only this many files, to try")
    ap.add_argument("--again", action="store_true", help="read the archive again, also if the lines are there")
    a = ap.parse_args()
    if a.again or a.limit or not corpus.RAW.exists():
        corpus.read_all(a.workers, a.limit)
    corpus.arrange()
