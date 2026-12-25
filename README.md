# ZYGOTE TUNE

**Vocal Pitch Intelligence & Correction Engine** — an original, deterministic pitch-correction
plug-in (VST3 / Standalone, Windows x64, C++20 + JUCE) built on the **ZYGOTE Vocal Intelligence
Architecture (ZVIA)**.

![ZYGOTE TUNE, Simple view](docs/images/zygote_tune_simple.png)

ZYGOTE TUNE covers the whole range of vocal tuning — from inaudible correction that keeps vibrato,
slides and the singer's identity intact, to hard-tuned, robotic and electronic effects, plus a
**Pitch Editing Studio** for note-by-note work on the host timeline — with every control
mathematically defined, documented and measured. No cloud, no hidden latency, and no network ever touches the sound: two small
ones, inside the plug-in, only help to decide *which note was meant*.

- **It follows notes, not pitch.** Flat, sharp, slurred or scooped: the voice ends up on the note. A vibrato, however
  wide or high, never changes the target; switched off, it is really off.
- **It reads the song.** From everything sung so far, and from the backing track when it is in the side-chain, it finds who is
  singing, in which key and where the melody goes - also when nobody sets a key.
- **It works for singers who cannot sing.** *Rescue* corrects to the note that was *meant*, not to the nearest one, and
  can follow a guide melody.
- **You can understand it.** A *Simple* view in plain words, an *Advanced* view with everything else.

## Why another tuner?

Research for this project (see [`docs/RESEARCH.md`](docs/RESEARCH.md), Italian) found that the
established real-time tuners share one structural limitation: they track F0, pick the nearest scale
note and glide towards it with **one speed that no vendor defines mathematically**, so attacks,
sustains, vibrato and melismas compete for the same time constant. ZVIA separates them:

- **Analysis before correction.** A *Multi-Estimator Pitch Consensus* (YIN difference function,
  normalised cross-correlation and harmonic-minus-interharmonic spectral evidence) votes on a set of
  candidates with explicit octave checks and continuity costs, decoded causally or with a fixed-lag
  Viterbi. Voicing uses its context: voiced consonants and note edges keep their voicing, breath and
  room noise do not gain any. Octave slips are put back in the voice's octave in both directions, also
  when the voice really doubles its period for a moment (creak, rough onsets, note tails). Every frame
  carries a voicing probability, a confidence that gates the correction and a **phonation estimate**
  (modal, breathy, head voice, vocal fry). Notes outside the voice range and chords are recognised and
  **left alone** instead of being "corrected" into artefacts.
- **Correction of notes, not of samples (ZAPTE).** The *ZYGOTE Adaptive Pitch Trajectory Engine* first decides which
  note is being sung: a minimum-cost path over the allowed notes, where changing note costs evidence (a lot for a
  semitone, little for a leap) and a movement already known to be a vibrato is no evidence. A bank of observers splits
  the pitch into centre, vibrato and jitter without looking ahead. The centre is corrected; vibrato and jitter have
  their own gains, **independent of the retune speed**. A quick glide to another note stays a glide, but leaves and
  lands cleanly; a slur goes from note to note.
- **Smart Notes: the song is read, not only the pitch.** An exact Bayesian engine keeps some 50,000 hypotheses of singer, key
  and melody at once: how flat or sharp the singer is, how much the intervals are squeezed, how large the errors are, where
  their reference drifts, which of 24 keys the song is in and when it changes, how melodies move, which phrases come back. In
  the normal mode it leaves the nearest note only when another is far more likely; in Rescue it says which note was meant. It
  adds no latency, costs a fraction of a per cent of a core and is remembered with the session.
- **It listens to the backing track.** In the side-chain it hears notes, chords, key, key changes and tuning. No key to set,
  the chords help to tell the notes, and the note grid moves to a track that is not at 440 Hz.
- **READ TAKE.** In the Pitch Editing Studio one button reads the whole take from both ends and finds the note every captured
  note was meant to be; the ones it is unsure of are marked.
- **Rescue, for singers who are far off key.** The nearest note is often not the one they meant. A Bayesian decoder learns, note by
  note, how flat or sharp the singer is, how much the intervals are squeezed and how large the errors are, and reads
  every syllable through those habits and the key. When the voice alone is not enough, a **guide** is: any voice or
  instrument on the side-chain input tells the melody, in any octave, and is never heard. **Auto** lets Rescue wait while
  the singer shows to be in tune, and the Rescue card tells in words how sharp or flat they sing, even with Rescue off.
- **Old sessions stay as they were.** A session saved before 0.5.0 plays with the engine it was made with, one of 0.5.0 - 0.7.0
  with the sound of 0.7.0, sample for sample, until you move it to the new one with one click.
- **A vibrato worth adding.** It opens up, wanders from swing to swing as much as that of trained singers, hurries at the
  end of the note, and deepens the singer's own instead of beating against it.
- **Retune Speed with a definition.** `R > 0` is the time to reach 90 % of the note (exponential,
  smooth or linear curve); `R = 0` is instant; **`R < 0` is anticipation**: the target trajectory is
  averaged over the next |R| of the declared lookahead, so the output arrives on the next note
  exactly when the singer does (down to −200 ms, 0.01 ms resolution).
- **Long notes, short notes, melismas, scoops.** Note phase and duration drive Short Notes, Long Notes, Natural
  Sustain and Pitch Sustain; runs are corrected note by note; onset scoops never choose the note; Humanize is split
  into four components.
- **Out Of Control.** The untamed note logic of 0.4, bit for bit, as an effect: targets wander inside wide vibratos, a
  negative Vibrato turns it upside down.
- **Three resynthesis engines and a hybrid.** Formant-preserving PSOLA, a phase-locked phase vocoder
  with true-envelope formants, and a harmonic-plus-noise engine that moves only the harmonics (breath
  and consonants stay untouched). **Auto** runs PSOLA and the vocoder side by side and crossfades
  frame by frame by the reliability of the analysis.
- **Honest latency.** Four quality modes, each with a fixed latency reported to the host.
- **Live corrects what you are hearing.** Once a note is known, *Live* measures its pitch on the newest
  period of the voice and predicts it to the sample being played, instead of applying the correction of
  15–20 ms earlier; the formants stay where they are. Same latency as before, about 3 ms.
- **Formant processing.** Formant shift and preservation in every engine, plus Formant Contrast
  (flatten or sharpen the formant peaks around the envelope's spectral tilt) and Formant Freeze (keep
  one vowel's timbre while the melody moves) in every engine: natively in the phase vocoder, through
  a latency-aligned envelope filter for the PSOLA and HNM engines, and through a zero-latency filter
  drawn on the harmonics of the voice in Live.
- **Chords and choirs.** A multi-pitch analysis recognises chords (intervals, triads, seventh chords,
  chords of several voices or of pure tones) and leaves them uncorrected; unison choirs and
  double-tracked vocals are recognised as an ensemble and corrected with the spectral engine, which
  moves every voice coherently. Reverb tails and legato overlaps of a solo voice are not taken for chords.
- **True-peak safety limiter.** Inter-sample peaks estimated with 4x oversampling, a 24-sample
  lookahead with a smooth attack, bit-transparent below the ceiling.
- **Harmony voices.** Up to two voices that sing a third, fourth, fifth, sixth or octave from the corrected note, counted in
  the degrees of the key and in the chosen tuning, each through its own formant-preserving engine, with level, pan and a
  touch of humanity. Off, they cost nothing.
- **MIDI out and Low Latency.** The melody as MIDI notes, where they are heard; and a Live mode about 1 ms faster
  (2.4 ms at 48 kHz).
- **Tunings.** Just intonation, Pythagorean, historical temperaments, maqam quarter tones and any twelve-note Scala file,
  relative to the key: the note logic keeps working on semitones and the corrected note lands where the tuning says.
- **Musical context.** 26 documented scales plus custom note sets, FIND KEY that sets key and scale once it is sure
  and shows its alternatives, a key-change timeline, MIDI target / octave / scale modes with
  velocity and channel, chord context from MIDI or a manual chord, virtual target notes.

## Simple and Advanced

![ZYGOTE TUNE, Advanced view](docs/images/zygote_tune_advanced.png)

**Simple** has what a take needs, with a caption under every control: six ways to sound, the key, Retune, Strength, Vibrato (with
its switch), Formant, Humanize, Rescue and Out Of Control. **Advanced** keeps them in place and adds the analysis, the
note editor and one page per question: Correction, Vibrato, Rescue, Song, Naturalness, Formant, MIDI & Chords, Harmony,
Output, Voice Range. The line at the bottom explains the control under the mouse.

![The SONG page: what is known of the singer, the key and the backing track](docs/images/zygote_tune_song.png)

## Pitch Editing Studio

![Pitch Editing Studio](docs/images/zygote_tune_studio.png)

Open it with **EDIT NOTES** (Advanced view), press **CAPTURE** and play the host: the pitch of the track is recorded on the host timeline and
segmented into notes while you play. **READ TAKE** finds the note each of them was meant to be. Then drag targets (semitone grid, or free cents with Alt),
apply **selective quantisation**, change drift correction, vibrato, transition time and onset
handling per note, bypass notes, split and merge them, or **draw pitch curves** that the output
follows exactly. Unedited notes stay with the real-time engine; edits are stored in the host project,
with 200-step undo/redo and an A/B switch. (No ARA2: the Studio works from the plug-in's own capture.)

## Measured results (synthetic material with exact ground truth, plus public datasets)

All numbers come from the reproducible benchmarks in [`Research/Reports`](Research/Reports) and the
test suite. The VST3 passes pluginval at strictness 10 and gives bit-identical output with any host block size. Listening
tests have **not** been done, and comparisons with commercial products are run internally only and not published, so
**no superiority over any product is claimed**.

| Pitch detection | ZVIA consensus | reference YIN |
|---|---|---|
| vocadito (real singing, 40 files) raw pitch accuracy | **0.983**, 0.19 % octave errors, voicing recall 0.995 with 0.203 false alarms (0.4.1: 0.980, 0.51 %, 0.995, 0.203) | 0.899 |
| PTDB-TUG (real speech, laryngograph reference, 4718 files) | **0.798**, voicing recall 0.904 with 0.041 false alarms (0.4.1: the same) | 0.600 |
| 22 synthetic signals, clean | 1.000 on 21/22, no octave errors | 0.000 on breathy, 0.895 on vocal fry |
| Synthetic vowel at 0 dB SNR | 0.979 causal / 0.988 with lookahead | 0.000 (voicing rejected) |

| Audio output on real singing (vocadito, 40 songs), against 0.4.1 | 0.4.1 | 0.5.0 |
|---|---|---|
| Live, hard settings: distance from the semitone, median / 90 % of steady frames | 9.3 / 27.6 ct | **0.8 / 5.4 ct** |
| Standard, hard settings | 1.6 / 8.5 ct | **0.9 / 4.0 ct** |
| High, natural settings: note centres, median | 4.5 ct | **1.1 ct** |
| Real vibrato (±68 ct, 25 VocalSet singers) with Vibrato at 0 %: what is left in Live / Standard / High | 51 / 22 / 28 ct | **3.5 / 2.4 / 2.2 ct** |
| Same notes, wrong changes of target per second | 3.7 / 2.7 / 1.1 | **0.34 / 0.21 / 0.14** |

| Time on the note that was meant: 78 recordings of 39 people, singers and not, two whole songs | nearest note | Rescue of 0.7.0 | 0.8.0 |
|---|---|---|---|
| live, key set / no key set | 0.85 / 0.68 | 0.92 / 0.68 | **0.94 / 0.85** |
| whole take (READ TAKE), key set / no key set | 0.87 / 0.71 | 0.94 / 0.71 | **0.97 / 0.92** |

| Rescue: time on the note that was meant (91 real melodies, sung badly on purpose; Standard) | 0.4.1 | Rescue | with a guide |
|---|---|---|---|
| in tune / always flat / poor / hopeless singer | 0.95 / 0.70 / 0.50 / 0.32 | 0.94 / **0.86** / **0.59** / **0.38** | 0.96 / **0.96** / **0.96** / **0.96** |

| Correction and quality | Result |
|---|---|
| Sustained note 35 cents sharp | residual median 0.8 cents (PSOLA), 1.0 cent (Live); all engines bring it to 220.006–220.009 Hz |
| Retune 10 / 50 / 200 ms | measured 90 % settling 7.5 / 47.5 / 197.5 ms |
| Formants, ±500 cents (PSOLA / HNM, preserve 100 %) | envelope kept within 0.8–1.5 dB / 0.5–1.0 dB |
| Level at ±500 cents, any engine | within 0.04 dB (adaptive wet/dry energy match) |
| Stereo, 0.5 ms / 3 dB between the channels, ±500 cents (Standard) | level difference kept within 0.15 dB, delay 0.496–0.505 ms, coherence ≥ 0.999 |
| Live engine, 110 Hz voice shifted | inter-harmonic noise −88…−115 dB (was −42…−53 dB before the quality fixes) |
| DC offset 0.05 with the pitch going down | passes as 0.0500, artefacts ≥ 67 dB below it |
| Strength 0 (transparency) | identical to the latency-aligned input in every quality, on real singing too (residual below −260 dB) |
| Chords | intervals, triads, seventh chords and pure-tone dyads left uncorrected (C4 + E4 sines: IMD+N −153 dB, 0.3.0: −12 dB); a detuned unison choir is flagged as an ensemble and still corrected |
| True-peak limiter, ceiling −1 dB | an fs/4 sine with samples at −3 dBFS and a 0 dBFS true peak comes out at −1.002 dBFS |
| Colour of the voice after a correction of up to a semitone (distance between harmonic envelopes, Standard) | 1.3–1.5 dB; an ideal shift: 1.1–1.3; 0.7.0: 1.6–2.0 |
| CPU, real singing, stereo, 48 kHz, one core of a Ryzen 5 3600 | Live 3.5 %, Standard 5.7 %; 0.7.0: 4.4 and 8.0 % |

### Latency (48 kHz, reported to the host)

| Voice range | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Wide 65–1200 Hz | 3.5 ms | 72.9 ms | 162.9 ms | 282.9 ms |
| Tenor 90–600 Hz | 3.9 ms | 61.3 ms | 151.3 ms | 271.3 ms |
| Soprano 180–1300 Hz | 2.8 ms | 47.4 ms | 137.3 ms | 257.4 ms |

Auto and Spectral need at least one STFT window (42.7 ms), which the Standard/High/Ultra budgets
already cover with the Wide range; HNM adds about 10 ms. *Live* always uses a low-latency
pitch-synchronous engine for tracking. Every value includes the
fixed 31-sample output stage of the true-peak limiter (0.65 ms at 48 kHz), present also with the
limiter off so that toggling it never shifts the timing.

## Features

- 10 modes with documented strategies: Natural, Studio, Live, Modern, Classic, Hard Tune, Robot,
  Electronic, Natural Vibrato, Manual.
- 97 parameters: Retune Speed (−200…+1000 ms, fine and super-fine drag, typed values), retune curve,
  strength, Flex Tune with soft knee and Dynamic Flex, confidence gate, Note Stabilizer with its own
  hysteresis and persistence, Hold Note, transitions (Natural, Quantize, Glide, Steps), vibrato switch, vibrato and
  micro-variation gains, natural vibrato rate, Rescue (amount, syllable hold, learning, guide, auto), Smart Notes, Listen To Track, Follow Track Tuning, Out Of Control, short/long note response, duration
  sensitivity, Natural Sustain, Pitch Sustain, Humanize and its four components, release
  preservation, artificial vibrato (depth, rate or tempo sync, shape, delay, attack, release, seeded
  variation), formant shift, preservation, contrast and freeze, engine choice, true-peak safety limiter, chord context and gravity, MIDI
  velocity and channel, MIDI out of the melody, tuning (just, Pythagorean, temperaments, maqam, Scala), two harmony voices
  with level and pan and their humanize, Low Latency, transpose and fine tune, A4 reference 415–466 Hz.
- Voice-range profiles (Wide, Bass, Baritone, Tenor, Alto, Soprano, Falsetto/Head, Rap/Spoken,
  Experimental) and **voice calibration**: sing for 8 seconds to measure range, typical pitch,
  intonation, vibrato, brightness and formants, apply the calibrated range, save voice profiles.
- Scrolling pitch display, analysis panel (note, deviation, confidence, phonation with H1–H2 and HNR,
  chord and ensemble read-out, limiter gain reduction,
  note phase, melisma, vibrato, drift and stability, correction, latency, key with alternatives), formant monitor (input/output envelopes, F1–F3, displacement), one-octave
  keyboard for custom scales and virtual MIDI targets.
- Pitch Editing Studio (above).
- **214 factory presets** in 14 categories, user presets, favourites; undo/redo; resizable vector
  UI; latency-compensated bypass; mono and stereo (shared analysis, image preserved).

## Installation (Windows 10/11 x64)

Download `ZYGOTE-TUNE-v0.8.0-windows-x64-VST3.zip` from the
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

Benchmarks (Python 3.11 with NumPy/SciPy/Matplotlib in `.venv`; the public datasets are downloaded
by `scripts\fetch_datasets.ps1` into the git-ignored `Research\Datasets`):

```powershell
.venv\Scripts\python.exe Research\Python\run_pitch_benchmark.py
.venv\Scripts\python.exe Research\Python\run_correction_benchmark.py
.venv\Scripts\python.exe Research\Python\run_quality_benchmark.py
.venv\Scripts\python.exe Research\Python\run_real_pitch_benchmark.py
.venv\Scripts\python.exe -I Research\Python\run_real_output_benchmark.py <renderer.exe> ...   # audio output on real singing
.venv\Scripts\python.exe -I Research\Python\run_vibrato_benchmark.py <renderer.exe> ...
.venv\Scripts\python.exe -I Research\Python\run_rescue_benchmark.py <renderer.exe> ...
.venv\Scripts\python.exe -I Research\Python\run_song_benchmark.py <renderer.exe> ...          # whole songs
.venv\Scripts\python.exe -I Research\Python\run_period_meter.py <renderer.exe> ...            # how clean the tuned voice is
```

## Documentation (Italian)

[Research](docs/RESEARCH.md) · [Mathematical model](docs/MATHEMATICAL_MODEL.md) ·
[Architecture](docs/ARCHITECTURE.md) · [Latency](docs/LATENCY.md) · [Validation](docs/VALIDATION.md) ·
[User manual](docs/USER_MANUAL.md) · [Neural networks: design and results](docs/NEURAL_DESIGN.md) · [Roadmap](docs/DEVELOPMENT_ROADMAP.md) · [Development log](docs/DEVELOPMENT_LOG.md)

## Status and known limitations

Version 0.8.0 is validated on synthetic signals, public datasets, 78 recordings of 39 real people who sing as well as they can,
pluginval (strictness 10, GUI tests skipped) and a VST3 host test (bit-identical output whatever the block size). Listening
tests are still to be done. With no key set and no backing track, a singer who is far off key and squeezes the intervals may be
read a semitone away for the whole song: setting the key, or sending the track to the side-chain, removes the doubt. The engine
corrects one voice; chords are detected and left uncorrected, unison choirs are corrected as an
ensemble, but a detuned choir singing a chord is recognised on part of its frames only. In Live
quality a delay between the stereo channels scales with the pitch shift (inherent to its
resampling), and the first correction of a note arrives with the analysis delay (about one period of
the lowest note of the voice range). Harmony voices, tunings and MIDI out are measured on synthetic notes and covered by
the tests, not yet on real sessions. No ARA2, no macOS build.

## Sister project

ZYGOTE TUNE shares its visual identity with
[ZYGOTE COMP](https://github.com/ZygoteCode/ZYGOTE-COMP), the adaptive vocal dynamics processor.

## Licence

GNU Affero General Public License v3.0 only — see [`LICENSE`](LICENSE). JUCE is used under its AGPLv3
option; the VST3 SDK (MIT) comes with JUCE. Third-party notices: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
Product names mentioned in the documentation are trademarks of their owners and are used only as
research references; ZYGOTE TUNE is not affiliated with them. The benchmark datasets (vocadito,
PTDB-TUG, VocalSet) are not redistributed; see their own licences.
