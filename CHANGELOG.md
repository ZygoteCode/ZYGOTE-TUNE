# Changelog

All notable changes to ZYGOTE TUNE are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[Semantic Versioning](https://semver.org/).

## [0.8.0] - 2026-12-25

ZYGOTE TUNE now reads the song. It finds which note every note was meant to be from everything sung so far - who is singing, in which key, where the
melody goes, what the backing track plays - also when nobody sets a key. The voice keeps its colour better, and all of it takes about a quarter less processor than 0.7.0.

### Added
- **SMART NOTES** (on in new instances). An exact engine finds the singer's habits, the key of the song and the way the melody moves together. In the normal
  mode it leaves the nearest note only when another one is far more likely; in Rescue it takes Rescue Amount as what is known of the singer, and when it is
  unsure it plays a note where a mistake would be small. With no key set it finds the key by itself, keeps one name for every note, follows a singer whose
  reference drifts by semitones in a song, and a song that changes key. Two small networks, trained on public-domain melodies and simulated singers, add 0.6 to 2.2
  points of the sung time, only where they were shown to help: Rescue with no key set, and whole takes. They are inside the plug-in and never touch the sound.
- **A SONG page**: SMART NOTES, LISTEN TO TRACK and FOLLOW ITS TUNING, with the key that was found, what is known of the singer and what is heard of
  the backing track. Off in sessions saved before, which sound as they did. A preset never changes them.
- **Listening to the backing track.** With the track in the side-chain ZYGOTE TUNE hears which
  notes and chords it plays, in which key, and how it is tuned, and follows it when it changes key. With no key set, the notes of the song are named by that key,
  never taken for certain; the chord under every note says which notes are likelier; and the note grid follows a track that is not at A = 440 Hz. No
  network: exact probabilities, with a few hundred numbers learned from public-domain accompaniments.
- **READ TAKE** in the Pitch Editing Studio: one button finds the note every captured note was meant to be, reading the whole take at once, before a note and
  after it. A note that was two is divided; notes edited by hand stay as they are; the ones it is unsure of are marked. A note that was read only tells the
  engine which note it is: Retune, Strength and everything else stay with the knobs. A song of four minutes takes about a second.
- **What is known of the song is saved with the session**: the singer, the key and the backing track are known before the first note when it is
  opened again. START AFRESH forgets them.

Share of the sung time on the note that was meant, 0.7.0 and now (the exact engine without its networks: 93.9, 84.3, 96.6 and 90.9 %):

| 78 recordings of 39 people, singers and not, two whole songs | nearest note | Rescue of 0.7.0 | now |
|---|---|---|---|
| live, key set | 85.1 % | 92.2 % | **93.9 %** |
| live, no key set | 68.3 % | 67.6 % | **85.4 %** |
| whole take (READ TAKE), key set | 86.6 % | 93.6 % | **97.1 %** |
| whole take, no key set | 71.2 % | 70.8 % | **91.6 %** |

| Backing track, simulated singers over accompaniments played by synthetic instruments | right |
|---|---|
| nobody sets a key | 55 % |
| the right key set by hand | 77 % |
| a track in the side-chain, no key set | **80 %** |

### Changed
- **Standard, High and Ultra keep the colour of the voice.** Moving a voice by whole periods weakens some of its harmonics, by an
  amount that can be calculated exactly from the voice itself; it is now given back, by a filter that turns no phase and so costs
  nothing in pitch accuracy. Distance between the harmonic envelopes of input and output, median over real singing: 1.6 - 2.0 dB
  before, 1.3 - 1.5 dB now for corrections up to a semitone, where an ideal shift measures 1.1 - 1.3; an octave down 2.0 and 1.6. No added latency.
- **Live keeps the colour of the voice in small corrections too.** The formants are put back in place from corrections of 20 cents on, and fully from 50
  (before: 40 and 100), with gains worked out at the harmonics themselves. For a correction of 50 cents the same distance goes from 1.85 to 1.15 dB, and
  the tuned voice is as clean as before or cleaner. Transpositions sound as in 0.7.0.
- **Cleaner note edges** in Standard, High and Ultra: the tuned voice fades into the dry signal outside the note, not on its edge, where two
  pitches used to beat.
- **Less processor**: a minute of stereo singing at 48 kHz takes 29 % fewer cycles in Standard and 21 % fewer in Live than in 0.7.0, as the plug-in opens, Smart Notes
  and the new voice engine included. The transforms and the loops of the pitch analysis use vector instructions, doing the same operations in the same order.
  Reading the song never fills an audio block: its work is done in small pieces between two frames of the analysis, and the longest block is as long as before.
- **FIND KEY** asks the engine that reads the song, and the backing track when there is one. On the same 78 recordings the key it sets is right to a
  semitone in 87 and 74 % of the two songs (0.7.0: 74 and 54 %) and wrong in 8 and 13 % (26 and 46 %); it takes about half a minute instead of 12 seconds, shows meanwhile
  what it thinks, and sets nothing when it is not sure. It no longer matters which key is set when it is asked.
- 97 parameters. The side-chain input is called *Guide / Track*.
- Sessions saved with 0.5.0 - 0.7.0 keep the sound of 0.7.0, byte for byte, until they are moved to the new one with a click.

### Known limits
- With no key set and no backing track, a singer who is far off key and squeezes the intervals may be read a semitone away for the whole song: from the voice alone
  it is the same song in another key. Setting the key, or sending the track to the side-chain, removes the doubt.
- A singer who is far off key is followed badly for the rest of a song that goes up by a semitone, unless the track is heard.
- In Live Rescue with a key set, a singer whose errors change from note to note is half a point worse than in 0.7.0 on short phrases (61.8 -> 61.3 %), and better on whole songs.
- Transposing by 300 cents in Standard, about 0.1 % more frames at the edges of the notes are read as unvoiced: the price of the colour given back.
- No listening test yet.

## [0.7.0] - 2026-12-22

What the other pitch correctors have and ZYGOTE TUNE did not: a lower latency for Live, the melody as MIDI, tunings other
than equal temperament, and harmony voices; and the pitch analysis 40 % cheaper. Every new feature is off by default, and
with the usual settings the output of every quality is that of 0.6.0 to within floating-point rounding (at most 1.5e-7);
sessions saved before 0.5.0 are still identical to 0.4.1 sample for sample.

### Added
- **LOW LATENCY** (Live only, off by default): about 1 ms less, 3.5 -> 2.4 ms at 48 kHz with the Wide voice range. Splices
  fade in 0.5 ms instead of 1 ms and the output stage has no lookahead: the safety limiter becomes an instantaneous soft
  clip that starts 1 dB under the ceiling and never exceeds it (inter-sample peaks are not checked). On the test recordings
  pitch, vibrato, voicing and level are those of normal Live.
- **MIDI OUT** (off by default): the melody as MIDI notes on channel 1 - the note the voice is tuned to, with the velocity of
  its attack, at the sample where it is heard. Incoming MIDI no longer passes through.
- **Tunings**: just intonation, Pythagorean, quarter-comma meantone, Werckmeister III, Kirnberger III, maqam Rast and Bayati
  (quarter tones) and any twelve-note **Scala (.scl)** file, relative to the key (its root never moves). The note logic keeps
  working on semitones through a monotonic warp of the pitch axis, so Rescue, chords, the Studio and MIDI Out are
  unchanged; the corrected note lands where the tuning says (E sung equal-tempered in C: -13.7 cents in just intonation,
  within 1 cent). Equal temperament leaves the output bit for bit as before. The custom table is saved with the session.
- **HARMONY**: up to two harmony voices that sing an interval from the corrected note - unison double, third, fourth,
  fifth, sixth or octave, above or below - counted in the degrees of the key (a third above E in C major is G), in the
  chosen tuning. Each has its own formant-preserving engine (PSOLA in Standard, High and Ultra; the resampling engine with
  its formant filter in Live), level, pan and a touch of humanity (a constant detune and a slow drift). They sing only where
  the lead is voiced, follow its vibrato and expression, and cost nothing when off. Measured: E sung 10 cents flat, third
  above in C major -> lead at 6399.5-6399.8 cents, harmony at 6699.5 (Live and Standard).
- 94 parameters (Low Latency, MIDI Out, Tuning, two harmony voices with level and pan, Harmony Humanize).

### Changed
- **CPU** at 48 kHz, stereo, one core, busy machine, two interleaved runs: Live 9.4-9.6 -> 6.35 %, Live transposing
  10.9-11.5 -> 7.8-7.9 %, Standard 14.6-15.2 -> 11.2-11.4 %, High 13.7-14.6 -> 11.2-11.3 %, Ultra 13.9-14.2 -> 10.9-11.2 %.
- **Pitch analysis 40 % cheaper** (every quality): the correlation and spectrum transforms are real FFTs, and the spectral
  magnitude skips `hypot`. Same decisions frame by frame (305 000 frames of VocalSet and 159 000 of speech: no voicing and no
  frequency changed by more than 0.01 cent); the audio differs only by floating-point rounding (at most 1.2·10⁻⁷).

### Validation
- Against 0.6.0: Rescue (91 melodies), vibrato (VocalSet), vocadito (hard, natural, +-300 cents, level) and the synthetic
  quality benchmark give the same numbers (one artefact at -156.2 dB moves by 0.0003 dB); old sessions identical to 0.4.1
  (15 of 15); Out Of Control: 1656 planner renders identical.
- pluginval 1.0.4, strictness 10 (GUI tests skipped): SUCCESS. In a VST3 host the output is bit-identical with blocks of 32,
  333, 512 and 4096 samples, also with harmony, tuning and Low Latency on (this test found that reset() did not clear the
  harmony voices: fixed before release).
- 146 DSP and 12 plug-in test cases pass.

## [0.6.0] - 2026-12-22

Every price that 0.5.0 paid for its improvements, measured again and paid back where the measurement says it can be;
where it cannot, the reason is measured too. Nothing in this release makes a number of 0.5.0 worse unless said below.

### Added
- **Rescue Auto** (new switch, off by default): Rescue waits while the singer has shown to be in tune and steps in as soon
  as they are not. A singer in tune keeps 96–97 % of the time on the right note with Rescue on (0.5.0: 94–95 %); a singer
  always ~70 cents off keeps 83–84 % instead of 86–87 %, because Auto first has to learn that they are off. Hence a switch.
- **The singer, in words**: the Rescue card tells how sharp or flat the singer is, how squeezed the intervals and how large
  the errors, also with Rescue off.
- **Old sessions sound as they did.** A session saved before 0.5.0 opens with the engine of 0.4.1, identical to it sample
  for sample (real and synthetic voices, Live, Standard and High, Formant Contrast included), with a banner and
  **USE THE NEW CORE** to move it on. The choice is saved with the session.
- Research tools: `zygote_tune_host`, a VST3 host that renders WAV files through any plug-in block by block like a DAW, and
  `run_transposition_meter.py`, a transposition meter that a change of timbre cannot fool.

### Fixed
- **No tail after a sudden silence in Live.** A transposed voice cut to digital silence rang for ~35 ms at −41…−66 dBFS (the
  formant filter's 20 Hz split let the fundamental through). Now, after 32 samples of digital silence, that part fades out in
  1 ms and starts again from rest: the output is exactly silent within 7 ms of the engine's delay. Anything that is not
  exactly silent comes out as in 0.5.0, and DC still passes exactly.
- **Samples that are not numbers** (NaN, ±∞ from a broken host or plug-in upstream) continue the last good one and fade out
  instead of becoming zeros: the output stays within −63…−65 dB of the clean one (0.5.0: −22…−30 dB) and no longer shifts.

### Changed
- **Live formant filter about 60 % cheaper** (real FFTs, float taps with AVX2, vector exponentials), same output within
  −140 dB. The one number that moves: artefacts with a DC offset at ±500 cents, −162 → −156 dB (0.4.1: −113 dB), below the
  noise of a 24-bit file.
  Measured against 0.5.0 with the machine busy (two interleaved runs, numbers inflated for every version): Live
  8.7–9.3 % instead of 9.6–9.9 %, transposing 11.9–12.4 % instead of 12.9–13.5 % (an earlier, quieter run: 10.8–11.4 %
  instead of 13.2–14.0 %). Still above 0.4.1 (7.4–8.8 / 7.8–8.4 %), whose formants simply followed the pitch.
- 84 parameters (Rescue Auto).

### Measured, not changed
- **Slow legato steps** still wait for a little more evidence than in 0.4.1 (Standard on vocadito: 4.1 % of the notes more
  than 50 ms late, 0.4.1: 2.5 %). A rule that changes note sooner once the voice rests elsewhere made them arrive sooner
  (2.7 %), but it also followed singers who drift 50 cents inside a note instead of bringing them back (note centres
  1.35 → 1.58 cents), and every narrower version kept the cost with less of the gain. Not adopted.
- **Live transposition precision**: the 0.5.0 "1.3–1.6 cents instead of 0.8–0.9" was mostly the meter. A pitch tracker on
  the output reads a different pitch when the spectral envelope changes: a fixed ±12 dB EQ on a plain resampler, which cannot
  move a pitch, raised that number from 0.76 to 1.23 cents. Measured with the new meter (the same EQ moves it by 0.00): Live
  with the formants kept 0.60 / 0.65 cents median at +300 / −300, formants moving with the pitch (0.4.1) 0.40 / 0.41, and
  Standard (PSOLA, which has always kept them) 0.73 / 0.84. Keeping formants still while the pitch moves costs a fraction of
  a cent; Live pays it less than Standard. On steady synthetic notes the error is 0.000 cents.
- **Vibrato 100 %** stays as in 0.5.0 (3 cents smaller on average in Standard and High, medians as in 0.4.1): every way of
  keeping more of it made the notes less precise (a notch at the vibrato rate: +1.7 cents of vibrato for up to +0.7 cents on
  the 90th percentile of the note centres; a slow centre: the whole vibrato, but note centres 8 times less precise).
- **Full-scale input transposed in Live** comes out 2–3 dB lower, as in 0.5.0: with the formants put back the waveform has
  higher peaks and the true-peak limiter keeps them under the ceiling. Not a defect.

### Validation
- pluginval 1.0.4, strictness 10 (GUI tests skipped): **SUCCESS**, including Steinberg's VST3 validator, state restoration,
  automation, parameter thread safety and fuzzing.
- In a VST3 host the plug-in gives bit-identical output with blocks of 32, 333, 512 and 4096 samples (Live, Standard, High).
- Standard, High and Ultra give the output of 0.5.0 sample for sample; Live matches 0.5.0 on every measured number (sung
  recordings of vocadito and VocalSet, vibrato, note decisions, Rescue, transposition, level); sessions saved before 0.5.0
  match 0.4.1 sample for sample; Out Of Control: 1656 planner renders identical.
- 134 DSP and 12 plug-in test cases pass.
- Compared internally with other pitch correctors installed on the development machine, through the same host and meter;
  those numbers are not published.

## [0.5.0] - 2026-12-21

A professional producer tried 0.4.1 and told us what was wrong with it. Every point was reproduced with a measurement
first; this release is the answer. Compared with 0.4.1 on the same real recordings, measured on the audio output.

### Added
- **Rescue**, for singers who are far off key (off by default): corrects to the note that was *meant* instead of the nearest
  one. It learns, note by note, how flat or sharp the singer is, how squeezed the intervals and how large the errors are, and
  reads every syllable through those habits and the key. Amount, Syllable Hold, Learn; what it learned survives a stop and
  can be forgotten.
- **Follow Guide**: a second input (side-chain) for a voice or an instrument that plays the melody. The singer follows it in
  their own octave; the guide is never heard, and may be up to 80 ms early or late.

  | time on the note that was meant (91 real melodies, sung badly on purpose; Standard) | 0.4.1 | Rescue | with a guide |
  |---|---|---|---|
  | always flat or sharp | 70 % | **86 %** | **96 %** |
  | squeezed intervals | 62 % | **72 %** | **96 %** |
  | poor singer | 50 % | **59 %** | **96 %** |
  | hopeless singer | 32 % | **38 %** | **96 %** |

- **Vibrato On/Off**: off means no vibrato at all, neither the singer's nor an added one, on any note.
- **Simple and Advanced views.** Simple has what a take needs, with a caption under every control; Advanced has one page per
  question. The bottom line explains the control under the mouse.
- **FIND KEY** sets key and scale once, as soon as the detection is sure.
- **Out Of Control**: the note logic of 0.4.1, bit for bit, as an effect.
- **Live keeps the formants in place**, and Formant, Preserve, Contrast and Freeze work in Live too, without added latency.
- 13 presets (214 in all) and a *Rescue & Off-Key Singers* category.

### Changed
- **Notes are tracked as notes.** The target used to be the note nearest to a moving average of the pitch: a wide vibrato on a
  high note changed it 4 to 11 times a second. It is now the cheapest path over the allowed notes. Right note on singing
  with vibrato 86 % → 99 % in Live, 90 % → 99 % in Standard, 94 % → 99.8 % in High; wrong changes per second 5.0 → 0.26, 3.3 → 0.23
  and 1.8 → 0.08. A note held half-way between two semitones still does not flutter (Stabilizer).
- **Vibrato at 0 % (and below) removes it.** Of a real ±68-cent vibrato 0.4.1 left 51, 22 and 28 cents in Live, Standard and High, brought
  it back on held notes and turned it upside down below 0 %; 3.5, 2.4 and 2.2 cents are left now (medians on the audio output, 25 VocalSet
  singers, default settings of each version). Wrong changes of note inside a vibrato: 3.7, 2.7, 1.1 → 0.34, 0.21, 0.14 per second; on high
  notes 6.8 and 7.4 → 1.2 and 0.6 in Live and Standard, 0.6 → 0 in High. Vibrato 50 % keeps half of it.
- **An added vibrato sounds sung**: it opens up, varies from swing to swing as much as that of trained singers, never jumps at a
  note change, and deepens the singer's own vibrato instead of beating against it.
- **Studio corrects to the end**: retune 15 ms, no tolerance, no natural sustain, no release exception. Natural stays gentle. A mode no
  longer touches Formant.
- **Glides and slurs**: a quick glide to another note stays, but leaves and lands cleanly; a slur goes from note to note; a slide that comes
  back is corrected.
- **Live corrects the audio being played** instead of the audio of 15-20 ms earlier. Same latency.

  | distance from the nearest semitone, real singing | 0.4.1 | 0.5.0 |
  |---|---|---|
  | Live, hard settings: median / 90 % of steady frames | 9.3 / 27.6 ct | **0.8 / 5.4 ct** |
  | Live, natural settings: frames off by more than 25 ct | 33 % | **4 %** |
  | Standard, hard settings: median / 90 % of steady frames | 1.6 / 8.5 ct | **0.9 / 4.0 ct** |
  | Standard, natural: note centres, median / frames off by more than 25 ct | 3.6 ct / 7.8 % | **1.3 ct / 3.0 %** |
  | High, natural: note centres, median / frames off by more than 25 ct | 4.5 ct / 10.3 % | **1.1 ct / 4.3 %** |

- **Octave errors on singing down by 63 %** (Standard): the octave is held through moments in which the voice really doubles its
  period.
- 76 → 83 parameters.

### Fixed
- **The Formant knob did nothing in Live** (0 cents measured): presets change the quality, which is why it seemed to work only
  with a preset. It moves the formants in every quality and with every engine, and has a test for each.
- **Note starts in Standard, High and Ultra** (Auto and Voice engines) were slightly out of phase with the dry consonant they are
  crossfaded from, and lost level. They start in phase now: voiced frames lost in the output fall by more than half.
- With Strength at 0 the output is identical to the input in every quality, on real voices too. Until 0.4.1 that held for synthetic
  signals only: Standard and High returned the voice moved by a fraction of a period, Live was not transparent above about 600 Hz.
- Inside a fast movement of the pitch (a vibrato, a slide) Standard, High and Ultra applied the correction of every period up to half a
  period early or late. It is now read on the period it is applied to: of a synthetic ±80-cent vibrato turned off, 10.4 cents were left
  (0.4.1), 1.8 are left now.
- Distortion and noise of Live at rest −109 → −148 dB, DC artefacts −113 → −162 dB.

### Good to know
- Sessions saved with 0.4.1 open with the new note logic, and a Vibrato below 0 % is now off; Out Of Control brings the old
  behaviour back.
- Live, transposing by ±300 cents: the shift error grows from 0.8-0.9 to 1.3-1.6 cents and the CPU from 5.9 to 7.8 % of a core: the price of
  formants that stay in place. Live without transposition: 4.9 → 5.8 %; with a strong correction (hard tune) the formant filter works all the
  time and Live needs up to about twice the CPU of 0.4.1 (5.9 → 10.8 % of a core, measured on a busy machine). The other qualities are unchanged.
- With Vibrato at 100 % the singer's vibrato is kept as in 0.4.1 by median (61, 63, 66 of 68 cents in Live, Standard, High); on average
  it comes out 3 cents smaller in Standard and High (62 and 64 against 65 and 67), where 0.4.1 also added jumps of note.
- On slow legato steps of a semitone the new note is sometimes reached a little later than in 0.4.1 (Standard, vocadito: notes on their
  pitch more than 50 ms into their steady part, 2.5 % → 4.1 %): the price of never jumping on a vibrato. The time spent on the right note
  still rises (97.4 → 98.5 %).
- Rescue is for singers who need it: on a singer in tune it costs a little (97 → 94 % of the time on the right note), and when it guesses wrong
  it can be far off (more than two semitones away 0.5 % → 2.7 % of the time for an unsteady singer). It is measured on real voices with
  simulated errors; it still has to be tried with singers who are really off key.

## [0.4.1] - 2026-12-21

### Added
- **Octave correction**: a decision an octave above the voice is moved to the voice's octave when real spectral
  peaks stand half-way between its harmonics (the odd harmonics of the lower voice). On real singing 98.6 % of
  the frames with this clue were octave errors. Hysteresis keeps the pitch from flickering between octaves.
- **Voicing context**: voiced consonants and note edges keep their voicing when they touch a clearly voiced frame
  at the same pitch, or keep a clean voice bar under friction at the voice's level and register. Breath and
  room noise far below the voice, and unsure decisions outside the voice's running register, are dropped.
- Regression tests for octave correction (without flicker), voiced consonants and breath; the ablation tool can
  test any decoding lag and any released renderer.

### Changed
- **No metric worse than 0.4.0 or 0.3.0 on real voices**, checked with the renderers of both releases rebuilt from
  their tags, including 4128 speech files never used for tuning:

  | | 0.3.0 | 0.4.0 | 0.4.1 |
  |---|---|---|---|
  | singing (vocadito): raw pitch accuracy | 0.975 | 0.978 | **0.980** |
  | singing: voicing recall / false alarms | 0.991 / 0.211 | 0.994 / 0.210 | **0.995 / 0.203** |
  | singing: octave errors | 0.73 % | 0.73 % | **0.51 %** |
  | speech (PTDB-TUG, 4718 files): raw pitch accuracy | 0.798 | 0.796 | **0.798** |
  | speech: voicing recall / false alarms | 0.904 / 0.047 | 0.899 / 0.043 | **0.904 / 0.041** |

- The speech recall lost in 0.4.0 is fully recovered; false alarms on speech are 13 % lower than in 0.3.0.
- The same holds with the Live and High decoding lags. On VocalSet (professional singing, no reference) octave jumps
  between consecutive frames drop by 31 % against 0.4.0.
- The end of the last note of a phrase is no longer smeared. No change in latency, parameters, presets, harmonic
  distortion or correction accuracy; CPU within measurement noise.

## [0.4.0] - 2026-12-20

### Added
- **Chord and choir detection**: a multi-pitch analysis (Klapuri-style iterative estimation with
  spectral-smoothness cancellation, every 10 ms on an 85 ms window) recognises intervals, triads,
  seventh chords, chords sung by several voices and chords of pure tones (sine synths, whistles), and
  leaves them uncorrected. Decaying previous notes (reverb tails, legato overlaps) are rejected as echoes.
  The analysis panel shows "chord (N notes): not corrected".
- **Ensemble detection**: unison choirs and double-tracked vocals (detuned partials with a still centroid)
  are corrected with the spectral engine in Auto, which moves every voice coherently; shown as "ensemble".
- **Formant Contrast and Formant Freeze for the Voice (PSOLA) and HNM engines**, through an envelope filter
  on the engine output (LPC envelope of the latency-aligned input, minimum-phase FIR). No added latency;
  bit-exact bypass when both are off. In Auto the PSOLA path is filtered and the spectral path applies them
  natively, so Auto no longer switches to the spectral engine while they are active.
- **True-peak limiter**: inter-sample peaks estimated with 4x oversampling, 24-sample lookahead with an attack
  ramp that reaches the required gain exactly at the peak, 50 ms release, stereo-linked, bit-transparent below
  the ceiling.
- Research tooling: rule-by-rule ablation on vocadito and PTDB-TUG (`Research/Python/ablate_checks.py`), renderer
  options `--engine`, `--checks` and output-stage settings, thread-CPU measurement in `zygote_tune_perf`.

### Changed
- Latency: +31 samples (0.65 ms at 48 kHz) in every mode for the true-peak lookahead, also with the limiter off.
- Formant Contrast sharpens or flattens the formant peaks around the envelope's spectral tilt instead of
  around its mean, so the overall brightness no longer changes; the same definition in every engine.
- Voicing: the inter-harmonic rule uses thresholds 0.5-0.8; interval patterns need confirmation by the
  multi-pitch analysis and 100 ms of persistence; the second-harmonic-series rule is off (it fired on reverb tails).
  Against 0.3.0 on real singing (vocadito): raw pitch accuracy 0.975 -> 0.978, voicing recall 0.991 -> 0.994,
  false alarms 0.211 -> 0.210. On speech (PTDB-TUG): false alarms 0.047 -> 0.043 and 6 % fewer wrongly pitched
  corrections, voicing recall 0.904 -> 0.899 (the frames dropped mostly carried a pitch off by more than 50 cents).
- CPU: the multi-pitch analysis costs about 1 % of a core; the true-peak stage is skipped while no sample is near
  the ceiling.

### Fixed
- A tempered third of pure tones (C4 + E4) was corrected towards a non-existent F0 between the notes
  (IMD+N -12.3 dB); it is now left intact (-153 dB).
- Found during validation, before release: pure tones passed for an ensemble (window sidelobes read as spread
  partials), and fifths of pure tones were no longer recognised once interval patterns needed confirmation.

## [0.3.0] - 2026-12-20

### Added
- **Safety limiter** on the output (on by default, ceiling -12..0 dB, default -0.3 dB): stereo-linked
  gain, instant attack so that no sample exceeds the ceiling, 50 ms release, no lookahead and therefore
  no added latency; bit-transparent while the output stays below the ceiling. The analysis panel shows
  the gain reduction. LIMITER toggle and Ceiling knob on the FORMANT & OUTPUT page; 76 parameters.

### Fixed
- Fourths and fifths are now recognised as two-note intervals and left uncorrected (the holes on the
  5th and 7th harmonics of their common subharmonic), like thirds and sixths.

## [0.2.0] - 2026-12-20

### Added
- **Formant Contrast** (-100..+100 %): flattens or sharpens the formant peaks of the spectral envelope
  (true envelope scaled around its mean over 100 Hz - 8 kHz; +100 % doubles the peaks in dB).
- **Formant Freeze**: holds the timbre (spectral envelope) of a settled voiced moment while the pitch
  keeps moving.
- Both run on the spectral path: in Auto the phase vocoder takes over with a 50 ms crossfade while
  either is active; the Voice and HNM engines and Live quality ignore them. CONTRAST knob and FREEZE
  toggle on the FORMANT & OUTPUT page; 74 parameters.
- Presets: Formant Sharpener, Vowel Freeze (201 in total).

### Fixed
- Stereo image with a delay between the channels (quality benchmark defect 6): the PSOLA engine now
  estimates the inter-channel delay and offsets each channel's grains, with a window sum per channel.
  At ±500 cents the level difference stays within 0.15 dB per note (was up to 1.36 dB) and the delay
  within 0.496-0.505 ms for 0.5 ms in.

## [0.1.0] - 2026-12-20

First complete release.

### Added
- **ZVIA engine** (pure C++20 DSP library, no allocation or locks in the audio path):
  - *Multi-Estimator Pitch Consensus*: decimated analysis, YIN CMNDF and NCCF from one FFT-based
    correlation, harmonic-minus-interharmonic spectral evidence, candidates with octave relatives,
    emission/continuity costs, causal or fixed-lag Viterbi decoding, voicing with a tracked noise
    floor and hysteresis, confidence from cost and estimator agreement.
  - *Robust analysis*: notes above the voice range are flagged and left uncorrected instead of being
    tracked an octave low; decisions with as much energy between the harmonics as on them lose their
    voicing (notes below the range, dense noise); two-note intervals (thirds, sixths: missing
    fundamental with sparse harmonics, or a second harmonic series) are marked polyphonic and left
    alone; phonation estimate (modal, breathy, head voice / falsetto, vocal fry) with H1-H2 and HNR;
    vocal fry is never corrected.
  - *ZAPTE* correction planner: vibrato-free note centre (centred mean, or a least-squares
    sinusoid-plus-trend fit when the lookahead is short), vibrato detection, target selection with
    direction-aware hysteresis and persistence (Note Stabilizer with its own hysteresis and
    persistence), Hold Note, Flex Tune with soft knee and Dynamic Flex, confidence gate, Retune Speed
    with a rigorous definition (90 % settling time, three curves, 0 = instant, negative = lookahead
    anticipation), transition styles (Natural, Quantize, Glide, Steps), signed vibrato and
    micro-variation gains independent of the speed, per-mode strategies (Classic, Decoupled,
    Manual), melisma detection (note-by-note correction of runs), onset scoop handling, note phase
    and duration intelligence (short-note and long-note response, duration sensitivity, Natural
    Sustain, Pitch Sustain), Humanize split into Naturalness, Expressiveness, Pitch Variation and
    Transition Humanize (measured natural overshoot), release preservation, artificial vibrato with
    release and host-tempo sync, natural vibrato rate scaling, formant shift and preservation, MIDI
    target / octave / scale modes with velocity and channel, chord context (MIDI or manual) with
    gravity, drift and stability statistics.
  - *Harmonic context*: 26 documented scales plus custom note sets; Auto Key with an ensemble of
    three key profiles, posterior, alternatives and an explicit ambiguity rule.
  - *Resynthesis*: formant-preserving PSOLA (phase-consistent marks, asymmetric windows forming an
    exact partition of unity), a phase-locked phase vocoder with true-envelope formant preservation
    and onset-anchored phase reset, a harmonic-plus-noise engine that synthesises only the change of
    the harmonic part (breath and consonants untouched), an **Auto** hybrid that crossfades PSOLA and
    the vocoder frame by frame by the reliability of the analysis, and a low-latency engine for Live
    tracking with correlation-aligned splices.
  - *Input conditioning and output integrity*: analysis high-pass, DC estimate that bypasses the
    shifters and is re-added after the latency, adaptive wet/dry energy match; consonant-preservation
    crossfade.
  - Four quality modes (Live ~3 ms, Standard, High, Ultra) with fixed latency reported to the host.
- **Pitch Editing Studio**: pitch capture on the host timeline, note segmentation, per-note targets,
  selective quantisation, drift correction, vibrato, transition time, onset handling and bypass,
  split and merge, drawn pitch curves, key-change timeline, 200-step undo/redo, A/B switch, edits
  stored in the host project (no ARA2).
- **Voice calibration**: measures range, typical pitch, intonation, vibrato, brightness and formants
  from 8 seconds of singing; Custom (Calibrated) voice profile; voice profiles saved as JSON.
- **Plug-in** (VST3 + Standalone): 72 parameters with stable IDs, 10 modes, voice-range profiles,
  engine choice, MIDI input with virtual target notes from the keyboard, undo/redo, versioned state,
  latency-compensated bypass, factory and user presets.
- **Interface** in the ZYGOTE visual identity: scrolling pitch display, analysis panel with Auto Key
  and phonation, formant monitor, note keyboard, Studio editor and inspector, voice calibration
  panel, preset browser, main and advanced controls (Expression, Humanize, Vibrato Synth, MIDI &
  Chords, Formant & Output, Formant Monitor, Voice), scalable canvas.
- **199 factory presets** in 13 categories.
- **Validation**: 99 DSP test cases and 8 plug-in test cases (every factory preset rendered);
  reproducible Python benchmarks for pitch detection on synthetic signals and on public datasets
  (vocadito, PTDB-TUG, VocalSet), correction, audio quality (with the defects it found fixed and
  regression-tested), latency and CPU; Italian documentation (research report, mathematical model,
  architecture, latency, validation, user manual, roadmap, development log).

### Known limitations
- No listening tests, automated DAW tests or pluginval runs yet; no comparison with commercial
  products.
- Fourths and fifths are not recognised as two-note intervals.
- With a delay between the stereo channels the Standard engine can shift the level difference by up
  to ~1.4 dB at ±500 cents.
- Already clipped full-scale input can exceed 0 dBFS after large downward shifts (no safety limiter).
- Live mode: formants follow the pitch on large shifts.
- No ARA2, no macOS build.
