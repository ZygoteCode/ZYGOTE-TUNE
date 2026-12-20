# Real-time vocal pitch correctors (state as of December 2026): documented design, controls, behaviour and reviewed weaknesses

Label legend used throughout: **[VENDOR DOC]** = manual, help page, product page or blog written by the vendor (marketing claims are flagged as such); **[REVIEW: outlet]** = magazine review; **[PRESS: outlet]** = news coverage that relays vendor launch claims (not independent testing); **[ESTABLISHED]** = general, uncontroversial technical knowledge; **[HYPOTHESIS]** = my speculation, kept minimal. "(excerpt)" means the fact comes from a search-result excerpt of the cited page because the page itself refused automated fetching (HTTP 403/401); treat these as slightly less certain. Antares help-centre articles, the Antares Pro 11 manual, soundtoys.com, Slate's support site and UA's help site all refused fetching, so some Pro 11-specific numbers could not be verified (see the Gaps sections).

---

## 1. Which real-time correctors are current in late 2026, and how do their architectures and usage philosophies differ?

### Takeaway
The market leader, Antares, rebuilt its range in 2025–2026: three paid editions (AutoTune 2026 for everyday correction, AutoTune Pro 11 for graph editing, harmony and ARA, AutoTune Advanced for flagship real-time correction with a vibrato-preserving engine) plus a free, limited AutoTune Go for FL Studio. Competitors split into two groups. MetaTune, Waves Tune Real-Time and Xpitch are dedicated automatic tuners. Nectar, Graillon, MAutoPitch, GSnap, Little AlterBoy and the DAW-bundled tuners have simpler correction. They all share one core model: track F0 continuously, pick the nearest allowed scale note, and glide toward it at a user-set speed, on monophonic input only.

### Cited Findings
- **Shared core principle (Antares):** Auto-Tune continuously tracks the input pitch and compares it with a user-defined scale. The nearest scale tone is continuously identified. No correction happens if the input already matches; otherwise pitch is moved toward the target. [VENDOR DOC] — [Antares-authored Auto-Tune Realtime Advanced manual (UAD)](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **Shared core principle (Waves):** Tune Real-Time detects the pitch, works out what the target should be, and corrects to the nearest *legal* note. Waves states that it cannot predict a vocalist's intentions without knowing about the music. [VENDOR DOC] — [Waves Tune Real-Time user guide (manuals.plus mirror of the official guide, published 4 Sep 2021)](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)
- **Antares restructuring, part 1:** AutoTune 2026 was announced on 21 Oct 2025 as a $300 perpetual product with an optimised algorithm (claimed 35% more efficient at 48 kHz, up to 2.3x faster at high sample rates). It **discontinued AutoTune Artist ($349) and AutoTune Access ($49)**. EFX+ ($199) was described as the cheapest remaining option and Pro as the premium tier ($459). Unlimited subscription: $24.99/month or $249.99/year. [PRESS: MusicRadar] — [MusicRadar, 21 Oct 2025](https://www.musicradar.com/music-tech/weve-taken-what-artists-love-about-autotune-and-rebuilt-it-for-a-new-generation-of-creators-antares-announces-autotune-2026-and-discontinues-artist-and-access-editions)
- **Antares restructuring, part 2:** AutoTune Advanced launched on 24 Sep 2026 as the new flagship of the *automatic* correction line. It is described as a ground-up rebuild of the Auto-Mode algorithm, built around a patent-pending vibrato detection and preservation engine called **DVA**. It sits above Pro 11 (which keeps Graph Mode and harmony generation) and AutoTune (2026). [PRESS: Music Business Worldwide] — [MBW, 28 Sep 2026](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
- **Current lineup on Antares' own page:** AutoTune Advanced (DVA, Live low-latency mode, live monitoring under 1 ms), AutoTune Pro 11 (Graph Mode, harmony generation, ARA2 in Logic, Studio One and Cubase/Nuendo), AutoTune (2026) (rebuilt, streamlined, CPU-friendly), AutoKey 2, and the Unlimited subscription (3 AutoTune editions plus AutoKey). [VENDOR DOC] — [antarestech.com/products/auto-tune](https://www.antarestech.com/products/auto-tune)
- **AutoTune Go:** a free FL Cloud plug-in for FL Studio 2025 or later. It has a reduced feature set and acts as an upsell path to AutoTune 2026. [VENDOR DOC] — [AutoTune Go User Guide (Antares help-centre attachment)](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932)
- **Legacy editions:** Antares says legacy versions stay downloadable for Unlimited subscribers. [VENDOR DOC] (excerpt) — [Antares help article 42856008091028](https://help.antarestech.com/hc/en-us/articles/42856008091028)
- **EFX+ status is contradictory.** Retailers list EFX+ as discontinued or not orderable ([BAX Shop](https://bax-shop.co.uk/effect-plugins/antares-auto-tune-efx-pitch-correction-download), [Vintage King](https://vintageking.com/products/antares-auto-tune-efx); excerpts), while MusicRadar (Oct 2025) still lists it at $199. EFX+ does not appear on Antares' current lineup page ([antarestech.com](https://www.antarestech.com/products/auto-tune)).
- **Slate Digital MetaTune** (reviewed Dec 2021, v0.0.1.20 build) is a real-time automatic tuner built on four main controls (Speed, Amount, Sustain, Note Stabilizer), plus Doubler, Groups and heat-map displays. It is sold for $199 or through the All Access Pass. [REVIEW: Sound On Sound] — [SOS, Dec 2021](https://www.soundonsound.com/reviews/slate-digital-metatune); controls listed in [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **Waves Tune Real-Time** (reviewed March 2017, $199) is a live-oriented tuner. It is compatible with SoundGrid and eMotion mixers and works with any console via MultiRack SoundGrid. It has no manual graph editing. [VENDOR DOC] [Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf); [REVIEW: SOS](https://www.soundonsound.com/reviews/waves-tune-real-time)
- **Nuro Audio Xpitch** is built on what Nuro calls a "Total Pitch Control" algorithm. It has Realtime and HQ modes, Quantum Key scale building, ±24-semitone pitch shift and Groups, and is sold as a lifetime licence. [VENDOR DOC] — [nuroaudio.com/pages/xpitch](https://nuroaudio.com/pages/xpitch). KVR lists version 1.5.1 (excerpt) — [KVR](https://www.kvraudio.com/product/xpitch-by-nuro-audio)
- **Xpitch Pro** (reported 18 Nov 2026) is a 4-plugin suite: Xpitch Pro with a graphical note editor, Xpitch Realtime, Xpitch Harmony and Xpitch Shift. Price $179.99 intro, then $199.99. [PRESS: The Beat Community] — [thebeatcommunity.com, 18 Nov 2026](https://thebeatcommunity.com/2026/11/18/nuro-audio-release-xpitch-pro/)
- **iZotope Nectar 4:** pitch correction is one module of a vocal suite. It is available as a mini-module, or as a component plug-in in Nectar 4 Advanced. Per-note editing is delegated to the bundled Melodyne 5 Essential. [VENDOR DOC] — [Nectar 4 Pitch docs](https://docs.izotope.com/nectar4/en/pitch/index.html)
- **Auburn Sounds Graillon 3** (introduced 1 Oct 2024; guide v3.2.0) is a vocal multi-effect: pitch correction, pitch shift, formant shift, bitcrusher, Pitch-Tracking Modulation, compressor, gate, preamp, chorus and doubler. It has three pitch engines. A Free edition exists, and the Full edition costs $29. [VENDOR DOC] — [Graillon product page](https://www.auburnsounds.com/products/Graillon.html); [Graillon 3 User's Guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)
- **MeldaProduction MAutoPitch** is a free automatic tuning plug-in for vocals and other monophonic instruments, with formant shift and stereo expansion. [VENDOR DOC] — [meldaproduction.com/MAutoPitch](https://www.meldaproduction.com/MAutoPitch)
- **GVST GSnap** is a free VST pitch corrector with Fixed (scale) and MIDI modes. [VENDOR DOC] — [gvst.uk/Downloads/GSnap](https://gvst.uk/Downloads/GSnap)
- **Soundtoys Little AlterBoy** is a pitch and formant manipulator with Quantize (nearest chromatic semitone as fast as possible), Robot (locks to one note, playable by MIDI) and Transpose modes. [REVIEW: Produce Like A Pro] — [producelikeapro.com](https://producelikeapro.com/blog/little-alterboy-review/)
- **DAW-bundled real-time tuners:**
  - Logic Pitch Correction (Response, Detune, Root/Scale, note exclusion and bypass, Ref. Pitch) — [Apple Logic Effects guide](https://help.apple.com/logicpro-effects/mac/10.1/en.lproj/lgcef2835c07.html)
  - Cubase Pitch Correct (Speed, Tolerance, Transpose, Formant Shift) — [Steinberg Pitch Correct, Cubase 13](https://www.steinberg.help/r/cubase-pro/cubaseplugref/13.0/en/_shared/topics/plug_ref/pitch_correct_r.html) (excerpt)
  - FL Studio Pitcher (Correction Speed, Gender/Formant, MIDI and harmonise modes) — [Image-Line Pitcher manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm)
- **Newtone** is Image-Line's *offline* pitch and time editor (developed under the name "Diva"), so it is not a real-time corrector. PitchHiker is Image-Line's separate real-time plug-in and was not researched. [VENDOR DOC] (excerpt) — [Image-Line Newtone manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Newtone.htm)

### Inferences
- The three real-time architectures that matter as benchmarks are Antares Auto-Mode (scale-snapping with Retune Speed plus modifiers), Waves (separate sustain Speed and Note Transition, plus explicit tolerance hysteresis) and MetaTune (speed adapted to note length, plus a note-stabiliser that needs lookahead). The others are variants of these.
- In late 2026 Antares is moving its differentiation to *vibrato intelligence* (DVA) and *latency* (under 1 ms Live mode). ZYGOTE TUNE has to compete on those two axes explicitly.

### Gaps
- No vendor statement was found on whether Auto-Tune Hybrid is still sold. Its manual exists only on Scribd, which was inaccessible. Hybrid's DSP was not researched.
- Hardware and mobile real-time tuners (TC-Helicon, Boss, Roland, the AutoKey mobile app) were not researched in depth.

---

## 2. Antares AutoTune family — what is documented for each of the 18 aspects?

### Takeaway
Antares documents *what* each control is for, but almost never *how* it is defined mathematically. Retune Speed is "milliseconds" with no stated meaning (time to reach the target, or time constant?), and Antares' own guidance bands conflict across its pages. Humanize, Flex-Tune and Natural Vibrato are unitless and have no ranges in the documents I could access. Latency is mode-dependent and partly uncompensated. Cheaper editions remove formant, throat and transpose controls. The 2026 flagship (Advanced) adds a vibrato-preserving engine and a Live mode under 1 ms, but no independent hands-on review was found.

### Cited Findings

#### 2a. Shared Auto-mode definitions (Antares-authored manuals for Auto-Tune Artist and for Auto-Tune Realtime Advanced on UAD, which contain the same text)
Sources: [Auto-Tune Realtime Advanced manual (UAD, written by Antares)](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf); [Auto-Tune Artist manual (mirror)](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf). All items below are [VENDOR DOC].
- **(1) Philosophy / intended input:** Intended for a well-isolated, monophonic source (one voice, or one instrument playing one pitch at a time). Not for multiple voices or instruments on one track, or chordal instruments. Noise or extreme breathiness can cause tracking errors, which Antares says can often be fixed with Tracking. — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(2) Modes:**
  - *Basic/Advanced views.* Hiding the Advanced view does not disable its settings.
  - *Classic Mode* restores the "Auto-Tune 5 sound": slightly brighter, with a more pronounced attack and transition between notes at fast Retune Speeds.
  - In Realtime Advanced, Flex-Tune is disabled in Classic. In Artist, Classic disables Formant, Throat Length, Transpose and Flex-Tune.
  - Sources: [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf); [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)
- **(3) Pitch detection:**
  - *Input Type* selects among algorithms optimised for different audio: Soprano, Alto/Tenor, Low Male, Instrument. Choose the best match for accurate detection and correction.
  - *Tracking* sets how much waveform variation is still treated as periodic. Default is 50. Raise it (more relaxed) for noisy or breathy signals; lower it (choosier) if you hear clicks or pops.
  - Sources: [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf); [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)
  - **Octave handling is not documented** beyond Input Type.
- **(4) Retune Speed:**
  - Defined only as how rapidly correction is applied, in milliseconds.
  - Zero gives immediate pitch changes and completely suppresses vibrato and pitch deviations.
  - 10–50 is typical for natural correction. Larger values let through more vibrato and expressive gestures but correct more slowly.
  - For the "Auto-Tune Effect", Antares recommends Retune Speed 0 and Flex-Tune 0. If that is too hard, try 2–3 or a little slower for slight pitch variation and less instant transitions.
  - **No full range is given, and the manuals do not say whether the value is time-to-target or a time constant.** — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(5) Note transitions:** There is no separate transition control in Auto mode. Transitions follow from Retune Speed, Classic/Modern and the scale. Removing scale notes makes jumps between distant notes sharper. — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(6) Humanize:**
  - Purpose: performances that mix short and long notes. Short notes need a fast Retune Speed, which makes sustained notes sound static.
  - Humanize applies a *slower* Retune Speed only during the sustained portion of longer notes.
  - Workflow: set Humanize to 0, tune Retune Speed on the shortest problem notes, then raise Humanize until sustained notes sound natural.
  - **The "long note" threshold, units and range are not documented.** — [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)
- **(7) Flex-Tune:**
  - At 0, every note is always pulled toward a scale note. When engaged, correction is applied only as the performer approaches the target. Higher values shrink the correction area around each scale note.
  - The tutorial says that at 10 the correction range is still wide (each triad note snaps as the sweep enters its range, then glides uncorrected to the next). At 55 the range is narrow.
  - **It is not defined in cents, and no range is stated.** — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(8) Vibrato:**
  - *Natural Vibrato* increases or reduces existing vibrato. The tutorial uses +12 and −12 (units not stated). It stays active even when all scale notes are bypassed, so it works independently of correction.
  - *Targeting Ignores Vibrato* stops wide vibrato that approaches neighbouring notes from flipping the target. In the tutorial, a sustained G with wide vibrato at Retune 24 and Low Male otherwise gets pulled toward G#/F#.
  - *Create Vibrato* parameters:
    - Shape: None, Sine, Square, Sawtooth
    - Rate (Hz)
    - Onset Delay (ms from note start)
    - Onset Rate (ms to reach full amount)
    - Variation (random note-to-note variation of Rate and Amount)
    - Pitch Amount (cents)
    - Amplitude Amount
    - Formant Amount
  - **No numeric ranges for any of these.** — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(9) Formant / throat:**
  - The Formant button corrects formants so large shifts avoid a chipmunk-like effect.
  - Throat uses Antares' *throat modelling*: the voice passes through a physical model of the human vocal tract, and the control sets the modelled throat length. It works only with Formant on.
  - Transpose: ±1 octave in semitone steps (Artist).
  - **No Throat Length numeric range is given in the extracted text.** — [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)
- **(10–11) Latency, live vs quality:** The *Use Low Latency* preference minimises processing delay for live monitoring. Turning it off gives the highest-quality processing. **No figures are given.** — [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)
- **(12) Key and scale:**
  - Key plus Scale. Chromatic snaps to the nearest 12-TET note.
  - Auto-Key sends key and scale when "Enable Auto-Key Key/Scale Detection" is on.
  - The Edit Scale Display lets you set each note to Bypass or Remove. Each scale remembers its own edits. A Cents row shows each note's interval from the root. Buttons: Set Major/Minor (from scales with more than 7 notes), Set All, Bypass All, Remove All.
  - The keyboard sets On/Bypass/Remove *per octave* and works only for 12-note scales. Latch or Momentary modes let you "play" notes live.
  - Scale list:
    - Major, Minor, Chromatic
    - Historical: Ling Lun, Scholar's Lute, Greek Diatonic/Chromatic/Enharmonic, Pythagorean, Just major/minor, Werckmeister III, Vallotti & Young, Barnes-Bach
    - Non-Western: Indian (22-tone), Slendro, Pelog, Arabic 1 (17-tone), Arabic 2
    - Experimental: 19/24/31/53-TET, Partch 43, Carlos Alpha (78.0-cent steps), Carlos Beta (63.8), Carlos Gamma (35.1), Harmonic
  - Source: [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(14) MIDI:**
  - *Target Notes* tunes to whatever MIDI notes are held. If no notes are held, audio passes through **untuned**.
  - *Learn Scale* clears the scale and re-enables notes from incoming MIDI.
  - *All Octaves* switches MIDI between all-octave and played-octave behaviour.
  - Parameters can be assigned to MIDI CC. — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(15) Stabilisation:** Tracking (periodicity tolerance), Targeting Ignores Vibrato, and scale editing. There is **no explicit note-hysteresis or minimum-duration control** in Auto mode. — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **Other:**
  - Detune shifts the reference pitch by −100 to +100 cents from A=440.
  - Stereo: *Select Pitch Reference* analyses one chosen channel and corrects both channels phase-coherently. Both channels must carry the same source.
  - Source: [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **(17) UI:**
  - A Pitch Display shows the *output* note. The *detected* note is highlighted in blue on the keyboard.
  - A Pitch Change Meter shows correction in cents (e.g. −50 = input 50 cents sharp, being lowered).
  - A Hold function freezes the displays. — [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)

#### 2b. Auto-Tune Pro lineage (Pro 2018 → Pro X 2022/23 → Pro 11 2024)
- **Pro (Oct 2018):**
  - Auto mode Basic view has four knobs (Retune Speed, Flex-Tune, Humanize, Natural Vibrato). The Advanced view adds seven rotary controls for artificial vibrato plus per-note scale editing.
  - Graph mode offers Line and Note tools, freehand curves, time editing, and Retune Speed per selected area.
  - Classic mode locks irrelevant controls.
  - Auto-Key is a separate plug-in with "Send to Auto-Tune".
  - Cons at the time: ARA only in Studio One, and Auto-Key can need a long playback before it finds the key.
  - Source: [REVIEW: SOS, Oct 2018](https://www.soundonsound.com/reviews/antares-auto-tune-pro)
- **Pro X (v10.0.0, reviewed Mar 2023):**
  - Graph-mode Correction Objects (Notes, Curves, Lines) can be mixed, and an object type can be auto-created after tracking.
  - Auto-mode Advanced tab toggles between Vibrato and Scale. Classic (Auto-Tune 5) and Modern styles both exist.
  - A low-latency configuration exists, but no figures are given.
  - New: Mix knob, undo/redo, Multiview, and *Input Type Learn*, which uses **machine learning** to suggest settings.
  - Cons: price; Graph mode is less clearly best-in-class next to polyphonic Melodyne.
  - Source: [REVIEW: SOS, Mar 2023](https://www.soundonsound.com/reviews/antares-auto-tune-pro-x)
- **Low Latency default:** Low Latency mode is off by default when Pro X and EFX+ 10 are first instantiated, and a bug in Pro X 10.6.0 affected the toggle. [VENDOR DOC] (excerpt) — [Antares help: Low Latency Mode Not Working](https://help.antarestech.com/hc/en-us/articles/47201781644948-Low-Latency-Mode-Not-Working)
- **Pro 11 (reviewed June 2024):**
  - *Harmony Player* in Auto mode gives up to 4 real-time harmony voices, each with interval, formant, pan and level. Triggers respond to MIDI CC, **not MIDI notes**, and work only with chromatic, major or minor scales.
  - ARA2 lets you edit in Graph without first playing the audio through.
  - New: Conform To Scale for Transpose; Graph-mode key modifiers for per-object Retune Speed (R), Vibrato (V) and Formant (F); a larger labelled GUI.
  - **MIDI Learn was not available in the VST3 version** during testing.
  - Harmonies auditioned solo showed occasional artefacts. The reviewer called the update evolutionary.
  - Price: perpetual £450/$459, including 6 months of Unlimited.
  - Source: [REVIEW: SOS, June 2024](https://www.soundonsound.com/reviews/antares-auto-tune-pro-11)
- **Pro 11 (MusicRadar, 29 Jul 2024):**
  - The default chromatic Auto mode retune speed is too fast for the reviewer.
  - Graph mode needs audio rendered into the plug-in first unless ARA is used. ARA in Logic needed Rosetta at the time.
  - Price listed as £315/€359/$329, which conflicts with SOS's $459 and may be a promotion.
  - Source: [REVIEW: MusicRadar](https://musicradar.com/reviews/antares-auto-tune-pro-11-review)
- **Pro 11.x release notes** mention fixes to restoring Retune Speed and Humanize settings in saved sessions. [VENDOR DOC] (excerpt) — [Auto-Tune Pro 11 Release Notes](https://help.antarestech.com/hc/en-us/articles/41117430548628-Auto-Tune-Pro-11-Release-Notes)

#### 2c. AutoTune 2026 (replaces Artist and Access; released Oct 2025)
- **Modes and controls:**
  - Modern mode (more natural) and Classic mode (the older Auto-Tune 5 algorithm).
  - Main controls: Speed, Humanize, Flex Tune. Flex Tune exists **only in Modern** mode.
  - A redesigned correction meter shows Flex Tune's effect with coloured brackets.
  - Voice type is manual or auto-detected. AutoKey is included.
  - Source: [REVIEW: SOS, Jan 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
- **Measured latency:** the highest-quality setting adds **58 ms**. Low-latency mode in Cubase measured **2.3 ms (Modern)** and **0.8 ms (Classic)**. [REVIEW: SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)
- **Vendor latency claim is internally inconsistent:** Low Latency mode is given as a core latency of **2.5 ms**, and also as **175 samples at 44.1 kHz**, which is about 3.97 ms. Round-trip latency depends on host and buffer. 32–64-sample buffers are recommended live. Classic is described as 0 ms Retune Speed and Modern as 15–50 ms, while the FAQ on the same page says 3–7 ms for hard tune and 20–45 ms for transparent. [VENDOR DOC] — [Antares blog: live performance with AutoTune 2026](https://www.antarestech.com/blog/real-time-pitch-correction-for-live-performance-with-autotune-2026)
- **Another Antares page gives different bands:** 0–5 ms robotic, 10–20 ms noticeable but musical, 40–80 ms natural. It says Classic **disables Flex Tune and Humanize**. Humanize is described as leaving quick passing notes natural while correcting sustained pitches. Vocal Range options are Soprano, Alto/Tenor, Baritone/Bass, plus Auto Detect. [VENDOR DOC] — [Antares blog: getting started with AutoTune 2026](https://www.antarestech.com/blog/tutorial-getting-started-with-autotune-2026)
- **Known bug:** Logic Pro reported incorrect latency numbers for AutoTune 2026. Antares says correct HQ and Low Latency numbers are reported while Input Monitoring is enabled. [VENDOR DOC] (excerpt) — [Antares help 47422439594132](https://help.antarestech.com/hc/en-us/articles/47422439594132-Incorrect-Latency-Numbers-Reported-in-AutoTune-2026)
- **UAD figures for Auto-Tune Realtime:** Classic adds **1–2 ms (≈50–100 samples at 44.1 kHz)** and Modern **4–7 ms (≈175–300 samples)**. UA says this latency is **not** handled by DAW or Console delay compensation because it **changes with settings**. [VENDOR DOC: Universal Audio] (excerpt) — [UA help: Considerations with Auto-Tune](https://help.uaudio.com/hc/en-us/articles/43460658366612)
- **Review criticisms:** AutoTune 2026 lacks Artist's Transpose and Throat/Formant controls and some of its unusual scales. Price may deter buyers. In a blind test it was hard to tell apart from Artist, while using less CPU. [REVIEW: SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)

#### 2d. AutoTune Advanced (launched 24 Sep 2026)
- **DVA:** patent-pending vibrato detection and preservation. It leaves the singer's vibrato uncorrected at transparent *and* hard-tuned settings, claimed even at the fastest retune settings, and has a real-time visualiser. **The detection method is not disclosed.** [PRESS: Production Expert (partner content)](https://www.production-expert.com/production-expert-1/antares-autotune-advanced-new-pitch-correction-plugin-with-vibrato-engine); [PRESS: MBW](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
- **Vibrato FX:** adds vibrato with sine, square, saw or triangle shapes, plus rate and cut/boost controls. A retailer lists the DVA visualiser with keep/cut/boost controls (excerpt: [Andertons](https://www.andertons.co.uk/antares-autotune-advanced-esd/)). Production Expert describes a DVA "Preserve" button, cut/boost of recorded vibrato, and Transpose and Formant linked across ±12 semitones. **No units or ranges.** [PRESS: Production Expert, partner](https://www.production-expert.com/production-expert-1/3-ways-to-control-vocal-vibrato-in-autotune-advanced)
- **Modes:** Live (monitoring), Low Latency (tracking), High Quality (mix), plus Classic/Modern. Live mode is claimed to stay **under 1 ms at every supported rate from 44.1 to 192 kHz**, with **0.84 ms at 44.1 kHz** cited. Buffer size and host are not stated. [PRESS: MBW](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/); [VENDOR DOC: Antares tutorial](https://www.antarestech.com/blog/tutorial-getting-started-with-autotune-2026)
- **Other features:** updated Formant Designer, redesigned custom-scale workflow, a 78-note Visual Keyboard for per-note behaviour, *MIDI Perform* (maps the tuning controls and Vibrato FX to a MIDI controller) and AutoKey 2 compatibility. **No Graph Mode** (that stays in Pro 11). Perpetual licence $450. [PRESS: Production Expert](https://www.production-expert.com/production-expert-1/antares-autotune-advanced-new-pitch-correction-plugin-with-vibrato-engine)
- **Evidence status:** Coverage found is launch material or partner content. No long-term hands-on test of DVA against rivals was found. Gearnews notes the price will keep it out of reach for many. (excerpt) — [Gearnews](https://www.gearnews.com/antares-autotune-advanced-studio/)

#### 2e. AutoTune Go (free with FL Studio 2025 or later)
- **Vocal Range** (formerly Input Type): voices Soprano, Alto/Tenor, Baritone/Bass (formerly "Low Male"); instruments High/Mid (formerly "Instrument") and Bass. Auto Detect is available.
- **Retune Speed** is limited to **4 notches: 3, 20, 100, 400 ms**. Full AutoTune 2026 allows free adjustment down to 0 ms.
- Classic algorithm only, Low Latency mode only, and only Chromatic/Major/Minor. Undo up to 99 steps.
- Upgrading to AutoTune 2026 unlocks:
  - Modern mode
  - HQ mode, described as more transparent Formant Correction for larger corrections, Modern only
  - adjustable Pitch Tracking, from relaxed (noisy/breathy) to precise (clean studio)
  - Humanize, Flex Tune, Detune, the extra scales (Harmonic Minor, Melodic Minor, Pentatonic, Dorian, Lydian, …), custom scales, and AutoKey compatibility
- Source: [VENDOR DOC] [AutoTune Go User Guide](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932)

#### 2f. EFX+ (status unclear), AutoKey
- **EFX+ (reviewed Sep 2019, $199):**
  - Voice type, user scale, Retune Speed and Humanize.
  - *Auto-Motion* melodic patterns, with Momentary/Toggle/Auto triggers and Hard/Soft/Legato correction.
  - Multi-FX rack: Pitch and Throat, Duet, Vocode, Tube Amp, Mutate, high-pass EQ.
  - Low-latency mode trades a little quality.
  - Cons: you cannot create your own patterns; effect slots come from templates only; Vocode has no MIDI control; needs a monophonic source.
  - Source: [REVIEW: SOS, Sep 2019](https://www.soundonsound.com/reviews/antares-auto-tune-efx)
- **AutoKey 2** finds key, scale and tempo and sends them to AutoTune in one click ([VENDOR DOC: Antares lineup](https://www.antarestech.com/products/auto-tune)), syncing all instances in a session ([VENDOR DOC: Antares tutorial](https://www.antarestech.com/blog/tutorial-getting-started-with-autotune-2026)). **No confidence metric is documented.**

### Inferences
- The *semantics* of Retune Speed are undefined in every Antares document accessed. The numbers are guidance bands, and they disagree between Antares pages (10–50, 15–50, 20–45, 40–80 ms "natural"). This makes speed settings non-portable and untestable.
- Humanize is in effect a hidden, note-length-dependent modulation of Retune Speed with an undisclosed threshold. It is coupled to Retune Speed by design (you must tune Speed first, then Humanize).
- Flex-Tune behaves like a dead-zone or capture-zone width that shrinks as the knob rises. It is *not* hysteresis. Exposing it in cents would make it testable.
- Antares latency is dynamic (it changes with settings and mode), is partly uncompensated on UAD, and has had host-reporting bugs. "Hidden latency" is a real, documented pain point.
- Cheaper Antares editions *remove* timbre controls (Transpose, Throat/Formant in AutoTune 2026), and the flagship (Advanced) *removes* manual editing. No single edition has everything.

### Gaps
- The Auto-Tune Pro 11 user guide (help-centre PDF) could not be accessed. Not verified: exact Retune Speed range (0–400 ms is a common belief, but only Go's 400 ms top notch is documented), Humanize range (0–100?), Flex-Tune range (0–100?), Natural Vibrato range and units (the tutorial's ±12 suggests at least ±12), Throat Length range (50–180%?), Create Vibrato ranges, Transpose range in Pro, and per-mode latency in samples for Pro 11.
- How Antares defines "sustained portion" for Humanize, and whether Retune Speed is time-to-target or a time constant: not documented anywhere I accessed.
- Historical Auto-Tune 5/7/8/Evo manuals (manualmachine.com) returned 403, so definitions in older Graph-mode docs (e.g. Make Notes/Curve, Number of Note Objects, Correct Time) were not verified.

---

## 3. Slate Digital MetaTune — what is documented for each of the 18 aspects?

### Takeaway
MetaTune is the only major tuner that documents **negative Speed** (0 to −3 ms, "even harder" tuning) and **signed, note-length-adaptive speed** (Sustain). Slate never explains what negative speed does mathematically. Note Stabilizer, its only stabilisation control, costs 280 ms of latency. MetaTune documents no formant, vibrato, MIDI or graph functions.

### Cited Findings
- **(1) Architecture:**
  - Four main controls: Speed, Amount, Sustain, Note Stabilizer. Speed and Amount sit on an "Orb" (inner and outer sphere).
  - Designed for monophonic sources.
  - Source: [VENDOR DOC] [Slate MetaTune docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
  - MetaTune reacts to all incoming audio rather than to individual notes, so it lacks Melodyne-style note-specific control. [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **(2) Modes:** A Low Latency tuning algorithm is offered for tracking and live monitoring. Note Stabilizer is disabled when Low Latency is on. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(3) Detection:** Input type, voice range and octave handling are **not documented**. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(4) Speed (ms):**
  - 200→20 ms: natural correction
  - 20→0 ms: robotic effect
  - **0 to −3 ms:** an even harder tuning effect. No further definition.
  - Source: [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
  - Slate would not fully explain how negative speed works, but states there is **no lookahead**, so it adds no latency. [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **(5/6) Sustain (Humanize equivalent):**
  - Adapts Speed to how long a note is held. Positive values make held notes retune faster (e.g. Speed 60 → 10 ms). Negative values make them retune slower (e.g. 2.0 → 25.0 ms).
  - No numeric range is given.
  - Source: [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
  - Negative Sustain combined with hard tuning keeps vibrato on sustained notes. The reviewer found this novel and useful. [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **(7) Amount:** 0–100%. At 0% there is no correction; at 100% pitch is always fully corrected. There is no cents-based tolerance. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(8) Vibrato:** No vibrato controls are documented. MetaTune can struggle with sustained notes that have strong, wide vibrato, though it still fares better than direct rivals. [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **(9) Formant:** Not documented in MetaTune. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(10/15) Note Stabilizer and latency:**
  - Ignores notes shorter than a threshold, whatever the Speed: Short 40 ms, Mid 80 ms, Long 200 ms.
  - **Adds 280 ms latency.** "None" disables it without changing latency during playback. No other feature adds latency. — [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
  - The reviewer measured about 3 ms nominal latency, plus about 280 ms with Note Stabilizer, which suits pre-recorded parts. [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **(12) Key and scale:**
  - Major/Minor key selection on the keyboard, a Key/Scale menu (scales not listed), a Chromatic toggle, and per-note toggling.
  - Reference pitch: A440 by default, adjustable by up to ±1 semitone in cents or Hz.
  - **No auto key detection.** Users read Input/Output *HeatMaps* and Detected Notes to choose a key manually.
  - Source: [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(13/14) Graph editing and MIDI:** Neither is documented. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **Other features:**
  - Doubler: two extra voices, Width 0–100%, Wet/Dry 0–100%.
  - Tone Generator.
  - Groups: up to 4; members must use the same plug-in format.
  - A/B snapshots, Undo/Redo of the last 20 actions, presets with a "Keep My Scale" option.
  - Source: [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(16) Vendor limitations:** monophonic only. Note Stabilizer adds latency. Noise and reverb handling are not covered. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)
- **(18) Reviews:**
  - Gentle settings give natural correction, on a par with the best competitors.
  - Cons: wide vibrato on sustained notes; Note Stabilizer latency; Slate is reluctant to explain negative Speed.
  - Source: [REVIEW: SOS, Dec 2021](https://www.soundonsound.com/reviews/slate-digital-metatune)

### Inferences
- MetaTune's Sustain is a *signed* Humanize: it can speed up *or* slow down correction on long notes. That is strictly more expressive than Antares' slow-only Humanize. But it is still not documented in time-domain terms: what counts as "held"? What is the curve?
- Note Stabilizer is in effect a minimum-note-duration filter that needs 280 ms of lookahead. It shows that robust note decisions need future context, and MetaTune offers only three fixed thresholds.
- Negative speed is marketed but undefined. [HYPOTHESIS] It may mean faster-than-instantaneous behaviour such as overshoot or anticipation, or simply a different, harder curve. Slate claims no lookahead, which rules out true anticipation. ZYGOTE TUNE can define such a control openly instead of copying an opaque one.

### Gaps
- Slate's "MetaTune Latency FAQs" support article was blocked (403). Exact Low Latency figures and per-sample-rate behaviour are not verified.
- The MetaTune software version and changelog (any formant or MIDI additions after 2021) were not found in accessible docs. The docs page shows only a © 2026 footer.

---

## 4. Waves Tune Real-Time — what is documented for each of the 18 aspects?

### Takeaway
Waves documents its controls most precisely of all the products: full ranges, defaults, units and even step sizes. Speed (sustain drift) and Note Transition are separate. Tolerance gives cents and time hysteresis. Vibrato Depth runs 0–200%. Latency is honestly described as dynamic, 0–4 ms depending on pitch, but it is reported to the host as zero.

### Cited Findings
All [VENDOR DOC] from the official guide via [manuals.plus mirror (published 4 Sep 2021)](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf) unless marked otherwise.
- **(1) Philosophy:** formant-corrected pitch shifting combined with controlled note transitions. It can preserve or manipulate natural vibrato, or create a quantised effect. It is meant to be programmed per song and singer, and should be the first insert on the track.
- **(2) Components:** Mono and Stereo. Stereo detection uses the summed signal (L+R)/2.
- **(3) Detection:** *Range* restricts detection and correction to a voice range (bass, baritone, tenor, soprano, …). The boundaries can be dragged on the keyboard. Notes outside the range are **bypassed**, which also helps exclude ambient sounds.
- **(4) Speed:**
  - The attack used to correct a *sustained* pitch drifting out of tune, in ms. Fast values flatten most pitch contours.
  - **Range 0.1–800 ms, logarithmic, 0.1 ms steps. Default 15 ms.**
- **(5) Note Transition:**
  - How fast correction is applied once a note change is detected. Fast sounds jumpy and quantised; slow preserves glissando without loosening sustain tightness.
  - **Range 0.1–800 ms (0.1 ms steps). Default 120 ms.**
  - *Link* ties Speed and Note Transition together (On/Off, default Off).
- **(15) Tolerance (hysteresis for changing the target note):**
  - *Cents* is added to the half-way margin between legal notes. In chromatic mode the margin is 50 cents, so Cents 10 means the target changes only at 60 cents deviation. **Range Off–40. Default Off.**
  - *Time* is how long the pitch must stay beyond the threshold before Note Transition starts. **Range Off–300 ms. Default Off.**
  - Waves warns that its detector is so accurate that tiny excursions past a note boundary flip the target, which is why tolerance exists. It also warns that very high values can flatten nuances the singer intended.
- **(8) Vibrato:**
  - *Vibrato On/Off* (default Off): when on, Note Transition does not affect natural vibrato.
  - *Vibrato Depth* **0–200%, default 100%.** 100% preserves vibrato even at fast transitions, below 100% reduces it, 0 flattens it, and above 100% exaggerates it.
  - Amplitude modulation is not affected. Waves says the vibrato handling also covers voice flutter and keeps correction natural even at Speed 0.1.
- **(7) Correction %:** **0.1–100%, default 100%.** It scales the applied correction (e.g. 40 cents sharp at 50% gives 20 cents down).
- **(9) Formant correction:** Corrected or Non-Corrected (default Corrected). Turning it off produces pitch-shifter artefacts, which suits quantise effects. There is no formant shift or throat control.
- **(10) Latency:**
  - Reports **zero latency** to the host, but the detection and correction process adds a **dynamic 0–4 ms that depends on the input note's pitch**. Lower notes have longer periods and therefore longer latency.
  - The reviewer had to drop the buffer from 256 to 64 samples at 44.1 kHz for comfortable monitoring. SoundGrid removes the computer round trip. [REVIEW: SOS, Mar 2017](https://www.soundonsound.com/reviews/waves-tune-real-time)
- **(12) Key and scale:**
  - Root and Scale presets, including non-Western scales; an asterisk marks a modified scale; Reset Scale.
  - *User Scale* starts with all notes illegal; *Chromatic* starts with all notes legal.
  - Reference Frequency **±100 cents (415.3–466.16 Hz), default A4 = 440 Hz.**
  - No automatic key detection. The Reference Tone and keyboard are suggested for finding the key by ear.
- **(13) Per-note rules (5 states):**
  - Legal
  - Illegal (tune to the nearest legal note)
  - Illegal Pitch-Up (tune to the nearest legal note above)
  - Illegal Pitch-Down (tune to the nearest legal note below)
  - Bypass
  - *Group Octaves* applies an edit to every octave. There is no graph or manual editing. [REVIEW: SOS](https://www.soundonsound.com/reviews/waves-tune-real-time)
- **(14) MIDI:**
  - MIDI Learn on any control, saved with presets.
  - Keyboard/MIDI function is either *Reference Tone* (level ±18 dB) or *Target Pitch*. Target Pitch forces the vocal to the played note **even if that note is set to Bypass**, at the Speed and Note Transition rates.
  - Notes outside Range cannot be shifted.
- **(16) Vendor limitations:**
  - Does not process polyphonic sounds.
  - Not a one-size-fits-all solution. Wrong settings can correct to legal but unwanted notes.
- **(17) UI:** Correction section, Pitch Correction Ratio knob with meter (target note and cents of correction), keyboard grid, global settings, and I/O meters from −28 to 0 dBFS.
- **(18) Reviews:**
  - Quality matched Antares Auto-Tune Live at the time.
  - Occasional pitch flutter on sustained notes.
  - Needs a low-latency system and a careful live routing setup.
  - Cannot add artificial vibrato, has no manual editing, and will not rescue someone who cannot sing.
  - Source: [REVIEW: SOS, Mar 2017](https://www.soundonsound.com/reviews/waves-tune-real-time)

### Inferences
- Waves separates three temporal concepts that Antares merges into Retune Speed plus Humanize:
  1. target-decision hysteresis (Tolerance Cents and Time)
  2. inter-note glide (Note Transition)
  3. intra-note drift correction (Speed)
  This separation is the clearest public precedent for a decomposed, testable design.
- "Reports zero latency, actually 0–4 ms depending on pitch" is a documented case of *hidden latency*, which ZYGOTE TUNE's rule 13 forbids.
- Summing stereo to (L+R)/2 for detection, versus Antares' selectable reference channel, is a documented design choice that ZYGOTE can expose as an option.

### Gaps
- The official waves.com PDF and the Full Compass copy were blocked (403). The mirror is dated 2021, and later Waves updates (e.g. V15/V16 changes) were not checked.
- The exact correction-curve shape for Speed and Note Transition (exponential? linear?) is not documented.

---

## 5. Nuro Audio Xpitch / Xpitch Pro — what is documented?

### Takeaway
Xpitch markets three intuitive controls (Transition, Sustain, Strength), Realtime and HQ modes, and Quantum Key, which builds a scale from what you sing. It publishes **no numeric ranges, latency figures or detection method**. The Nov 2026 Pro suite adds a graph editor, a harmoniser and a shifter.

### Cited Findings
- **(1) Architecture:** an "all-new" Total Pitch Control algorithm, claimed to enable extreme formant shifting, natural correction and Quantum Key, and to be CPU-efficient. [VENDOR DOC, marketing] — [nuroaudio.com/pages/xpitch](https://nuroaudio.com/pages/xpitch)
- **(2/10/11) Modes and latency:**
  - Realtime mode is claimed to have no detectable latency and to be very light on CPU. The same page also calls it "Ultra Low Latency Mode", so the naming is inconsistent.
  - HQ mode is for higher-quality tuning and shifting after tracking.
  - **No ms or sample figures.**
  - Source: [VENDOR DOC, marketing] [Nuro](https://nuroaudio.com/pages/xpitch)
- **(4/5/6/7) Controls:**
  - *Transition*: slow gives natural transitions, fast gives a robotic effect.
  - *Sustain*: higher keeps human variation and vibrato on long notes, lower flattens long notes and controls drift.
  - *Strength*: 100% snaps to the pitch centre, lower keeps character.
  - **No numeric ranges.**
  - Source: [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch)
- **(9) Pitch and formant shift:** pitch shift −24 to +24 semitones. Formant can be shifted independently or linked to the pitch shift. Sample-accurate Mix. [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch)
- **(12) Quantum Key:** sing or play back vocals and it builds a custom scale automatically. Detected notes light up and can be edited or locked with a click. A reference tone helps check by ear. [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch)
- **(17) UI:** Groups control many instances at once. [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch)
- **(13/14) Xpitch Pro suite (Nov 2026):**
  - A graphical editor that combines automatic tuning with note-by-note pitch-curve and formant editing.
  - Xpitch Harmony has Auto Harmony, Chord Player and MIDI IN modes.
  - Xpitch Shift shifts up to ±24 semitones.
  - Quantum Key gives scale detection and control grouping.
  - Source: [PRESS: The Beat Community](https://thebeatcommunity.com/2026/11/18/nuro-audio-release-xpitch-pro/)
- **(16) Limitations:** none stated. The platform list is VST3/AAX on Windows, and Windows requires an Intel CPU. [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch)

### Inferences
- Xpitch's Transition/Sustain/Strength mirrors the Waves split (Note Transition, Speed, Correction %), relabelled for usability. Its lack of units is a weakness ZYGOTE can exploit by being numerically transparent.
- Quantum Key, a scale learned from the performance, is a usability idea worth matching. It should come with displayed confidence, per ZYGOTE rule 11.

### Gaps
- No magazine review of Xpitch or Xpitch Pro was found. No independent latency measurement was found. It is unknown whether Quantum Key outputs any confidence measure.

---

## 6. iZotope Nectar 4 (Pitch module) — what is documented?

### Takeaway
Nectar's real-time pitch module is basic: Speed 0–200 ms, Strength, Major/Minor/Custom scales with Auto Detect showing the three likeliest scales, a Low/Mid/High vocal register, and formant shift and scale. Latency and MIDI are undocumented, and manual editing is outsourced to Melodyne Essential.

### Cited Findings
All [VENDOR DOC] — [Nectar 4 Pitch docs](https://docs.izotope.com/nectar4/en/pitch/index.html) unless marked.
- **(4) Speed:** **0–200 ms.** Lower is faster and can sound robotic; higher is slower and more natural.
- **(7/8) Strength:** how strictly input is pulled to scale notes. Higher values reduce or remove natural vibrato. No range is given, and there is no dedicated vibrato control.
- **(12) Scale:**
  - Major, Minor or Custom; the default is "No Key".
  - *Auto Detect* shows the **three most likely scales** while audio plays, and the user applies or dismisses one.
  - Custom is a per-note keyboard. Changing the root transposes the custom intervals.
  - Calibration defaults to A = 440 Hz.
- **(9) Transpose and formant:**
  - Transpose −12 to +12 semitones (default 0), applied first in the signal flow.
  - Formants are preserved by default. *Formant Shift* is in semitone steps (default 0). *Formant Scale* moves formants in the direction of the pitch shift.
- **(3) Detection:** *Vocal Register* Low/Mid/High, shared with other modules. If artefacts appear, try Low or High.
- **(16) Notes:** the Pitch Mix slider can cause a doubling effect. In Nectar 3 the Pitch module was always first in the chain and could not be moved, and Auto Detect was PLUS-only. [VENDOR DOC] — [Nectar 3 Pitch docs](https://s3.amazonaws.com/izotopedownloads/docs/nectar300/en/pitch/index.html)
- **(10/14) Latency and MIDI:** not documented.

### Inferences
- Showing *ranked key candidates* instead of one answer is a good, documented precedent for "never declare a key without confidence" (ZYGOTE rule 11).
- Nectar's Strength couples vibrato loss to correction strength, the very coupling ZYGOTE should avoid.

### Gaps
- No Nectar 4 magazine review content on pitch correction was retrieved, and the Strength range and units are undocumented.

---

## 7. Other real-time tuners (Graillon 3, MAutoPitch, GSnap, Little AlterBoy, Logic, Cubase, FL Studio) — what is documented?

### Takeaway
The smaller tools add useful, documented ideas that the leaders lack:
- Graillon: *Snap Min* (a tolerance band that lets vibrato live), *Snap Max* (maximum capture distance), *Inertia* (note stickiness) and per-note cent tuning.
- GSnap: a cents-based *Threshold*, a separate detection-confidence *Speed*, and MIDI pitch-bend and vibrato.
- MAutoPitch: a continuous *Keep formants* amount.
- FL Pitcher: explicit MIDI octave semantics.

They also show how inconsistent the meaning of "Speed" is across the industry.

### Cited Findings
- **Graillon 3 (guide v3.2.0)** [VENDOR DOC] — [Graillon 3 User's Guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf):
  - Engines:
    - G2: the Graillon 2 algorithm, sometimes preferable for male voice
    - G3: better detection, especially of high notes impossible in G2, plus better preservation of personality
    - I2: G3 plus the Inner Pitch v2 shifter, more natural for bass and complex material, but very CPU-heavy ("very slow mode")
  - Pitch Shift ±12 semitones. Formant preservation on/off, *Formant Amount* 0–100% (the guide says formant preservation often sounds harsh and should be scaled back), *Formant Shift* ±12 semitones.
  - *Correction Amount* 0–100% (most useful at 0 or 100%). *Smooth* sets transition speed; minimum gives hard tuning.
  - *Inertia* makes chosen notes "stick" to reduce jumps, but **may change the melody** and is described as quite critical.
  - *Snap Min* is the minimum deviation that warrants correction. Below it a tolerance lets vibrato live, but it does not suit robotic sounds.
  - *Snap Max* is how far notes can snap (default 8 semitones).
  - Major/minor scale menu. Full edition adds per-note tuning knobs (**−100 to +100 cents**) to escape equal temperament, plus scale rotation.
  - Pitch-Tracking Modulation (Full): ring or Bode modulation at fixed ratios of the detected pitch (1/4, 1/3, 1/2, 2/3).
  - Supported sample rates 22.05–192 kHz.
  - Changelog items include "latency is not 0 anymore" because of pitch shifting, and a past fix where VST3 latency reporting was correct only at 44.1 kHz.
- **MAutoPitch** [VENDOR DOC] (excerpt of Melda's intro PDF; direct fetch returned 401) — [MAutoPitch intro PDF](https://develop.meldaproduction.com/download/documentation/MAutoPitch_intro.pdf):
  - *Depth* 0–100%, default 50% (how accurate the output should be; 100% sounds machine-like)
  - *Speed* 0–100%, default 50% (how quickly it adjusts after a note change; higher is faster but less natural)
  - *Detune* −100 to +100 cents, default 0
  - *Keep formants* 0–100%, default 100%
  - Other features: MIDI learn, multi-channel and ambisonic operation, auto gain compensation and a limiter. Free. [VENDOR DOC] [MAutoPitch features](https://www.meldaproduction.com/MAutoPitch/features)
- **GSnap** [VENDOR DOC] — [gvst.uk/Downloads/GSnap](https://gvst.uk/Downloads/GSnap):
  - *Min/Max Freq* set the detection band. *Gate* ignores low-level audio.
  - ***Speed* is how many waveform repetitions detection needs:** lower is faster but risks false detection.
  - *Threshold* is the snap zone in cents: 100 for standard scales, 150 for pentatonic.
  - *Amount* is the correction percentage. *Attack/Release* set how fast full correction is reached and released (very fast attack gives an artificial snap).
  - MIDI mode snaps to the nearest held note. Pitch-bend up to 200 cents; mod-wheel vibrato up to 200 cents; Vib Speed in Hz. Calibrate defaults to A = 440 Hz.
  - Monophonic only; rapid, complex material may need heavy MIDI programming and still sound unrealistic.
- **Little AlterBoy:**
  - Quantize tunes to the nearest chromatic semitone as fast as possible. Robot locks to one note (set by the Pitch control or played by MIDI). Formant moves independently of pitch.
  - Reviewers disagree on whether it is truly real-time.
  - Source: [REVIEW: Produce Like A Pro](https://producelikeapro.com/blog/little-alterboy-review/)
  - Exact pitch and formant ranges were not verified (soundtoys.com was blocked).
- **Logic Pitch Correction:**
  - *Response* is how quickly the voice reaches the corrected pitch. Apple says a value that is too high turns smooth portamenti into semitone-stepped glissandi, and too low means the output does not follow quickly enough. **No units or range on the page.**
  - Also: Detune, Root/Scale grids, per-note exclusion and bypass, Ref. Pitch in cents, Use Global Tuning, and a Correction Amount display with an average marker.
  - Source: [VENDOR DOC] [Apple Logic Effects: Pitch Correction](https://help.apple.com/logicpro-effects/mac/10.1/en.lproj/lgcef2835c07.html)
- **Cubase Pitch Correct:**
  - Cubase 13 describes Correction *Speed* as the **sensitivity of analysis**, while the v9 manual described it as **smoothness of the pitch change** (higher = immediate). The definition changed between versions.
  - *Tolerance*: low values catch pitch changes quickly, high values stop vibrato being read as note changes.
  - Also: Transpose in semitones, Formant Shift.
  - Sources: [VENDOR DOC] (excerpts) [Cubase 13 Pitch Correct](https://www.steinberg.help/r/cubase-pro/cubaseplugref/13.0/en/_shared/topics/plug_ref/pitch_correct_r.html); [Cubase 9 Pitch Correct](https://archive.steinberg.help/cubase_plugin_reference/v9/en/_shared/topics/plug_ref/pitch_correct_r.html)
- **FL Studio Pitcher** [VENDOR DOC] — [Image-Line Pitcher](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm):
  - Correction Speed (no numeric range). Fine tune ±100 cents. Minimum detection frequency, with suggested 80–170 Hz for male and 170–220 Hz for female voices. Formant preservation switch, and a Gender formant override.
  - MIDI modes:
    - *MIDI*: the note, in the detected octave
    - *Octaves*: the exact note and octave played
    - *Harmonize*: up to 4 voices
  - Monophonic only. Put it first, because phasing, chorus and reverb hurt detection.
  - **Image-Line advises placing MIDI notes slightly before the vocal so the attack is not missed**, which implies no lookahead.

### Inferences
- "Speed" means at least five different things across vendors:
  - Antares and Nectar: ms of correction rate, where smaller is faster
  - MAutoPitch: % where higher is faster
  - Logic Response: polarity as worded by Apple (high = stepped)
  - Cubase Speed: analysis sensitivity, with a changed definition
  - GSnap Speed: detection window
  A rigorously defined, unit-bearing ZYGOTE parameter set would be a genuine differentiator.
- Graillon's Snap Min/Snap Max and GSnap's Threshold are documented, cents-based versions of Antares' unitless Flex-Tune. That is good precedent for defining correction zones in cents.
- Graillon's warning that Inertia may change the melody, and MetaTune's minimum-duration Note Stabilizer, show that note-stabilisers can wreck melismas (ZYGOTE rule 10). Stabilisation should be confidence- and lookahead-based, not blindly sticky.

### Gaps
- Logic Response units and range, Cubase Speed/Tolerance/Formant ranges, and Little AlterBoy ranges were not verified.
- No magazine reviews of these tools were collected. The MusicTech news item on the free Graillon 3 was not read.

---

## 8. Which numeric ranges and defaults are documented? (cross-product table)

### Takeaway
Waves, MetaTune (partially), Nectar, Graillon, MAutoPitch and the Antares Detune/Tracking controls have documented numbers. The core Antares controls (Retune Speed range, Humanize, Flex-Tune, Natural Vibrato, Throat Length, Create Vibrato) have **no ranges in any Antares document accessible to this research**.

### Cited Findings

| Product | Parameter | Documented range / units | Default | Source |
|---|---|---|---|---|
| Antares (Artist / Realtime Adv.) | Retune Speed | ms; 0 = instant; 10–50 typical natural; full range **not documented** | not documented | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| AutoTune Go | Retune Speed | 4 notches: 3 / 20 / 100 / 400 ms | not stated | [Go guide](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932) |
| AutoTune 2026 (vendor guidance) | Retune Speed bands | 0–5 robotic; 10–20 musical; 40–80 natural (one page); Classic 0, Modern 15–50, FAQ 3–7 / 20–45 (another page) | — | [Antares tutorial](https://www.antarestech.com/blog/tutorial-getting-started-with-autotune-2026); [Antares live blog](https://www.antarestech.com/blog/real-time-pitch-correction-for-live-performance-with-autotune-2026) |
| Antares | Humanize | unitless; range not documented | not documented | [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf) |
| Antares | Flex-Tune | unitless; tutorial uses 10 and 55; range not documented | not documented | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| Antares | Natural Vibrato | tutorial uses +12 / −12; units not documented | not documented | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| Antares | Tracking | unitless | 50 | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| Antares | Detune | −100 to +100 cents (re A=440) | 0 / 440 Hz | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| Antares Artist | Transpose | ±1 octave, semitone steps | not stated | [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf) |
| Antares | Create Vibrato Rate / Onset Delay / Onset Rate / Pitch Amount | Hz / ms / ms / cents; ranges not documented | not documented | [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf) |
| Antares | Throat Length | range not documented in accessed docs | — | [Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf) |
| AutoTune Advanced | Transpose + Formant (linked) | ±12 semitones (partner article) | — | [Production Expert](https://www.production-expert.com/production-expert-1/3-ways-to-control-vocal-vibrato-in-autotune-advanced) |
| MetaTune | Speed | 200→20 natural; 20→0 robotic; 0→−3 ms harder | not stated | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| MetaTune | Amount | 0–100% | not stated | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| MetaTune | Sustain | signed; examples 60→10 ms (+), 2→25 ms (−); range not stated | not stated | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| MetaTune | Note Stabilizer | None / 40 / 80 / 200 ms; +280 ms latency | not stated | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| MetaTune | Reference pitch | ±1 semitone (cents or Hz) | A440 | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| MetaTune | Doubler Width / Wet-Dry | 0–100% / 0–100% | not stated | [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html) |
| Waves Tune RT | Speed | 0.1–800 ms, log, 0.1 ms steps | 15 ms | [Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf) |
| Waves Tune RT | Note Transition | 0.1–800 ms | 120 ms | same |
| Waves Tune RT | Tolerance Cents / Time | Off–40 cents / Off–300 ms | Off / Off | same |
| Waves Tune RT | Vibrato Depth | 0–200% (with Vibrato On/Off) | 100% (Vibrato Off) | same |
| Waves Tune RT | Correction % | 0.1–100% | 100% | same |
| Waves Tune RT | Reference Frequency | ±100 cents (415.3–466.16 Hz) | 440 Hz | same |
| Waves Tune RT | Latency | dynamic 0–4 ms (pitch-dependent), reported as 0 | — | same |
| Nectar 4 | Speed | 0–200 ms | not stated | [Nectar 4 docs](https://docs.izotope.com/nectar4/en/pitch/index.html) |
| Nectar 4 | Transpose / Formant Shift | −12…+12 st / semitone steps | 0 / 0 | same |
| Xpitch | Pitch shift | −24…+24 st | — | [Nuro](https://nuroaudio.com/pages/xpitch) |
| Graillon 3 | Correction Amount / Formant Amount | 0–100% / 0–100% | not stated | [Graillon 3 guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf) |
| Graillon 3 | Pitch Shift / Formant Shift | ±12 st / ±12 st | not stated | same |
| Graillon 3 | Snap Max | up to N semitones | 8 st | same |
| Graillon 3 (Full) | Per-note tuning | −100…+100 cents | 0 | same |
| MAutoPitch | Depth / Speed | 0–100% / 0–100% | 50% / 50% | [Melda intro PDF](https://develop.meldaproduction.com/download/documentation/MAutoPitch_intro.pdf) (excerpt) |
| MAutoPitch | Detune / Keep formants | ±100 cents / 0–100% | 0 / 100% | same |
| GSnap | Threshold | cents (100 standard; 150 pentatonic guidance) | not stated | [GSnap](https://gvst.uk/Downloads/GSnap) |
| GSnap | MIDI pitch-bend / vibrato max | 200 cents / 200 cents | — | same |
| FL Pitcher | Fine tune | ±100 cents | — | [Pitcher](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm) |
| AutoTune 2026 | Latency (measured) | HQ +58 ms; Low-latency 2.3 ms Modern / 0.8 ms Classic (Cubase) | — | [SOS](https://www.soundonsound.com/reviews/antares-autotune-2026) |
| AutoTune 2026 | Latency (vendor) | 2.5 ms core **and** "175 samples @44.1 kHz" (≈3.97 ms) — inconsistent | — | [Antares live blog](https://www.antarestech.com/blog/real-time-pitch-correction-for-live-performance-with-autotune-2026) |
| Auto-Tune Realtime (UAD) | Added latency | Classic 1–2 ms (≈50–100 smp), Modern 4–7 ms (≈175–300 smp) at 44.1 kHz; not compensated | — | [UA help](https://help.uaudio.com/hc/en-us/articles/43460658366612) (excerpt) |
| AutoTune Advanced | Live-mode latency | <1 ms at 44.1–192 kHz; 0.84 ms at 44.1 kHz (vendor claim) | — | [MBW](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/) |
| MetaTune | Latency (measured) | ~3 ms nominal; +~280 ms with Note Stabilizer | — | [SOS](https://www.soundonsound.com/reviews/slate-digital-metatune) |

### Inferences
- These figures commonly circulate as if official: "Retune Speed 0–400 ms", "Humanize 0–100", "Flex-Tune 0–100" and "Throat 50–180%". **None of them was found in accessible Antares documentation.** The report should treat them as unverified unless the Pro 11 manual is obtained.
- Waves is the only vendor that documents step resolution (0.1 ms) and a log taper. ZYGOTE can match or beat that with finer resolution near 0 and documented negative values.

### Gaps
- Pro 11 per-parameter ranges; MetaTune Sustain range; Xpitch ranges; Nectar Strength range; Logic Response range.

---

## 9. What do vendors document about "Retune Speed 0" (and negative speed), and about artefacts at extreme settings?

### Takeaway
Only Antares defines speed 0 explicitly: instant pitch changes with vibrato **completely suppressed**. MetaTune goes below zero without explaining it. Waves stops at 0.1 ms but claims vibrato can still be preserved there through its separate Vibrato Depth. Vendors document artefacts mostly as troubleshooting tips: Tracking for clicks and pops, a different register in Nectar, avoiding high Tolerance, harsh formant preservation in Graillon, and stepped glissandi in Logic.

### Cited Findings
- **Antares:**
  - Retune Speed 0 gives immediate changes and complete suppression of vibrato and deviations.
  - The "Auto-Tune Effect" is described as pitch quantisation: each note is limited to its exact target, variation is stripped out, and transitions are forced to be instantaneous. Recipe: Flex-Tune 0, Retune 0, the right scale.
  - Remove notes for more dramatic transitions, or try 2–3 ms.
  - Classic mode gives a more pronounced attack and transitions at fast speeds.
  - Source: [VENDOR DOC] [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **AutoTune Go** cannot reach 0 (its minimum notch is 3 ms). The 0 ms "AutoTune Effect" requires an upgrade. [VENDOR DOC] [Go guide](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932)
- **AutoTune Advanced** claims DVA keeps vibrato even at the fastest retune settings. [PRESS: Production Expert (partner)](https://www.production-expert.com/production-expert-1/antares-autotune-advanced-new-pitch-correction-plugin-with-vibrato-engine)
- **MetaTune** goes from 0 to −3 ms for even harder tuning, with no lookahead per Slate. The mechanism is undisclosed. [VENDOR DOC] [Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html); [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **Waves:**
  - Minimum Speed and Note Transition is 0.1 ms. For a quantise effect, set both to minimum and switch Vibrato off. If the vocal has wide vibrato, switch Vibrato on with Depth 0.
  - With Vibrato on and Depth 100%, natural vibrato and flutter are preserved even at Speed 0.1.
  - Too-high Tolerance can flatten intended nuances. Formant off gives pitch-shifter artefacts.
  - Source: [VENDOR DOC] [Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)
- **Nectar:** 0 ms sounds robotic. Try Low or High Vocal Register if artefacts occur. [VENDOR DOC] [Nectar 4 docs](https://docs.izotope.com/nectar4/en/pitch/index.html)
- **Graillon:** minimum Smooth gives hard tuning. Snap Min does not suit robotic sounds. Inertia can alter the melody. Formant preservation can sound harsh. [VENDOR DOC] [Graillon 3 guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)
- **GSnap:** very fast Attack can give an artificial snap. Low detection Speed risks false detections. [VENDOR DOC] [GSnap](https://gvst.uk/Downloads/GSnap)
- **Logic:** too-high Response turns portamenti into semitone-stepped glissandi. [VENDOR DOC] [Apple](https://help.apple.com/logicpro-effects/mac/10.1/en.lproj/lgcef2835c07.html)
- **Antares Tracking:** for clicks or pops, use a lower (choosier) Tracking value; for breathy or noisy input, use a higher one. [VENDOR DOC] [UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- **Real-world artefacts in reviews:** flutter on sustained notes (Waves) and trouble with wide vibrato on sustained notes (MetaTune; the reviewer says this is common to real-time correctors). [REVIEW: SOS Waves](https://www.soundonsound.com/reviews/waves-tune-real-time); [REVIEW: SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune)

### Inferences
- "Zero" is not a well-defined physical concept in these products. With any detection delay, instantaneous correction still lags the input. [ESTABLISHED: a pitch estimator needs at least about one period of signal, and GSnap explicitly ties detection speed to the number of waveform repetitions — [GSnap](https://gvst.uk/Downloads/GSnap); Waves ties latency to note period — [Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)]
- Coupling "speed 0" with "vibrato destroyed" (Antares) is a design choice, not a necessity. Waves and DVA show that vibrato handling can be decoupled from correction speed.

### Gaps
- No vendor publishes step responses, overshoot behaviour or transition-curve shapes for its speed controls.

---

## 10. Which edition and pricing differences change the DSP features?

### Takeaway
DSP features are fragmented across Antares editions, deliberately in Go's case: notched speeds, Classic-only, low-latency-only. Formant, throat and transpose are missing in AutoTune 2026. Graph and harmony are only in Pro 11. DVA and Live mode are only in Advanced. Competitors gate fewer DSP features: Graillon's Full edition adds modulation and per-note cent tuning, and Nectar's component plug-in is Advanced-only.

### Cited Findings
- **AutoTune Go (free with FL Studio 2025 or later):** 4 retune notches, Classic only, Low Latency only, 3 scales, no Humanize/Flex/Detune/HQ/Modern. [VENDOR DOC] [Go guide](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932)
- **AutoTune 2026 ($300 perpetual; £282 per SOS):** Modern/Classic, HQ/Low-Latency, Speed/Humanize/Flex Tune, AutoKey. No Transpose or Throat/Formant, and fewer exotic scales than Artist. [PRESS: MusicRadar](https://www.musicradar.com/music-tech/weve-taken-what-artists-love-about-autotune-and-rebuilt-it-for-a-new-generation-of-creators-antares-announces-autotune-2026-and-discontinues-artist-and-access-editions); [REVIEW: SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)
- **AutoTune Pro 11:** Graph Mode, Harmony Player, ARA2, formant controls. Price conflicts: $459/£450 per SOS and MusicRadar news, £315/$329 in the MusicRadar review. [REVIEW: SOS](https://www.soundonsound.com/reviews/antares-auto-tune-pro-11); [REVIEW: MusicRadar](https://musicradar.com/reviews/antares-auto-tune-pro-11-review)
- **AutoTune Advanced ($450 perpetual; included in Unlimited):** DVA, Vibrato FX, Live mode under 1 ms, Formant Designer, MIDI Perform. No Graph Mode. [PRESS: Production Expert](https://www.production-expert.com/production-expert-1/antares-autotune-advanced-new-pitch-correction-plugin-with-vibrato-engine)
- **Unlimited subscription:** $24.99/month or $249.99/year as of Oct 2025 (MusicRadar). SOS in 2024 quoted from $14.33–$14.58/month, so prices vary by time and promotion. [PRESS: MusicRadar](https://www.musicradar.com/music-tech/weve-taken-what-artists-love-about-autotune-and-rebuilt-it-for-a-new-generation-of-creators-antares-announces-autotune-2026-and-discontinues-artist-and-access-editions); [REVIEW: SOS Pro 11](https://www.soundonsound.com/reviews/antares-auto-tune-pro-11)
- **MetaTune:** $199 or the All Access Pass from $9.99/month (2021). [REVIEW: SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **Waves Tune Real-Time:** $199 / £195 (2017). [REVIEW: SOS](https://www.soundonsound.com/reviews/waves-tune-real-time)
- **Xpitch:** lifetime licence, no subscription. The Pro suite is $179.99 intro, then $199.99. [VENDOR DOC] [Nuro](https://nuroaudio.com/pages/xpitch); [PRESS](https://thebeatcommunity.com/2026/11/18/nuro-audio-release-xpitch-pro/)
- **Graillon 3:** Free edition, or Full at $29, which adds PTM, keyboard tuning (per-note cents) and the doubler. [VENDOR DOC] [Graillon](https://www.auburnsounds.com/products/Graillon.html)
- **Nectar:** the Pitch component plug-in is only in Nectar 4 Advanced. In Nectar 3, Auto Detect (key) was PLUS-only. [VENDOR DOC] [Nectar 4 docs](https://docs.izotope.com/nectar4/en/pitch/index.html); [Nectar 3 docs](https://s3.amazonaws.com/izotopedownloads/docs/nectar300/en/pitch/index.html)
- **MAutoPitch and GSnap:** free. [VENDOR DOC] [Melda](https://www.meldaproduction.com/MAutoPitch); [GSnap](https://gvst.uk/Downloads/GSnap)

### Inferences
- A single, complete ZYGOTE engine, with formant, vibrato intelligence, manual and MIDI control and every latency mode in one plug-in, directly answers the fragmentation that reviewers criticise (e.g. SOS on missing Transpose and Throat in AutoTune 2026).

### Gaps
- Current (Dec 2026) street prices for Pro 11 and Unlimited were not confirmed. The EFX+ and Hybrid sales status is unresolved.

---

## 11. Implications for ZYGOTE TUNE (gaps, weaknesses and opportunities an original design can address)

### Takeaway
The documented weaknesses fall into eight groups that an original, deterministic design can beat measurably, without copying any proprietary method:
1. undefined or inconsistent parameter semantics
2. coupled controls (speed, humanize, vibrato, strength)
3. hidden or dynamic latency
4. note-decision stabilisers that need large fixed lookahead or can alter melodies
5. vibrato destroyed at fast speeds
6. timbre controls missing or removed in some editions or modes
7. key detection without confidence
8. no published benchmarks

### Cited Findings (evidence base for each opportunity)
- **Retune Speed semantics are undefined.** Antares gives only "how rapidly", in ms, with no time-to-target or time-constant definition ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)), and its "natural" bands conflict across its own pages: 10–50, 15–50, 20–45 and 40–80 ms ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf); [live blog](https://www.antarestech.com/blog/real-time-pitch-correction-for-live-performance-with-autotune-2026); [tutorial](https://www.antarestech.com/blog/tutorial-getting-started-with-autotune-2026)). The meaning of "Speed" differs across Nectar, MAutoPitch, Logic, Cubase and GSnap ([Nectar](https://docs.izotope.com/nectar4/en/pitch/index.html); [Melda](https://develop.meldaproduction.com/download/documentation/MAutoPitch_intro.pdf); [Apple](https://help.apple.com/logicpro-effects/mac/10.1/en.lproj/lgcef2835c07.html); [Steinberg](https://www.steinberg.help/r/cubase-pro/cubaseplugref/13.0/en/_shared/topics/plug_ref/pitch_correct_r.html); [GSnap](https://gvst.uk/Downloads/GSnap)).
- **Negative speed exists but is a black box.** MetaTune offers 0 to −3 ms ([Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)), and SOS reports Slate is reluctant to explain it ([SOS](https://www.soundonsound.com/reviews/slate-digital-metatune)).
- **Humanize is hidden and coupled.** Antares Humanize only slows correction on an undefined "sustained portion", and you must set Speed first ([Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)). MetaTune Sustain is signed but has no range ([Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)). Xpitch Sustain has no units ([Nuro](https://nuroaudio.com/pages/xpitch)).
- **Waves has a clean decomposition:** Speed for drift, Note Transition for jumps, and Tolerance Cents/Time for target hysteresis, all with documented ranges ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
- **Stabilisers cost latency or musicality.** MetaTune Note Stabilizer uses 40/80/200 ms thresholds and adds 280 ms latency ([Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)). Graillon's Inertia may change the melody ([Graillon guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)). Waves warns that high Tolerance flattens nuance ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
- **Flex-Tune is unitless** ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)). Cents-based alternatives exist in GSnap Threshold ([GSnap](https://gvst.uk/Downloads/GSnap)) and Graillon Snap Min/Max ([Graillon guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)). AutoTune 2026 at least visualises Flex Tune with brackets ([SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)).
- **Vibrato:**
  - Antares speed 0 completely suppresses vibrato ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)).
  - Waves Vibrato Depth 0–200% preserves vibrato even at 0.1 ms ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
  - Nectar's Strength removes vibrato as it rises ([Nectar](https://docs.izotope.com/nectar4/en/pitch/index.html)).
  - Wide vibrato on sustained notes defeats real-time correctors ([SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune)), and Waves shows flutter on sustained notes ([SOS Waves](https://www.soundonsound.com/reviews/waves-tune-real-time)).
  - Antares made patent-pending vibrato preservation (DVA) its 2026 flagship feature ([MBW](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)).
- **Latency honesty:**
  - Waves reports 0 to the host while adding 0–4 ms that depends on pitch ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
  - UA's Auto-Tune latency changes with settings and is not compensated ([UA help](https://help.uaudio.com/hc/en-us/articles/43460658366612), excerpt).
  - AutoTune 2026 latency was misreported in Logic ([Antares help](https://help.antarestech.com/hc/en-us/articles/47422439594132-Incorrect-Latency-Numbers-Reported-in-AutoTune-2026), excerpt), and Antares' 2.5 ms versus 175-sample marketing figures conflict ([Antares blog](https://www.antarestech.com/blog/real-time-pitch-correction-for-live-performance-with-autotune-2026)).
  - AutoTune 2026 HQ adds 58 ms ([SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)).
  - Graillon had a VST3 bug where latency was reported correctly only at 44.1 kHz ([Graillon guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)).
- **The flagship latency target is set by Antares:** Live mode under 1 ms at 44.1–192 kHz, 0.84 ms at 44.1 kHz, as a vendor claim ([MBW](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)).
- **Timbre controls are missing or limited:**
  - AutoTune 2026 has no Throat/Formant or Transpose ([SOS](https://www.soundonsound.com/reviews/antares-autotune-2026)).
  - Artist's Classic mode disables Formant, Throat and Transpose ([Artist manual](https://www.barryrudolph.com/recall/manuals/auto-tune_artist.pdf)).
  - Waves formant control is on/off only ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)). MetaTune documents no formant control ([Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)).
  - Graillon's formant preservation can sound harsh ([Graillon guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)).
  - Continuous Keep-formants exists in MAutoPitch ([Melda](https://develop.meldaproduction.com/download/documentation/MAutoPitch_intro.pdf)), and Formant Shift plus Scale exists in Nectar ([Nectar](https://docs.izotope.com/nectar4/en/pitch/index.html)).
- **Detection and voice type:**
  - Antares uses Input Type or Vocal Range with Auto Detect ([Go guide](https://help.antarestech.com/hc/en-us/article_attachments/51955997574932)). Pro X's Input Type Learn uses ML ([SOS Pro X](https://www.soundonsound.com/reviews/antares-auto-tune-pro-x)).
  - Waves restricts detection with Range ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)), and GSnap and Pitcher set frequency bounds ([GSnap](https://gvst.uk/Downloads/GSnap); [Pitcher](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm)).
  - Graillon's G3 engine improved high-note detection ([Graillon guide](https://www.auburnsounds.com/downloads/Graillon%203%20User's%20Guide.pdf)).
  - Octave-error handling is undocumented everywhere.
- **Key detection:**
  - Antares AutoKey is a separate tool and was slow to lock in 2018 ([SOS 2018](https://www.soundonsound.com/reviews/antares-auto-tune-pro)).
  - Nectar shows its top 3 candidates ([Nectar](https://docs.izotope.com/nectar4/en/pitch/index.html)), and Xpitch builds a scale from the performance ([Nuro](https://nuroaudio.com/pages/xpitch)).
  - MetaTune has only manual heat maps ([Slate docs](https://docs.slatedigital.com/MetaTune/MetaTune.html)).
- **MIDI semantics differ:**
  - Antares Target Notes passes audio through untuned when no note is held ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)), while Waves Target Pitch overrides Bypass ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
  - Pitcher separates MIDI-in-detected-octave from exact Octaves mode and advises sending MIDI early ([Pitcher](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Pitcher.htm)).
  - GSnap has MIDI pitch-bend and mod-wheel vibrato up to 200 cents ([GSnap](https://gvst.uk/Downloads/GSnap)).
  - Pro 11 lacked MIDI Learn in VST3, and harmony triggers respond only to CC ([SOS Pro 11](https://www.soundonsound.com/reviews/antares-auto-tune-pro-11)).
- **Stereo:** Antares uses a phase-coherent reference channel ([UAD manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)); Waves detects on (L+R)/2 ([Waves guide](https://manuals.plus/waves/waves-tune-real-time-plugin-manual.pdf)).
- **No measurable claims:**
  - Antares' accuracy and DVA claims are unmeasured in the coverage found ([Production Expert](https://www.production-expert.com/production-expert-1/antares-autotune-advanced-new-pitch-correction-plugin-with-vibrato-engine)).
  - Xpitch claims "no detectable latency" without figures ([Nuro](https://nuroaudio.com/pages/xpitch)).
  - No vendor publishes pitch-tracking error, octave-error rate or step responses.

### Inferences (design opportunities; these are proposals, not facts)
1. **Define speed mathematically and publish it.** Express correction speed in an exactly specified unit, for example the time constant τ of a documented first-order (or critically damped second-order) glide, *or* the settle time to within ±X cents. Give 0.01–0.1 ms resolution near zero and publish step and ramp responses measured on synthetic tones. Define **negative speed** openly (for example, controlled overshoot with a documented damping ratio, or an anticipatory onset that uses declared lookahead) and state its latency cost. Never present it as a mystery.
2. **Decouple the three time scales that competitors entangle:**
   - (a) target-note decision: hysteresis in cents, plus minimum dwell in ms and an optional lookahead window
   - (b) inter-note transition speed, which can differ for ascending and descending intervals and for interval size
   - (c) intra-note drift correction
   Waves proves the user value of this split. ZYGOTE can extend it with a state display.
3. **Make Humanize/Sustain explicit and signed.** Use a documented note-duration classifier with user thresholds in ms. Offer a "predicted" (real-time, causal) and a "true" (lookahead-confirmed) sustain detection, matching the user's "sustain sia vero sia non vero". Apply a signed scaling of speed on long notes (MetaTune-like flexibility) with a published curve, and show which state each note is in.
4. **Express Flex-Tune as a cents-based capture curve.** Define correction strength as a documented function of deviation from the target (dead-zone, soft knee, full-capture radius in cents), shown as brackets on the meter. This replaces a unitless knob and generalises GSnap Threshold and Graillon Snap Min/Max.
5. **Vibrato as a separate signal component.** Estimate the note centre over vibrato cycles so wide vibrato does not flip the target (the problem behind Antares' Targeting Ignores Vibrato, and the SOS complaints). Give independent depth scaling (0–200%, Waves-like) and documented created-vibrato ranges (rate in Hz, depth in cents, onset delay and rate in ms, variation in %), which Antares does not publish. **IP caution:** DVA is patent-pending, so ZYGOTE's method must be independently derived, documented and checked against Antares' published claims once available. Do not imitate its UI or wording.
6. **Latency honesty as a feature.** Use a fixed, mode-specific latency, always reported to the host and identical at all sample rates in samples-per-ms terms where possible, with a published per-mode, per-sample-rate table. Add automated tests that check reported against measured latency (this answers the bugs documented in Waves, UA, Antares/Logic and Graillon). Offer a zero-lookahead Live mode aimed at the Antares Advanced sub-1 ms benchmark, and quality modes whose extra latency is shown in the UI.
7. **Make lookahead a first-class, user-set control** (for example 0 / 5 / 10 / 20 / 50 / 100+ ms) feeding note segmentation, sustain classification and transition anticipation. This replaces MetaTune's fixed 280 ms Note Stabilizer and AutoTune 2026's opaque 58 ms HQ path.
8. **Timbre in every mode.** Provide a continuous formant-preservation amount, independent formant shift in semitones and a documented vocal-tract-length (spectral-envelope warp) factor, available in hard-tune and live modes too. Antares Classic and AutoTune 2026 drop these.
9. **Detection robustness with reported confidence.** Use an explicit F0 search range (auto-estimated with confidence, user-overridable), octave-error safeguards, voiced/unvoiced gating (no correction on unvoiced segments, rule 5) and a periodicity-tolerance control with documented meaning (Antares Tracking is unitless). Use no undocumented ML (Pro X's ML-based Input Type Learn is a precedent to avoid unless fully documented).
10. **Key and scale intelligence with confidence.** Integrate key detection with ranked candidates and confidence (Nectar-style), plus a performance-learned scale (Xpitch-style), and never auto-apply below a threshold. Support arbitrary cents-based scales and per-octave note states (On/Bypass/Remove, plus Waves-style force-up/force-down). Antares' historical and microtonal scale list sets the breadth benchmark.
11. **Documented MIDI semantics:**
    - target notes, with a selectable fallback when no note is held (pass-through or last target)
    - "octave as played" versus "nearest octave"
    - learn scale
    - MIDI pitch-bend and vibrato depth in cents
    - MIDI Learn in VST3, plus note-based (not only CC) triggering
12. **Stereo:** offer a selectable analysis source (L, R, mid sum, or a designated reference) with phase-coherent correction of both channels.
13. **One complete engine** instead of edition gating, since reviewers penalise missing Transpose and Formant (SOS on AutoTune 2026) and price (several reviews).
14. **Publish reproducible benchmarks**, an area where no competitor publishes anything:
    - pitch-tracking error (cents)
    - octave-error rate
    - vibrato-depth preservation error
    - transition-time accuracy against the specified speed
    - latency per mode
    - CPU per instance
    This directly supports ZYGOTE rules 16 and 17 and the "DSP engineer can reproduce the results" success criterion.
15. **UX transparency:** show detected pitch versus output target (as Antares does), plus internal state such as target-decision confidence, sustain/transition state, active tolerance window and actual latency. Support grouping and linking of instances (as MetaTune and Xpitch do) and generous undo.

### Gaps
- Whether ZYGOTE's planned vibrato or negative-speed methods could collide with Antares' DVA patent application or other patents cannot be judged from this research. A dedicated patent search is needed. No patent documents were reviewed here.
- Competitor behaviour was not measured (no listening or measurement tests were run). All comparative weaknesses above come from vendor documents and magazine reviews only. Forum complaints are covered by another researcher.
