# Offline / graphical vocal pitch editors and hardware / historical pitch processors: documented design and behaviour (as of December 2026)

Scope: Celemony Melodyne 5 (editions, DNA, centre/modulation/drift, formants, note separation, sibilants, ARA), Synchro Arts RePitch and Revoice Pro (APT), Apple Logic Pro Flex Pitch, Steinberg Cubase VariAudio 3, Waves Tune (the scan-based graphical editor), Eventide H910 / H949 / H3000 (plus the modern Eventide H90 re-implementations), TC-Helicon VoiceLive / VoiceWorks hardware correction, Roland VT-4 and Boss VE-500. Written for ZYGOTE TUNE, a deterministic C++/JUCE VST3 pitch corrector with an optional pitch-editing studio.

Labels: [VENDOR DOC] = vendor manual, help page or product page. [REVIEW: X] = press review or tutorial. [PAPER] = academic or patent source. [ESTABLISHED] = textbook DSP or physics fact. [HYPOTHESIS] = my inference, not documented. **(snippet)** = I read the claim only in a search-engine extract of the cited page, because the page refused automated fetching (HTTP 403 or a binary PDF). Treat snippet claims as lower confidence.

Main Melodyne source: the official Melodyne 5 studio manual PDF from the Celemony Help Center, footer "Last updated on 10/15/2026". It is cited below as "M5 manual p.N" and links to https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live. The page numbers are those printed in the PDF footer.

---

## 1. How each system defines and separates pitch centre, pitch modulation (vibrato), pitch drift, note boundaries and transitions: controls, ranges, semantics

### Takeaway
The offline editors all use essentially the same model. Each detected note's F0 contour is split into three parts, each with its own gain:
- a per-note **pitch centre**: a perceptually weighted "centre of gravity", not a plain mean;
- a slow **drift**: treated as unintentional;
- a fast **modulation**: vibrato and trills, treated as intentional.

Adjacent notes are joined by **transitions** that can be edited. A transition exists only when the boundary between the notes is "soft" (legato), not "hard". Melodyne documents this model most explicitly, with signed percentages: 100% = original, 0% = flat, −100% = inverted. RePitch, Flex Pitch and VariAudio expose the same three parts through handles on each note (centre or quantize, drift or tilt, vibrato or modulation), mostly without published numeric ranges. The hardware units (TC-Helicon, Roland, Boss, Eventide H3000) instead expose real-time "amount / attack / window" or style presets.

### Cited Findings

**Celemony Melodyne 5: pitch centre**
- [VENDOR DOC] The Pitch Tool edits each note's "pitch center", described as the note's centre of gravity. The centre can be edited independently of the note's modulation and drift. Pitch Modulation and Pitch Drift are the 1st and 2nd sub-tools of the Pitch Tool (F2 pressed twice or three times). — [M5 manual p.148](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **How the centre is computed (qualitative only):** the "fine offset" that a double-click correction uses is derived from the pitch curve across the whole note. Melodyne weights the central part of a note more than its beginning and end, because the centre dominates perceived pitch. The manual describes the inspector value as a recommendation that the user accepts by double-clicking or Alt-dragging. No formula is published. — [M5 manual p.150](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne 5's new centre calculation:** version 5 introduced a "musically weighted" pitch-centre calculation. Projects from older versions can be re-analysed with Alt-double-click in Note Assignment Mode, after which blobs shift slightly up or down. Celemony claims that Select All plus a double-click now gives musically correct intonation (vendor claim, not independently verified). — [M5 manual pp.79, 219–221](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [REVIEW: Sound On Sound, Sam Inglis, July 2020] In the reviewer's example, the new centre algorithm ignored a quiet, sharp portion of the note. The reviewer says this reduces the need to chop notes manually. — [SOS Melodyne 5 review](https://www.soundonsound.com/reviews/celemony-melodyne-5)
- [VENDOR DOC] **Pitch grid and snapping:**
  - Grid modes are No Snap, Chromatic Snap, Key/Scale Snap and Chord Snap. Holding Alt ignores the grid.
  - The inspector shows the deviation in cents from equal temperament, and the Note Inspector shows frequency in Hz.
  - A double-click with Chromatic Snap sets the fine offset to 0 cents.
  - With Chord Snap, a double-click may move a note to a different lane, e.g. an E becomes F over an F-minor chord.
  - Alt+double-click snaps to the nearest chord tone but keeps the original cent offset. Celemony suggests this for keeping chorus-like richness.
  — [M5 manual pp.148–150](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] Splitting notes into smaller fragments and correcting each one gets closer to perfect intonation, but the manual warns that the emotional impact may suffer. — [M5 manual p.150](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)

**Celemony Melodyne 5: modulation and drift**
- [VENDOR DOC] Definitions: *pitch modulation* = rapid, usually intentional variations such as trills and vibrato. *Pitch drift* = slow, usually unintentional fluctuations that point to poor technique. — [M5 manual p.153](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live); [Celemony help page](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolModulationDrift_2)
- [VENDOR DOC] **Gains:** both are set in percent, where 100% = original, 0% = a straight line and −100% = the same curve inverted around an unchanged axis.
  - Dragging down reduces the component to zero and then inverts it.
  - Double-click toggles between the original and none.
  - Removing both gives an unnaturally flat monotone that the manual says can suit effects.
  - Mixed selections show relative changes.
  - **No maximum (>100%) value is documented.**
  — [M5 manual pp.153–154](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [REVIEW: Sound On Sound] The Pitch Modulation and Pitch Drift tools are not included in Melodyne Essential **(snippet)**. — [SOS "Melodyne Multi FX"](https://www.soundonsound.com/techniques/melodyne-multi-fx)

**Celemony Melodyne 5: Correct Pitch macro**
- [VENDOR DOC] **Upper slider (pitch centre):**
  - Runs from 0% (no influence) to 100% (full power) and acts on the pitch centre.
  - Targets the nearest semitone by default. With "Snap to Chord Scale" it targets the nearest scale degree or chord tone instead.
  - The response is deliberately non-linear: low settings only affect notes that are badly out of tune and leave near-correct notes alone. At 100%, every selected note is exactly in tune.
  — [M5 manual p.133](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Lower slider (drift):**
  - Progressively reduces drift (slow wavering) while leaving modulation and vibrato untouched. No numeric range is stated in the text.
  - Both sliders can be adjusted live during playback.
  - Notes already tuned by hand are excluded by default (option "Include notes fine-tuned manually").
  - The macro remembers the settings applied to each note.
  — [M5 manual p.134](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)

**Celemony Melodyne 5: transitions and note boundaries**
- [VENDOR DOC] **Transitions:** when a tonal relationship between consecutive notes is detected, the transition is drawn as an orange line. Vertically dragging the rear part of a note with the Pitch Tool makes the transition steeper or shallower. Transitions exist only across *soft* separations; turning a separation *hard* removes the transition. — [M5 manual p.151](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Soft vs hard separations:**
  - A soft separation links consecutive notes: moving the end of one note moves the start of the next, which preserves phrasing. Only soft separations carry pitch, formant and amplitude transitions.
  - Notes on either side of a hard separation are independent.
  - Hard separations can become soft only if they were originally soft. The exception is the Percussive algorithm, where all separations start hard.
  - After a split, each fragment gets its own newly computed pitch centre, so the fragments may jump apart in pitch.
  — [M5 manual pp.146–147, 174–176](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Slicing commands:**
  - "Separate Note" slices notes automatically.
  - "Separate Notes as Trills" places separations on the rising and falling slopes of the pitch curve, so each vibrato peak and valley becomes its own note. Celemony suggests this for tuning trills, or for taming an unruly vibrato by applying Correct Pitch to its extremes. It requires pronounced fluctuations and works only with the Melodic algorithm.
  — [M5 manual pp.175–176](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Humanization:** "Add Random Deviations" (slight, moderate or drastic, and repeatable) randomizes the pitch of selected notes. Celemony suggests it for making doubled tracks sound like real unison performers. — [M5 manual pp.151–152](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)

**Synchro Arts RePitch**
- [VENDOR DOC] **Note model:**
  - A *note block* is one semitone high and is centred on the frequency that RePitch's "predictor" expects listeners to hear. The *note center* is the block's middle; a block that is off-centre in its lane indicates mistuning.
  - *Transitions* are the yellow pitch sections between blocks. They can be edited, and their level changed without changing timing.
  — [RePitch 1.4 user guide, Pitch Editing Tools](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/pitch-editing-tools.html)
- [VENDOR DOC] **Controls:**
  - Center Notes tool with a Pitch Correction control from 0% to 100%.
  - Level Change from −10 dB to +10 dB.
  - A Drift control (left control point), with no documented range.
  - A Modulation control (grey box above the note) that reduces or expands pitch variation, and can flatten or gradually invert the contour.
  - Tilt, by modifier-dragging at a note's top edge.
  - Draw tool to redraw pitch in voiced regions.
  - Shaper tool, which adds shape points to reshape vibrato or contour.
  - "Smooth Selected Notes", which smooths further each time it is applied.
  - "Join Selected Notes", which changes how pitch is determined.
  - "Move note centers to 100%".
  - Double-click snaps a note to the scale (Snap on) or chromatically (Snap off).
  — [RePitch 1.4 user guide](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/pitch-editing-tools.html)
- [VENDOR DOC] The drift ("pitch trend") control was added in v1.1.x, and modulation/drift editing was reworked in a later update **(snippet)**. — [RePitch what's new](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/what-s-new-notes.html); [SOS news](https://www.soundonsound.com/news/synchro-arts-repitch-gets-updated)
- [REVIEW: SOS, Sam Inglis, Feb 2023] **Macros:**
  - Applied after detection; they set the correction amount, formant, scale enforcement and one of five pitch ranges.
  - Macros cannot change drift or modulation.
  - The default "Snap All to Note Centers" sounds natural but often doesn't go far enough, because it ignores drift and modulation.
  - Drift is edited through pop-up sliders, which the reviewer found cumbersome.
  — [SOS RePitch review](https://www.soundonsound.com/reviews/synchro-arts-repitch)

**Synchro Arts Revoice Pro (APT, Audio Performance Transfer)**
- [VENDOR DOC] **Music mode** splits pitch into long-term variation ("Tuning") and short-term variation ("Fit"):
  - Tuning: 0% keeps the Dub's own long-term tuning; 100% applies the Guide's.
  - Fit: 0% leaves short-term variation alone; 100% matches it exactly. The manual's example of short-term variation is vibrato.
  — [Revoice Pro 4.3 manual, Adjusting APT settings](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/AdjustingAPTsettings.html)
- [VENDOR DOC] **Dialog mode:**
  - Tolerance in %.
  - Transfer Strength: 100% = Guide pitch only, 0% = Dub pitch only.
  - Correction rule: Nearest Octave (exact pitch, but natural octave jumps allowed), Absolute, Relative (relative to the Guide at phrase starts) or Monotone (all pitch set to the measured average).
  - Pitch Offset in %.
  - "Smooth Jumps in Pitch", on by default.
  — [Revoice Pro 4.3 manual](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/AdjustingAPTsettings.html)
- [VENDOR DOC] Pitch-transfer tightness, offset and strength can vary along the timeline **(snippet)**. — [Revoice Pro 3.3 manual, APT Setup](https://www.synchroarts.com/manuals/legacy/RevoiceProV3.3/Manual/APT%20Setup.html)
- [VENDOR DOC] Music mode arrived in Revoice Pro 4, with time constants tuned for musical signals **(snippet)**. — [Revoice Pro 4.3 manual, Dialog or Music mode](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/Newtopic45.html)

**Apple Logic Pro Flex Pitch**
- [VENDOR DOC] **Note editing:**
  - Audio sections identified as notes are shown like Piano Roll notes.
  - Notes are moved by dragging, split with the Scissors tool and merged with the Glue tool.
  - **Hotspots** on a selected note: upper-left = pitch drift at the note start, upper-middle = vibrato, upper-right = drift at the note end, lower-left = gain, lower-middle = fine pitch, lower-right = formant shift.
  - No numeric ranges are published.
  — [Logic Pro 10.4 help, Flex Pitch editing](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcpc53e6bef.html)
- [VENDOR DOC] **Pitch quantize:**
  - The Pitch Correction slider increases correction to the right and decreases it to the left. It has no numeric scale.
  - The default target is the nearest chromatic note; Scale Quantize menus set the key and a major or minor scale.
  - The help page does not say whether vibrato or drift are protected.
  — [Logic Pro 10.2.1 help, Quantize pitch](https://help.apple.com/logicpro/mac/10.2.1/en.lproj/lgcp8836920c.html)

**Steinberg Cubase VariAudio 3**
- [VENDOR DOC] **(snippet)** Smart Controls appear on each segment and come in two sets: Show Default and Show All.
  - Straighten Pitch Curve is at the centre of the top edge.
  - Set Range controls at the top-left and top-right limit straightening to a time range, so only that part of the curve is straightened.
  - The Inspector offers Correct Pitch (to the nearest pitch) and Straighten Curve.
  — [steinberg.help, Straightening ranges](https://steinberg.help/nuendo/v12/en/cubase_nuendo/topics/sample_editor_variaudio/sample_editor_variaudio_straightening_ranges_of_micro_pitch_curves_t.html); [Smart Controls](https://steinberg.help/nuendo/v12/en/cubase_nuendo/topics/sample_editor_variaudio/sample_editor_variaudio_smart_controls_r.html); [VariAudio Inspector section](https://steinberg.help/nuendo/v12/en/cubase_nuendo/topics/sample_editor_variaudio/sample_editor_variaudio_section_r.html)
- [REVIEW: SOS, John Walden, May 2019]
  - About 12 Smart Controls appear when All is selected.
  - Pitch Snap Mode can be Absolute or Relative, and Shift overrides snapping.
  - Notes are split or glued at the base of a segment.
  - Straighten Pitch Curve can *reduce or enhance* vibrato-type variation, and range markers keep note onsets and endings out of the effect.
  - Tilt and Tilt Anchor correct drift; Alt tilts the whole segment, while the left or right control tilts only the start or end.
  - Aggressive straightening quickly sounds unnatural.
  — [SOS VariAudio 3](https://www.soundonsound.com/techniques/cubase-pro-using-variaudio-3-pitch-correction)
- [REVIEW: MusicRadar / Computer Music, 10 June 2019]
  - By default a segment shows four handles: bottom = quantize, top = straighten.
  - Show All gives 11 handles, including Volume (lower-right), Tilt (upper corners, with an anchor) and Shift Formant (lower-left). The count differs from SOS's "about 12".
  — [MusicRadar VariAudio 3](https://www.musicradar.com/how-to/how-to-get-your-head-around-cubase-10s-variaudio-3)
- [REVIEW: SOS] The straighten range controls do not limit tilting; tilting still affects note starts and ends **(snippet)**. — [SOS Cubase Pro 10 coverage](https://www.soundonsound.com/node/4920110)

**Waves Tune (scan-based graphical editor)**
- [REVIEW: Mix, Barry Rudolph, 2007]
  - Notes are blocks aligned to a piano keyboard; original pitch is drawn in orange, corrected pitch in green.
  - A note-pitch-change sensitivity control splits melismas and portamento into more segments.
  - Correction controls: **Speed** (how fast pitch is corrected), **Note Transition** (correction speed between note blocks) and **Ratio** (overall intensity).
  - The Vibrato button sets the target to the *average pitch of the detected vibrato*, keeping the vibrato's depth and shape. Removing vibrato leaves only its amplitude component.
  — [Mix field test](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804)
- [REVIEW: MusicRadar, Andy Jones, 13 June 2024]
  - A segmentation section sets the tuning "rules": root, scale, vibrato and strictness.
  - The curve tool keeps the vibrato contour; the line tool gives straight, robotic lines.
  - Speed and Transition at minimum give hard, square tuning lines.
  - Vibrato can be synthetic or natural, with a selectable waveform.
  — [MusicRadar](https://www.musicradar.com/how-to/get-more-from-waves-tune)
- [REVIEW: SOS] Speed governs the first note of a legato phrase, and Note Transition governs how quickly correction is applied as one note moves into the next **(snippet; the exact SOS page is not verified)**.

**Hardware correction analogues**
- [VENDOR DOC] **TC-Helicon VoiceLive Touch 2, Hardtune styles:**
  - *Pop*: classic full-on Hardtune.
  - *Country Gliss*: slides between notes are left uncorrected, but hard correction is applied near scale tones.
  - *Robot*: everything is forced to a single note, and Key is ignored.
  - *Correct Natural*: subtler settings.
  - *Correct Chromatic*: correction without key or scale.
  - *Drone*: forces the voice to the root of the instrument chord.
  - *Gender Bender*: no correction, only shift and gender.
  — [VoiceLive Touch 2 manual, printed pp.27–28](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf)
- [VENDOR DOC] **(snippet)** **TC-Helicon VoiceWorks:**
  - *Amount* runs from 0% to 100%, but 0% does not switch correction off; correction still depends on how far the input is out of tune.
  - *Attack* runs from 0% (slow) to 100% (fast). 16–40% is the most transparent range, and high settings sound robotic.
  - *Window* is the maximum distance from the target that still gets corrected, up to 200 cents.
  - The VoiceLive spec sheet lists the same Amount, Attack and 200-cent window controls.
  — [VoiceWorks Plus manual](https://cf3.zzounds.com/media/voiceworksplus-manual-english-7ecceb38bf5fa65978e96453329604d0.pdf); [VoiceLive spec sheet](https://www.fullcompass.com/common/files/3082-VoiceLiveSpecSheet.pdf). Which PDF each sentence comes from is not verified.
- [REVIEW: SOS, Rory Dow, April 2019] **Roland VT-4:**
  - The Auto Pitch knob gives no correction fully anticlockwise and hard quantization fully clockwise.
  - The Key knob selects 12 major keys; turning it three clicks right gives the relative minor. No other scales are available.
  - Robot mode holds the voice at the note set by Key.
  — [SOS VT-4 review](https://www.soundonsound.com/reviews/roland-vt-4-voice-transformer)
- [VENDOR DOC] **Boss VE-500:** pitch correction is guided by guitar or MIDI, the same way as the harmony function. Modes range from transparent pitch stabilization to hard correction, electronic tones and robot voices. Boss's product page lists no parameters. — [Boss VE-500 page](https://www.boss.info/products/ve-500/)
- [REVIEW: Music Technology, Vic Lennard, April 1990] **Eventide H3000:**
  - Diatonic Shift analyses each incoming note and applies a per-note harmony interval; Expert mode calibrates notes in cents.
  - A "Quantise" function snaps the input to the nearest in-key semitone, but only if the unit is tuned to the song.
  - Vibrato made Quantise warble unless tuning was exact.
  — [muzines archive](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327)

### Inferences
- **Industry standard:** a three-part decomposition (centre + drift + modulation) with separate gains is the de facto standard for offline editing. Melodyne, RePitch, Flex Pitch (drift at start/end + vibrato) and VariAudio (quantize + tilt + straighten) all use it, and Revoice Pro's Music mode (long-term "Tuning" vs short-term "Fit") reaches it from the vocal-alignment side.
- **The pitch centre is not a plain average.** It is weighted toward the stable, central, perceptually dominant part of the note (Melodyne pp.150 and 219–221; SOS 2020; RePitch's "predictor").
- **Two semantics of "correction strength" are documented:**
  - (a) a proportional pull toward the target: RePitch 0–100%, Melodyne double-click / 100%;
  - (b) deviation-dependent and non-linear: Melodyne's macro at low settings only touches badly mistuned notes, and TC-Helicon's Amount/Window depend on how far the input is from the target.
- **Drift models vary:**
  - linear: VariAudio and RePitch Tilt;
  - separate onset and offset drift: Flex Pitch start/end hotspots;
  - an unrestricted slow component: Melodyne drift, Revoice "Tuning".
- **Signed gains with inversion** (Melodyne −100%) and "enhance" (VariAudio straighten) are documented precedents for "negative" or exaggerating controls.
- **Boundary type matters as much as boundary position.** Transitions (pitch, formant, amplitude) only exist across soft (legato) separations.

### Gaps
- No vendor publishes the time constant, filter or model that separates drift from modulation (Melodyne, RePitch, Revoice Pro, Flex Pitch, VariAudio).
- No vendor publishes the centre-weighting formula. Melodyne's description is qualitative.
- Melodyne's modulation/drift maximum (any value above 100%) is not documented in the 2026 manual.
- Numeric ranges for RePitch drift/modulation, all Flex Pitch hotspots and all VariAudio Smart Controls were not found. The current Cubase 14/15 help pages could not be fetched (403; old URLs redirect to archive.steinberg.help).
- The official Waves Tune user guide was not retrieved, so the units and ranges of Speed, Note Transition and Ratio are unverified.

---

## 2. Formant handling: independent formant shift, preservation when notes move, ranges

### Takeaway
Every offline editor here preserves formants when notes are transposed and also offers an independent formant shift. Melodyne goes furthest:
- automatic formant correction with **separate 0–100% amounts for upward and downward transposition**;
- a per-note formant offset in cents, from a few cents to several thousand;
- editable formant *transitions* between notes;
- a track-level formant knob and Sound Editor that work together with per-note offsets.

Flex Pitch, VariAudio and RePitch offer a per-note or per-region formant shift with no published range. Hardware exposes formants as a "gender" control.

### Cited Findings
- [VENDOR DOC] **Melodyne, automatic formant correction:** transposing a note automatically corrects its formants to avoid the "Mickey Mouse" effect. A whole-tone transposition up shifts the formants back down a tone. The Formants Up and Down sliders set the correction separately for upward and downward moves, from none (fully left) to 100% (fully right). Celemony notes that for some instruments, such as acoustic guitar, formants that follow the pitch may sound better. — [M5 manual p.95](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live); [Melodyne editor 5 help, Algorithm Inspector](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_2?env=live)
- [VENDOR DOC] **Melodyne, other formant controls:**
  - *Formant Character* changes the weighting of shifted formants.
  - *Formant Center* applies only to the Universal and Percussive algorithms. With the Melodic, Polyphonic and Percussive Pitched algorithms it is derived from the detected pitches.
  — [M5 manual p.95](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, Formant Tool (per note):**
  - Formants are defined as spectral emphases independent of the fundamental's pitch.
  - Shifts are shown as beams labelled in cents (100 cents = 1 semitone). The usable range runs from a few cents for subtle nuance to several thousand for drastic denaturing.
  - Double-click restores the original.
  - A *Formant Transitions Tool* at the end of a note sets how fast the formants move between adjacent notes. Like pitch transitions, this works only across soft separations.
  — [M5 manual pp.155–157](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, track level vs note level:** the Sound Editor (Studio) and the Track Inspector's Formants knob shift the formant structure of the whole track. The Formant Tool adds a note-based offset on top of that. All three can be used at once. — [M5 manual pp.211–212](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, playback options:**
  - "Tonal" vs "Complex" playback types.
  - "Tonal (high)" for sopranos and very high instruments, which Celemony advises against for normal registers.
  - "Character": *Crisp* uses a smaller processing window for fast changes; *Smooth* uses a larger window and suits sustained sounds, where Crisp can sound restless.
  — [M5 manual p.94](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [REVIEW: SOS 2020] In Melodyne 5, formant changes (like pitch and time changes) apply only to the pitched part of a note, leaving sibilants unchanged. — [SOS Melodyne 5 review](https://www.soundonsound.com/reviews/celemony-melodyne-5)
- [VENDOR DOC] **Logic Flex Pitch:**
  - Each note has a formant-shift hotspot (lower-right).
  - *Formant Track* sets the interval at which formants are tracked along the signal.
  - *Formant Shift* sets how formants respond to pitch shifts; at 0 they move together with the pitch shift. The page does not explain other values.
  - No ranges are published.
  — [Logic 10.4 help](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcpc53e6bef.html); [Logic 10.2.1 help, Flex Pitch algorithm](https://help.apple.com/logicpro/mac/10.2.1/en.lproj/lgcpba8e3301.html)
- [VENDOR DOC] **Cubase VariAudio:** the Shift Formant Smart Control (lower-left of a segment) shifts the segment's formants **(snippet)**. — [steinberg.help Smart Controls](https://steinberg.help/nuendo/v12/en/cubase_nuendo/topics/sample_editor_variaudio/sample_editor_variaudio_smart_controls_r.html); position confirmed by [MusicRadar](https://www.musicradar.com/how-to/how-to-get-your-head-around-cubase-10s-variaudio-3)
- [REVIEW: SOS tutorial] Pushing Shift Formant well above 50% sounds obviously artificial **(snippet; exact SOS page unverified; treat as unverified)**.
- [VENDOR DOC] **RePitch:** the Formants control shifts formant resonances without changing pitch and applies to the whole selected region. Down sounds more masculine; up sounds feminine or "chipmunk". No units or default are documented. — [RePitch 1.4 guide](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/pitch-editing-tools.html)
- [VENDOR DOC] **Revoice Pro APT:**
  - "Formants – Linear shift" shifts formant frequencies, with no documented range.
  - "Advanced Algorithm" tries to preserve the source envelope during pitch correction (off by default; recommended if artefacts appear).
  - "Hi Res Mode" suggested for higher-pitched signals.
  — [Revoice Pro 4.3 manual](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/AdjustingAPTsettings.html)
- [REVIEW: Mix 2007] Waves Tune preserves formants; the global formant-correction on/off is chosen before scanning. — [Mix field test](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804)
- [VENDOR DOC] Waves Tune: formant correction is recommended for vocals and can be changed after scanning **(snippet, from a third-party mirror of the Waves manual)**. — [manual mirror](https://manualmachine.com/wavesaudio/wavestune/6484945-user-guide)
- [VENDOR DOC] **TC-Helicon VoiceLive Touch 2:** Gender from −50 to −1 makes the voice deeper; 1 to 50 makes it more feminine. Hardtune Shift covers ±36 semitones. — [VLT2 manual pp.27–28](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf)
- [REVIEW: SOS 2019] Roland VT-4: the Pitch slider transposes up to an octave either way; the Formant slider gives "gender-bending" results with no numeric range stated. — [SOS VT-4](https://www.soundonsound.com/reviews/roland-vt-4-voice-transformer)
- [ESTABLISHED] The H910-era shifters read RAM at a different rate than it was written, which Eventide likens to changing tape speed. Resampling of this kind moves formants together with pitch; these units had no formant control. — mechanism per [Eventide H910 flashback](https://www.eventideaudio.com/blog/aagnello/50th-flashback-42-h910-harmonizer-product)

### Inferences
- **Formant preservation:** "preserve formants on transposition" is the default for vocals everywhere. Melodyne makes the preservation **amount** adjustable and **asymmetric** (up vs down), and lets the user turn it off for instruments.
- **Formant offset:** an independent formant offset is universal. The best-documented unit is cents (Melodyne), so a cents-based formant control is defensible.
- **Formant transitions:** formant transitions as a parameter separate from pitch transitions (Melodyne) is a little-known but documented idea. It avoids timbre jumps when adjacent notes have different formant offsets.
- **Processing window:** window size is exposed to users as a sound "character" (Melodyne Crisp vs Smooth). This is a documented trade-off: small windows suit fast changes, large windows suit sustained sounds.

### Gaps
- No vendor documents its formant-estimation method (envelope estimator, LPC, cepstrum, etc.) or its accuracy.
- Logic's Formant Shift semantics beyond "0 = formants follow pitch" are undocumented.
- Formant ranges for VariAudio, RePitch, Revoice Pro and Waves Tune are not published.

---

## 3. Sibilants, unvoiced segments, breaths and polyphonic material: handling and documented limitations

### Takeaway
The leading editors detect unvoiced or noisy segments and **exclude them from pitch processing**:
- Melodyne keeps sibilants acoustically unchanged even when the note is shifted, handles mixed voiced-plus-noise moments, and offers a sibilant/pitched balance control from −100% to +100%;
- RePitch marks unvoiced segments, which cannot be pitch-corrected but follow timing edits.

Polyphony is the main limit. Only Melodyne's DNA (Editor and Studio editions) edits notes within chords, and it separates notes by pitch, not by instrument. Flex Pitch, RePitch and Waves Tune are documented as monophonic only. Vendors also warn that reverb and dirty input damage detection.

### Cited Findings
- [VENDOR DOC] **Melodyne, what counts as a sibilant:** for vocals, fricatives and digraphs (s, z, ch, zh), fragments such as k and t, and inhalation or exhalation noise between words. More generally, any part of the signal that is mostly noise. — [M5 manual pp.67, 135, 164](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, how sibilants are handled:**
  - With the Melodic algorithm, sibilants stay unchanged when their syllable is moved in pitch. In the manual's example word "sweet", only "wee" changes pitch.
  - Timing edits never squeeze or stretch sibilants.
  - Borderline cases where sibilant and pitched components sound at the same time are handled.
  - The Correct Pitch macro moves sibilants visually but not acoustically. Sibilants can still be pitch-shifted manually as an effect.
  — [M5 manual pp.67–68, 135](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, Sibilant Balance Tool:**
  - Dragging up attenuates the pitched part; dragging down attenuates the sibilants.
  - Double-click sets −100% (sibilants muted).
  - Celemony suggests −40% to −10% as a de-esser replacement, about −80% for backing vocals or doubles, and splitting into ±100% tracks for separate effects processing.
  - The tool acts only on the noise component, so blended moments are handled.
  - Only available with the Melodic and Percussive Pitched algorithms.
  — [M5 manual pp.163–165](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, sibilant detection:**
  - Exists only in the Melodic and Percussive Pitched algorithms (on by default in Melodic, off in Percussive Pitched).
  - Old version-4 projects must be re-detected to use it, which loses all previous edits.
  - Detection can be adjusted with the Sibilant Range Tool in Note Assignment Mode.
  — [M5 manual pp.66–67, 165, 219](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- **Conflict:** SOS's July 2020 review said sibilant classification could not be manually overridden ([SOS](https://www.soundonsound.com/reviews/celemony-melodyne-5)). The 2026 manual documents the Sibilant Range Tool ([M5 manual p.165](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)). This was presumably added after the review, but I did not verify that.
- [VENDOR DOC] **Melodyne, input quality:**
  - Melodic material is monophonic, but reverb makes notes overlap and creates a kind of polyphony, so Celemony asks for the driest recording possible.
  - Melodyne should go in the first insert slot, before reverb, echo or distortion.
  — [M5 manual pp.9, 67](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne, detection limits and algorithms:**
  - Detection cannot always be perfect, especially on polyphonic material; users should check it in Note Assignment Mode.
  - Algorithms: Melodic (voice, speech, sax, flute, monophonic bass), Percussive, Percussive Pitched (808, tabla), Polyphonic Sustain or Decay, and Universal.
  - Universal shows all notes at the same pitch and disables scale functions, and the Attack Speed tool is unavailable with it.
  — [M5 manual pp.64–66](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne DNA:** edits individual notes inside chords (piano, guitar), but separates notes **by pitch, not by instrument**. Two instruments playing the same note on one track produce a single blob. — [M5 manual p.68](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne editions:** Essential and Assistant handle monophonic sources only; Editor adds DNA polyphonic editing; Studio adds multitrack note editing and the Sound Editor. — [Celemony "What can Melodyne do"](https://scd-assets.celemony.com/en/melodyne/what-can-melodyne-do)
- [VENDOR DOC] **Melodyne, robustness and switching:**
  - An optional "robust pitch curve" mode is offered for instruments with "technical" polyphony, such as electric upright bass or FM synths.
  - Switching algorithm triggers a new analysis and discards earlier edits.
  — [Melodyne editor 5 help, Algorithm Inspector](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_2?env=live)
- [REVIEW: SOS, Feb 2023] **RePitch:**
  - Monophonic only.
  - Unvoiced segments (breaths, consonants) are shown in green, cannot be pitch-corrected and follow warp timing edits.
  - Detection sometimes splits or merges notes, or places fragments an octave or two off, and there is no sensitivity setting.
  — [SOS RePitch review](https://www.soundonsound.com/reviews/synchro-arts-repitch)
- [VENDOR DOC] **Logic Flex Pitch:** pitch quantizing is accurate only on monophonic regions; avoid regions with chords or unpitched sounds. — [Logic 10.2.1 help](https://help.apple.com/logicpro/mac/10.2.1/en.lproj/lgcp8836920c.html)
- [REVIEW: Mix 2007] Waves Tune corrects monophonic sources. — [Mix field test](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804)
- [REVIEW: SOS 2019] For VariAudio, clean up breaths, plosives and sibilance (and comp) first, then render a clean event. — [SOS VariAudio 3](https://www.soundonsound.com/techniques/cubase-pro-using-variaudio-3-pitch-correction)
- [VENDOR DOC] **Eventide H90:**
  - The Diatonic algorithm tracks monophonically and works best on single, isolated notes and octaves.
  - The separate Polyphony algorithm uses "SIFT" (Spectral Instantaneous Frequency Tracking), which Eventide claims has "zero tracking errors" (vendor claim).
  — [Eventide H90 manual, Pitch algorithms](https://cdn.eventideaudio.com/manuals/h90/1.7.1/content/algorithms/pitch.html)
- [REVIEW: Valhalla DSP blog, Sean Costello] Autocorrelation-based splice selection (as in the H949) works best on near-periodic, monophonic material such as voice or single guitar lines, and degrades on chords and drums **(snippet)**. — [Valhalla DSP, H949 and de-glitching](https://valhalladsp.com/2010/05/07/pitch-shifting-the-h949-and-de-glitching/)
- [REVIEW: Music Technology 1990] The H3000 treats mono and polyphonic lines differently and must be told which it is getting. Limiting the note range improves accuracy and speed. — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327)
- [VENDOR DOC] **TC-Helicon VoiceLive Touch 2:** the global "Pitch Cor Amt" applies light chromatic correction. The singer hears slight chorusing (the difference between sung and corrected pitch), which TC-Helicon calls normal. It is switched off in Talk mode and is not meant to produce the Auto-Tune effect even at maximum. — [VLT2 manual, Setup menu, printed p.58](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf)

### Inferences
- **Voiced/unvoiced handling:** the documented best practice is to split each frame into a harmonic and a noise component, pitch-shift and formant-process only the harmonic part, leave unvoiced segments alone, and let them follow timing. This matches ZYGOTE TUNE rules 5 and 6 (no correction on unvoiced segments; don't destroy consonants).
- **Sibilant/pitched balance:** this is a low-cost by-product once the harmonic/noise split exists (Melodyne Sibilant Balance).
- **Polyphony:** only DNA-class offline analysis attempts it, and even DNA cannot separate instruments playing the same pitch. A real-time vocal plugin should state plainly that it is monophonic (ZYGOTE TUNE rule 12).
- **Reverb:** reverb counts as a source of "polyphony" and is a documented reason for detection failures. Insert position and dry input belong in ZYGOTE TUNE's user guidance.

### Gaps
- No vendor documents its voiced/unvoiced classifier or sibilant detector (features, thresholds) or reports accuracy figures.
- No VariAudio documentation was found on unvoiced handling or polyphonic limits (official pages blocked).
- I found no published benchmark of octave-error rates for any of these editors.

---

## 4. Latency and workflow: offline analysis, ARA 2, and what needs offline analysis versus real time

### Takeaway
All the graphical editors need the **whole clip analysed before editing**: through a "transfer" or "capture" recording pass (Melodyne, RePitch non-ARA), a scan (Waves Tune) or a detection step (VariAudio, Flex Pitch). ARA 2 removes the transfer step by giving the plug-in direct access to the host's audio files and musical data such as tempo and chords.

The features that depend on seeing the whole note or phrase are inherently offline or high-latency:
- perceptually weighted note centres over complete notes;
- user-corrected segmentation;
- per-note macros with memory;
- timing edits;
- DNA polyphony.

Real-time hardware offers only amount/attack/window or style presets. One documented real-time datum: Waves Tune's plug-in latency is 3,072 samples at 44.1/48 kHz.

### Cited Findings
- [VENDOR DOC] **Melodyne transfer (non-ARA):**
  - The plug-in must record its own copy of the passages played back in the DAW (Transfer button, then play) before it can detect and display notes.
  - Celemony says transfers take more effort than one would like but are the only way around the limits of real-time plug-in interfaces. ARA removes the need.
  - Detection time and memory scale mainly with the number of notes: files longer than an hour are slow, and files longer than two hours may be impossible to load.
  — [M5 manual pp.9, 34–35](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC] **Melodyne with and without ARA:** Melodyne runs as VST3, AU, AAX or ARA. Without ARA, the transfer takes some time. With ARA, DAW tracks open directly and musical parameters are exchanged. — [Celemony](https://scd-assets.celemony.com/en/melodyne/what-can-melodyne-do)
- [VENDOR DOC] **Melodyne, ARA-specific behaviour:**
  - Melodyne can import the DAW's chord track over ARA, and later chord changes in the DAW are reflected immediately.
  - Melodyne 5.3 is required for ARA in Pro Tools 2022.9.
  — [M5 manual p.222 and version history](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live)
- [VENDOR DOC / REFERENCE] **ARA history (snippets):**
  - Developed by Celemony with PreSonus and first presented in autumn 2011; the SDK has been open source under Apache 2.0 since May 2021. — [Wikipedia, Audio Random Access](https://en.wikipedia.org/wiki/Audio_Random_Access)
  - ARA 2 was announced at NAMM 2018. — [KVR](https://www.kvraudio.com/news/40087)
  - In Cubase, ARA 2 keeps all of Melodyne's editing features, including blobs from several tracks in one editor, and needs Melodyne ≥ 4.2.2. — [SOS](https://www.soundonsound.com/techniques/cubase-pro-workflow-benefits-melodyne-ara-2)
  - Pro Tools gained Melodyne ARA in version 2022.9. — [Avid](https://www.avid.com/resource-center/ara-melodyne)
- [VENDOR DOC] Synchro Arts tools support ARA in Pro Tools 2024.6 and later **(snippet)**. — [Synchro Arts](https://www.synchroarts.com/pro-tools-ara-integration)
- [REVIEW: SOS 2023] **RePitch workflow:**
  - The real-time version needs a "capture" playback pass.
  - The ARA version starts working immediately. At review time it ran only in VST/AU ARA hosts, not Pro Tools.
  - Edits can cascade to doubles through VocAlign (SynchroLink).
  — [SOS RePitch](https://www.soundonsound.com/reviews/synchro-arts-repitch)
- [VENDOR DOC] RePitch: changing the Macro re-analyses the captured audio and discards manual edits once the user accepts a warning. — [RePitch 1.4 guide](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/pitch-editing-tools.html)
- [REVIEW: Mix 2007] **Waves Tune:**
  - The audio must be scanned before any correction.
  - It holds up to 10 minutes of audio, with 32 undo steps.
  - **Latency is 3,072 samples at 44.1/48 kHz and 6,144 samples at 88.2/96 kHz.** The workaround is to offset a copied track or rely on host delay compensation.
  — [Mix field test](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804)
- [VENDOR DOC] Waves Tune shows the intended correction while scanning but bypasses the audible correction until the scan finishes; analysis is limited to a session window **(snippet, third-party manual mirror and blog)**. — [manual mirror](https://manualmachine.com/wavesaudio/wavestune/6484945-user-guide); [blog summary](https://josephnilo.com/blog/waves-tune-explained/)
- [VENDOR DOC] **Logic Flex Pitch:**
  - Choosing a flex algorithm switches Freeze Mode to Source Only.
  - Flex Pitch in the Tracks area requires "Show Advanced Tools".
  — [Logic 10.2.1 help](https://help.apple.com/logicpro/mac/10.2.1/en.lproj/lgcpba8e3301.html); [Logic 10.4 help](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcpc53e6bef.html)
- [REVIEW: SOS 2019] VariAudio: "Edit VariAudio" runs an initial pitch detection that overlays segments and the pitch curve. — [SOS VariAudio 3](https://www.soundonsound.com/techniques/cubase-pro-using-variaudio-3-pitch-correction)
- [REVIEW: Music Technology 1990] Eventide H3000: a wider note range increases the delay before harmonies appear. The reviewer could not measure the latency. — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327)
- [VENDOR DOC] **Real-time hardware:**
  - VoiceLive Touch 2 Key = Auto analyses chords from guitar, music player, MIDI keyboard or the RoomSense mics. A fixed key with a major or minor scale is the alternative.
  - Boss VE-500 is guided by guitar or MIDI.
  - Neither publishes its correction latency.
  — [VLT2 manual](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf); [Boss](https://www.boss.info/products/ve-500/)

### Inferences
- **Offline-only or high-latency features:**
  - whole-note perceptual centres (computed over the complete pitch curve);
  - user-corrected segmentation;
  - re-detection when switching algorithm;
  - per-note macro memory;
  - timing tools (time handles, attack speed);
  - DNA polyphony;
  - redraw tools (RePitch Draw, Melodyne curve editing).
- **ARA 2 is the documented bridge.** Its SDK is Apache-2.0 [per Wikipedia, snippet]; whether that is compatible with ZYGOTE TUNE's licence and distribution is still to be verified. A plug-in can add an ARA "studio" mode for offline-grade analysis without a transfer pass.
- **Without ARA,** the documented fallback is Melodyne/RePitch-style capture. It is workable but criticized as extra effort, and Celemony itself says it exists only because real-time plug-in interfaces impose it.
- **Latency reporting:** Waves Tune's documented 3,072-sample latency shows that a graphical tool built on a real-time plug-in API had to report non-trivial latency to the host. ZYGOTE TUNE must report latency per mode (rule 13).

### Gaps
- Correction latency for TC-Helicon, Roland VT-4, Boss VE-500 and the H3000 is not documented in the sources found.
- Current Waves Tune latency and session limits could not be confirmed from an official 2026 Waves document.
- Whether Ableton Live hosts Melodyne via ARA was not established from the sources read (the manual edition I read is labelled for Live 12.4, but that is not evidence of ARA support).

---

## 5. Hardware and historical pitch shifters: documented methods (delay-line splice/crossfade, de-glitching), latency, character, legacy

### Takeaway
Eventide documents its **H910** Harmonizer (mid-1970s) as a circular delay buffer read at a different rate than it is written, like a tape-speed change. When the read pointer runs out of buffer it must **jump**; the H910 softened the jump with a crossfade between two offset taps at *random* splice points, producing the famous "glitch". The **H949** (1979) offered a slow-crossfade algorithm (no hard glitches, but "swimming" at extreme ratios) and an optional board that chose splice points by **autocorrelation**: the first intelligent real-time de-glitching. It also introduced **MicroPitch**, small detunings for doubling. The **H3000** (1987) added intelligent **diatonic** shifting from analysis of the input pitch, including an early input-quantize mode. Modern Eventide products re-implement these splice behaviours as selectable "characters".

### Cited Findings
- [VENDOR DOC] **H910, mechanism:**
  - Audio is read from RAM at a different rate than it was written, which Eventide likens to changing tape speed.
  - The circular delay buffer was typically 20–30 ms. For real-time use the maximum delay should stay around 20 ms.
  - When the delay must jump abruptly, the result is the glitch. Two offset delays were crossfaded at the splice, but phase cancellation could still cause soft dropouts.
  - Glitches become more frequent the further the ratio is from unison.
  — [Eventide H910 flashback](https://www.eventideaudio.com/blog/aagnello/50th-flashback-42-h910-harmonizer-product)
- [VENDOR DOC] **H910, specifications:**
  - Manual pitch ratio from 0.50 to 2.00 (an octave down to an octave up); control-voltage range of two octaves.
  - Anti-Feedback varies the pitch by a few cents around unison at its maximum setting.
  - Optional two-octave keyboard (middle C = ratio 1.00) with Glide, able to control up to three H910s.
  - Built from CMOS logic chips; PCB laid out around 1974.
  — [Eventide H910 flashback](https://www.eventideaudio.com/blog/aagnello/50th-flashback-42-h910-harmonizer-product)
- [VENDOR DOC] **H910, splices:** splice points were chosen at random, like an angled tape splice, so results were uneven. A real-time shifter may make hundreds of splices where a tape editor makes about a dozen. The unit offered about 100 ms of delay and used 4k-bit RAM. — [Eventide "Ding Dong! The Glitch is Dead"](https://www.eventideaudio.com/?p=102032)
- [VENDOR DOC] **H949 (1979), algorithms and de-glitching:**
  - Algorithm #1 was a slow, gentle crossfade with no hard glitches but a "swimming" effect at extreme ratios.
  - Algorithm #2 was H910-like.
  - Intelligent de-glitching by autocorrelation needed many thousands of multiplications per second. It shipped as the optional LU-618 "Lupine" board, using Reticon analog CCD correlators, priced at US$740 in 1979. Eventide calls it the first intelligent real-time de-glitching hardware.
  — [Eventide "Ding Dong!"](https://www.eventideaudio.com/?p=102032); [Eventide Flashback 7.1](https://www.eventideaudio.com/blog/flashback-7-1-the-h949-harmonizer/)
- [VENDOR DOC] **H949, hardware:**
  - 16K memory addressed by four AM2901 bit-slice ALUs.
  - 16 instructions and 16 memory addresses per sample period, about 20 µs assuming a 50 kHz sample rate.
  - The H949 introduced the term "micropitch" and had fine enough resolution for tuning use.
  — [Eventide Flashback 7.1](https://www.eventideaudio.com/blog/flashback-7-1-the-h949-harmonizer/)
- [UNVERIFIED] MicroPitch is credited with 0.1% resolution and a proprietary single-sideband modulation technique for small shifts **(snippets; source attribution unclear; treat as unverified)**.
- [REVIEW/PAPER: Valhalla DSP] **(snippet)**
  - In two-tap shifters, the crossfade between read taps causes a level dip heard as stuttering.
  - The H949 approach (described with reference to an Anthony Agnello patent) compares the two delayed signals to find maximum phase similarity, not just zero crossings.
  — [Valhalla DSP](https://valhalladsp.com/2010/05/07/pitch-shifting-the-h949-and-de-glitching/)
- [VENDOR DOC] **Eventide H90 (modern re-implementations):**
  - H910/H949 splice types: *H910* (free-running LC master clock that drifts, which Eventide says brings the glitch back), *H949-1* (glitches increase away from 1:1, best for small ratios), *H949-2* (much less glitching but adds coloration, best for extreme ratios) and *Modern* (more DSP, even less glitching).
  - Pitch control modes: Normal, Micro (fine control around unison) and Chromatic.
  - *MicroPitch*: voice A shifts up from unison to +50 cents and voice B down to −50 cents; modulation rate 0.1–10 Hz. Eventide pitches it for vocal doubling and thickening.
  - *PolyFlex* detune ±50 cents.
  - *Diatonic*: 13 scales and a LEARN key function.
  — [H90 manual](https://cdn.eventideaudio.com/manuals/h90/1.7.1/content/algorithms/pitch.html)
- [REVIEW: MusicRadar retrospective] The H3000 debuted in 1987 as an "intelligent pitch-changer" making stereo harmonies in a chosen key. It is generally credited as the first intelligent diatonic shifter **(snippet)**. — [MusicRadar vintage icons H3000](https://www.musicradar.com/news/vintage-music-tech-icons-Eventide-H3000)
- [REVIEW: Music Technology, April 1990] **H3000 in use:**
  - Diatonic intervals span −1 to +1 octave.
  - Diatonic delay goes up to 1 s.
  - The unit is 16-bit / 44.1 kHz.
  - Quantise had to be used sparingly; vibrato caused problems unless tuning was exact.
  - The reviewer found it always glitched a little, especially in Diatonic Shift; restricting the lowest note helped.
  — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327)
- [VENDOR DOC] **TC-Helicon:** Hardtune styles (Pop, Country Gliss, Robot, Correct Natural, Correct Chromatic, Drone, Gender Bender), Shift ±36 semitones and Gender ±50. Key can be Auto, from chords detected on guitar, aux, MIDI or room mics, or fixed with a major or minor scale. — [VLT2 manual](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf)
- [VENDOR DOC] **TC-Helicon (snippet):** Amount, Attack and a 200-cent Window, with transparent correction at Attack 16–40% and robotic results at high values. — [VoiceWorks Plus manual](https://cf3.zzounds.com/media/voiceworksplus-manual-english-7ecceb38bf5fa65978e96453329604d0.pdf); [VoiceLive spec sheet](https://www.fullcompass.com/common/files/3082-VoiceLiveSpecSheet.pdf)
- [VENDOR DOC] TC-Helicon VoiceTone C1: the Attack control ranges from no audible correction (gender-only use) up to hard settings where tuning becomes an effect **(snippet)**. — [VoiceTone C1 manual](https://www.fullcompass.com/common/files/14025-TCHeliconVoiceToneC1Manual.pdf)
- [REVIEW: SOS 2019] **Roland VT-4:**
  - Auto Pitch runs continuously from off to hard-quantized.
  - Major or relative-minor keys only.
  - Eight Robot variations, some using feedback for a '70s sci-fi comb-filter sound.
  - MIDI notes control the Robot/Vocoder carrier.
  - Tracking was excellent, with no odd glitches.
  — [SOS VT-4](https://www.soundonsound.com/reviews/roland-vt-4-voice-transformer)
- [VENDOR DOC] **Boss VE-500:** transparent pitch stabilization; alternative modes for hard correction, electronic tones and robot voices; guided by guitar or MIDI. — [Boss VE-500](https://www.boss.info/products/ve-500/)
- [ESTABLISHED] A variable-rate read of a circular buffer with crossfaded splices is the basic time-domain pitch-shifting method. Choosing splice points by signal similarity (autocorrelation) is the core idea behind later overlap-add (SOLA/PSOLA-family) shifters. *(The lineage is a general DSP observation, not an Eventide claim.)*

### Inferences
- **Three documented generations of real-time shifting:**
  - (1) random splices: H910 glitch;
  - (2) slow crossfades: H949 Alg #1, no glitch but "swimming";
  - (3) signal-adaptive splice points: H949 autocorrelation option.
  Eventide's own modern emulation frames the remaining trade-off as **glitch vs coloration** (H949-1 vs H949-2 vs Modern).
- **Elements that became standard in later products:**
  - micro-detune doubling (MicroPitch at ±50 cents in modern Eventide);
  - key-aware diatonic processing driven by input pitch analysis (H3000);
  - "amount / attack / window" real-time correction semantics (TC-Helicon); attack is the hardware ancestor of "retune speed" **[HYPOTHESIS: analogy, not documented lineage]**;
  - gender/formant macros on live hardware.
- **Vibrato breaks naive quantization.** The H3000 Quantise problems are a 1990 field report of what happens when every movement of the input is quantized. That is exactly ZYGOTE TUNE rules 8 and 9 (don't flatten all vibrato; not every pitch movement is an error).
- **Glide-preserving style:** TC-Helicon's "Country Gliss" (slides left uncorrected, notes hard-corrected near scale tones) is a documented hardware precedent for correcting notes while leaving transitions alone.

### Gaps
- No primary Eventide document on H3000 de-glitching or splice logic was found.
- Correction latency for any of these hardware units is undocumented in the sources found.
- The Boss VE-500 Parameter Guide (the PDF with the PITCH CORRECT parameters) was not retrieved: the owner's manual PDF is encrypted, and the Parameter Guide is a separate download.
- The original H949 MicroPitch method and resolution are unverified.

---

## 6. Reviews: strengths, artefacts and weaknesses

### Takeaway
Reviewers praise Melodyne for natural results and its centre/drift/modulation tools; RePitch for its interface, drawing tools and VocAlign integration; VariAudio for efficiency; and Waves Tune for sound quality. The recurring weaknesses:
- automatic detection or segmentation errors without user sensitivity control (RePitch);
- macros that cannot touch drift or vibrato (RePitch);
- unnatural results from aggressive straightening (VariAudio) or heavy formant shifts;
- slow, meticulous manual work (Waves Tune);
- chord and sibilant analysis that is "fussy" or vocal-biased (Melodyne 5);
- historical hardware glitches and vibrato warble (H3000).

I found **no independent, controlled A/B artefact benchmark** across these editors; artefact claims are qualitative.

### Cited Findings
- [REVIEW: SOS, Sam Inglis, July 2020] **Melodyne 5:**
  - Strengths: Sibilant Balance is a big time-saver; the Leveling macro works on polyphonic material too; the new pitch-centre maths reduces manual chopping.
  - Weaknesses: Sibilant Balance can't boost a consonant without splitting it out; chord detection puts in too many chord changes and depends on the source; Leveling above about 25% on drums caused abrupt jumps in cymbal spill; sibilant detection is aimed at vocals and largely ignores noise in instrument recordings.
  — [SOS Melodyne 5](https://www.soundonsound.com/reviews/celemony-melodyne-5)
- [REVIEW: SOS, Sam Inglis, Feb 2023] **RePitch:**
  - Strengths: clean interface with a "heat map" of processed areas; a Draw tool with no direct Melodyne equivalent; strong documentation and VocAlign integration; results can match Melodyne in skilled hands.
  - Weaknesses: limited macros; slow undo of Draw edits; heavy Draw edits can cause artefacts; vibrato needs a light touch; Melodyne's modulation and drift tools are judged more natural and easier to apply to multiple selections; detection errors with no sensitivity control.
  — [SOS RePitch](https://www.soundonsound.com/reviews/synchro-arts-repitch)
- [REVIEW: SOS, John Walden, May 2019] VariAudio 3: the author says it sets the bar for efficient vocal pitch correction, but natural results still need manual input and critical listening, and over-straightening sounds unnatural. — [SOS VariAudio 3](https://www.soundonsound.com/techniques/cubase-pro-using-variaudio-3-pitch-correction)
- [REVIEW: Attack Magazine] Logic Pro X's Flex Pitch: results sound good for note fixes and whole-vocal shifts, but calling it Apple's answer to Melodyne overstates it **(snippet)**. User forum and blog reports of Flex Pitch artefacts are anecdotal and are excluded here. — [Attack Magazine Logic Pro X review](https://attackmagazine.com/reviews/gear-software/apple-logic-pro-x/5)
- [REVIEW: Mix, Barry Rudolph, 2007] Waves Tune: praised for elegant operation and sound quality, and for preserving formants and vibrato character. Extreme settings sound jagged and robotically quantized; tuning is time-intensive; latency needs a workaround in some hosts. — [Mix field test](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804)
- [REVIEW: MusicRadar, 13 June 2024] Waves Tune: the interface looks dated, and the plug-in does little beyond its core features. It is praised for natural tuning more than for the hard Auto-Tune character. — [MusicRadar](https://www.musicradar.com/how-to/get-more-from-waves-tune)
- [REVIEW: Music Technology, April 1990] Eventide H3000:
  - Persistent slight glitching, especially in Diatonic Shift.
  - More output noise than the reviewer expected.
  - Correcting one vocal took about an hour, much of it spent finding a drop-out point to stop vibrato warble.
  - Overall a professional unit that takes time to master.
  — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327)
- [REVIEW: SOS, Rory Dow, April 2019] Roland VT-4: pitch correction was fast and accurate with excellent tracking and no glitches, but scales are limited to major and relative minor. — [SOS VT-4](https://www.soundonsound.com/reviews/roland-vt-4-voice-transformer)

### Inferences
- **The two most-cited user pain points:** (a) segmentation and detection errors the user cannot steer, and (b) correction that ignores the centre/drift/vibrato structure (macros that only snap note centres). Both are design targets ZYGOTE TUNE can measure (rule 16: no superiority claims without benchmarks).
- **Over-processing:** "unnatural with aggressive settings" appears for straightening (VariAudio) and formant shifting (VariAudio, snippet). Sensible default ranges and perceptual guard-rails are worth designing in.

### Gaps
- No independent, quantitative artefact or accuracy comparison of Melodyne, RePitch, VariAudio, Flex Pitch and Waves Tune was found.
- No 2025–2026 review of the newest versions (Melodyne 5.x, RePitch 2.x, Cubase 14/15 VariAudio) was read. The RePitch 2.0 manual exists ([PDF](https://www.synchroarts.com/manuals/RePitchV2/repitch_manual_2.0.1.pdf)) but was not analysed.

---

## 7. Implications for ZYGOTE TUNE

### Takeaway
ZYGOTE TUNE can borrow the **data model** of the offline editors, so its real-time engine thinks in notes:
- note objects with soft/hard boundaries;
- a perceptually weighted pitch centre;
- separate signed gains for drift and modulation;
- transitions as first-class objects;
- voiced/unvoiced separation;
- asymmetric formant preservation plus an independent formant offset in cents.

What a real-time plugin cannot borrow is the **whole-note foresight** behind those editors' centres and segmentation, plus user-corrected analysis, polyphonic note separation and timing edits. These need bounded lookahead (with honestly reported latency) or an optional ARA 2 / capture-based "studio" mode.

### Cited Findings (evidence base for the lessons below; see sections 1–6 for details)
- **Centre / drift / modulation:** decomposition with signed gains; 100% = original, 0% = flat, −100% = inverted — [M5 manual pp.153–154](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). Revoice Pro's long-term "Tuning" vs short-term "Fit" (0–100% each) — [Revoice Pro 4.3](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/AdjustingAPTsettings.html). VariAudio straighten can reduce *or enhance* vibrato — [SOS](https://www.soundonsound.com/techniques/cubase-pro-using-variaudio-3-pitch-correction).
- **Centre computation:** centre computed over the whole note with the middle weighted more; the Melodyne 5 "musically weighted" method — [M5 manual pp.150, 219–221](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live).
- **Non-linear correction strength:** Melodyne's macro at low settings touches only badly mistuned notes — [M5 manual p.133](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). TC-Helicon Amount/Window (200 cents; snippet) — [VoiceWorks manual](https://cf3.zzounds.com/media/voiceworksplus-manual-english-7ecceb38bf5fa65978e96453329604d0.pdf).
- **Transitions:** soft vs hard separations govern pitch, formant and amplitude transitions — [M5 manual pp.151, 157, 175](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). Separate Speed vs Note Transition in Waves Tune — [Mix](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804). "Country Gliss" leaves slides uncorrected — [VLT2 manual](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf).
- **Vibrato:** Waves Tune targets the average pitch of the vibrato — [Mix](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804). H3000 Quantise warbled on vibrato — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327). "Separate Notes as Trills" — [M5 manual p.176](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live).
- **Unvoiced segments:** sibilants left unaltered, blended moments handled, Sibilant Balance −100% to +100% — [M5 manual pp.67–68, 163–165](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). RePitch unvoiced segments are not pitch-corrected — [SOS](https://www.soundonsound.com/reviews/synchro-arts-repitch).
- **Formants:** separate Up/Down formant-correction amounts; Formant Tool in cents (a few to several thousand); formant transitions — [M5 manual pp.95, 155–157](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). Gender ±50 — [VLT2 manual](https://vintageking.com/cdn/shop/files/tc_helicon_voicelive_touch_2_manual.pdf).
- **Register / voice type:** RePitch's five pitch ranges — [SOS](https://www.soundonsound.com/reviews/synchro-arts-repitch). Waves Tune bass/baritone/soprano range — [MusicRadar](https://www.musicradar.com/how-to/get-more-from-waves-tune). Melodyne "Tonal (high)" — [M5 manual p.94](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). H3000 note-range limiting improves accuracy and speed — [muzines](https://www.muzines.co.uk/articles/eventide-h3000-ultra-harmoniser/327). Revoice Hi Res Mode for high voices — [Revoice Pro 4.3](https://www.synchroarts.com/manuals/legacy/RevoiceProV4.3/Manual/AdjustingAPTsettings.html).
- **Processing character:** Crisp (small window) vs Smooth (large window) — [M5 manual p.94](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). Robust pitch-curve option — [Melodyne editor help](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_2?env=live).
- **Humanization:** Random Deviations (slight/moderate/drastic) — [M5 manual pp.151–152](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). MicroPitch ±50 cents — [H90 manual](https://cdn.eventideaudio.com/manuals/h90/1.7.1/content/algorithms/pitch.html).
- **Manual edits vs automation:** Melodyne excludes hand-tuned notes from macros by default and remembers per-note settings — [M5 manual p.134](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live). RePitch macro changes discard manual edits — [RePitch guide](https://www.synchroarts.com/manuals/RePitchV1/Manual/HTML/pitch-editing-tools.html).
- **Offline access and latency:** transfer/capture vs ARA — [M5 manual p.34](https://helpcenter.celemony.com/M5/pdf/melodyneStudio5/en?env=live); [Celemony](https://scd-assets.celemony.com/en/melodyne/what-can-melodyne-do). ARA SDK under Apache 2.0 (snippet) — [Wikipedia](https://en.wikipedia.org/wiki/Audio_Random_Access). Waves Tune latency 3,072 samples — [Mix](https://www.mixonline.com/technology/field-test-waves-tune-pitch-correction-plug-369804).
- **Splice-based shifting:** glitch vs swimming vs coloration trade-offs — [Eventide](https://www.eventideaudio.com/?p=102032); [H90 manual](https://cdn.eventideaudio.com/manuals/h90/1.7.1/content/algorithms/pitch.html).

### Inferences (concrete design lessons)
1. **Note segmentation as a first-class, steerable process.**
   - Run a causal note tracker that emits note objects (onset, provisional centre, voicing, boundary type) within the lookahead budget.
   - Classify each boundary as *soft* (legato: carries a transition, keeps correction state continuous) or *hard* (re-articulation or silence: resets the correction state, no transition), following Melodyne's soft/hard semantics.
   - Expose a **note sensitivity** control, as Waves Tune does. Its absence in RePitch was criticized.
   - In studio mode, allow split/join, and recompute the centre after each split, as Melodyne does.
2. **Centre estimator: perceptual, robust, progressive.**
   - Weight frames by stability and loudness, and down-weight onset and offset glides and quiet, unstable frames (Melodyne 5's documented behaviour).
   - In real time, refine the centre progressively as the note sustains: an early estimate from the lookahead window, converging as more of the note arrives. Optionally freeze it after a confidence threshold so the target does not wander. [HYPOTHESIS: design, not vendor-documented]
3. **Signed component gains with editor-style semantics.**
   - Model each note as F0(t) = centre + drift(t) + modulation(t) + transition(t) [HYPOTHESIS: a formalization consistent with the documented controls].
   - Give each component a gain where 100% = keep, 0% = remove and negative = invert. Allow >100% (enhance) where safe: VariAudio documents "enhance" and Melodyne documents inversion.
   - This gives a principled home for "negative" settings, as an exaggerate/invert family rather than an ad-hoc hack.
   - The centre pull is separate: 0–100% toward the target note, the same semantics as Melodyne's macro and RePitch's Pitch Correction.
4. **Deviation-dependent correction curve.**
   - Provide *tolerance* (dead-band) and *window* (maximum correctable deviation) parameters, plus an amount curve that can leave nearly in-tune notes alone at low settings, as Melodyne's macro and TC-Helicon's Amount/Window do.
   - This is the documented way to keep identity while fixing only the clear misses.
5. **Separate time constants for different musical moments.**
   - (a) phrase-onset capture: Waves Tune Speed for the first note of a phrase;
   - (b) note-to-note transition time: Note Transition, Melodyne's transition steepness;
   - (c) sustain behaviour: drift and modulation gains.
   - Offer a "protect glides" style in which transitions keep their natural shape while note bodies are corrected (TC-Helicon Country Gliss).
6. **Drift model with explicit onset and offset parts.**
   - Combine Flex Pitch's start/end drift hotspots and VariAudio/RePitch tilt into one model: onset glide + body tilt/slow drift + offset glide. Each gets its own gain, and a range limit (like VariAudio's Set Range) excludes onsets and endings from straightening.
7. **Vibrato-aware targets.**
   - Compute the target from the centre with modulation excluded: the Waves Tune vibrato average, and Melodyne's drift slider leaving vibrato untouched. Never quantize raw instantaneous F0 during vibrato (the documented H3000 Quantise warble).
   - Studio option: the equivalent of "Separate Notes as Trills", correcting the extremes of trills or an unruly vibrato.
8. **Voiced/unvoiced split before any processing.**
   - Use a harmonic + noise decomposition. Pitch and formant processing apply to the harmonic part only; unvoiced or sibilant segments pass through unchanged and follow timing only. This is Melodyne's and RePitch's documented behaviour, and ZYGOTE TUNE rules 5 and 6.
   - An optional **sibilant balance** (−100% to +100%) is then almost free.
9. **Formant independence, done as documented by the best editor.**
   - (a) Preservation amount, *separately for upward and downward shifts* (Melodyne Formants Up/Down 0–100%).
   - (b) Independent formant offset in cents, per note in studio mode and global in real time.
   - (c) Formant-transition smoothing between notes with different offsets.
   - (d) An optional character/weighting control (Melodyne Formant Character).
   - (e) A "gender" macro mapped onto (b) for live users, as TC-Helicon and Roland VT-4 do.
10. **Voice-type / register selection constrains the tracker.**
    - Every analysis system here asks for or benefits from a range: RePitch five ranges, Waves Tune bass/baritone/soprano, Melodyne Tonal (high), H3000 note-range limiting, Revoice Hi Res.
    - Use the voice type to restrict the F0 search range (fewer octave errors, lower detection latency) and to choose processing parameters per register.
11. **Character and robustness modes.**
    - Expose a window-size character (Crisp vs Smooth, as in Melodyne) or adapt it automatically to note type: short window on fast passages and onsets, long window on sustains.
    - Offer a "robust tracking" mode for breathy, distorted or doubled sources (Melodyne robust pitch curve).
12. **Deterministic humanization.**
    - Melodyne's Random Deviations (slight/moderate/drastic) and Eventide MicroPitch (±50 cents, slow modulation) are documented precedents for humanize/double features.
    - ZYGOTE TUNE should implement them with seeded, reproducible generators to stay deterministic.
13. **Manual intent wins.**
    - In studio mode, automatic macros must never overwrite manual note edits by default, and should remember per-note settings (Melodyne).
    - Avoid the RePitch anti-pattern where changing a macro discards manual edits.
14. **Real time vs offline: an explicit split.**
    - *Can borrow* in real time (with bounded lookahead): note objects; soft/hard boundaries; progressive centres; component gains; tolerance and window; separate transition timing; glide protection; voiced/unvoiced gating; formant preservation and offset; register constraints; character modes; deterministic humanize; key and scale (including key from MIDI or a sidechain, as hardware does with guitar or MIDI guidance).
    - *Cannot borrow without offline access*: true whole-note centres from the very first sample; user-corrected segmentation; retroactive re-analysis; DNA-style polyphonic note editing; time and attack-speed edits; redrawn curves; macros applied to whole takes with per-note memory.
    - Provide these in an optional **ARA 2 studio mode** (SDK under Apache 2.0 per Wikipedia, snippet; still to be verified for ZYGOTE TUNE's licence and distribution) and/or a capture-based fallback, like Melodyne's and RePitch's transfer/capture.
15. **Latency honesty.**
    - Report the exact latency per mode to the host. Waves Tune's documented 3,072 samples at 44.1/48 kHz shows graphical tools still incur real latency.
    - Offer a low-latency live mode, documenting that live monitoring of corrected pitch can sound like chorusing to the singer (TC-Helicon note).
16. **Optional vintage character.** Eventide documents the glitch / swimming / coloration trade-off of splice-based shifting and still sells it as selectable "splice types". A clean primary engine can offer an *optional* vintage-splice character for robotic or electronic presets, clearly separated from the transparent path.
17. **Benchmark targets drawn from documented complaints.**
    - Measure segmentation errors (splits, merges, octave fragments; the RePitch criticism).
    - Measure how naturally vibrato and drift edits sound (Melodyne vs RePitch comparison).
    - Measure artefacts at aggressive straightening and large formant shifts (VariAudio notes).
    - Measure vibrato warble under hard correction (H3000 lesson).
    - This gives the "beyond competitors" claims a falsifiable basis (rule 16).

### Gaps
- No vendor documents the numeric separation between drift and vibrato, the centre-weighting formula, the voiced/unvoiced classifier or the formant estimator. ZYGOTE TUNE must derive these from the scientific literature (other researchers' scope) and validate them with its own tests.
- No independent quantitative benchmark of offline editors exists in the sources found. ZYGOTE TUNE will need its own corpus and metrics before claiming superiority.
- Apache-2.0 ARA SDK compatibility with ZYGOTE TUNE's licence and distribution model, and the JUCE/ARA integration path, were not verified in this research.
- Exact parameters of the current Cubase VariAudio, Waves Tune and Boss VE-500 could not be confirmed from primary 2026 documents (blocked or encrypted pages).
