# Correction and quality benchmark (generated)

Generated 2026-12-20 by `Research/Python/run_correction_benchmark.py` (48 kHz, synthetic voices from `zt/signals.py`, voice range 65-1200 Hz unless stated). Output pitch is measured by the ZVIA analyser itself (lag 4), which was validated separately (PITCH_BENCHMARK.md); planned trajectories come from the engine's frame log. Synthetic material only: listening tests and real recordings are still required.

## 1. Reported latency (ms at 48 kHz)

| voice range | Live | Standard | High | Ultra |
|---|---|---|---|---|
| Wide 65-1200 Hz | 3.5 | 72.9 | 162.9 | 282.9 |
| Bass 55-350 Hz | 5.3 | 79.1 | 169.1 | 289.1 |
| Tenor 90-600 Hz | 3.9 | 61.3 | 151.3 | 271.3 |
| Soprano 180-1300 Hz | 2.8 | 47.4 | 137.3 | 257.4 |

## 2. Detuned sustained notes (A3 + 35 cents, 1.5 s): residual deviation after correction

| quality | input median dev. (ct) | output median dev. (ct) | output p95 dev. (ct) |
|---|---|---|---|
| live | 35.0 | 1.24 | 3.45 |
| standard | 35.0 | 0.79 | 2.31 |
| high | 35.0 | 0.82 | 2.33 |
| ultra | 35.0 | 0.81 | 2.26 |

## 3. Retune Speed: measured 90 % settling of the planned correction (note 40 cents sharp)

| retune (ms) | quality | measured 90 % time (ms) | overshoot (ct) |
|---|---|---|---|
| 0 | standard | 0.0 | 3.67 |
| 10 | standard | 7.5 | 2.56 |
| 50 | standard | 47.5 | 0.90 |
| 200 | standard | 197.5 | 0.26 |
| -20 | standard | 0.0 | 3.86 |
| -80 | high | 0.0 | 1.02 |

Negative values anticipate: the correction is already complete at the note onset (0 ms) because the target trajectory is averaged over the next |R| of the lookahead.

## 4. Note Stabilizer: target switches per second on a note sung between two semitones

Input: A3 + 50 cents with a slow 15-cent wobble (0.7 Hz) and 2 cents of jitter, 3 s.

| stabilizer | target switches / s |
|---|---|
| 0 % | 1.33 |
| 50 % | 0.00 |
| 100 % | 0.00 |

## 5. Vibrato kept or removed at Retune 0 ms (input: A3 + 25 cents, vibrato 5.8 Hz, +-80 cents)

| vibrato amount | output centre error (ct) | output vibrato extent (ct, half peak-to-peak) |
|---|---|---|
| 100 % | +0.9 | 80.7 |
| 50 % | +0.3 | 41.4 |
| 0 % | +0.1 | 10.4 |

## 6. Formants when shifting: harmonic-envelope test on a synthetic /a/ at 196 Hz

The input's spectral envelope S(f) is known exactly. For each output harmonic k (up to 5 kHz) the measured amplitude is compared with two predictions: envelope preserved, A_k = S(k f_out), and formants following the pitch, A_k = S(k f_in). Cells: RMS error in dB against the preserved / following prediction (level-normalised). A formant-preserving engine has a small first number and a large second one.

| shift | Standard, preserve 100 % | Standard, preserve 0 % | Live engine |
|---|---|---|---|
| -500 ct | 1.5 / 5.0 dB | 4.7 / 0.4 dB | 4.7 / 0.4 dB |
| -200 ct | 1.1 / 3.7 dB | 3.6 / 0.4 dB | 3.6 / 0.4 dB |
| +200 ct | 0.9 / 3.5 dB | 3.8 / 0.4 dB | 3.8 / 0.4 dB |
| +500 ct | 0.8 / 5.6 dB | 5.6 / 0.4 dB | 5.6 / 0.4 dB |

## 7. Transparency: strength 0, no transpose (output vs latency-aligned input)

| quality | null SNR (dB) |
|---|---|
| live | 238.1 |
| standard | 238.1 |
| high | 238.1 |
| ultra | 238.1 |

With strength 0 the PSOLA engine is an exact identity on voiced grains (asymmetric windows form a partition of unity); the residual comes from the analysis marks on noise and the voiced/unvoiced crossfade.

## 8. CPU (offline render, one core, includes file I/O)

| quality | real-time factor (x faster than real time) |
|---|---|
| live (stereo) | 12 |
| standard (stereo) | 8 |
| high (stereo) | 8 |
| ultra (stereo) | 8 |

Note (0.4.0): the final run of this script happened while other jobs loaded the machine to ~88 % CPU, which
made its wall-clock factors meaningless (7 / 4 / 4 / 4). The table shows the run of the same day with the CPU
free, on a 0.4.0 development build whose multi-F0 stage was still about four times more expensive (so the
figures are conservative). Interleaved 0.3.0 / 0.4.0 measurements are in docs/VALIDATION.md 8.8.

