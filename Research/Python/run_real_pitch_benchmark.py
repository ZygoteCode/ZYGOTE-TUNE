"""Real-recording pitch benchmark (vocadito, PTDB-TUG, VocalSet).

Datasets: fetched by scripts/fetch_datasets.ps1 into Research/Datasets (gitignored, untrusted data:
nothing in them is executed; run this script in isolated mode):

  .venv\\Scripts\\python.exe -I Research\\Python\\run_real_pitch_benchmark.py --stage check
  .venv\\Scripts\\python.exe -I Research\\Python\\run_real_pitch_benchmark.py --stage analyse --dataset vocadito
  .venv\\Scripts\\python.exe -I Research\\Python\\run_real_pitch_benchmark.py --stage analyse --dataset ptdb --offset 0 --limit 800
  .venv\\Scripts\\python.exe -I Research\\Python\\run_real_pitch_benchmark.py --stage align
  .venv\\Scripts\\python.exe -I Research\\Python\\run_real_pitch_benchmark.py --stage report

Stages
  check    vectorised YIN/ACF (realbench/fastbase.py) against zt/baselines.py on real audio
  analyse  per file: ZVIA (Research/Tools/zygote_tune_render.exe --analyze; lags 0/4/16, profile and
           wide ranges), reference YIN and ACF; cached as .npz (resumable, batch with --offset/--limit)
  align    reference time-offset check (RPA versus a shift of the reference time axis)
  report   metrics (zt/metrics.py pitch_metrics plus pooled counts), breakdowns, failure analysis,
           Research/Reports/REAL_PITCH_BENCHMARK.md and real_pitch_summary.json
"""
from __future__ import annotations

import argparse
import sys
import time
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from realbench import analysis, datasets  # noqa: E402


def stage_check():
    from realbench import fastbase
    for item in (datasets.vocadito_items()[0], datasets.ptdb_items()[0]):
        x, fs = analysis.read_mono(item.wav)
        start = int(1.0 * fs)  # skip the leading silence
        print(item.uid, fastbase.check_equivalence(x[start:], fs, *item.rng, seconds=2.0), flush=True)


def stage_analyse(args):
    items = datasets.items_for(args.dataset, subset=not args.full_vocalset)
    batch = items[args.offset: args.offset + args.limit] if args.limit else items[args.offset:]
    todo = [it for it in batch if not analysis.npz_path(it).exists()]
    print(f"{args.dataset}: {len(items)} files, batch {args.offset}..{args.offset + len(batch)}, "
          f"{len(todo)} to analyse", flush=True)
    t0 = time.time()
    done = 0
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        for path, status in pool.map(analysis.analyse_item, todo, chunksize=1):
            done += 1
            if done % 25 == 0 or done == len(todo):
                print(f"  {done}/{len(todo)} ({time.time() - t0:.0f} s)", flush=True)
    have = sum(analysis.npz_path(it).exists() for it in items)
    print(f"{args.dataset}: {have}/{len(items)} files cached", flush=True)


def stage_rezvia(args):
    """Re-run only the ZVIA rows with the current analyser copy (see realbench/rezvia.py)."""
    from realbench import rezvia
    paths = rezvia.old_paths(args.dataset)
    batch = paths[args.offset: args.offset + args.limit] if args.limit else paths[args.offset:]
    todo = [p for p in batch if not (rezvia.new_dir(args.dataset) / p.name).exists()]
    print(f"{args.dataset}: {len(paths)} cached, batch {args.offset}..{args.offset + len(batch)}, {len(todo)} to redo", flush=True)
    t0, done = time.time(), 0
    with ProcessPoolExecutor(max_workers=args.workers) as pool:
        for _ in pool.map(rezvia.rezvia_file, todo, chunksize=1):
            done += 1
            if done % 100 == 0 or done == len(todo):
                print(f"  {done}/{len(todo)} ({time.time() - t0:.0f} s)", flush=True)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--stage", choices=["check", "analyse", "align", "report", "rezvia", "swap", "compare"], required=True)
    ap.add_argument("--dataset", choices=["vocadito", "ptdb", "vocalset"], default="vocadito")
    ap.add_argument("--offset", type=int, default=0)
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--workers", type=int, default=6)
    ap.add_argument("--full-vocalset", action="store_true", help="all VocalSet takes, not the vowel-a subset")
    ap.add_argument("--only", default="vocadito,ptdb,vocalset", help="datasets included by --stage report")
    args = ap.parse_args()
    if args.stage == "check":
        stage_check()
    elif args.stage == "analyse":
        stage_analyse(args)
    elif args.stage == "rezvia":
        stage_rezvia(args)
    elif args.stage == "compare":
        from realbench import compare
        compare.stage_compare(args.workers)
    elif args.stage == "swap":
        from realbench import rezvia
        rezvia.swap(args.dataset, "33ced62a")
    elif args.stage == "align":
        from realbench import evaluate
        evaluate.stage_align()
    else:
        from realbench import report
        report.stage_report(args)


if __name__ == "__main__":
    main()
