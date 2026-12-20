# ZYGOTE TUNE

**Vocal Pitch Intelligence & Correction Engine** — an original, deterministic pitch-correction
plug-in (VST3 / Standalone, Windows x64, C++20 + JUCE) built on the **ZYGOTE Vocal Intelligence
Architecture (ZVIA)**.

![ZYGOTE TUNE interface](docs/images/zygote_tune_ui_v0.1.png)

ZYGOTE TUNE covers the whole range of vocal tuning — from inaudible correction that keeps vibrato,
slides and the singer's identity intact, to hard-tuned, robotic and electronic effects — with every
control mathematically defined, documented and measured. No machine learning, no cloud, no hidden
latency.

## Why another tuner?

Research for this project (see [`docs/RESEARCH.md`](docs/RESEARCH.md), Italian) found that the
established real-time tuners share one structural limitation: they track F0, pick the nearest scale
note and glide towards it with **one speed that no vendor defines mathematically**, so attacks,
sustains, vibrato and melismas compete for the same time constant. ZVIA separates them:

- **Analysis before correction.** A *Multi-Estimator Pitch Consensus* (YIN difference function,
  normalised cross-correlation and harmonic-minus-interharmonic spectral evidence) votes on a set of
  candidates with explicit octave checks and continuity costs, decoded causally or with a fixed-lag
  Viterbi. Every frame carries a voicing probability and a confidence that gates the correction.
- **Correction as a planned trajectory (ZAPTE).** The *ZYGOTE Adaptive Pitch Trajectory Engine*
  corrects only the **note centre**; vibrato and micro-variation are separate components with
  signed gains (keep, remove, invert, exaggerate) that are **independent of the retune speed**.
- **Retune Speed with a definition.** `R > 0` is the time to reach 90 % of the note (exponential,
  smooth or linear curve); `R = 0` is instant; **`R < 0` is anticipation**: the target trajectory is
  averaged over the next |R| of the declared lookahead, so the output arrives on the next note
  exactly when the singer does (down to −200 ms in Ultra quality, 0.01 ms resolution).
- **Long and short notes are different.** Note phase (onset, body, sustain, release) and duration
  drive *Short Note Response*, *Humanize*, and two independent sustain controls: *Natural Sustain*
  (keeps the life of long notes) and *Pitch Sustain* (locks their centre without touching vibrato).
- **Formants as a first-class control.** The PSOLA engine keeps the spectral envelope when the
  pitch moves (measured within ~1 dB) and offers an independent formant shift and preservation amount.
- **Honest latency.** Four quality modes, each with a fixed latency reported to the host.
- **Musical context.** 26 documented scales plus custom note sets, Auto Key that reports its
  confidence and alternatives (and refuses to guess when the evidence is ambiguous), MIDI target and
  MIDI scale modes.

## Measured results (v0.1.0, synthetic material with exact ground truth)

All numbers come from the reproducible benchmarks in [`Research/`](Research/Reports) and the test
suite; real annotated recordings, listening tests and comparisons with commercial products are still
to be done, so **no superiority over any product is claimed**.

| Pitch detection (22 synthetic signals) | ZVIA consensus | best single estimator inside it | reference YIN |
|---|---|---|---|
| Raw pitch accuracy, clean voices | 1.000 on 21/22 | 1.000 | 1.000 (0.000 on breathy, 0.895 on vocal fry) |
| Raw pitch accuracy at 0 dB SNR | 0.979 causal / 0.988 with lookahead | 0.941 | 0.000 (voicing rejected) |
| Octave errors over the suite | 0 | up to 29 % at 0 dB (YIN rule) | — |

| Correction | Result |
|---|---|
| Sustained note 35 cents sharp | residual median 0.9 cents (PSOLA), 1.3 cents (Live) |
| Retune 10 / 50 / 200 ms | measured 90 % settling 7.5 / 47.5 / 197.5 ms |
| Negative retune | correction complete at the note onset |
| Note Stabilizer on a note sung between two semitones | 1.33 target switches/s at 0 %, none at 50 % |
| Vibrato ±80 cents at Retune 0 ms | kept: 80.8 cents with Vibrato 100 %; removed: 9.5 cents residual with 0 % |
| Formants, ±500 cents shift (PSOLA, preserve 100 %) | envelope kept within 0.8–1.5 dB |
| Strength 0 (transparency) | bit-identical to the latency-aligned input |
| CPU, stereo, one core (`zygote_tune_perf`) | 3.8–4.8 % at 44.1/48 kHz, 4.1–5.6 % at 96 kHz |

### Latency (48 kHz, reported to the host)

| Voice range | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Wide 65–1200 Hz | 2.9 ms | 72.2 ms | 162.2 ms | 282.2 ms |
| Tenor 90–600 Hz | 3.2 ms | 60.6 ms | 150.7 ms | 270.6 ms |
| Soprano 180–1300 Hz | 2.1 ms | 46.7 ms | 136.7 ms | 256.7 ms |

*Live* uses a low-latency pitch-synchronous resampling engine for tracking (formants follow the
pitch there); *Standard/High/Ultra* use the formant-preserving PSOLA engine with growing lookahead
(centred vibrato analysis, anticipation, release preservation).

## Features

- 10 modes with documented strategies: Natural, Studio, Live, Modern, Classic, Hard Tune, Robot,
  Electronic, Natural Vibrato, Manual.
- Retune Speed (−200…+1000 ms, fine and super-fine drag, typed values), retune curve, strength,
  Flex Tune with soft knee, confidence gate, Note Stabilizer, transitions (Natural, Quantize, Glide,
  Steps) with their own time, vibrato and micro-variation gains (−100…200 %), short-note response,
  sustain threshold, Natural Sustain, Pitch Sustain, Humanize (seeded, reproducible), release
  preservation, artificial vibrato (depth, rate, shape, delay, attack, seeded variation), formant
  shift and preservation, transpose and fine tune, A4 reference 415–466 Hz.
- Voice-range profiles (Wide, Bass, Baritone, Tenor, Alto, Soprano, Falsetto/Head, Rap/Spoken,
  Experimental) that also set the latency.
- Scrolling pitch display (original, corrected, targets, flex band, scale rows), analysis panel
  (note, deviation, confidence, voicing, note phase and age, vibrato rate/depth, correction,
  latency, Auto Key with alternatives), one-octave note keyboard for custom scales with detected,
  target and MIDI notes.
- 180+ factory presets in 13 categories, user presets, favourites; undo/redo; resizable vector UI;
  latency-compensated bypass; mono and stereo (shared analysis, image preserved).

## Installation (Windows 10/11 x64)

Download `ZYGOTE-TUNE-v0.1.0-windows-x64-VST3.zip` from the
[Releases](https://github.com/ZygoteCode/ZYGOTE-TUNE/releases) page and copy the whole
`ZYGOTE TUNE.vst3` folder to `C:\Program Files\Common Files\VST3\` (administrator rights needed),
then rescan plug-ins in your host. The Standalone build is in the `-Standalone.zip` archive. The
binaries are not code-signed and need no Visual C++ redistributable.

## Building

Requirements: Visual Studio 2022/2026 with the C++ x64 workload (its bundled CMake and Ninja are
used), Git, PowerShell.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 v3.16.1 into External/
.\scripts\build.ps1                # Release build + all tests
.\scripts\package_release.ps1      # zips + SHA256SUMS into dist/
```

Benchmarks (Python 3.11 with NumPy/SciPy/Matplotlib in `.venv`):

```powershell
.venv\Scripts\python.exe Research\Python\run_pitch_benchmark.py
.venv\Scripts\python.exe Research\Python\run_correction_benchmark.py
```

## Documentation (Italian)

[Research](docs/RESEARCH.md) · [Mathematical model](docs/MATHEMATICAL_MODEL.md) ·
[Architecture](docs/ARCHITECTURE.md) · [Latency](docs/LATENCY.md) · [Validation](docs/VALIDATION.md) ·
[User manual](docs/USER_MANUAL.md) · [Roadmap](docs/DEVELOPMENT_ROADMAP.md) · [Development log](docs/DEVELOPMENT_LOG.md)

## Status and known limitations

Version 0.1.0 is the first complete release. Not yet included: formant analysis/visualisation panel,
harmonic-plus-noise and phase-vocoder engines, chord tracks beyond MIDI Scale mode, drawable pitch
curves, an offline Pitch Editing Studio, ARA2, macOS builds. The engine is designed for monophonic
vocals; harmonies or bleed reduce the confidence and therefore the correction.

## Sister project

ZYGOTE TUNE shares its visual identity with
[ZYGOTE COMP](https://github.com/ZygoteCode/ZYGOTE-COMP), the adaptive vocal dynamics processor.

## Licence

GNU Affero General Public License v3.0 only — see [`LICENSE`](LICENSE). JUCE is used under its AGPLv3
option; the VST3 SDK (MIT) comes with JUCE. Third-party notices: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
Product names mentioned in the documentation are trademarks of their owners and are used only as
research references; ZYGOTE TUNE is not affiliated with them.
