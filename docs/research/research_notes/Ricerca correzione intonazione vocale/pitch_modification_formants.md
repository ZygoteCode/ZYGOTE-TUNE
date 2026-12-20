# Pitch modification and formant (spectral-envelope) processing for the singing voice: evidence base for the ZYGOTE TUNE resynthesis and formant engines

Scope and conventions (compiled 2026-12-20). Labels: **[ESTABLISHED]** = standard, textbook-level DSP fact; **[PAPER: x]** = what the cited source reports (not replicated by us); **[HYPOTHESIS]** = our inference or design proposal, to be validated by measurement. Equations are transcribed from the cited sources. Several PDFs were text-extracted with some maths symbols lost; those cases are flagged. All numbers carry a source; derived arithmetic is shown explicitly and labelled [HYPOTHESIS]. Neural vocoders are outside the design by constraint and are not discussed.

---

## 1. TD-PSOLA and variants (FD-PSOLA, LP-PSOLA, MBR-PSOLA): pitch marks and GCI detection, windowing, OLA normalisation, large shifts, unvoiced segments, artefacts, latency

### Takeaway
TD-PSOLA cuts the signal into Hann-type grains, 2 to 4 local periods long, centred on pitch marks, and overlap-adds them at the target period. It is the cheapest and most "natural" engine for moderate shifts **if** the marks are synchronous with glottal closure. Its known failure modes are: grains taken from wrong marks; reverberant echoes with long windows; formant-bandwidth widening with short windows; and tonal noise when unvoiced grains are repeated. On singing, the reliability of glottal-closure detection drops sharply with pitch for most detectors. SEDREAMS and YAGA are the exceptions.

### Cited Findings
**Framework and windowing**
- [PAPER: Charpentier & Moulines, Eurospeech 1989, DOI 10.21437/Eurospeech.1989-172] Analysis short-term (ST) signals are x_m(n) = h_m(t_m − n)·x(n). The windows are centred on pitch marks t_m, placed pitch-synchronously in voiced portions and at a constant rate in unvoiced portions. Windows are typically Hann-type, always longer than one period, and proportional to the local period P with a factor μ from 2 (short) to 4 (long). μ = 2 and μ = 4 correspond to 50% and 75% overlap. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] Synthesis builds a mapping from synthesis marks t̃_q to analysis marks t_m. Successive synthesis marks are spaced by the local *synthesis* period. TD-PSOLA copies the selected analysis ST-signal and translates it by δ_q = t̃_q − t_m. FD-PSOLA additionally modifies each ST-spectrum. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] OLA normalisation. Two options are given:
  - Least-squares OLA (after Griffin & Lim 1984), with an energy-compensation factor a_q and a time-varying denominator built from the synthesis windows.
  - Simple OLA, with a denominator of summed windows.
  When the synthesis window length equals twice the synthesis period and a_q = 1, the normalisation is constant and the scheme reduces to a plain sum of windowed, translated copies of the original. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] Spectral interpretation: periodising one prototype ST-signal at the new period amounts to sampling its short-term spectrum at the new harmonic frequencies. This is the mechanism by which PSOLA approximately "preserves the envelope". — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] Independent pitch (β) and time (γ) factors are realised in one mapping step. It combines a joint pitch-and-time scaling by β with a compensating time scaling by γ/β, so some analysis grains are duplicated or dropped. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Santacruz et al., Applied Sciences 2016, DOI 10.3390/app6110368] A singing-voice PSOLA implementation:
  - Pitch marks are taken from a mean-based signal (Blackman window of 1.5 to 2 times the mean period).
  - Minimum mark spacing is Fs/f0_max, with f0_max = 900 Hz.
  - Synthesis uses Hann grains of length L = 2·P(t_i) and the recursion t_(k+1) = t_k + P(t_k)/β, with β = 2^(N/12).
  — [Santacruz et al. 2016](https://www.mdpi.com/2076-3417/6/11/368)

**Artefacts and limits**
- [PAPER: Charpentier & Moulines 1989] With long analysis windows (narrow-band), TD-PSOLA sounds reverberant: echoes appear at the *original* period. Harmonics of the synthesis signal falling between original harmonics are attenuated. For 1/2 < β < 3/2, the maximum-attenuation zones lie around multiples of f_m = β·F0/(2|β−1|). This formula is reconstructed from a partially garbled extraction, but it matches the paper's example: even β = 1.05 at F0 = 100 Hz gives an attenuation zone near 1000 Hz. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] With short windows (wide-band, about 2 periods), the ST-spectrum approximates the envelope, but as a smeared estimate (the window bandwidth exceeds F0). The main distortion is a **widening of formant bandwidths**, judged only slightly perceptible. **Best quality requires marks synchronised to the glottal closure instant.** A wrongly positioned window also distorts formant amplitudes. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] Unvoiced segments:
  - Slowing unvoiced portions by factors of about 2 or more repeats unvoiced grains. This creates short-term autocorrelation, heard as **tonal noise**.
  - Remedies: time-reverse every repeated grain (for factor 2), or use FD-PSOLA with phase randomisation.
  - Voiced fricatives show milder tonal noise. Raising pitch while slowing down can trigger it.
  — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: ESOLA, arXiv:1801.06492] Inaccurate pitch marks cause spectral, pitch and phase mismatches between adjacent frames. — [ESOLA paper](https://arxiv.org/html/1801.06492v1)

**Variants**
- [PAPER: Charpentier & Moulines 1989] FD-PSOLA:
  - Estimates an envelope and flattens the source spectrum, then re-spaces harmonics in one of two ways:
    - (a) Compression-expansion: linear resampling of the complex spectrum. It carries local harmonic phase, amplitude and voicing to other frequencies. Lowering pitch leaves an empty high-frequency band.
    - (b) Elimination-repetition of harmonics. This needs precise F0 and compensation of the linear-phase term, i.e. marks at maximum excitation.
  - A mixed scheme uses (a) at low frequencies and (b) at high frequencies.
  - Zero-phasing only the low frequencies avoids high-frequency "buzziness".
  - Linear or non-linear envelope modification is listed as a voice-quality control.
  - Cost in 1989: about 5 Mflop/s and about 5 MB of memory.
  — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Charpentier & Moulines 1989] LP-PSOLA applies PSOLA to the LPC residual, whose spectrum is roughly flat. This preserves the envelope with LPC resolution, but cannot reproduce sharp spectral zeros. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf). **Contradicting evidence:** in the ESOLA study, LP-PSOLA pitch scaling was rated *worse* than TD-PSOLA, which the authors attribute to filtering in the LP-residual domain — [ESOLA paper](https://arxiv.org/html/1801.06492v1)
- [PAPER: Dutoit & Leich, Speech Communication 13(3–4):435–440, 1993, DOI 10.1016/0167-6393(93)90042-J] MBR-PSOLA re-synthesises the voiced segment database with an MBE model at constant pitch and constant initial phases. This removes pitch and phase mismatches and enables spectral interpolation between segments. A 1994 follow-up by the same authors reports slight buzziness. Both points are known only from abstracts and secondary summaries. — [dblp record](https://dblp.dagstuhl.de/rec/journals/speech/DutoitL93.html); [Dutoit 1994 (summary via search)](https://www.ee.columbia.edu/~dpwe/papers/Dutoit94-synth.pdf). Stylianou independently describes MBROLA as constant-phase, constant-pitch re-synthesis with linear smoothing at unit boundaries — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- Primary references confirmed through reference lists:
  - Moulines & Charpentier, Speech Communication 9(5–6):453–467, 1990 — [WORLD paper refs](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
  - Hamon, Moulines & Charpentier, "A diphone synthesis system based on time-domain modifications of speech", ICASSP Glasgow 1989 — [Charpentier & Moulines 1989 refs](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)

**Glottal closure instant (GCI) / epoch detection: speech**
- [PAPER: Drugman et al., "Detection of GCIs from speech signals: a quantitative review", IEEE TASLP 2012 / arXiv:2001.00473] Methods compared, with the prior knowledge each needs:
  - **HE**: centre of gravity of the LP-residual Hilbert envelope, Blackman window of 1.1·T0mean.
  - **DYPSA**: group delay of the LP residual plus N-best dynamic programming.
  - **ZFR**: zero-frequency resonator, trend removal over 1.5·T0mean.
  - **SEDREAMS**: mean-based signal with a Blackman window of 1.75·T0mean, presence intervals of 0.35·local period, refined on LP-residual discontinuities.
  - **YAGA**: inverse-filtered source, wavelet multiscale product, group delay, dynamic programming.
  All assume positive speech polarity, so a polarity detector is needed. — [Drugman et al.](https://ar5iv.labs.arxiv.org/html/2001.00473)
- [PAPER: Drugman et al.] Clean speech, six databases:

  | Method | Identification rate (IDR) | Identification accuracy (IDA) | Within ±0.25 ms |
  |---|---|---|---|
  | SEDREAMS | 98.08–99.29% | 0.30–0.45 ms | 80.78–94.65% |
  | YAGA | 95.70–99.13% | 0.28–0.49 ms | 81.05–95.14% |
  | ZFR | 87.36–99.26% (speaker-dependent) | — | — |
  | DYPSA | down to 82.33% (RAB, with 15.80% false alarms) | — | — |

  — [Drugman et al.](https://ar5iv.labs.arxiv.org/html/2001.00473)
- [PAPER: Drugman et al.] Robustness and cost:
  - SEDREAMS and ZFR are nearly unaffected by noise down to 0 dB SNR. DYPSA degrades most.
  - Under reverberation (T60 100–500 ms), LP-based methods suffer and ZFR is least sensitive.
  - Relative computation time (MATLAB, Core 2 Duo 2.2 GHz, % of real time, male/female): Fast SEDREAMS 5.4/6.9; DYPSA 19.9/19.4; SEDREAMS 27.8/27.1; YAGA 28.6/28.3; ZFR 75.7/74.9.
  — [Drugman et al.](https://ar5iv.labs.arxiv.org/html/2001.00473)

**GCI detection: singing (directly relevant to PSOLA on vocals)**
- [PAPER: Babacan et al., Interspeech 2013, DOI 10.21437/Interspeech.2013-34] Setup: 13 trained singers (7 bass-baritones, 3 countertenors, 3 sopranos), EGG ground truth, vowels including glissandos and arpeggios, laryngeal mechanisms M1 and M2. Identification rates:

  | Group | SEDREAMS | YAGA | HE | ZFR | DYPSA |
  |---|---|---|---|---|---|
  | Sopranos | 95.09% | 89.52% | 77.47% | 75.30% | 64.30% (35.50% misses) |
  | Mechanism M2 | 96.49% | 92.27% | 83.05% | 79.18% | 74.03% |

  ZFR produced 70.23% false alarms on baritones. — [Babacan et al. 2013](https://www.isca-archive.org/interspeech_2013/babacan13_interspeech.pdf)
- [PAPER: Babacan et al. 2013] Conclusions:
  - Only SEDREAMS and YAGA are consistently reliable across singer types. DYPSA and HE lose reliability as pitch rises. ZFR's false alarms make it impractical.
  - Accuracy never reaches speech levels (IDA 0.19–0.48 ms). YAGA is most accurate for baritones and countertenors, SEDREAMS for sopranos.
  - The stated reason: residual and source discontinuities are weaker in higher-pitched singing.
  - Polarity was corrected with RESKEW.
  — [Babacan et al. 2013](https://www.isca-archive.org/interspeech_2013/babacan13_interspeech.pdf)

### Inferences
- [HYPOTHESIS] For typical pitch *correction* (shifts mostly within a few semitones), wide-band TD-PSOLA's envelope smearing is small. The dominant risk is mark quality, not the OLA itself. ZYGOTE should therefore invest in a SEDREAMS-like epoch detector with YAGA-like refinement for low voices, plus a polarity detector. A fallback should place "virtual" marks phase-locked to the F0 integral when GCI confidence is low (high-pitched M2 singing, breathy phonation).
- [HYPOTHESIS] PSOLA must never shift pitch in unvoiced frames. With pitch-only modification (γ = 1), repeated unvoiced grains are avoidable by bypassing unvoiced frames entirely (delay-compensated), which also satisfies "do not correct unvoiced segments without reason". Voiced fricatives need split-band handling (Charpentier's own recommendation for FD processing of mixed regions).
- [HYPOTHESIS] Algorithmic look-ahead of a centred-grain PSOLA, derived from the geometry above:
  - Each grain extends T0 to the right of its mark.
  - Nearest-mark mapping can pick a mark up to T0/2 ahead of the output time, giving about 1.5·T0max.
  - A centred SEDREAMS-style mean-based window (1.75·T0) adds about 0.875·T0max.
  - Total is about **2.4·T0max**, plus the F0 detector's own look-ahead.
  - Example: F0min = 100 Hz (T0max = 10 ms) gives about 24 ms plus F0 look-ahead.

### Gaps
- The Moulines & Charpentier 1990 and Hamon et al. 1989 full texts were not read. The review by Moulines & Laroche (Speech Communication 16(2):175–205, 1995, DOI 10.1016/0167-6393(94)00054-E) was available only at abstract level — [Crossref](https://api.crossref.org/works/10.1016%2F0167-6393%2894%2900054-E).
- I found no primary source giving a validated "acceptable" pitch-factor range for TD-PSOLA. The ESOLA abstract's 0.5–2 range refers to ESOLA's own time-scaling.
- Original DYPSA, YAGA and ZFF papers were not read; their numbers come via the two comparative studies above.

---

## 2. WSOLA / SOLA-family time-scale modification plus resampling as a pitch shifter

### Takeaway
Time-scale modification followed by resampling gives a correct pitch, but it moves formants by the same factor (the "chipmunk" effect), so explicit envelope correction is required. WSOLA-style methods suit monophonic voice, are robust (no explicit marks), and are cheap. Epoch-aligned OLA (ESOLA) scored best in one recent speech listening test. Typical WSOLA frames (about 50 ms plus tolerance) are long for live use.

### Cited Findings
- [PAPER: Driedger & Müller, "A review of time-scale modification of music signals", Applied Sciences 6(2):57, 2016, DOI 10.3390/app6020057]
  - Frames are generally 50–100 ms.
  - The synthesis hop Hs is N/2 or N/4, with analysis hop Ha = Hs/α.
  - WSOLA uses N ≈ 50 ms and tolerance Δmax ≈ 25 ms. The tolerance should be at least half a period of the lowest frequency (about 20 Hz assumed).
  - WSOLA suits monophonic input but not complex mixtures.
  — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: Driedger & Müller 2016] Artefacts:
  - Plain OLA: phase-jump artefacts and a periodic warbling frequency modulation on harmonic signals.
  - WSOLA: transient doubling (stuttering) when stretching and transient skipping when compressing.
  — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: Driedger & Müller 2016, Sec. 7.2] Pitch shifting is done by resampling and then time-stretching back to the original length. Upward shifts of singing by several semitones sound artificial ("chipmunk") because the envelope is scaled with the harmonics. The correction multiplies the shifted spectrum by the ratio of the original envelope to the shifted envelope (their Eq. 36). The authors call envelope estimation highly complex and error-prone. — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: ESOLA, arXiv:1801.06492] Method:
  - Epochs come from a zero-frequency resonator: first difference, two passes through an ideal 0-Hz resonator, repeated mean subtraction over 1–2 average periods, positive zero crossings.
  - Frames are 20 ms with 50% overlap, aligned to epochs.
  - Pitch scaling = time-scaling by 1/β and resampling by Fs/β (order-independent, per the paper).
  - WSOLA cannot produce an exact time-scale factor.
  — [ESOLA paper](https://arxiv.org/html/1801.06492v1)
- [PAPER: ESOLA] Pitch-scale MOS (25 listeners, 3 CMU Arctic utterances at 16 kHz, factors 0.5–2):

  | Method | MOS range |
  |---|---|
  | ESOLA | 4.25–4.60 |
  | SOLAFS | 3.95–4.30 |
  | WSOLA | 2.35–3.30 |
  | TD-PSOLA | 1.40–2.40 |
  | LP-PSOLA | 1.45–1.85 |

  Execution time for a 12 s signal (MATLAB): ESOLA 0.65–0.91 s (including epoch extraction), WSOLA 1.83–4.59 s, SOLAFS 1.73–6.89 s, TD-PSOLA about 74 s. — [ESOLA paper](https://arxiv.org/html/1801.06492v1). **Caveat:** these are the authors' own baseline implementations. The very low TD-PSOLA scores and 74 s runtime suggest a weak pitch-marking implementation, not a property of PSOLA itself (our reading).
- [PAPER: Charpentier & Moulines 1989] TD-PSOLA is close to TDHS (Malah 1979) for factor-2 time-scaling with 2-period windows. It differs from SOLA (Roucos & Wilgus), which works asynchronously and re-synchronises by autocorrelation. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Laroche & Dolson, WASPAA 1999] For time-scaling plus resampling, cost depends on the factor and on the order of the two stages:
  - Resample first for upward shifts; time-scale first for downward shifts.
  - Reversing the order gives the same result if the phase-vocoder window is scaled by the factor.
  - The scheme allows only linear (uniform) frequency scaling.
  — [Laroche & Dolson 1999](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)

### Inferences
- [HYPOTHESIS] For ZYGOTE, TSM-plus-resampling is only acceptable with a downstream envelope-ratio stage (Eq. 36 style). Without it, it violates the "no unintended formant change" rule.
- [HYPOTHESIS] Epoch-aligned OLA (ESOLA-like) is a good basis for a low-latency engine because it inherits PSOLA's shape preservation. Its 20 ms frames are shorter than WSOLA's 50 ms plus 25 ms. Resampling still moves formants, so it needs the same envelope correction.

### Gaps
- The Verhelst & Roelands (ICASSP 1993) WSOLA original was not read; WSOLA facts come from the Driedger & Müller review.
- No singing-voice listening tests of WSOLA or ESOLA pitch shifting were found.

---

## 3. Phase vocoder: phase locking, transients, phasiness, window and hop, latency, real-time variants; resampling vs frequency-domain shifting

### Takeaway
The plain phase vocoder (PV) propagates each bin's phase from its estimated instantaneous frequency. This breaks vertical (across-bin) phase coherence, which is heard as "phasiness". Peak-based identity or scaled phase locking (Laroche & Dolson) largely fixes this, allows 50% overlap, and enables direct per-peak frequency shifting without resampling. The price is latency of about one window, and a long window is required to resolve low voices.

### Cited Findings
**Standard PV equations**
- [PAPER: Laroche & Dolson, "Phase-vocoder: about this phasiness business", WASPAA 1997] With analysis hop R_a, synthesis hop R_s and Ω_k = 2πk/N:
  - Heterodyned phase increment: Δφ_k^u = ∠X(t_a^u, Ω_k) − ∠X(t_a^(u−1), Ω_k) − R_a·Ω_k.
  - Wrap to its principal value Δ_pφ_k^u in [−π, π].
  - Instantaneous frequency: ω̂_k(t_a^u) = Ω_k + Δ_pφ_k^u / R_a (Eq. 1).
  - Synthesis phase: ∠Y(t_s^u, Ω_k) = ∠Y(t_s^(u−1), Ω_k) + R_s·ω̂_k(t_a^u) (Eq. 2).
  - Magnitudes are copied: |Y| = |X|.
  — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)
- [PAPER: Laroche & Dolson 1997]
  - Phasiness (also called "reverberation" or "loss of presence") is attributed to lost phase coherence: horizontal (frame to frame) and vertical (between neighbouring channels within a frame).
  - A one-frame phase mis-estimate does not drift if the unwrapping factor is right.
  - For integer factors, unwrapping errors are transparent, so unwrapping can be skipped.
  - In their test, a chirp crossing channels produced strong amplitude modulation: FFT 1024, hops 128 and 256, Hann windows equal to the FFT size.
  — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)
- Foundational references, confirmed via reference lists:
  - Flanagan & Golden, Bell Syst. Tech. J. 45:1493–1509 (1966)
  - Portnoff, IEEE TASSP 29(3):374–390 (1981)
  - Allen & Rabiner, Proc. IEEE 65(11):1558–1564 (1977)
  - Puckette, "Phase-locked vocoder", WASPAA 1995
  — [Laroche & Dolson 1999 refs](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)

**Phase locking**
- [PAPER: Laroche & Dolson 1997]
  - Loose phase locking (Puckette) is very cheap, but the quality gain is limited.
  - Peak picking: a channel louder than its 4 nearest neighbours.
  - Regions of influence: bounded at the midpoint between peaks, or at the minimum between them.
  - Only peak phases are propagated with Eq. 2. — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)
- [PAPER: Laroche & Dolson 1997] **Identity phase locking** (Eq. 8): ∠Y(t_s^u, Ω_k) = ∠Y(t_s^u, Ω_kl) + ∠X(t_a^u, Ω_k) − ∠X(t_a^u, Ω_kl), for all k in the region of peak k_l.
  - Implemented as Y = Z·X with one phasor Z per peak, i.e. one complex multiply per bin.
  - Unwrapping is done only on peaks, so **50% input overlap** works without unwrapping errors. That is a factor-2 speed-up over 75%.
  - Peaks are tracked across frames, using the previous peak's phases, to prevent slow phase drift.
  — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)
- [PAPER: Laroche & Dolson 1997] **Scaled phase locking** (Eq. 9): the same rule, but the analysis phase difference is multiplied by a parameter, after vertical unwrapping around each peak. The parameter lies between 1 and the time-scale factor (symbols lost in extraction; mapping inferred from context).
  - At 75% overlap, setting the parameter equal to the factor beats identity locking.
  - At 50% overlap it must stay near 1 to avoid roughness.
  - Informal listening: both schemes strongly reduce phasiness, scaled beats identity, and both beat loose locking. Speech gains presence.
  - Residual phasiness remains at large factors (the extracted text shows "3", with the comparison symbol lost).
  - Overall cost reduction: a factor larger than 2.
  — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)

**Pitch shifting in the frequency domain (no resampling)**
- [PAPER: Laroche & Dolson, "New phase-vocoder techniques for pitch-shifting, harmonizing and other exotic effects", WASPAA 1999] Method:
  - Detect peaks (louder than 2 neighbours on each side), split the axis into regions of influence, and **translate each region** by Δω.
  - Keep phase coherence by multiplying the region by Z_u = e^(jΔω·R), accumulated as Z_(u+1) = Z_u·e^(jΔω_(u+1)·R). Δω may change every frame.
  - No arctangent or phase unwrapping is needed.
  - Peak frequency can be refined by a 3-bin parabola on dB magnitudes; this is exact for a pure sinusoid with a Gaussian window.
  - Regions spilling below 0 Hz are reflected with complex conjugation.
  — [Laroche & Dolson 1999](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)
- [PAPER: Laroche & Dolson 1999] Integer-bin vs fractional shifts:
  - Integer-bin shifts allow **50% overlap**. The rotations become multiples of π (sign flips), and cost is barely above a 50%-overlap FFT/IFFT pass-through.
  - Fractional shifts with linear interpolation need **75% overlap**. With a Hann window at the worst case (half-bin shift), sidebands are about −21 dB at 50% overlap versus about −51 dB at 75%.
  - Cost does not depend on the shift amount. Per-peak shifts enable harmonising, chorusing and non-linear frequency mappings.
  — [Laroche & Dolson 1999](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)

**Transients, real-time variants, envelope preservation**
- [PAPER: Driedger & Müller 2016] PV-TSM typically uses N ≈ 100 ms for frequency resolution. Its artefacts are transient smearing (loss of vertical coherence) and phasiness. — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: Röbel, "A new approach to transient processing in the phase vocoder", DAFx 2003] Transient detection and processing operate per spectral bin. This reduces artefacts on stationary partials near transients and places no constraint on the time-dilation factor during transients. The detection criterion tracks the transient position to choose where to reinitialise the phase. Known at abstract level only. — [HAL hal-01161124](https://hal.archives-ouvertes.fr/hal-01161124); [DAFx archive](https://dafx.de/paper-archive/details/svqqbE0vLRFuz4BsmGhoDg)
- [PAPER: Průša & Holighaus, "Phase vocoder done right", arXiv:2202.07382] Phase-gradient heap integration (real-time variant RTPGHI, Průša & Søndergaard, DAFx 2016) avoids explicit peak picking, peak tracking and separate transient detection. A centred-difference variant uses **one look-ahead frame**; a causal variant uses past frames only. Known at abstract and summary level; no millisecond latency figure was found. — [arXiv 2202.07382](https://arxiv.org/abs/2202.07382); [RTPGHI, DAFx 2016](https://dafx.de/paper-archive/details/KyhYU44R13wwkkqNs3bgPw); [online variant description](https://arxiv.org/pdf/2211.08246)
- [PAPER: Röbel & Rodet, DAFx 2005] For envelope-preserving pitch shifting in the phase vocoder:
  - An iterative cepstral "true envelope" estimator was judged the most promising, with a Hamming smoothing window to reduce the ringing of rectangular smoothing.
  - Complexity is slightly above standard LPC.
  - The paper also identifies the main problems of envelope preservation in a PV and proposes a remedy (details not retrieved).
  — [DAFx archive](https://dafx.de/paper-archive/details/EDSTSaO17Gd_0LV03iwDfw)
- [PAPER: Röbel & Rodet, ICMC 2005] A real-time implementation of the true-envelope estimator cuts its run time by a factor of **2 to 9**, depending on cepstral order, which makes real-time use feasible (figure from a secondary extraction of the full text). A third-party summary of the DAFx paper instead gives 2.5–11 (unverified; conflicting). — [HAL hal-01161347](https://hal.archives-ouvertes.fr/hal-01161347); [typeset summary](https://typeset.io/pdf/real-time-signal-transposition-with-envelope-preservation-in-1qwi30repp.pdf)

### Inferences
- [ESTABLISHED] A Hann window's main lobe is 4 bins wide (±2·fs/N).
- [HYPOTHESIS] Resolving harmonics spaced F0 apart with non-overlapping main lobes therefore needs N ≥ 4·fs/F0. Example: F0 = 100 Hz at 48 kHz gives N ≥ 1920, so 2048 (42.7 ms). A causal block PV then has at least one window of latency plus a hop for the output OLA. The PV is unsuitable as ZYGOTE's live engine for low voices. It is the natural engine for polyphonic bleed, non-linear "exotic" shifts and harmoniser-type effects.
- [HYPOTHESIS] For voice pitch correction, integer-bin peak shifting at 50% overlap plus envelope-ratio correction is the cheapest high-quality PV variant. Fractional precision can come from a larger FFT or from 75% overlap.

### Gaps
- The Dolson 1986 tutorial and the Laroche & Dolson 1999 IEEE TSAP article were not read. The phase-locking equations come from their 1997 WASPAA paper.
- No objective phasiness metric with published thresholds was found.
- Röbel's shape-invariant PV work (2010) was not read.

---

## 4. Sinusoidal modelling, harmonic-plus-noise model, harmonic resynthesis at a new F0 with envelope sampling

### Takeaway
Sinusoidal and harmonic-plus-noise models (HNM) represent voiced speech as harmonics up to a time-varying maximum voiced frequency Fm, plus modulated noise above it. Pitch shifting then means re-sampling amplitude and phase at the new harmonic frequencies. Formant preservation follows by construction, and pitch, vibrato and harmonic phase can be controlled per harmonic. In TTS tests HNM beat TD-PSOLA, increasingly so at larger modification factors. Its weak points are dependence on accurate F0 and Fm and on a good phase model.

### Cited Findings
- [PAPER: McAulay & Quatieri, IEEE TASSP 34(4):744–754, 1986 (citation confirmed via reference lists)] is the canonical sinusoidal analysis/synthesis model. — [WORLD paper refs](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [ESTABLISHED; Smith, *Spectral Audio Signal Processing* / PARSHL] Peaks are refined by a parabola through 3 dB-magnitude bins. They are linked frame to frame into tracks that can be born or die. McAulay-Quatieri phase interpolation uses a **cubic** phase polynomial because frequency and phase at both frame ends give 4 constraints. — [JOS SASP: sinusoidal modelling](https://ccrma.stanford.edu/~jos/sasp/Sinusoidal_Modeling_Systems.html); [JOS: peak interpolation](https://ccrma.stanford.edu/%7Ejos/sasp/Sinusoidal_Peak_Interpolation.html); [PARSHL](https://ccrma.stanford.edu/%7Ejos/parshl/parshl.pdf)
- [PAPER: Stylianou, "Applying the harmonic plus noise model in concatenative speech synthesis", IEEE TSAP 9(1), 2001] Model:
  - The spectrum splits at a time-varying maximum voiced frequency Fm: harmonics below, modulated noise above.
  - F0 and Fm are estimated every 10 ms.
  - Voicing compares a harmonic re-synthesis against the original over the first 4 harmonics (typical threshold of magnitude 15 dB; sign lost in extraction).
  - Fm comes from per-peak harmonic tests, a 3-point median filter on binary voiced/unvoiced decisions, and the highest voiced entry.
  - Dynamic-programming pitch tracking removes gross halving and doubling errors, which the author calls crucial.
  — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- [PAPER: Stylianou 2001] Analysis and synthesis details:
  - Analysis instants are pitch-synchronous in voiced frames and every 10 ms in unvoiced frames. The windows are not GCI-centred.
  - Inter-frame phase mismatch is removed by a **centre-of-gravity** phase correction on frames 2 periods long. This removes the linear-phase term so frames align at their centre of gravity.
  - Pitch modification **resamples the complex spectrum** up to Fm, so the harmonic band is unchanged before and after modification. Resampling amplitude and unwrapped phase separately gave comparable results, with a slight preference for the complex approach on some low-pitched vowels.
  - Noise part: white Gaussian noise through a normalised all-pole filter (AR from a 20 ms correlation window), scaled by the variance envelope, high-passed at Fm when voiced, and modulated by a pitch-synchronous triangular-like time envelope. The author says this synchronisation matters for vowel quality.
  — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- [PAPER: Stylianou 2001] Listening test:
  - 41 listeners rated intelligibility, naturalness and pleasantness, with MNRU Q10/Q35 references; speech was 16 kHz, with diphones from 6 speakers.
  - HNM was consistently rated higher than TD-PSOLA on all three scales.
  - HNM was less sensitive to the inventory type: 0.10 versus 0.19 difference.
  - The best speaker scored HNM 3.45 versus TD-PSOLA 3.14.
  - The author infers that the gap grows with the modification factor. TD-PSOLA also required re-preparing the database because of quality problems.
  — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- [PAPER: Charpentier & Moulines 1989] FD-PSOLA compression-expansion is the frequency-domain counterpart of residual resampling and allows time-varying resampling rates. Zero phase across the whole band causes buzziness. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Morise et al. 2016 (WORLD)] Humans perceive phase differences more easily in low-F0 speech (citing Plomp & Steeneken 1969). A minimum-phase approximation is therefore inappropriate for low-pitched speech. Legacy-STRAIGHT's group-delay manipulation helps there. — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)

### Inferences
- [HYPOTHESIS] A harmonic-plus-noise engine is the strongest candidate for ZYGOTE's "studio" quality, for four reasons:
  - Exact target F0: phase is the integral of the target F0, so arbitrarily fast or negative "retune" trajectories are possible.
  - Harmonic amplitudes are sampled from an envelope that can be warped independently, which decouples formants.
  - Vibrato and humanisation can be re-synthesised rather than inherited.
  - Breath and aspiration stay in a separate residual path.
- [HYPOTHESIS] Phase model: keep the measured relative harmonic phases, aligned by GCI or centre of gravity (a "shape-invariant" approach). Do not use zero or minimum phase. The 1989 and 2016 sources both link zero or minimum phase to buzziness or low-pitch degradation. Conversely, deliberate constant or zero-phase locking is a legitimate **robotic** texture control.

### Gaps
- Quatieri & McAulay's shape-invariant modification paper (IEEE TSP 1992) and Serra & Smith SMS (CMJ 14(4), 1990) were not read. SMS is cited only via reference lists.
- No published listening test comparing HNM with PSOLA on *singing* pitch correction was found.

---

## 5. WORLD and STRAIGHT: envelope and aperiodicity estimation, real-time feasibility, licences

### Takeaway
WORLD (DIO or Harvest for F0, CheapTrick for the envelope, D4C for aperiodicity, minimum-phase synthesis) is a high-quality, BSD-licensed vocoder and was validated in copy synthesis. It was **not** evaluated for pitch shifting in its 2016 paper and depends on high SNR. Its CheapTrick equations are a ready, documented F0-adaptive envelope estimator. Legacy-STRAIGHT is now public (reportedly Apache-2.0).

### Cited Findings
- [PAPER: Morise, Yokomori & Ozawa, IEICE Trans. Inf. & Syst. E99-D(7):1877–1884, 2016, DOI 10.1587/transinf.2015EDP7457] **DIO**:
  - Low-pass filtering at many cut-offs.
  - For each filtered signal, four interval measures: positive and negative zero-crossing intervals, peak interval and dip interval.
  - Their mean is the F0 candidate and their spread gives its reliability; the most reliable candidate is chosen.
  - Claimed to be much faster than YIN and SWIPE with no worse performance.
  — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [PAPER: WORLD 2016] **CheapTrick** (Speech Communication 67:1–7, 2015):
  - Hann window of length **3·T0**.
  - Power stabilisation: ∫₀^{3T0}(y(t)w(t))²dt = 1.125·∫₀^{T0} y²(t)dt.
  - Spectral smoothing with a rectangular window of width 2ω0/3: P_s(ω) = (3/(2ω0))∫_{−ω0/3}^{ω0/3} P(ω+λ)dλ.
  - Liftering: P_l(ω) = exp(F[l_s(τ)·l_q(τ)·p_s(τ)]), where l_s(τ) = sin(πf0τ)/(πf0τ), l_q(τ) = q̃0 + 2q̃1·cos(2πτ/T0), and p_s = F⁻¹[log P_s].
  - Constants: **q̃0 = 1.18, q̃1 = −0.09**.
  — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [PAPER: WORLD 2016] **PLATINUM**, the excitation method used in that version:
  - 2·T0 window.
  - Excitation spectrum = X(ω)/S_m(ω), where S_m is a minimum-phase spectrum from the cepstrum of P_l.
  - Pulse origins: the maximum of y(t)² within t_a ± T0.
  **Synthesis** convolves the minimum-phase response with the excitation, and F0 sets the pulse positions. The current repository cites the D4C edition instead (D4C: Speech Communication 84:57–65, 2016). — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf); [WORLD GitHub](https://github.com/mmorise/World)
- [PAPER: WORLD 2016] Evaluation:
  - MUSHRA with 10 listeners (HD650), 40 words, 4 speakers, 48 kHz/16-bit.
  - WORLD v0.1.4 settings: 5 ms frame shift, 80–640 Hz F0 range, FFT 2048.
  - WORLD beat TANDEM-STRAIGHT and Legacy-STRAIGHT overall (p < 0.0001). For female speech there was no significant difference from Legacy-STRAIGHT.
  - It was more than 10× faster, and the only one of the three with real-time capability (MATLAB, i7-3540M).
  - Limitations: DIO needs high-SNR speech, and voicing errors degrade quality.
  - Pitch-shifted quality was **not** evaluated, and the authors call for such a test.
  - They also state that PESQ and LSD are not appropriate for high-quality synthesis evaluation.
  — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [PAPER: WORLD GitHub] Repository facts:
  - Released under the **modified-BSD** licence, with the author's statement that no algorithm in WORLD is patented.
  - Components: DIO and Harvest (Interspeech 2017) for F0, CheapTrick, D4C, synthesis, and an optional real-time synthesis function (Morise, APSIPA ASC 2020, pp. 821–825).
  — [WORLD GitHub](https://github.com/mmorise/World)
- [PAPER: WORLD 2016 refs] STRAIGHT and its descendants:
  - **STRAIGHT**: Kawahara, Masuda-Katsuse & de Cheveigné, Speech Communication 27(3–4):187–207, 1999. It uses pitch-adaptive time-frequency smoothing and instantaneous-frequency F0.
  - Legacy-STRAIGHT manipulates group delay to avoid buzzy timbre.
  - Real-time STRAIGHT (Banno et al., Acoust. Sci. & Tech. 28(3):140–146, 2007) uses a simplified algorithm that degrades quality.
  — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- Legacy-STRAIGHT is public on GitHub (version STRAIGHTV40_007), with a Zenodo DOI release. Licensees agreed to open it after 15 July 2018, and Kansai TLO had also licensed it commercially. Its licence is listed as **Apache-2.0** by third-party metadata and a PyPI port; the repository LICENSE file was not checked directly. — [legacy_STRAIGHT GitHub](https://github.com/HidekiKawahara/legacy_STRAIGHT); [Zenodo](https://zenodo.org/records/2525490); [pylstraight](https://pypi.python.org/pypi/pylstraight)

### Inferences
- [HYPOTHESIS] For ZYGOTE:
  - Use CheapTrick's documented, F0-adaptive envelope as the **reference estimator**, both in the offline/render path and in the formant-integrity monitor.
  - Use D4C-style band aperiodicity as the voiced/unvoiced split metric.
  - Do **not** use minimum-phase WORLD synthesis as the main vocal engine. Low-pitch phase matters (Section 4), and the noise sensitivity is a problem for real vocal takes.
  - The BSD licence makes code reuse possible, with attribution.

### Gaps
- D4C, Harvest and the APSIPA 2020 real-time synthesis paper were not read, so their internals, latency and streaming constraints are unverified.
- The TANDEM-STRAIGHT licence was not checked.

---

## 6. Spectral-envelope estimation, envelope-preserving pitch shifting, formant shifting by warping, vocal-tract-length scaling

### Takeaway
Envelope-preserving pitch shifting multiplies the shifted spectrum by E_target(ω)/E_shifted(ω). Formant shifting replaces E_target with a frequency-warped envelope. The difficulty is estimating E robustly when harmonics sparsely sample it. The F0-adaptive estimators (CheapTrick, true envelope with model order ≈ Fs/(2F0)) are designed for this. LPC is cheaper but biased toward harmonics at high F0.

### Cited Findings
- [PAPER: Driedger & Müller 2016] The envelope-ratio correction (Eq. 36) multiplies the shifted spectrum by Γ_m/Γ_m^Shift. LPC and cepstrum are listed as estimators that may need manual parameters such as a pitch range. — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: WORLD 2016] Cepstrum and LPC (Atal & Hanauer 1971) are the typical estimators. The WORLD authors say they do not yield natural synthesis because the estimate depends on the window's temporal position. STRAIGHT and CheapTrick target removal of that time-varying component. F0-adaptive multi-frame integration (Nakano & Goto 2012) is cited as an alternative. — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [PAPER: Röbel & Rodet 2005] See Section 3: true envelope chosen over other estimators, Hamming smoothing window, complexity slightly above LPC; real-time version 2–9× faster. — [DAFx archive](https://dafx.de/paper-archive/details/EDSTSaO17Gd_0LV03iwDfw); [HAL](https://hal.archives-ouvertes.fr/hal-01161347)
- [PAPER: Villavicencio, Röbel & Rodet (via secondary extraction)] Harmonics sample the vocal-tract filter at intervals of F0, which motivates a true-envelope cepstral order Ô = Fs/(2F0). The actual error-minimising order may differ. Röbel and Villavicencio's 2007 synthetic study (Pattern Recognition Letters) confirms the order–F0 relation for the true envelope. — [typeset summary](https://typeset.io/pdf/applying-improved-spectral-modeling-for-high-quality-voice-1if232iphi.pdf); [PRL 2007 summary](https://www.bohrium.com/paper-details/on-cepstral-and-all-pole-based-spectral-envelope-modeling-with-unknown-model-order/812004242205179905-2594). **Conflict:** IRCAM's AudioSculpt documentation is quoted in search snippets as bounding the parameter by SR/(0.5·F0max), which does not match Fs/(2F0). The page could not be fetched (expired TLS certificate), so this is unverified. — [AudioSculpt doc](https://support.ircam.fr/docs/AudioSculpt/3.0/co/True%20Envelope.html)
- [PAPER: Charpentier & Moulines 1989] FD-PSOLA estimates an envelope, flattens the source and modifies the source harmonics only. Linear or non-linear envelope modification is offered as a voice-quality control. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Santacruz et al. 2016] Formant-driven pitch shifting (FDPS) for singing:
  - PSOLA plus an envelope filter H2/H1 built from a resonator model (one glottal and four formant resonators), a 3 dB low-shelf at 500 Hz, and at most 60 samples of delay.
  - In their sung-vowel data, F1 rises roughly linearly with f0 and is the most affected parameter. F2 and F3 follow logarithmic/exponential trends. Bandwidths are unrelated to pitch.
  - Shifts smaller than a fifth produced little perceptible change.
  - Data: amateur singers, sustained vowels only.
  — [Santacruz et al. 2016](https://www.mdpi.com/2076-3417/6/11/368)
- [PAPER: VTLN literature] Warping families are linear, piecewise-linear, non-linear and bilinear (all-pass). Piecewise-linear warps are usually anchored so that Nyquist maps to itself. The bilinear all-pass warp is a linear transform in the cepstral domain, which allows cheap cepstral-domain warping. — [Saheer et al., ICASSP 2010](https://infoscience.epfl.ch/record/146484/files/Saheer_ICASSP_2010.pdf?version=1); [Emori & Shinoda, Eurospeech 2001](https://www.isca-archive.org/eurospeech_2001/emori01_eurospeech.pdf); [KIT all-pass VTLN page](https://isl.iar.kit.edu/english/9696.php)

### Inferences
- [HYPOTHESIS] Formant-preserving correction: E_target(ω) = E_in(ω). Formant shift by factor α: E_target(ω) = E_in(ω/α) with a Nyquist-anchored piecewise-linear map, or an all-pass (bilinear) cepstral warp. Gain is applied as E_target/E_out on the engine output, or the engine processes a whitened excitation (see Implications).
- [HYPOTHESIS] At high F0, freeze or integrate the envelope across frames (a Nakano & Goto-style multi-frame approach) rather than re-estimating it from 3–5 harmonics.
- [HYPOTHESIS] Offer a "natural register" option (formants follow pitch, F1 rising with f0, after Santacruz's data) as an artistic mode, not a default. The data come from four amateur singers.

### Gaps
- Makhoul 1975, discrete all-pole modelling (El-Jaroudi & Makhoul 1991) and Imai & Abe's original true envelope were not read.
- No quantitative true-envelope vs LPC vs discrete all-pole error table was retrieved.
- Röbel & Rodet's specific phase-vocoder envelope-preservation remedies were not retrieved.

---

## 7. Formant estimation: LPC roots, bandwidths, tracking, accuracy, failure on high-pitched voices

### Takeaway
LPC formant estimates are accurate for low F0, roughly within 6–13 Hz for F1 and F2 at F0 of 110–220 Hz in one synthetic study. They degrade at about 330 Hz, are pulled toward harmonics as F0 rises, and produce bandwidths much noisier than centre frequencies. A formant monitor for singing cannot rely on LPC peaks at high F0.

### Cited Findings
- [ESTABLISHED; standard LPC relation, not re-verified against a source in this session] A pole z = r·e^(jθ) of the LPC polynomial gives formant frequency F = θ·fs/(2π) and bandwidth B ≈ −(fs/π)·ln r.
- [PAPER: Mehta & Wolfe, JASA 137(2):944–950, 2015, DOI 10.1121/1.4906840] Covariance-method LP with mixed excitation at 20 dB SNR:
  - At F0 = 110 and 220 Hz, centre frequencies and bandwidths were accurate to within **6 Hz for F1** and **13 Hz for F2**.
  - At **330 Hz**, both centre-frequency and bandwidth estimation suffered.
  - F2 and F3 are harder with harmonics present, attributed to sparser harmonic sampling of the envelope.
  - With stochastic excitation, bandwidth standard deviations averaged **2.3×** those of centre frequencies, and mean absolute bias was **31.4 Hz** for bandwidth versus **0.4 Hz** for centre frequency.
  — [Mehta & Wolfe 2015](https://pmc.ncbi.nlm.nih.gov/articles/PMC5392065)
- [PAPER: Shadle, Nam & Whalen, JASA 139(2):713–727, 2016] On natural speech, F0 bias affects all automatic methods tested (including LPC-Burg and weighted LP). Only formants measured manually from reassigned spectrograms appeared accurate (abstract level). — [DOI 10.1121/1.4940665](https://doi.org/10.1121/1.4940665)
- [PAPER: Chen, Whalen & Shadle, JASA Express Letters 2019] On 470,000 synthesised vowels, F0-induced formant errors were large and systematic and did not average out with large samples (abstract level). — [DOI 10.1121/1.5103195](https://doi.org/10.1121/1.5103195)
- [PAPER: Santacruz et al. 2016] Formant bandwidths in sung vowels showed no meaningful relation to pitch, and altering them changed perceived intensity. — [Santacruz et al. 2016](https://www.mdpi.com/2076-3417/6/11/368)

### Inferences
- [HYPOTHESIS] ZYGOTE's formant-integrity monitor should:
  - (a) Use envelope-domain distances (same estimator on input and output) as the primary metric.
  - (b) Use LPC-root F1–F3 tracks, with continuity-constrained (Viterbi-style) tracking, only when F0 is below roughly 250–300 Hz. The bound is set conservatively under Mehta & Wolfe's 330 Hz degradation and should be tuned on our corpus.
  - (c) Never act on bandwidth estimates alone.
- [HYPOTHESIS] For sopranos and high belts, formant "integrity" can only be verified relative to the input's own smoothed, multi-frame envelope, not against absolute formant values.

### Gaps
- Klatt's (1986) figure of about 60 Hz F1/F2 error at F0 100–300 Hz is known only via a secondary summary (unverified).
- No singing-specific formant-tracking accuracy benchmark with EGG or MRI ground truth was found.
- VTR-database tracker accuracy numbers were not retrieved.

---

## 8. Published quality comparisons and artefact catalogues

### Takeaway
No published head-to-head listening test compares PSOLA, phase vocoder, HNM and WORLD for **singing-voice pitch correction** at musically relevant shifts. The available evidence is TTS-oriented:
- PSOLA variants were roughly equal to each other and much better than LPC.
- HNM beat TD-PSOLA, increasingly with larger factors.
- Phase-locked PV beat plain PV.
- An epoch-aligned OLA beat its own baselines in one speech MOS test.
- WORLD beat STRAIGHT variants in copy synthesis only.

### Cited Findings
- [PAPER: Charpentier & Moulines 1989] Formal pairwise-preference test (16 subjects, 10 French sentences): FD-PSOLA, TD-PSOLA and LP-PSOLA were all much better than improved-excitation LPC and roughly equivalent to each other. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Stylianou 2001] HNM was rated higher than TD-PSOLA on intelligibility, naturalness and pleasantness (41 listeners). The gap is described as growing with modification factor. — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- [PAPER: ESOLA] MOS table in Section 2: ESOLA > SOLAFS > WSOLA > TD-PSOLA ≈ LP-PSOLA for pitch scaling, with the caveat on baseline implementations. — [ESOLA paper](https://arxiv.org/html/1801.06492v1)
- [PAPER: Laroche & Dolson 1997] Informal tests: scaled phase locking > identity phase locking > loose phase locking, with residual phasiness at large factors. — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)
- [PAPER: WORLD 2016] MUSHRA copy-synthesis results as in Section 5; pitch shifting not evaluated. — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)
- [PAPER: Santacruz et al. 2016] 23 participants, 0–100 scale. Formant-driven pitch shifting (FDPS) versus Logic Pro X versus plain PSOLA:
  - Isolated notes, all listeners: 61.4 vs 60.8 vs 60.0.
  - Professional-background headphone listeners: 65.2 vs 58.0 vs 54.7.
  - Listeners with elementary background did not show this trend.
  - The authors call the differences subtle; no significance tests are reported.
  — [Santacruz et al. 2016](https://www.mdpi.com/2076-3417/6/11/368)
- [PAPER: Driedger & Müller 2016] Artefact catalogue:
  - OLA: phase jumps and warbling.
  - WSOLA: transient doubling and skipping.
  - PV: phasiness and transient smearing.
  - No listening tests are reported in this review.
  — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: Charpentier & Moulines 1989; Laroche & Dolson 1997] The PSOLA catalogue (reverberant echoes with long windows, bandwidth widening, tonal noise on repeated unvoiced grains, mark-position errors) and the PV catalogue (phasiness or "loss of presence", channel-crossing amplitude modulation) are in Sections 1 and 3. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf); [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf)

### Inferences
- [HYPOTHESIS] Mapping methods to conditions from this evidence:
  - Small shifts with clean, confident epochs: PSOLA-family, since its artefacts are minimal and it is cheapest.
  - Large shifts, or explicit formant or harmonic control: HNM-family, since the gap over PSOLA grows with factor.
  - Polyphonic bleed, noisy segments or "exotic" non-linear shifts: phase-locked PV.
  - Offline analysis and validation: WORLD-style analysis.
  This mapping is a starting point that ZYGOTE must confirm with its own MUSHRA tests, since none of the cited tests used singing pitch correction.

### Gaps
- Moulines & Laroche (1995) likely contains the most systematic PSOLA-vs-PV comparison, but only its abstract was accessible.
- No independent, peer-reviewed evaluation of commercial vocal pitch correctors' resynthesis quality was found in this scope.

---

## 9. Real-time engineering: latency budget, CPU cost, public descriptions of commercial-grade systems

### Takeaway
- Latency scales with the analysis support each engine needs:
  - PSOLA/ESOLA: a few local periods.
  - HNM: a few periods of the lowest F0, plus F0 tracking.
  - PV: one long window (about 40 ms or more for low voices at 48 kHz).
- CPU is modest for all of them on modern hardware.
- Published real-time evidence comes from TTS (PSOLA on a 386 PC in 1989), from E-mu/Creative's public PV papers and patent, and from IRCAM's real-time true envelope.

### Cited Findings
- [PAPER: Charpentier & Moulines 1989] TD-PSOLA is called computationally very efficient for real time. In 1989 real-time diphone systems ran TD-PSOLA on a 386 PC and LP-PSOLA on a TMS320C25 DSP. FD-PSOLA needed about 5 Mflop/s. — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- [PAPER: Laroche & Dolson 1997/1999]
  - Identity locking allows 50% overlap, a factor-2 speed-up.
  - Integer-bin peak shifting costs barely more than a 50%-overlap FFT/IFFT pass-through.
  - Fractional shifting needs 75% overlap, which doubles FFT cost.
  — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf); [Laroche & Dolson 1999](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)
- [PAPER: Driedger & Müller 2016] Typical support: PV about 100 ms; WSOLA about 50 ms frames plus 25 ms tolerance; OLA for percussive content about 10 ms. — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- [PAPER: ESOLA] 20 ms frames with 50% overlap; about 0.65–0.91 s of MATLAB time for 12 s of audio, including epoch extraction. — [ESOLA paper](https://arxiv.org/html/1801.06492v1)
- [PAPER: Drugman et al.] Fast SEDREAMS takes about 5–7% of real time in MATLAB. — [Drugman et al.](https://ar5iv.labs.arxiv.org/html/2001.00473)
- [PAPER: WORLD 2016; Röbel & Rodet ICMC 2005] WORLD is real-time-capable in MATLAB copy synthesis, whereas real-time STRAIGHT required quality-degrading simplifications. The true envelope was made real-time by a 2–9× speed-up. — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf); [HAL hal-01161347](https://hal.archives-ouvertes.fr/hal-01161347)
- [PAPER: US 6,549,884 B1, Laroche & Dolson, Creative Technology] A commercial lab's public description of real-time PV pitch shifting:
  - Detect peaks and regions of influence, then shift each region (by integer or non-integer bins) with phase adjustment.
  - Copying a region gives harmonising or chorusing.
  - The stated aim is cost independent of the shift factor.
  — [Google Patents US6549884](https://patents.google.com/patent/US6549884)
- [PAPER: Santacruz et al. 2016] A singing PSOLA system with an envelope filter adding at most 60 samples of delay (low-shelf compensation). — [Santacruz et al. 2016](https://www.mdpi.com/2076-3417/6/11/368)

### Inferences
- [HYPOTHESIS] Derived algorithmic latency, excluding the F0 detector's look-ahead, host buffering and any musical "intent" look-ahead. Here T0max = 1/F0min (the voice-type preset), at 48 kHz:

  | Engine | Formula | F0min = 80 Hz | F0min = 150 Hz | F0min = 250 Hz |
  |---|---|---|---|---|
  | Epoch-synchronous OLA (PSOLA/ESOLA), centred grains | ≈ 2.4·T0max | ≈ 30 ms | ≈ 16 ms | ≈ 9.5 ms |
  | HNM analysis/synthesis, centred 3·T0 analysis window plus grain/OLA | ≈ 1.5·T0max + 1.5·T0max | ≈ 37.5 ms | ≈ 20 ms | ≈ 12 ms |

  - Phase-locked PV (N = 2048, hop 512, 75%): ≈ 42.7 ms + 10.7 ms ≈ 53 ms. With N = 1024 (21.3 ms plus hop), harmonics are resolved only above about 190 Hz (4-bin rule from Section 3).
  - Ultra-low-latency variant (asymmetric or causal grains, past-only epoch detection): about 0.5–1·T0max. Its quality cost is unknown and must be measured before it is offered.
- [HYPOTHESIS] CPU: a harmonic bank with Fm = 5 kHz at F0 = 100 Hz has about 50 partials, i.e. about 2.4 M oscillator-samples/s at 48 kHz. That is well within one modern core with table- or recursion-based oscillators. The FFT-based PV and envelope estimators dominate cost; this needs benchmarking.

### Gaps
- The Antares pitch-correction patent (US 5,973,252) could not be retrieved (Google Patents returned HTTP 503). Its contents and status are unverified here; the separate real-time-correctors notes may cover it.
- No peer-reviewed measured latency figures for commercial vocal tuners were found. Undocumented internals must not be attributed to products.
- No millisecond latency figure for RTPGHI was found.

---

## 10. Licences and patents

### Takeaway
The founding PSOLA patent family (France Telecom/Hamon) and the Laroche–Dolson peak-shifting PV patent are listed as expired on Google Patents. WORLD is BSD-licensed and declared patent-free by its author, and Legacy-STRAIGHT is reportedly Apache-2.0. No formant-correction patent was identified, which is a gap, not a clearance. A professional freedom-to-operate search is still needed (this is not legal advice).

### Cited Findings
- EP0363233 ("Procédé et dispositif de synthèse de la parole par addition-recouvrement de formes d'onde"; inventor C. Hamon; France Telecom / French State) is "Expired – Lifetime" on Google Patents (Google's assumption, not a legal determination). US counterpart US 5,327,498 is also listed as expired. — [Google Patents EP0363233](https://patents.google.com/patent/EP0363233); [Google Patents US5327498](https://patents.google.com/patent/US5327498)
- The 1989 PSOLA paper itself cites French patent No. 8811517 (Hamon, 1988). — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- US 6,549,884 B1 "Phase-vocoder pitch-shifting" (Laroche & Dolson; Creative Technology Ltd): filed 1999-09-21, granted 2003-04-15. Status is "Expired – Lifetime", anticipated expiration 2019-09-21. Independent claims cover peak and region detection and shifting a region's amplitude characteristics to another bin region. Dependent claims cover integer and non-integer shifts, phase adjustment by multiples of π, interpolation, and harmonise/chorus copying. — [Google Patents US6549884](https://patents.google.com/patent/US6549884)
- Pitch-shifting patents citing or cited by US6549884 include Yamaha's "Pitch shifting apparatus" (US7490035B2, US20070282602A1) and others. Their status and any formant content are unverified. — [Google Patents US6549884](https://patents.google.com/patent/US6549884)
- WORLD: modified-BSD; the author states no algorithm in WORLD is patented. — [WORLD GitHub](https://github.com/mmorise/World)
- Legacy-STRAIGHT: public; Apache-2.0 per third-party metadata (repository LICENSE file not checked directly). — [legacy_STRAIGHT GitHub](https://github.com/HidekiKawahara/legacy_STRAIGHT); [pylstraight](https://pypi.python.org/pypi/pylstraight)
- Patents on transient handling in time-scale/phase-vocoder processing exist (e.g. US 9,230,557, "Apparatus, method and computer program for manipulating an audio signal comprising a transient event"). Status and scope were not checked. — [USPTO US9230557](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/9230557)

### Inferences
- [HYPOTHESIS] Classic TD-PSOLA, phase-locked PV and peak-shifting PV pitch shifting appear to be off-patent. Later refinements, such as specific transient processors and specific formant-correction schemes in commercial products, may still be protected. ZYGOTE's original contributions should be documented with dates (invention log) and screened before release.

### Gaps
- No formant-correction or formant-preserving pitch-shift patent was identified or checked.
- The MBROLA licence was not verified.
- IRCAM SuperVP / AudioSculpt licensing was not checked.
- Antares US 5,973,252 status is unverified (fetch failed).

---

## Implications for ZYGOTE TUNE: proposed hybrid resynthesis architecture

### Takeaway
[HYPOTHESIS, to be validated] Build **one shared analysis front-end** and a **source/timbre-decoupled** set of engines:
- **E1**, an epoch-synchronous OLA (PSOLA/ESOLA family), for live and small shifts.
- **E2**, a harmonic-plus-noise resynthesiser, for studio quality, large shifts and creative control.
- **E3**, a peak-locked phase vocoder, for low-confidence or polyphonic material and exotic effects.

All engines run at a **single constant reported latency per mode**. A common **timbre stage** performs formant preservation and shift for every engine, so engine switches never change formants. Engine transitions are epoch-aligned, phase-handed-over crossfades.

### Cited Findings
These are the evidence anchors the design rests on:
- PSOLA quality hinges on GCI-synchronous marks, and its distortions are mild for moderate modifications — [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- SEDREAMS and YAGA are the only GCI detectors that remain reliable on sopranos and in M2 singing — [Babacan et al. 2013](https://www.isca-archive.org/interspeech_2013/babacan13_interspeech.pdf)
- HNM's advantage over TD-PSOLA grows with modification factor; its pitch-synchronous noise modulation matters for vowel quality — [Stylianou 2001](https://www.ee.columbia.edu/~dpwe/classes/e6820-2007-05/papers/Styl01-hnm.pdf)
- Phase-locked PV and per-peak frequency shifting have cost independent of the shift, with 50% overlap for integer-bin shifts — [Laroche & Dolson 1997](https://www.ee.columbia.edu/~dpwe/papers/LaroD97-phasiness.pdf); [Laroche & Dolson 1999](https://www.ee.columbia.edu/~dpwe/papers/LaroD99-pvoc.pdf)
- Envelope-ratio correction for formant preservation — [Driedger & Müller 2016](https://www.mdpi.com/2076-3417/6/2/57)
- F0-adaptive envelope estimation: CheapTrick equations — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf); true-envelope order tied to F0 — [typeset summary](https://typeset.io/pdf/applying-improved-spectral-modeling-for-high-quality-voice-1if232iphi.pdf)
- Minimum and zero phase degrade low voices or cause buzziness — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf); [Charpentier & Moulines 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.pdf)
- LPC formant estimates degrade at about 330 Hz F0 — [Mehta & Wolfe 2015](https://pmc.ncbi.nlm.nih.gov/articles/PMC5392065)
- PESQ and LSD are not appropriate as final quality metrics for high-quality synthesis — [WORLD paper](https://www.jstage.jst.go.jp/article/transinf/E99.D/7/E99.D_2015EDP7457/_pdf)

### Inferences

All items in this section are [HYPOTHESIS] design proposals.

**A. Shared analysis front-end (runs once, feeds all engines)**
1. F0 plus voicing probability and confidence, from the pitch-tracking module (separate research notes).
2. **Epoch track**:
   - SEDREAMS-style mean-based interval search, refined on LP-residual discontinuities, with an optional YAGA-style refinement for low voices.
   - A polarity detector.
   - Per-epoch confidence, from the agreement between epoch spacing and 1/F0 and the residual peak salience.
   - A fallback of virtual epochs phase-locked to ∫F0 when confidence is low.
3. **Envelope track**: a CheapTrick-equivalent (3·T0 Hann window, 2ω0/3 smoothing, liftering) or a true envelope with order ≈ Fs/(2F0). At high F0, a multi-frame integrated envelope is held per vowel segment.
4. **Harmonic/noise split**: per-frame maximum voiced frequency Fm (HNM-style), or D4C-style band aperiodicity. A residual r = x − h (harmonic model) is kept for breath and aspiration.
5. **Event classes**: onset/transient flag (bin-level, after Röbel), unvoiced consonant flag, and polyphony/bleed score (inharmonic energy ratio).

**B. Engines (all accept a sample-accurate target-F0 trajectory, so retune speed, negative/"anticipatory" retune, flex and humanise are all upstream decisions)**

| Engine | Method | Use when | Strengths | Known risks (from literature) |
|---|---|---|---|---|
| E1 Epoch-OLA | TD-PSOLA/ESOLA on the voiced harmonic band. Synthesis marks follow t̃_(q+1) = t̃_q + 1/F0_target(t̃_q). Unvoiced frames bypassed. | Live mode; shifts within a few semitones; epoch confidence high | Lowest latency; shape-invariant; cheapest | Mark errors → mismatches; formant-bandwidth widening; reverberant echoes if windows are long; tonal noise if unvoiced grains repeat (avoided by bypass) |
| E2 Harmonic+noise | Harmonics up to Fm re-synthesised at the target F0. Amplitudes sampled from the target envelope. **Measured relative phases** kept around epochs (shape-invariant). Residual noise re-modulated pitch-synchronously at the new period. | Studio and render; large shifts; formant shift or "fake" timbres; robotic or "hard" modes; vibrato reshaping | Exact pitch; per-harmonic control; formants decoupled by construction | Depends on F0/Fm accuracy (gross errors critical); phase-model buzziness if phases are constant or zero (that becomes a feature for robotic presets) |
| E3 Peak-locked PV | Laroche–Dolson identity-locked peak shifting (integer bins at 50% overlap; fractional at 75%), followed by the timbre stage | Low voicing or epoch confidence; bleed or polyphony; harmoniser and non-linear spectral effects | Robust without epochs; cost independent of shift | Latency of about 1 window; residual phasiness at large factors; transient smearing (needs bin-level transient reset) |
| (Render only) Vocoder reference | WORLD-style analysis (BSD) for offline validation and extreme re-synthesis | Offline/ARA-style render; QA | Documented; licence-friendly | High-SNR requirement; minimum-phase limits on low voices |

**C. Source/timbre decoupling (formant preservation and shift for every engine)**
- Timbre stage: Y′(ω) = Y(ω)·E_target(ω)/E_Y(ω). E_Y is estimated on the engine output with the *same* estimator as E_in.
  - For preservation, E_target(ω) = E_in(ω).
  - For a formant shift by factor α, E_target(ω) = E_in(W_α⁻¹(ω)), where W_α is a Nyquist-anchored piecewise-linear or bilinear all-pass warp. α can be independent of pitch, tied to pitch (natural-register mode), or automated.
- Alternative to test: whiten with E_in, run E1/E2 on the excitation, then re-colour with E_target. This is the LP-PSOLA idea, but with a cepstral or true envelope instead of LPC, to keep spectral zeros. It must be A/B-tested against direct E1, because one study found LP-domain PSOLA worse than direct TD-PSOLA.
- Consonant and unvoiced protection: unvoiced frames and plosive onsets pass through untouched, delay-aligned. A null test (output minus delayed input) must give silence there when no formant shift is requested.

**D. Switching and blending without audible mode changes**
1. **Constant latency.** The plugin reports L_mode = max over the engines enabled in that mode. Faster engines are padded with delay lines, so engine choice never changes host delay compensation.
2. **Per-frame suitability scores** combine epoch confidence, voicing probability, harmonicity, |shift| in semitones, F0 range (harmonic sampling density), bleed score, and transient flag. Decisions use hysteresis and a minimum dwell time; thresholds are to be set from listening tests, not invented.
3. **Epoch-aligned crossfades.** Equal-power fades span at least 2 periods and start and end on epochs.
   - **Phase handover:** when entering E2, E2's harmonic phases are initialised from a pitch-synchronous DFT of E1's output at the handover epoch.
   - When entering E3, peak phases are re-initialised at the handover frame (as in Röbel's transient phase reset).
   - Both outputs share the same timbre stage, so only fine structure changes during the fade.
4. **Crossfade-cancellation guard:** monitor the energy of (a+b) against energy(a) + energy(b) during each fade. If coherence is low, lengthen the fade or delay the switch.

**E. Formant-integrity monitoring (always on; shown in the UI)**
- Primary metric: frame-wise log-spectral distance between E_target and E_Y′, Bark-weighted, 0–5 kHz, voiced frames only, using the same estimator on both sides. A deviation above threshold triggers more correction or routing to E2, where envelope control is explicit.
- Secondary metric: LPC-root F1–F3 tracks with continuity constraints, used only when F0 is below about 250–300 Hz (tunable). Bandwidths are not used for decisions.
- "Envelope observability" index (F0 versus expected formant spacing): at high F0 the monitor compares against the input's held, multi-frame envelope instead of per-frame estimates.

**F. Latency per quality mode (algorithmic; the F0-tracker look-ahead and musical look-ahead come from the other modules)**

| Mode | Engines | Derived algorithmic latency (48 kHz) |
|---|---|---|
| Live | E1 (+E3 off) | ≈ 2.4·T0max. Bass preset F0min = 80 Hz: ≈ 30 ms. Alto (150 Hz): ≈ 16 ms. Soprano (250 Hz): ≈ 9.5 ms. "Ultra-low" causal-grain variant ≈ 0.5–1·T0max, gated on listening tests. |
| Studio | E1 + E2 (+E3) | Max of HNM ≈ 3·T0max (≈ 37.5 ms at 80 Hz) and PV ≈ 53 ms (N = 2048, 75%) if E3 is enabled, plus configurable note-intent look-ahead. |
| Render | All engines + vocoder reference, bidirectional smoothing | Not real-time; whole-clip analysis. |

**G. Objective validation plan (every claim of superiority needs these numbers)**
1. **Pitch accuracy**: re-estimate F0 on the output with an independent estimator. Report median and 95th-percentile |cents| error versus the target trajectory, settling time after note changes, and error during vibrato. Cover shifts from −12 to +12 semitones in 1-semitone steps, plus continuous glides.
2. **Formant preservation and shift**: envelope LSD between E_target and the output (same estimator), and F1–F3 deviation on low-F0 material, broken down by voice type (bass to soprano) and vowel. These are diagnostics only; final quality comes from item 8.
3. **Shape invariance and phasiness**: deviation of output relative harmonic phases (φ_k − k·φ_1 at epochs) from the input's, plus a vertical-coherence index around spectral peaks for E3.
4. **Aperiodicity and breath preservation**: band-aperiodicity difference between input and output.
5. **Consonant and transient integrity**: null test in unvoiced and onset regions; onset rise-time and pre-echo energy (catches PV smearing and WSOLA doubling).
6. **Mode-switch audibility**: forced-switch sweeps; spectral-flux spikes at switch points; ABX tests.
7. **Latency and CPU**: impulse-train latency measured as exactly equal to the reported latency at all sample rates and block sizes; real-time factor per engine at 44.1, 48 and 96 kHz with 32–1024-sample blocks.
8. **Epoch detector**: IDR, miss rate, false-alarm rate and IDA against EGG references, on the speech databases used by Drugman et al. and on a singing set with EGG covering sopranos and M2 (dataset availability to be confirmed).
9. **Listening tests**: MUSHRA (ITU-R BS.1534, as used for WORLD) against baselines built in-house (TD-PSOLA, identity-locked PV, WORLD resynthesis). Commercial references only where licences allow. Report confidence intervals and significance.

### Gaps
- All latency figures above are derived arithmetic, not measurements. They exclude the F0-tracker look-ahead, which the pitch-estimation notes must supply.
- The thresholds for engine selection, crossfade length and integrity alarms have no published values for singing. They must come from ZYGOTE's own pilot listening tests.
- An EGG-referenced singing corpus that is publicly available for epoch-detector validation was not identified (the LYRICS database's availability is unknown).
