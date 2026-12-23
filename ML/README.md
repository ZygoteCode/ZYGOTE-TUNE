# ZYGOTE TUNE — machine learning lab

Control-rate networks that decide which note a singer meant. The DSP does everything else. Design, maths, results and limits:
[docs/NEURAL_DESIGN.md](../docs/NEURAL_DESIGN.md) (Italian).

Nothing in this folder ships in the plug-in; only exported weights will, once they pass the tests of section 8 of that document.
**No network has been trained for release yet.**

| File | What it is |
|---|---|
| `zt_ml/melody.py`, `singer.py`, `hearing.py` | songs, singers who miss notes, and what the plug-in hears of them; in batches on the training device |
| `zt_ml/bayes.py`, `keys.py`, `motif.py` | the exact experts: the singer, key and singer together, the phrases that come back |
| `zt_ml/intent.py` | the network that weighs the experts |
| `zt_ml/train_intent.py`, `run_all.py` | training within a time budget; everything in a row |
| `zt_ml/calibrate.py` | how sure the network must be before it overrules the nearest note |
| `zt_ml/evaluate_intent.py`, `tunes.py` | the exams: 18 traditional tunes, 91 recorded melodies, long simulated songs |
| `zt_ml/export.py` | weights for `Source/DSP/Neural/IntentNet` with a built-in check |
| `tests/` | the batched filter against a plain port of the plug-in's |

Needs Python 3.11 with PyTorch (CUDA for the real runs), NumPy and SciPy.

```
cd ML
python tests/test_bayes.py
python -m zt_ml.run_all --minutes 45 --wait
```
