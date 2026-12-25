# ZYGOTE TUNE — machine learning lab

Control-rate networks that decide which note a singer meant. The DSP does everything else. Design, maths, results and limits:
[docs/NEURAL_DESIGN.md](../docs/NEURAL_DESIGN.md) (Italian).

Nothing in this folder ships in the plug-in but the exported weights in `weights/`. Both networks there passed the tests of section 8 of that document: trained on
24 December 2026 (25 minutes on an RTX 2060), then on the engine of 0.8.0 (25 December: short trials and the official 23 minutes), means of the weights along the way. A new training starts from them.

| File | What it is |
|---|---|
| `build_people.py` | an exam of real people: 78 recordings of two whole songs, the melody found from what 39 singers agree on |
| `build_backing.py`, `zt_ml/backing.py`, `synth.py`, `backing_fit.py`, `backing_exam.py` | the same songs with their accompaniment, a band of synthetic instruments that plays them, what the plug-in learns of key and chords from what its listener hears, and the exam |
| `build_corpus.py`, `zt_ml/corpus.py`, `midi.py` | the bank of real melodies, from the public-domain scores of PDMX; what is in the exams is taken out |
| `zt_ml/melody.py`, `singer.py`, `hearing.py` | generated songs, singers who miss notes, and what the plug-in hears of them; in batches on the training device |
| `build_hearing.py` | how the C++ planner cuts twenty real songs into stretches, for the simulator to copy |
| `zt_ml/steps.py` | how often every degree and interval occurs in real melodies, by key |
| `zt_ml/filter.py` | what can be known exactly, without any training: singer, key and the last note together, 609 or 3528 states, no loop over the song; phrases that come back; what is believed of the singer beforehand follows Rescue Amount. The plug-in has the same engine in C++ |
| `zt_ml/intent.py` | the network: belief propagation unrolled, exact layers with learned corrections, starting from that filter |
| `zt_ml/train_intent.py`, `run_all.py` | training within a time budget; everything in a row, and its rehearsal |
| `zt_ml/calibrate.py` | how sure the filter must be before it overrules the nearest note in the normal mode; that nobody who sings in tune does worse in Rescue than with 0.7.0 |
| `build_replay.py`, `zt_ml/exams.py`, `tunes.py` | the exams, in the questions the C++ planner asks: 91 recordings, 18 whole songs, 860 real tunes kept aside; with a key and without |
| `zt_ml/published.py`, `decoder.py` | Rescue of 0.7.0, the baseline |
| `zt_ml/export.py` | weights for `Source/DSP/Neural/IntentNet` with a built-in check |
| `weights/intent-live.ztn` | the network for Rescue with no key set, live; 577,000 weights. AGPL-3.0-only, as the plug-in; what it learned from: PDMX and vocadito, both CC BY 4.0 (written in the file too) |
| `weights/intent-studio.ztn` | the network that reads a whole take, with a key set or without; the same size and licence |
| `tests/` | no sight of the future, padding, exact gradients, C++ against PyTorch, the training step on an imagined graphics card and (`on_card.py`, half a minute, keeps nothing) on the real one, the baseline, the MIDI reader against damaged files, the bank |

Needs Python 3.11 with PyTorch (CUDA for the real runs), NumPy and SciPy.

```
powershell -ExecutionPolicy Bypass -File scripts\fetch_datasets.ps1 -Only pdmx     (440 MB, once)
.venv\Scripts\python.exe -I ML\build_corpus.py                                    (6 minutes, once)
.venv\Scripts\python.exe -I ML\build_hearing.py build\release\Tools\zygote_tune_render.exe
.venv\Scripts\python.exe -I ML\build_replay.py build\release\Tools\zygote_tune_render.exe
cd ML
python tests/test_intent.py
python tests/test_card.py
python tests/test_parity.py ..\build\release\Tools\zygote_tune_render.exe
python tests/on_card.py                           (speed, memory, half precision on the real card)
python -m zt_ml.run_all --rehearse                (everything but the training)
python -m zt_ml.run_all --wait                    (about 34 minutes in all on an RTX 2060 nobody else uses)
```

`--rehearse` trains both networks for half a minute and then runs every part that follows for real, so that nothing goes wrong for the first time
when the card has done its work; it writes how long each part takes in `ML/runs/rehearsal-live.times.json`.
