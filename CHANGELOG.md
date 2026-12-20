# Changelog

All notable changes to ZYGOTE TUNE are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/).

## [0.1.0] - 2026-12-20

First complete release.

### Added
- **ZVIA engine** (pure C++20 DSP library, no allocation or locks in the audio path):
  - *Multi-Estimator Pitch Consensus*: decimated analysis, YIN CMNDF and NCCF from one FFT-based
    correlation, harmonic-minus-interharmonic spectral evidence, candidates with octave relatives,
    emission/continuity costs, causal or fixed-lag Viterbi decoding, voicing with a tracked noise
    floor and hysteresis, confidence from cost and estimator agreement.
  - *ZAPTE* correction planner: vibrato-free note centre, vibrato detection, target selection with
    hysteresis and persistence (Note Stabilizer), Flex Tune with soft knee, confidence gate,
    Retune Speed with a rigorous definition (90 % settling time, three curves, 0 = instant, negative =
    lookahead anticipation), transition styles (Natural, Quantize, Glide, Steps), signed vibrato and
    micro-variation gains independent of the speed, note phase and duration intelligence (short-note
    response, Natural Sustain, Pitch Sustain, Humanize with seeded micro-variation, release
    preservation), artificial vibrato, formant shift and preservation, MIDI target / octave / scale.
  - *Harmonic context*: 26 documented scales plus custom note sets; Auto Key with an ensemble of
    three key profiles, posterior, alternatives and an explicit ambiguity rule.
  - *Resynthesis*: formant-preserving pitch-synchronous engine (phase-consistent marks, asymmetric
    windows forming an exact partition of unity, formant ratio per grain) and a low-latency
    variable-rate pitch-synchronous engine for tracking; consonant-preservation crossfade.
  - Four quality modes (Live ~3 ms, Standard, High, Ultra) with fixed latency reported to the host.
- **Plug-in** (VST3 + Standalone): 50 parameters with stable IDs, 10 modes, voice-range profiles,
  MIDI input, undo/redo, versioned state, latency-compensated bypass, factory and user presets.
- **Interface** in the ZYGOTE visual identity: scrolling pitch display, analysis panel with Auto
  Key, note keyboard, preset browser, main and advanced controls, scalable canvas.
- **180+ factory presets** in 13 categories.
- **Validation**: 38 automated test cases (DSP and plug-in), reproducible Python benchmarks for
  pitch detection, correction, formants, transparency, latency and CPU on synthetic material with
  exact ground truth; Italian documentation (research report, mathematical model, architecture,
  latency, validation, user manual).

### Known limitations
- Synthetic validation only; listening tests and annotated real recordings are pending.
- Live mode: formants follow the pitch on large shifts.
- No formant visualisation panel, harmonic-plus-noise engine, chord tracks, drawable pitch curves,
  offline editing studio, ARA2 or macOS build yet.
