# Monophonic F0 estimation, voicing detection and note segmentation for the singing voice (real-time, low-latency) — research notes for ZYGOTE TUNE

Scope: deterministic (non-ML) pitch tracking for a C++/JUCE VST3 pitch corrector running at 44.1–192 kHz with declared latency. Neural trackers (CREPE, SPICE, FCN-F0, PESTO) appear only as accuracy context.

Labels used: **[ESTABLISHED]** = textbook or multi-source consensus (source still given); **[PAPER: x]** = specific result or claim of paper x; **[HYPOTHESIS]** = my inference or design proposal, not a published result. "Unverified" marks anything I could not check against a source I opened in this session.

Source reading status (so the report writer can weigh claims):
- Full text read (PDF text extracted): YIN (de Cheveigné & Kawahara 2002), pYIN (Mauch & Dixon 2014), CREPE (Kim et al. 2018), Harvest (Morise 2017), Babacan et al. 2013, Strömbergsson 2016, Jouvet & Laprie 2017, Molina et al. 2014, Derrien 2014.
- HTML read through a summarising fetch: Marttila & Reiss 2025 (arXiv 2507.11233, SWIPE kernels), vocadito (Bittner et al. 2021, via ar5iv), mir_eval melody documentation.
- Snippet or abstract level only (not opened): Tony paper (Mauch et al. 2015), Li et al. 2021, the DAFx-10 pitch-tracker comparison by von dem Knesebeck & Zölzer. Not retrieved at all: SWIPE JASA original (URL returned 404), RAPT chapter, YAAPT, Hermes SHS, Noll/Schroeder HPS, McLeod–Wyvill MPM (TLS failure), Ryynänen & Klapuri, MIR-1K and iKala papers.

---

## 1. Algorithms: equations, parameters, failure modes

### Takeaway
YIN's cumulative-mean-normalised difference function (CMNDF) is still the best-documented, cheapest, lowest-latency time-domain core, with roughly 3x lower gross error than the competing methods in its own evaluation. Its weak points are voicing decisions and reverberation, and fine accuracy at low F0 is limited by the window. Spectral harmonic-template methods (SWIPE′) and instantaneous-frequency (IF) refinement (Harvest, STRAIGHT/NDF) fail in different ways. That makes them natural partners in a consensus tracker.

### Cited Findings

**YIN (de Cheveigné & Kawahara 2002, JASA 111(4):1917–1930, doi:10.1121/1.1458024)**
- [PAPER: YIN] Step 1, autocorrelation over an integration window W: $r_t(\tau)=\sum_{j=t+1}^{t+W} x_j x_{j+\tau}$ (Eq. 1). The more common "shrinking window" variant $\sum_{j=t+1}^{t+W-\tau}$ (Eq. 2) tapers the ACF with lag. Eq. 1 is prone to choosing higher-order peaks (too-low F0). Eq. 2 is prone to choosing the zero-lag peak (too-high F0), especially with small W. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Step 2, difference function $d_t(\tau)=\sum_{j=1}^{W}(x_j-x_{j+\tau})^2$ (Eq. 6), which expands to $d_t(\tau)=r_t(0)+r_{t+\tau}(0)-2r_t(\tau)$ (Eq. 7). The second energy term varies with τ, so ACF maxima and difference-function minima can differ. Switching from ACF to the difference function cut the gross error from 10.0% to 1.95%, which the authors attribute to the ACF's sensitivity to amplitude changes. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Step 3, CMNDF: $d'_t(\tau)=1$ if $\tau=0$, else $d_t(\tau)\big/\big[\tfrac{1}{\tau}\sum_{j=1}^{\tau}d_t(j)\big]$ (Eq. 8). It starts at 1, stays high at small lags, and suppresses spurious dips from a strong first formant (F1 and F0 ranges overlap). This reduced "too high" errors (1.95% → 1.69%) and removed the need for an upper F0 limit. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Step 4, absolute threshold: choose the smallest τ giving a local minimum of d′ below a threshold, otherwise the global minimum. With threshold 0.1, error fell from 1.69% to 0.78% (fewer too-low errors, very slight rise in too-high errors). The threshold can be read as the tolerated proportion of aperiodic power: d′(T) is proportional to the aperiodic/total power ratio. The authors state the exact threshold value does not critically affect error rates. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Step 5, parabolic interpolation of the dip gives sub-sample resolution. It had little effect on gross errors (0.78% → 0.77%). — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Step 6, best local estimate: for each t, look for the minimum of $d'_u(T_u)$ over $u\in[t-T_{max}/2,\,t+T_{max}/2]$, then re-run the estimate with a restricted range. With $T_{max}$ = 25 ms and a final range of ±20% of the initial estimate, error fell from 0.77% to 0.50%. The authors describe this as choosing on quality rather than mere continuity, unlike median smoothing or DP. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Table I conditions: integration window 25 ms, window shift 1 sample, search range 40–800 Hz, threshold 0.1, measured on a subset of the evaluation database. Cumulative gross error rates: step 1 10.0%, step 2 1.95%, step 3 1.69%, step 4 0.78%, step 5 0.77%, step 6 0.50%. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] YIN needs no upper F0 bound but tends to fail for F0 above one quarter of the sampling rate. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] For a time-varying (gliding) F0 the dip value $d(\tau)$ grows with the cube of W. The paper proposes splitting the window into segments with different τ, and also a periodic model with time-varying amplitude (its Eq. 12), which gave more reliable and accurate period estimation in its example. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Accuracy profile: about 99% of YIN estimates were within 20% of the reference, 94% within 5% and about 60% within 1%. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)

**pYIN (Mauch & Dixon, ICASSP 2014, pp. 659–663)**
- [PAPER: pYIN] Stage 1 keeps the YIN pipeline but replaces the single threshold with a prior over N = 100 thresholds $s_i$ = 0.01…1.00 (step 0.01). The candidate probability is $P(\tau=\tau_0\mid S,x_t)=\sum_i a(s_i,\tau)\,P(s_i)\,[Y(x_t,s_i)=\tau]$. Here $a=1$ if $d'(\tau)<s_i$, otherwise $p_a$ (the "absolute minimum" fallback), with $p_a$ = 0.01. Probability mass not assigned to any candidate is read as P(unvoiced). Frequencies are refined by parabolic interpolation on d′. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: pYIN] The threshold priors are Beta distributions with means 0.10, 0.15 and 0.20 and β = 18, 11⅓ and 8. The extracted text gives α as 1, which contradicts the stated means. [HYPOTHESIS] α = 2 reproduces them exactly (mean = α/(α+β)), so this is probably a typo or an extraction artefact; check against the pYIN source before implementing. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: pYIN] Stage 2 HMM: M = 480 pitch bins of 10 cents spanning 55 Hz (A1) to just under 880 Hz (A5). Each pitch bin has a voiced and an unvoiced state (2M states). Observation: $p_{m,1}=0.5\,p^*_m$ and $p_{m,0}=0.5\,(1-\sum_k p^*_k)$. Voicing transition: stay 0.99, switch 0.01. Pitch transition: triangular, at most 25 bins (2.5 semitones) per frame, peak at 0. Initial probabilities are uniform over unvoiced states, and decoding uses a sparse Viterbi. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: pYIN] Settings: frame 2048 samples (46.4 ms) and hop 256 (5.8 ms) at 44.1 kHz. The paper describes the extra cost over YIN as low, and the probabilistic candidates are obtained in one YIN loop. Released as an open-source C++ Vamp library (code.soundsoftware.ac.uk/projects/pyin). — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)

**SWIPE / SWIPE′ (Camacho & Harris 2008, JASA 124(3):1638–1652)**
- [PAPER: Marttila & Reiss 2025, describing SWIPE] For a candidate $f_c$, SWIPE's score is the normalised inner product between a kernel and the square-root magnitude spectrum, in [−1, 1]. The kernel has cosine lobes of width $f_c/2$ at integer harmonics, decaying like a sawtooth spectrum, with negative valleys at half-integer multiples. The ideal window is $T=8/f_c$. SWIPE′ drops non-prime harmonics except the first to reduce octave (subharmonic) errors. The spectrum is resampled to ERB (speech) or mel (instruments). — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)
- [PAPER: Marttila & Reiss 2025] Reported SWIPE accuracy depends heavily on implementation and search range. SPTK SWIPE with a 2 kHz upper limit reached RPA 96.5% (MIR-1K) and 94.1% (MDB-stem-synth), but only 68.2% and 61.4% with an 8 kHz upper limit. Their own mel-sampled version reached 96.2% and 96.1%, against previously reported baselines of 86.6% and 90.7%. Their DSP baselines used no Viterbi and no peak refinement, with the candidate score threshold set to 0. — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)
- [PAPER: Marttila & Reiss 2025] Window lengths: power-of-two windows interpolated to the ideal length. At 44.1 kHz the longest window needed was 327 ms (candidate grid 27.5–8055 Hz, 3 bins per semitone). — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)

**Autocorrelation / NCCF family (Praat ACF, RAPT, REAPER, Kaldi pitch)**
- [PAPER: Strömbergsson 2016] Praat's default F0 method is autocorrelation (Boersma 1993). RAPT ("ESPS"/get_f0) uses a cross-correlation function. Snack's RAPT defaults: min pitch 60 Hz, max pitch 400 Hz, window length 0.0075 s. Praat's default range is 75–500 Hz. — [Strömbergsson 2016](https://www.isca-archive.org/interspeech_2016/strombergsson16_interspeech.pdf)
- [PAPER: Babacan et al. 2013] RAPT (Talkin 1995) is described as a robust multi-rate algorithm (they used the SPTK 3.5 implementation). Praat's default voiced/unvoiced threshold is 0.45, and 0.25 was optimal for singing. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: Jouvet & Laprie 2017] RAPT, REAPER and Martin's spectral method include a DTW/DP correction and smoothing stage to limit halving and doubling and to improve voicing decisions. The authors note this stage can be counterproductive on noisy speech. REAPER's default range is 40–500 Hz (from its epoch_tracker.h). Kaldi's pitch tracker is an enhanced RAPT that outputs F0 for every frame; they voiced frames with an NCCF threshold of 0.5. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Jouvet & Laprie 2017] Time-domain challenge: normalise the correlation to avoid halving or doubling. Frequency-domain challenge: minimise the risk of pitch halving, e.g. by shaping comb-tooth heights or using the harmonic versus inter-harmonic valley contrast. Voicing is usually a threshold on the detection criterion. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)

**Instantaneous-frequency and filter-bank methods (Harvest, DIO, STRAIGHT family)**
- [PAPER: Harvest] Step 1 band-pass filters $h(t)=w(t)\cos(\omega_c t)$, with a Nuttall-type window $w(t)$ spanning $-2T_c<t<2T_c$ (4 periods of the centre frequency). Centre frequencies are spaced 40 per octave between the floor and ceiling. Each output gives a basic candidate as the inverse of the mean of four zero-crossing/peak intervals. Candidates outside $\omega_c\pm10\%$ are dropped. A candidate is accepted when filters across a ±10% band agree. Candidates are overlapped onto neighbouring frames within ±3 ms. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Harvest] IF refinement uses Flanagan's IF, $\omega_i=(\Re S\,\Im\partial_tS-\Im S\,\Re\partial_tS)/|S|^2$, with a Blackman window 3T0 wide. Refined F0: $\hat\omega_0=\sum_{k=1}^{K}|S(k\omega_0)|\,\omega_i(k\omega_0)\big/\sum_k k|S(k\omega_0)|$ with K = 6 harmonics. The reliability score $r$ is built from the deviations $\omega_i(k\omega_0)/k-\omega_0$, and candidates scoring below 2.5 are removed. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Harvest] Harvest works on a 1 ms frame shift (other shifts by interpolation). Its parameters were tuned to minimise the error rate on a speech database. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Harvest] Related work: DIO and its improved version (Daido & Hisaminato 2016) target real-time analysis/synthesis; NDF (STRAIGHT) and XSX (TANDEM-STRAIGHT) target high quality; YANGsaf (Kawahara et al. 2016, arXiv:1605.07809) is a related IF-based method. The C++ release is in the WORLD repository (github.com/mmorise/World). — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Babacan et al. 2013] STRAIGHT's extractor (time-interval plus frequency cues, partly IF-based) needed its default 1 ms shift. A 10 ms shift caused large inaccuracies and jumps. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: Jouvet & Laprie 2017] NDF computed every 1 ms and then downsampled to 10 ms worked much better than direct 10 ms computation, mainly through a much lower voicing error. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)

**Parametric / high-resolution (low latency)**
- [PAPER: Derrien 2014] An ESPRIT-based exponentially-damped-sinusoid decomposition, followed by a Doval & Rodet-style likelihood over partials, returned the correct MIDI note after about 12 ms (≈ one period, the theoretical minimum) on a guitar E2. YIN needed about 20 ms on the same note. The cost is O(KN log N) (K ≈ 6 partials, N < 300), tested offline only. — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)

**Others in the requested list**
- [PAPER: Harvest references] Bibliographic anchors for classical methods: Noll 1964 (JASA 36(2):269–302) and Noll 1967 "Cepstrum pitch determination" (JASA 41(2):293–309); Nakatani & Irino 2004 (JASA 116(6):3690–3700, dominant harmonic components); Kawahara et al. 1999 (Speech Communication 27:187–207, IF-based F0 in STRAIGHT). — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Jouvet & Laprie references] Hermes 1988, "Measurement of pitch by subharmonic summation" (JASA 83(1):257–264), implemented in Praat as SHS. Martin 1982 spectral comb (ICASSP). Medan et al. 1991 SRPD. Kawahara et al. 1999 TEMPO (Eurospeech). On clean PTDB-TUG, Praat's SHS was much worse than Praat ACF/CCF and was left out of the plot. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Jouvet & Laprie references] Tsanas et al. 2014 (JASA 135(5):2885–2901) fused several F0 estimators with adaptive Kalman filtering for sustained vowels. This is direct prior art for multi-estimator fusion; its results were not retrieved here. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: CREPE] Neural context only: CREPE takes 1024 samples at 16 kHz (64 ms) and outputs 360 bins of 20 cents from C1 (32.70 Hz) to B7 (1975.5 Hz). Each frame is processed independently, without temporal tracking. — [CREPE](https://arxiv.org/abs/1802.06182)
- [ESTABLISHED] Pitch is a perceptual attribute and does not correspond exactly to physical F0. Trackers estimate F0. — [CREPE](https://arxiv.org/abs/1802.06182). Harvest defines F0 as the shortest period of glottal vibration. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)

### Inferences
- [HYPOTHESIS] The CMNDF value d′(τ) is the natural periodicity/aperiodicity feature for confidence, since YIN shows it is proportional to the aperiodic/total power ratio. The pYIN threshold prior turns it into calibrated-looking candidate probabilities at almost no cost.
- [HYPOTHESIS] Different estimator families make different mistakes. ACF/NACF are too-high-prone, SHS is too-low-prone (see section 2), SWIPE′ explicitly suppresses subharmonics, and IF refinement is precise but needs dense hops. Fusing them should reduce gross errors more than tuning any one of them.
- [HYPOTHESIS] Since the YIN dip degrades as W³ under glides, singing with vibrato and portamento favours the shortest stable window, about one $T_{max}$ for the voice type, plus pitch-adaptive re-analysis once F0 is known.

### Gaps
- The SWIPE JASA original was not opened (the URL 404'd). The kernel's harmonic decay law, the exact ERB sampling density and the voicing (strength) threshold are taken from a 2025 secondary description or are unverified. SPTK's default strength threshold (believed to be 0.3) is unverified.
- RAPT internals (NCCF on a decimated signal then full-rate refinement, DP cost constants such as voicing bias and octave-jump "double cost") are unverified: the chapter was not retrieved. REAPER's GCI-based method is likewise not detailed here.
- YAAPT (Zahorian & Hu 2008; NLFER voicing, spectral harmonic correlation, NCCF on a squared signal, DP) was not retrieved.
- HPS (Schroeder 1968; Noll 1969: $P(f)=\prod_{k=1}^{K}|X(kf)|$), SHS weighting constants (often quoted as compression factor 0.84 and 15 harmonics) and McLeod–Wyvill MPM/NSDF ($n(\tau)=2r(\tau)/m(\tau)$, $m(\tau)=\sum(x_j^2+x_{j+\tau}^2)$) are all unverified. Abe et al. 1995 IF harmonics tracking was not retrieved.
- SAcC (Lee & Ellis 2012) uses a trained classifier (ML) and was not researched.

---

## 2. Octave and sub-octave errors: causes, handling, reported rates

### Takeaway
Octave-type errors come from two mirrored mechanisms. Too-low (subharmonic) errors happen when a higher-order period dip or peak wins. Too-high errors come from formant-induced dips or peaks at short lags, or from missing or weak fundamentals. Every strong method uses at least one explicit counter-measure: CMNDF plus smallest-τ thresholding, prime-harmonic templates, IF consistency scores, or continuity priors with octave-jump costs. Published octave-error rates for good trackers are about 0.3–1.7% of voiced frames on clean or synthetic material, much higher under reverberation.

### Cited Findings
- [PAPER: YIN] The paper notes that subharmonic errors are often called "octave errors" improperly, because the ratio is not necessarily a power of two (1/3 also occurs). — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Mechanisms: CMNDF (step 3) reduces too-high errors from F1 resonance dips. The absolute threshold with smallest-τ rule (step 4) reduces too-low errors. Eq. 1 ACF favours higher-order peaks, and the tapered Eq. 2 favours the zero-lag side. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Table II, gross error (%) averaged over four laryngograph databases, with the too-low/too-high split, search range 40–800 Hz and no post-processing: YIN 1.03 (0.37/0.66); nacf 4.8 (0.16/4.7); acf 5.0 (0.23/4.8); shs 8.7 (8.6/0.18); fxcep 6.0 (5.0/1.0); ac 5.1 (4.1/1.0); cc 4.5 (3.4/1.1); additive 3.1 (2.5/0.55); TEMPO 3.4 (0.53/2.9); fxac 15.2 (14.2/1.0); pda 16.8 (14.2/2.6). Under this wide range, normalised ACFs fail mostly too high and subharmonic summation mostly too low. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: pYIN] On >30 h of synthesised singing (including degraded versions), pYIN octave-error rates were 0.5%, 0.9% and 1.7% for prior means 0.10, 0.15 and 0.20. In a breathy real female voice, YIN 0.15 made many octave errors that pYIN avoided. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Marttila & Reiss / SWIPE′] The harmonics of a true F0 also contribute to the scores at f/2, f/3, and so on. Keeping only the first and prime harmonics in the kernel removes much of that subharmonic support. — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)
- [PAPER: Harvest] The filter bank produces double-pitch candidates alongside the true F0. They are rejected by the IF reliability score (threshold 2.5) and by a continuity rule: the candidate at frame N must lie within ±0.8% of $f_0(N-1)$ or of the linear extrapolation $2f_0(N-1)-f_0(N-2)$ (1 ms frames), otherwise the frame becomes unvoiced. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Babacan et al. 2013] A statistical/musical post-process (Bozkurt 2008) that corrects sudden F0 changes cut singing GPE (1-semitone criterion) from 1.01% to 0.65% for RAPT and from 2.44% to 0.91% for YIN, with no change in VDE and similar FPE. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: CREPE] RPA and RCA at 50 cents on MDB-stem-synth: pYIN 0.919 / 0.936, SWIPE 0.925 / 0.936, CREPE 0.967 / 0.970. On RWC-synth: pYIN 0.990 / 0.990, SWIPE 0.963 / 0.966, CREPE 0.999 / 0.999. — [CREPE](https://arxiv.org/abs/1802.06182)
- [PAPER: Jouvet & Laprie 2017] DP/DTW smoothing (RAPT, REAPER, Martin) is meant to prevent halving and doubling but can hurt in noise. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Babacan et al. 2013] Reverberation degrades gross errors sharply: YIN* went from 0.91% GPE (dry) to about 7% at T60 = 100 ms, while STRAIGHT (IF-based) stayed almost unchanged. All methods gained 3–6 points of GPE as T60 rose from 100 to 500 ms. — [Babacan et al.](https://arxiv.org/abs/1912.12609)

### Inferences
- [HYPOTHESIS] RCA − RPA estimates the share of frames with octave errors: about 1.7 percentage points for pYIN and 1.1 for SWIPE on MDB-stem-synth (CREPE Table 1). Octave errors are therefore a minority of residual errors on clean synthetic data. Most remaining misses are voicing or non-octave errors.
- [HYPOTHESIS] Pairing estimators with opposite octave-error tendencies (CMNDF/NCCF prone to too-high, comb/SHS prone to too-low, per YIN Table II) makes their disagreement an explicit octave-ambiguity detector.
- [HYPOTHESIS] Because ratio-3 errors exist, octave checks must test {1/3, 1/2, 2, 3} relations, not just factors of 2.
- [HYPOTHESIS] Reverberation (live rooms, monitor bleed) is the main octave and gross-error risk for a live plug-in. IF-based refinement should get more weight when a reverberation or aperiodicity indicator is high.

### Gaps
- No source found that isolates octave-error rates of RAPT, Harvest and SWIPE′ on singing specifically. Most comparisons report GPE or FFE without the octave/non-octave split.
- No published octave-disambiguation method specific to vocal fry or growl (period-doubled phonation). YIN excluded fry from evaluation because F0 is not defined there.

---

## 3. Voicing detection

### Takeaway
Voicing is the dominant error source in real conditions. On clean speech, voicing errors drive overall frame error (FFE). In noise, most errors are voiced frames classified as unvoiced, except babble, which also produces many unvoiced-as-voiced errors. Raw YIN has no voicing detector and over-detects voicing when its minimum is used. Probabilistic voicing (pYIN's unvoiced mass plus HMM states) and tuned thresholds (Praat) perform best among classical methods.

### Cited Findings
- [PAPER: pYIN] Unvoiced probability is the probability mass not assigned to any YIN candidate, $1-\sum_k p^*_k$, fed to unvoiced HMM states with a 0.99/0.01 voicing transition. Voicing recall was 92.5%, 94.1% and 95.0%, and specificity 91.9%, 90.6% and 88.9% (prior means 0.10/0.15/0.20). — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Strömbergsson 2016] On PTDB-TUG clean speech with default settings, YIN's VDE was 25.47%. 93% of those errors were over-identification of voicing (79% with gender-adapted ranges). Praat's VDE was 4.96% and RAPT's 7.86%. On frames where trackers agree with the reference on voicing, YIN had the lowest GPE (1.39%) and FPE (31.85 cents). — [Strömbergsson 2016](https://www.isca-archive.org/interspeech_2016/strombergsson16_interspeech.pdf)
- [PAPER: Babacan et al. 2013] On sung vowels with EGG reference, Praat gave the best voicing boundaries (VDE 0.81%), followed by RAPT (1.05%). STRAIGHT's own V/UV gave VDE above 30%, so RAPT's decisions were substituted for STRAIGHT and YIN. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: Jouvet & Laprie 2017] On noisy speech, voicing decisions were always the main cause of errors, mostly voiced→unvoiced. FFE reached about 25% at −5 dB SNR for most of 17 implementations. VDE with babble noise, given as total (v→uv + u→v): RAPT (SPTK) 4.6 / 11.8 / 21.5% at clean / 10 dB / 0 dB; REAPER 5.0 / 8.3 / 20.8%; NDF 6.7 / 10.0 / 19.0%; Praat ACF 4.6 / 16.2 / 25.0%; YIN 6.4 / 12.1 / 21.7%. Babble produced many unvoiced→voiced errors for all algorithms. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Jouvet & Laprie 2017] SNR estimation heuristic (ISIP tool) from the frame-energy distribution: the 20% lowest energies estimate noise and the 85% point estimates speech+noise. The authors call these thresholds arbitrary. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Harvest] Harvest is designed to avoid voiced→unvoiced errors. It prunes voiced runs shorter than 6 ms and expands voiced sections into neighbouring frames when a candidate lies within ±18% (up to 100 ms each side). It then prunes runs shorter than 2200/f ms and bridges unvoiced gaps shorter than 9 ms by linear interpolation. Its voiced sections were longer than those of SWIPE′, NDF, XSX and YANGsaf (ratios 0.58–0.79 for those methods relative to Harvest). — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Derrien 2014] For note segmentation, thresholding YIN's periodicity (inverse aperiodicity) was unstable and produced ghost notes. A model-fit criterion (modified ESTER) from the ESPRIT decomposition was more stable but rose more slowly. — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)
- [PAPER: Molina et al. 2014] Their baseline singing transcriber treated YIN frames as unvoiced by an aperiodicity threshold of 0.4 and discarded notes shorter than 100 ms. — [Molina et al. ISMIR 2014](https://archives.ismir.net/ismir2014/paper/000298.pdf)
- [PAPER: vocadito] Even CREPE, a neural tracker, had voicing recall 0.89 and voicing false alarm 0.31 on solo singing (RPA 0.98, RCA 0.98, OA 0.82). — [vocadito](https://ar5iv.labs.arxiv.org/html/2110.05580)

### Inferences
- [HYPOTHESIS] For a pitch corrector, voicing errors are asymmetric in cost. False "voiced" on breaths or sibilants makes the shifter process noise, producing audible artefacts. False "unvoiced" on soft voiced onsets leaves correction holes or glitches. A soft, confidence-weighted gate (crossfading correction depth by $p_v$) is safer than a binary decision.
- [HYPOTHESIS] Voicing features worth fusing: CMNDF minimum (aperiodicity), NCCF peak, harmonic-template score, energy relative to a tracked noise floor, and an IF consistency score. Add sibilance cues (zero-crossing rate, high-band energy ratio) to veto voicing on fricatives.

### Gaps
- No source opened here for classic ZCR/energy-based voicing detectors or for YAAPT's NLFER, so their accuracy figures are unverified.
- No singing-specific study found that quantifies voicing errors on consonants and breaths in sung lyrics (Babacan used vowels only).

---

## 4. Temporal tracking and smoothing (DP / Viterbi / HMM / fixed-lag)

### Takeaway
Multi-candidate frame analysis followed by sequence decoding is the strongest classical recipe: RAPT's DP, pYIN's HMM and Harvest's contour connection all follow it, and pYIN shows the gain comes from keeping several candidates before smoothing. All published decoders are offline (full Viterbi, bidirectional expansion, zero-phase filtering). I found no published figure for accuracy as a function of lookahead.

### Cited Findings
- [PAPER: pYIN] Smoothing a single YIN estimate per frame (YIN+S) can lower recall below raw YIN, because errors cannot be recovered. pYIN's multi-candidate HMM raised median recall to 0.977 / 0.982 / 0.984, against all YIN medians below 0.951, with full-candidate coverage at 0.98. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: pYIN] Median precision and F, read from box-plot labels and mapped to methods using the paper's narrative: pYIN precision 0.985 / 0.981 / 0.970 and F 0.981 / 0.981 / 0.975; YIN precision 0.908 / 0.852 / 0.809 and F 0.917 / 0.894 / 0.858; YIN+S precision 0.987 / 0.986 / 0.984 and F 0.950 / 0.960 / 0.958 (best precision, by labelling fewer frames voiced). A frame counts as correct within one semitone. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: pYIN] Candidate-set recall by degradation (full candidates vs YIN 0.10): original 0.993 vs 0.988; noise 0.993 vs 0.980; "sound" 0.990 vs 0.886; live recording 0.750 vs 0.648; phone 0.953 vs 0.880; clipping 0.985 vs 0.979. Live-recording degradation is the hardest case even for the full candidate set. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Harvest] Contour generation runs in stages: pick the highest-reliability candidates, prune rapid changes (±0.8% rule), prune short voiced runs, expand voiced sections in both directions, bridge short gaps, then smooth each voiced section with a zero-lag 2nd-order Butterworth filter at 30 Hz. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: YIN] Step 6 searches only ±$T_{max}/2$ around each frame and chooses on dip quality, not continuity. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: CREPE] Frame-independent estimation without temporal tracking. The authors expect smoothing (HMM-like or recurrent) to help further. — [CREPE](https://arxiv.org/abs/1802.06182)
- [PAPER: Jouvet & Laprie 2017] They conclude that, since algorithms degrade differently with noise type and SNR, an adequate combination of several approaches should give more robust estimation in noise. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)

### Inferences
- [HYPOTHESIS] pYIN's 0.01 switch probability per 5.8 ms hop corresponds to a voicing-change hazard of about 1.73 s⁻¹ (−ln 0.99 / 0.0058 s). Its 2.5-semitone-per-frame jump limit allows about 430 semitones/s, which is very permissive. Expressing both as rates (per second) keeps behaviour independent of hop size and sample rate.
- [HYPOTHESIS] Harvest's ±0.8%-per-ms rule around a linear extrapolation allows about ±13.8 cents/ms of deviation from the predicted glide. This makes it a useful "physiologically plausible slew" bound that tolerates vibrato and portamento.
- [HYPOTHESIS] Causal options, in order of latency: (a) forward-only filtering (max-product "current best", zero extra lag); (b) fixed-lag Viterbi (decide frame t−L from a traceback over the last L frames, adding L·hop of latency); (c) full offline Viterbi plus bidirectional expansion plus zero-phase smoothing (studio/render). Octave switches can be delayed by hysteresis without delaying normal tracking.

### Gaps
- No published measurements of pitch-tracking accuracy versus fixed-lag lookahead were found. ZYGOTE TUNE must measure this curve itself (see the benchmark in section 8). Online/short-time Viterbi literature (e.g. Bloit & Rodet 2008 for phone recognition) was not retrieved.

---

## 5. Real-time constraints: window per lowest F0, latency, cost, FFT acceleration

### Takeaway
The hard lower bound on algorithmic delay is about one period of the lowest admissible F0. Robust time-domain estimation typically needs two periods (window ≥ $T_{max}$ plus lags up to $T_{max}$). YIN can stop early at about $T_{max}+T$. Measured YIN note delays on guitar were 20–35 ms, against about 12 ms for a high-resolution parametric method. Spectral template methods want about 8 periods (SWIPE), which only suits studio modes.

### Cited Findings
- [PAPER: YIN] The integration window must be no shorter than the largest expected period. With lags up to $T_{max}$, this gives the rule of thumb that estimation needs signal covering twice the largest expected period. Larger windows give fewer errors but coarser time resolution. YIN's statistics used a 25 ms window and a 25 ms period range, the shortest compatible with a 40 Hz floor. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Latency: the absolute-threshold step lets a calculation started at t = 0 stop as soon as an acceptable candidate appears, cutting latency to $T_{max}+T$. Shortening integration below $T_{max}$ risks locking onto the fine structure of a long period. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: YIN] Computation: energy terms of Eq. 7 can be computed by recursion over τ. An FFT implementation of the cross term is much faster at reduced frame rates, but has a lag-dependent bias (fewer terms at large τ, correctable by dividing by W−τ) and less stable large-τ values. The direct/recursive approach can be faster when a high-resolution time series is needed. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: Derrien 2014] Definition: algorithmic delay is the time from note onset to the last sample of the first window giving an accurate F0 (and periodicity above threshold). It can be shorter or longer than the window. — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)
- [PAPER: Derrien 2014] Measurements, guitar at 11.025 kHz, f_min 80 Hz, hop 8 samples (0.72 ms): the minimal buffer giving correct F0 over the guitar range was 300 samples for YIN and 260 for ESPRIT. On E2, ESPRIT returned the correct note after about 12 ms and YIN after about 20 ms. Including periodicity thresholding, the delays were about 12 ms (ESPRIT) and about 35 ms (YIN). — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)
- [PAPER: Derrien 2014] Citing von dem Knesebeck & Zölzer (DAFx-10), the paper reports a full YIN-method delay of about 30 ms for guitar. It also reports a measured average latency of 50 ms for a commercial guitar-to-MIDI system (Roland GR55). — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf); DAFx archive entry: [Comparison of Pitch Trackers for Real-Time Guitar Effects](https://dafx.de/paper-archive/details/YqpITEVWc0YiBv60Pg_KiQ)
- [PAPER: Babacan et al. 2013] Window trade-off for singing: low voices need windows covering at least two glottal cycles, while short windows follow fine pitch variation. Optimised window lengths were 125 ms (SRH), 100 ms (SSH) and 10 ms (YIN), against defaults of 100 / 100 / 16 ms, with an F0 range of 60–1500 Hz and a 10 ms hop. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: pYIN / CREPE / Harvest / SWIPE] Typical offline settings: pYIN 46.4 ms frames, 5.8 ms hop ([pYIN](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)); CREPE 64 ms input ([CREPE](https://arxiv.org/abs/1802.06182)); Harvest 1 ms hop, filters spanning 4 periods of the centre frequency, IF window 3T0 ([Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)); SWIPE ideal window 8/f ([arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)).
- [PAPER: Derrien 2014] Time-domain methods are described as usually more efficient for real-time single-pitch estimation, with YIN as a reference: accurate, moderate complexity, relatively low algorithmic delay. — [Derrien DAFx-14](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)

### Inferences
- [HYPOTHESIS] Worst-case YIN-style latency is about $2T_{max}$ at the lowest admissible note, by voice preset (equal temperament, A4 = 440 Hz; these are arithmetic results):

| Preset (proposal) | f_min | T_max | worst-case ≈ 2·T_max |
|---|---|---|---|
| Bass | 55 Hz (A1) | 18.2 ms | 36.4 ms |
| Baritone | 73.4 Hz (D2) | 13.6 ms | 27.2 ms |
| Tenor | 98 Hz (G2) | 10.2 ms | 20.4 ms |
| Alto / countertenor | 130.8 Hz (C3) | 7.6 ms | 15.3 ms |
| Soprano | 174.6 Hz (F3) | 5.7 ms | 11.5 ms |
| Wide / unknown | 40 Hz | 25 ms | 50 ms |

  So a ≤ 10–20 ms live budget is realistic for tenor-to-soprano presets. Bass and baritone presets cannot meet it at their lowest notes without either (a) integration shorter than $T_{max}$ (risky per YIN) or (b) a high-resolution parametric "fast-attack" estimator (Derrien-style, ≈ 1 period). Voice-type selection is therefore a latency control, not just a range control.
- [HYPOTHESIS] After lock-in, analysis can be pitch-adaptive: integration of about 1–2 current periods instead of $T_{max}$. Worst-case latency then applies only at onsets and the lowest notes, and steady-state tracking is fast.
- [HYPOTHESIS] Spectral templates at 8/f (97 ms at E2, 18 ms at A4) suit studio mode. In live mode, use shorter windows (≈ 4/f) for high candidates only, or use the template estimator as a slower octave arbiter.
- [HYPOTHESIS] Run the analysis path at a decimated internal rate of 16–24 kHz (integer factors from 44.1–192 kHz) so CPU cost is independent of the host rate. YIN's failure above fs/4 is harmless at this rate for F0 ≤ 1.6 kHz. The decimator's group delay must be included in the declared latency.

### Gaps
- No published CPU benchmarks per algorithm per sample rate were found (Harvest gives no real-time factor in the opened text). Per-channel CPU must be measured in-house.

---

## 6. Note segmentation of singing from F0 tracks

### Takeaway
Note-level transcription of singing is far from solved. Quantising F0 to the nearest semitone is a poor note estimator. Human annotators disagree substantially, which caps achievable scores. HMM note models (Ryynänen lineage, used in pYIN/Tony) and explicit split/merge/voicing diagnostics (Molina framework) are the reference tools. Pitch bends at note onsets are a common cause of spurious splits.

### Cited Findings
- [PAPER: pYIN] pYIN's voiced/unvoiced-per-pitch HMM was inspired by Ryynänen's note-event modelling (PhD thesis, Tampere University of Technology, 2004). — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Molina et al. 2014] Evaluation framework for singing transcription: 38 melodies by untrained adult and child singers, 1154 s in total (children 14 melodies / 557 s; adult male 13 / 315 s; adult female 11 / 281 s), cross-annotated, with a public Matlab toolbox. Correct-note criteria: onset within ±50 ms; pitch within ±0.5 semitone; offset within ±20% of the reference duration or ±50 ms, whichever is larger. Reported as precision/recall/F for COnPOff, COnP and COn, plus error categories: only-bad-onset/pitch/offset, split, merged, spurious, non-detected. — [Molina et al. ISMIR 2014](https://archives.ismir.net/ismir2014/paper/000298.pdf)
- [PAPER: Molina et al. 2014] Comparing Gómez & Bonada (2013), Ryynänen (2008 HMM) and Melotranscript (commercial, auditory-model based) against a YIN rounding baseline: the commercial system was best on most measures, thanks to better segmentation and voicing. Gómez & Bonada was best for onsets but tended to split. Ryynänen tended to merge and had voicing (spurious) errors. All methods had about 20% only-bad-onset notes; ±50 ms onsets were judged very restrictive for sung lyrics. All methods, especially Gómez & Bonada, split notes with onset pitch bends. — [Molina et al. ISMIR 2014](https://archives.ismir.net/ismir2014/paper/000298.pdf)
- [PAPER: vocadito] vocadito has 40 solo-singing excerpts of 10–40 s, 7 languages, about 29 singers, 44.1 kHz. F0 was made with Tony from pYIN and manually corrected; two annotators made separate note annotations in Tony. Inter-annotator note agreement: Acc 0.83, F 0.64, Fno 0.74 (means; the text quotes Acc 0.80). VOCANO note baseline: F 0.43–0.50, Fno 0.57–0.64. Quantised ground-truth F0 used as notes: F 0.20, Fno 0.38. — [vocadito](https://ar5iv.labs.arxiv.org/html/2110.05580)
- [PAPER: Tony, abstract level] Tony is a free, open-source tool for melody and note annotation with a built-in automatic note transcription that the authors report compares favourably with existing tools. Its paper also measured annotation time over 96 recordings. — [Tony publication page](https://code.soundsoftware.ac.uk/publications/147) (paper not opened)
- [PAPER: Li et al. 2021, snippet only] A later paper reports state-of-the-art COnPOff below 60% for singing transcription. — [Li et al. 2021](https://webspace.eecs.qmul.ac.uk/s.e.dixon/pub/2021/LiDemirelProutskovaDixon-NLP4MusA2021.pdf) (not opened; treat as unverified)

### Inferences
- [HYPOTHESIS] For "real note correction" and long/short-note sustain logic, ZYGOTE TUNE needs a note layer separate from the F0 layer. Model per-semitone (or per-scale-degree) note states (attack / stable / release / silence). Use a vibrato-compensated note centre, computed as a running mean over one vibrato cycle, so vibrato does not cause splits. Allow onset glides (pitch bends) inside the attack state.
- [HYPOTHESIS] Note evaluation should report COnPOff/COnP/COn plus split/merge/spurious rates, and should be read against the human ceiling (vocadito F ≈ 0.64, Fno ≈ 0.74).

### Gaps
- Tony's note-HMM parameters and reported accuracy, Ryynänen & Klapuri 2004 model details, SiPTH (Molina et al. 2015) and HMM-based note transcription accuracies were not retrieved. Exact figures for Molina et al.'s compared systems appear only in a bar chart, not in the text.

---

## 7. Evaluation: metrics, datasets, published comparisons, licences

### Takeaway
There are two metric families. Speech uses GPE at 20%, FPE, VDE and FFE (Rabiner/Chu–Alwan lineage). MIR uses RPA/RCA at 50 cents, voicing recall/false alarm and OA (mir_eval). Results swing with reference construction, parameter choices and implementation, sometimes more than between algorithms. Any ZYGOTE TUNE claim must publish settings and use several reference types: synthetic exact, EGG/laryngograph, and manual singing annotations.

### Cited Findings

**Metrics**
- [ESTABLISHED] GPE is the fraction of frames voiced in both estimate and reference whose relative error exceeds a threshold: 20% in speech, 1 semitone in Babacan's singing study. FPE is the standard deviation of the error (in cents) on frames without gross error. VDE is the fraction of frames with a wrong V/UV decision. FFE is the fraction of frames with either a GPE or a VDE error, a single overall measure (Chu & Alwan 2009). — [Babacan et al.](https://arxiv.org/abs/1912.12609); [Strömbergsson 2016](https://www.isca-archive.org/interspeech_2016/strombergsson16_interspeech.pdf); [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [ESTABLISHED] mir_eval melody metrics: voicing recall, voicing false alarm, raw pitch accuracy (within 50 cents by default), raw chroma accuracy (octave-folded, 50 cents), overall accuracy (including correctly unvoiced frames). Cents are relative to 10 Hz. The estimate is linearly resampled to the reference timebase. Negative Hz encodes "unvoiced, but here is a pitch guess". — [mir_eval melody docs](https://mir-eval.readthedocs.io/latest/api/melody.html)
- [PAPER: CREPE] Stricter tolerances reveal precision differences. RPA at 50 / 25 / 10 cents on MDB-stem-synth: CREPE 0.967 / 0.953 / 0.909; pYIN 0.919 / 0.890 / 0.826; SWIPE 0.925 / 0.897 / 0.816. On RWC-synth: CREPE 0.999 / 0.999 / 0.995; pYIN 0.990 / 0.972 / 0.908; SWIPE 0.963 / 0.949 / 0.833. — [CREPE](https://arxiv.org/abs/1802.06182)
- [PAPER: Jouvet & Laprie 2017] Each algorithm has its own time offset. They chose an optimal offset per algorithm by grid search minimising FFE on clean data. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)

**Datasets (ground truth)**
- [PAPER: Strömbergsson 2016; Jouvet & Laprie 2017] PTDB-TUG: 20 native English speakers (10 female, 10 male, aged 22–48) reading TIMIT sentences; 4720 sentences; microphone and laryngograph at 48 kHz/16-bit. Reference F0 at 10 ms intervals comes from RAPT on the high-pass-filtered laryngograph signal, so RAPT may be favoured. — [Strömbergsson 2016](https://www.isca-archive.org/interspeech_2016/strombergsson16_interspeech.pdf); [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: YIN] Keele (DB5): 5 male and 5 female English speakers, phonetically balanced text, 0.15 h, laryngograph. Bagshaw/FDA (DB2): 1 male and 1 female speaker × 50 English sentences, 0.12 h. YIN's five databases total 1.9 h from 48 speakers. Ground truth for DB1–DB4 was derived from the laryngograph using YIN itself and checked visually, which may favour YIN. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: Harvest] Bagshaw database as used there: 100 items, 2 speakers, 20 kHz. Japanese DB1: 840 items, 14 speakers, 16 kHz. EGG references come from NDF on the differentiated EGG. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: CREPE] MDB-stem-synth: 230 MedleyDB stems re-synthesised with perfect F0 by analysis/synthesis (Salamon et al. ISMIR 2017), 25 instruments, 15.56 h. Includes 41 male-singer and 58 electric-bass tracks; female singer is also present (count not stated in text). RWC-synth: 6.16 h, a fixed small sum of sinusoids, timbrally homogeneous. — [CREPE](https://arxiv.org/abs/1802.06182)
- [PAPER: pYIN] pYIN's synthetic singing came from RWC Popular (100 songs) F0 tracks at 44.1 kHz, plus 5 Audio Degradation Toolbox presets, over 30 h in total. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Babacan et al. 2013] Singing with EGG: 13 trained singers from the LYRICS database (7 bass-baritones F2–F4, 3 countertenors F3–F5, 3 sopranos C4–C6); sustained vowels, crescendo-decrescendo, arpeggios and glissandos in laryngeal mechanisms M1 and M2; 524 recordings retained. Reference from RAPT on EGG/dEGG, manually verified. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: Jouvet & Laprie 2017] SPEECON Spanish: 60 speakers, about 1 min each, car/office/public places, 1 close-talk and 3 distant microphones, manually rechecked pitch marks (ELRA catalogue item ELRA-S0218). Noise for simulation: NOISEX-92 (babble, factory1/2, pink, white) added with FaNT at 20…−5 dB SNR. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: vocadito / Molina] Solo singing with manual F0/notes: vocadito (CC licence on Zenodo) and the Molina transcription set (freely available with toolbox). — [vocadito](https://ar5iv.labs.arxiv.org/html/2110.05580); [Molina et al.](https://archives.ismir.net/ismir2014/paper/000298.pdf)

**Published comparisons (classical methods)**
- [PAPER: YIN] Laryngograph speech, 20% GPE, average of 4 databases: YIN 1.03% versus 3.1–16.8% for ten other methods (about 3x lower than the best competitor). — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf)
- [PAPER: Harvest] Gross error rate (20%, all frames, database V/UV used, 40–800 Hz, 1 ms shift), DB1 / DB2 (Bagshaw): YIN 1.84 / 3.64; SWIPE′ 1.19 / 3.99; NDF 0.91 / 2.34; XSX 0.97 / 2.32; DIO 1.33 / 4.99; YANGsaf 0.95 / 5.03; Harvest 0.33 / 1.61. Harvest was tuned on DB1. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Babacan et al. 2013] Singing (GPE at 1 semitone, FPE in cents, VDE, FFE): RAPT* 0.65 / 21.98 / 1.05 / 1.66; YINv* 0.91 / 12.95 / 1.05 / 1.90 (unoptimised YINvu FPE 8.38 cents); Praat* 1.41 / 21.94 / 0.81 / 2.13; STRAIGHTv* 1.25 / 17.22 / 1.05 / 2.21; SRH* 1.61 / 17.36 / 1.33 / 2.84; SSH* 1.91 / 19.43 / 1.39 / 3.16. GPE fell 2–4x from baritones to sopranos. YIN* FPE was 15 cents for baritones and 8.4 cents for sopranos. M2 gave lower FPE than M1 for all methods. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- [PAPER: Strömbergsson 2016] PTDB-TUG, default settings, all speakers (GPE % / FPE cents / VDE % / FFE %): Praat 2.09 / 33.83 / 4.96 / 7.05; RAPT (Snack) 4.67 / 44.95 / 7.86 / 12.53; YIN 1.39 / 31.85 / 25.47 / 26.86. Gender-adapted ranges (male 75–300 Hz, female 100–500 Hz) helped Praat (FFE 6.20) but not YIN. Female FFE was worse than male for Praat. — [Strömbergsson 2016](https://www.isca-archive.org/interspeech_2016/strombergsson16_interspeech.pdf)
- [PAPER: Jouvet & Laprie 2017] Clean PTDB-TUG FFE averaged 5.05% (Praat ACF, best) to 8.06% (SRPD) across 15 plotted implementations, with large speaker variation, and was usually worse for female speakers. At 10 dB SNR (average of five noises): RAPT-SPTK 8.5%, RAPT-Snack 8.6%, REAPER 8.9%, NDF 9.6%, Praat ACF 10.2%, YIN 10.6% FFE. Babble was the most harmful noise. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: Marttila & Reiss 2025] DSP-only RPA: pYIN 95.4% (MIR-1K) and 89.4% (MDB-stem-synth + PTDB-TUG test split); SWIPE 96.2% and 93.2%. Noise robustness on MIR-1K, RPA at clean / 5 / 0 / −5 / −10 dB: pYIN 95.4 / 95.3 / 95.1 / 93.7 / 85.8; SWIPE 96.2 / 93.9 / 91.2 / 85.6 / 75.2. — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)
- [PAPER: CREPE] Under additive noise, pYIN was almost unaffected by brown noise, attributed to YIN's robustness to low-frequency noise. CREPE led for pub and white noise. — [CREPE](https://arxiv.org/abs/1802.06182)

**Availability / licences (as far as verified)**
- [PAPER: pYIN] pYIN: open-source C++ Vamp library. — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- [PAPER: Harvest] Harvest/DIO: released in C++ (WORLD, github.com/mmorise/World) and Matlab. — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Harvest / Babacan] YIN: author's Matlab code (audition.ens.fr/adc/sw/yin.zip). — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- [PAPER: Jouvet & Laprie] REAPER: github.com/google/REAPER. SPTK (RAPT, SWIPE), Snack, Praat, Kaldi, ESTL and STRAIGHT are listed as toolkits. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- [PAPER: CREPE] CREPE: open-source Python module (github.com/marl/crepe). — [CREPE](https://arxiv.org/abs/1802.06182)

### Inferences
- [HYPOTHESIS] Reference-construction bias is real and must be controlled: RAPT-derived PTDB-TUG favours RAPT, YIN-derived references favoured YIN in its own paper, and Babacan used RAPT on EGG. ZYGOTE TUNE's headline numbers should therefore rest on (i) exact-truth synthetic sets and (ii) at least two EGG-referenced sets with different reference extractors.
- [HYPOTHESIS] 1% ≈ 17 cents, 5% ≈ 85 cents and 20% ≈ 316 cents, so the speech GPE threshold is far looser than musical tolerances. Report RPA at 50/25/10 cents and FPE in cents for a pitch corrector.

### Gaps
- Exact licence types (GPL, BSD, Apache, MIT, CC variants) of pYIN, WORLD, SPTK, Praat, REAPER, CREPE, PTDB-TUG, MIR-1K and vocadito were not verified. This matters for rule 19 (no dependencies incompatible with commercial distribution). Clean-room implementation from the papers is recommended over code reuse until licences are confirmed.
- MIR-1K (Hsu & Jang 2010) and iKala (Chan et al. 2015) dataset specifics, sizes and current availability were not verified. iKala's public availability is uncertain.
- No accuracy comparison specific to singing that includes Harvest, SWIPE′ and pYIN together under one protocol was found.

---

## 8. Implications for ZYGOTE TUNE: a deterministic multi-estimator consensus tracker (ZVIA-F0 proposal)

### Takeaway
Proposal [HYPOTHESIS, to be validated]: build a candidate-lattice tracker. Each hop collects multiple F0 candidates from complementary deterministic estimators: CMNDF with pYIN-style threshold prior, NCCF, a prime-harmonic sqrt-spectrum template, and IF refinement and scoring. Candidates are augmented with explicit {1/3, 1/2, 2, 3} octave hypotheses, scored by a documented weighted log-likelihood with context-dependent weights (SNR, reverberation, register), and decoded with a voiced/unvoiced candidate HMM. Three decoding modes are offered: causal (Live), fixed-lag (Live+) and offline (Studio). Outputs are F0, voicing probability and calibrated confidence, with latency declared to the host.

### Cited Findings (evidence each design choice rests on)
- Multi-candidate before smoothing beats single-estimate smoothing (pYIN recall 0.977–0.984 vs < 0.951). — [pYIN PDF](https://webspace.eecs.qmul.ac.uk/simond/pub/2014/MauchDixon-PYIN-ICASSP2014.pdf)
- Combining approaches is recommended because degradation differs by noise type and SNR. — [Jouvet & Laprie](https://new.eurasip.org/Proceedings/Eusipco/Eusipco2017/papers/1570342455.pdf)
- The spectral template (SWIPE) beats pYIN on clean data (96.1% vs 91.6% RPA on MDB-stem-synth), and pYIN degrades less at low SNR (85.8% vs 75.2% at −10 dB). — [arXiv 2507.11233](https://arxiv.org/html/2507.11233v1)
- IF-based STRAIGHT is the most reverberation-robust, and YIN the least. — [Babacan et al.](https://arxiv.org/abs/1912.12609)
- IF refinement with K = 6 harmonics and a reliability score works as a candidate filter (Harvest, best GER in its tests). — [Harvest](https://www.isca-archive.org/interspeech_2017/morise17b_interspeech.pdf)
- Latency floor is about $T_{max}$. YIN reaches $T_{max}+T$, and the rule of thumb is $2T_{max}$. — [YIN PDF](https://cagnazzo.wp.imt.fr/files/2013/05/2002_JASA_YIN.pdf); [Derrien](https://www.dafx14.fau.de/papers/dafx14_olivier_derrien_a_very_low_latency_pitch_.pdf)

### Inferences (the concrete design; all items [HYPOTHESIS])

**8.1 Front end**
- Analysis-only branch decimated to a fixed internal rate $f_a$ ∈ [16, 24] kHz by integer factors: 44.1→22.05 (÷2), 48→24 (÷2), 88.2/96 (÷4), 176.4/192 (÷8). Use a minimum-phase anti-alias filter in Live mode (low delay) and a linear-phase one in Studio. This keeps CPU constant across host rates and satisfies YIN's F0 < fs/4 condition for F0 ≤ 1.6 kHz. The decimator delay is added to the declared latency.
- DC/rumble high-pass (~40–50 Hz). A mild low-pass (~1–2 kHz) for the time-domain branch only, to reduce formant-driven too-high dips; the spectral branch uses the full band up to about 5 kHz.
- Noise floor and SNR tracker (energy-CDF heuristic as in Jouvet & Laprie) plus a reverberation/aperiodicity index (decay of d′ minima after offsets) as context features.

**8.2 Candidate generation (per hop; hop ≈ 1.5–3 ms at $f_a$)**
- E1, CMNDF (YIN steps 2–5) via recursive energy terms and an FFT cross term. Keep all local minima below 1.0 and give them pYIN Stage-1 probabilities under a Beta threshold prior (α = 2 to match the stated means; verify). Keep the top 3. Optionally use the time-varying-amplitude model (YIN Eq. 12) on onsets and crescendos.
- E2, NCCF peaks (normalised cross-correlation, RAPT-style): top 3 with peak heights. These have different too-high/too-low tendencies from the comb estimator.
- E3, prime-harmonic template on $|X|^{1/2}$ (SWIPE′ principle) evaluated on a log-frequency candidate grid at 10–20 cents. Studio windows use ≈ 8/f. Live windows use ≈ 4/f, or E3 is evaluated only above 150–200 Hz and otherwise acts as a slower octave arbiter. Top 3.
- Octave augmentation: for the best two candidates add {f/3, f/2, 2f, 3f} inside the soft range, then deduplicate within 25 cents. That gives about 10–15 candidates.
- E4, IF refinement of every surviving candidate (Harvest Eq. 4 style, K = 6, Blackman window ≈ 3/f). It returns refined $\hat f$ and reliability $r$ (Harvest-like). This is the precision stage and the main reverberation-robust evidence.

**8.3 Per-candidate score (documented, deterministic)**
$$\ell(c)=w_1\,\phi_1\!\big(d'(\tau_c)\big)+w_2\,\phi_2\!\big(\rho(\tau_c)\big)+w_3\,\phi_3\!\big(S'(f_c)\big)+w_4\,\phi_4(r_c)+w_5\,\Omega(c)+\log\pi_{voice}(f_c)$$
- $\phi_1(d')=-d'/s_1$ (aperiodicity; YIN: d′ ∝ aperiodic/total power); $\phi_2(\rho)=\log\frac{1+\rho}{2}$ (NCCF); $\phi_3(S')=(S'-1)/s_3$ (template score in [−1, 1]); $\phi_4(r)=\log(\min(r,r_{max})/r_{max})$.
- $\Omega(c)$, the octave-consistency term:
  - (i) Smallest-period rule: if the dip at $\tau_c/2$ (i.e. 2f) is within ε of the dip at $\tau_c$, penalise $c$ (YIN step-4 logic).
  - (ii) Sub-octave test: $A_{odd}/A_{even}$ of $|X(kf_c)|^{1/2}$ for k ≤ K. A very low odd/even ratio means $f_c$ is probably half the true F0.
  - (iii) Super-octave test: energy at $(k+\tfrac12)f_c$ relative to $kf_c$. Substantial half-harmonic energy suggests $f_c/2$, or subharmonic phonation (fry/growl). The latter is flagged as ambiguous and resolved by continuity, never forced.
  - (iv) Ratio-3 tests.
- $\pi_{voice}$: a soft raised-cosine prior over the selected voice-type range, not hard limits.
- Context-dependent weights $w_e(\text{SNR}, \text{reverb}, f)$. Raise $w_3$ in clean conditions. Raise $w_1$ at low SNR and with low-frequency noise. Raise $w_4$ under reverberation. Add an agreement bonus when ≥ 2 independent estimators support $c$ within ±30 cents. Constants are tuned by grid search on a development split (as Harvest tuned on DB1), then frozen and published. There are no learned models, consistent with rule 14.

**8.4 Decoder (candidate lattice + voicing states)**
- States per hop: candidates (≈ 10–15) plus one unvoiced state. This costs O(15²) per hop, far cheaper than a 10-cent grid. A grid fallback exists: about 640 bins for 40–1600 Hz × 2 voicing states with sparse transitions.
- Transition cost:
  $$-\log P(j\mid i)=\lambda_s\,\psi\!\Big(\tfrac{|c_j-\hat c_j^{pred}|}{\Delta t}\Big)+\lambda_{oct}\,\mathbb{1}\big[\,|c_j-c_i|\approx1200k\pm60\,\big]+\lambda_v\,\mathbb{1}[v_j\neq v_i]$$
  - $\hat c^{pred}$ is a linear extrapolation (Harvest's $2f_0(N-1)-f_0(N-2)$ idea), so glides and vibrato are free.
  - ψ is Huber-like: quadratic inside a vibrato/glide band, linear outside, so legato note jumps stay possible.
  - Voicing-switch hazard is specified per second (default ≈ 1.7 s⁻¹, equivalent to pYIN's 0.01 per 5.8 ms) and converted to per-hop probability $1-e^{-\text{rate}\,\Delta t}$.
- Modes:
  - Live, causal: max-product forward pass with the current argmax. Octave switches need M consecutive supporting hops (hysteresis); this delays only octave changes.
  - Live+: fixed-lag traceback with L ∈ {5, 10, 20} ms; added latency L.
  - Studio: full Viterbi plus bidirectional voiced-region expansion (Harvest-like ±18%, ≤ 100 ms) plus zero-phase smoothing with cutoff ≥ 20–30 Hz, so vibrato (≈ 4–8 Hz) is preserved and never flattened (user rule 8).
- Declared latency = decimator delay + window look-ahead (estimate time-stamped at window centre) + L + (shifter latency, researched elsewhere). It is reported via JUCE `setLatencySamples` and shown in the UI (user rule 13).

**8.5 Window sizes per voice range**
- Presets set $f_{min}$ and therefore $T_{max}$: Bass 55 Hz (18.2 ms), Baritone 73.4 Hz (13.6 ms), Tenor 98 Hz (10.2 ms), Alto/Countertenor 130.8 Hz (7.6 ms), Soprano 174.6 Hz (5.7 ms), Wide 40 Hz (25 ms).
- Live CMNDF uses W = $T_{max}$ (YIN minimum for stability) with early termination ($T_{max}+T$). Studio uses W = 2$T_{max}$ for stability.
- After lock-in, switch to pitch-adaptive integration W ≈ 1.5–2 × current period to follow vibrato and glides (YIN: glide error grows as W³).
- Optional research item: a "fast-attack" high-resolution estimator (ESPRIT/EDS, Derrien) only at onsets of low presets, if CPU allows.

**8.6 Voicing and confidence**
- $p_v$ comes from the decoder's posterior mass on voiced states. Observations combine d′ minimum, NCCF peak, S′ max, IF reliability, energy above the noise floor, and a sibilance veto (ZCR / high-band ratio).
- Hysteresis (two thresholds), minimum voiced run (≈ 20–30 ms for correction gating; Harvest prunes at 6 ms for analysis), and gap bridging below ≈ 9 ms (Harvest).
- Confidence $C\in[0,1]$ = monotone mapping of: decoder posterior margin (best vs second-best path), estimator agreement (entropy over estimators' top candidates), d′, and SNR. Calibrate it once on exact-truth synthetic plus annotated sets with isotonic binning into a fixed 32-entry lookup table. The target is that frames with C ≈ p are within 50 cents of truth with frequency p. Freeze and document the table.
- C drives correction depth and the "hold last reliable pitch" behaviour (user rules 5, 6 and 9: no correction of unvoiced or uncertain frames, no consonant damage).

**8.7 Benchmark protocol (reproducible; gate for any superiority claim, per user rule 16)**
- Datasets:
  - Exact-truth synthetic: MDB-stem-synth vocal stems and RWC-synth.
  - An in-house generator: glottal-source + formant-filter singing with controlled vibrato (rate and extent), glides, jitter/shimmer, breathiness, fry, missing fundamental and amplitude ramps, rendered at 44.1/48/96/192 kHz.
  - EGG/laryngograph: PTDB-TUG, Keele, Bagshaw-FDA, and LYRICS if obtainable.
  - Manually annotated singing: MIR-1K, vocadito, the Molina set.
- Degradations: NOISEX-92 babble/factory/pink/white at 20…−5 dB via FaNT (Jouvet protocol); image-method RIRs with T60 100–500 ms (Babacan protocol); Audio Degradation Toolbox presets (pYIN/CREPE protocol).
- Metrics:
  - mir_eval RPA/RCA at 50/25/10 cents, VR, VFA, OA.
  - GPE (20% and 1 semitone), FPE (cents), VDE, FFE.
  - Octave-error rate by ratio class (1/3, 1/2, 2, 3).
  - Latency: Derrien's algorithmic-delay definition, measured on synthetic onsets per preset and note. Report both offset-aligned (Jouvet grid search) and unaligned scores, since a real-time tool must not hide constant delay.
  - Accuracy vs fixed lag L ∈ {0, 2.9, 5.8, 11.6, 23.2, 46.4, 92.8 ms, offline}. This is the missing curve in the literature.
  - Calibration: reliability diagram and expected calibration error.
  - CPU per channel per host rate.
  - Note metrics COnPOff/COnP/COn plus split/merge/spurious/non-detected (Molina toolbox), read against the vocadito human ceiling.
- Baselines, all with published parameters:
  - YIN (author code).
  - pYIN (Vamp or librosa).
  - SWIPE (SPTK with a 2 kHz upper limit, plus a mel-sampled variant).
  - RAPT (SPTK/Snack) and REAPER.
  - Praat ACF.
  - Harvest and DIO (WORLD).
  - CREPE as a non-shipped neural reference.
- Statistics: per-track scores, paired Wilcoxon tests, bootstrap 95% CIs. All configs and scripts go in the repository so a DSP engineer can reproduce every number.

### Gaps
- Every constant above ($s_1$, $s_3$, λ's, weights, κ thresholds, hysteresis M, window multipliers) is a proposal. None comes from a published singing benchmark, and all must be fixed on a development split and then frozen before test-set evaluation.
- The causal-versus-fixed-lag accuracy trade-off is unquantified in the literature and must be measured.
- Whether the four-estimator fusion actually beats pYIN or SWIPE alone on singing is unproven. It is the central hypothesis the benchmark must test (rule 16).
