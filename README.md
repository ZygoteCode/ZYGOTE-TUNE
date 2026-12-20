# ZYGOTE TUNE

**Vocal Pitch Intelligence & Correction Engine** — an original, deterministic pitch-correction
plug-in (VST3 / Standalone, C++20 + JUCE) built on the **ZYGOTE Vocal Intelligence Architecture
(ZVIA)**.

> **Status: in development.** The repository is being built milestone by milestone
> (see [Roadmap](#roadmap)). There is no public release yet; the first release will be
> published here once the plug-in is complete, measured and tested.

ZYGOTE TUNE aims to cover the whole range of vocal tuning — from inaudible correction that keeps
vibrato, slides and the singer's identity intact, to hard-tuned, robotic and electronic effects —
with every behaviour mathematically defined, documented and measured.

## Design goals

- **Analysis before correction.** ZVIA separates performance analysis, musical interpretation,
  correction planning, pitch transformation, timbre (formant) handling and output verification.
  Every analysis value carries a confidence; uncertain estimates reduce or suspend correction
  instead of producing wrong notes.
- **Multi-estimator pitch consensus.** Several pitch estimators (time-domain difference function,
  normalised cross-correlation, harmonic spectral evidence, multiple resolutions) vote on a set of
  candidates with explicit octave / sub-octave checks and temporal continuity, rather than trusting
  a single detector.
- **Correction as a planned trajectory (ZAPTE).** The *ZYGOTE Adaptive Pitch Trajectory Engine*
  corrects the note *centre* separately from vibrato and micro-variation, so speed, strength,
  tolerance (flex), transitions, vibrato and humanisation are independent controls with defined
  semantics — including **negative Retune Speed**, defined rigorously as anticipatory correction
  that uses the declared lookahead.
- **Long and short notes are different.** Note-phase and duration awareness (onset, body, sustain,
  release), with independent *Natural Sustain* and *Pitch Stabilizer* controls.
- **Formants as a first-class engine.** Formant preservation, shift and vocal-tract-length scaling
  independent of pitch, with integrity monitoring.
- **Honest latency.** Live, Standard, High-Quality and Offline-Render modes with the latency of each
  declared to the host and measured.
- **Musical context.** Key and scale library with custom scales, automatic key detection that
  reports its confidence and alternatives, MIDI target notes and chord-aware targets.
- **Real-time safe.** No allocation, locks, file or network access in the audio callback; no cloud,
  no undocumented machine-learning models.

## Roadmap

| Milestone | Content | Status |
|---|---|---|
| M1 Research | competitors, user complaints, pitch estimation, resynthesis and formants, singing perception, key detection, licences and patents | in progress |
| M2 Pitch detection core | multi-estimator consensus, confidence, voicing, octave-error handling, benchmarks | planned |
| M3 Musical intelligence | notes, targets, scales, auto key, MIDI, chord context | planned |
| M4 Pitch correction (ZAPTE) | retune speed (incl. negative/predictive), strength, flex tune, transitions, stabilizer, lookahead | planned |
| M5 Resynthesis | PSOLA, phase vocoder, consonant preservation, hybrid selection | planned |
| M6 Formant intelligence | analysis, preservation, shift, vocal-tract scaling, integrity monitoring | planned |
| M7 Expression | vibrato engine, humanisation, dual sustain, note-duration intelligence | planned |
| M8 Creative engine | robot, electronic, hard tune, artificial vibrato | planned |
| M9 Plug-in & GUI | parameters, automation, MIDI, ZYGOTE interface, presets browser, state | planned |
| M10 Presets | 180+ verified factory presets | planned |
| M11 Benchmarks & release | measurements, performance, stability, documentation, release | planned |

Detailed plan and log (Italian): [`docs/DEVELOPMENT_ROADMAP.md`](docs/DEVELOPMENT_ROADMAP.md),
[`docs/DEVELOPMENT_LOG.md`](docs/DEVELOPMENT_LOG.md).

## Building (Windows)

Requirements: Visual Studio 2022/2026 with the C++ x64 workload (its bundled CMake and Ninja are
used), Git, PowerShell.

```powershell
.\scripts\fetch_dependencies.ps1   # JUCE 9.0.7 and Catch2 v3.16.1 into External/
.\scripts\build.ps1                # Release build + tests
```

The VST3 bundle is produced in
`build\release\Source\ZygoteTune_artefacts\Release\VST3\ZYGOTE TUNE.vst3`.

## Sister project

ZYGOTE TUNE shares its visual identity with
[ZYGOTE COMP](https://github.com/ZygoteCode/ZYGOTE-COMP), the adaptive vocal dynamics processor.

## Licence

GNU Affero General Public License v3.0 only — see [`LICENSE`](LICENSE). JUCE is used under its
AGPLv3 option; the VST3 SDK headers come with JUCE. Third-party notices will be listed in
`THIRD_PARTY_NOTICES.md` with the first release.
