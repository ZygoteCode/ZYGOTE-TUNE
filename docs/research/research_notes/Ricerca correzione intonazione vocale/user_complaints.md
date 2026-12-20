# User complaints about vocal pitch-correction tools: a convenience-sample catalogue (as of 20 December 2026)

Scope: the Auto-Tune family (Auto-Tune Pro / Pro X, EFX+, Unlimited, AutoTune 2026, AutoTune Advanced, Auto-Key), Slate Digital MetaTune, Waves Tune / Waves Tune Real-Time, Nuro Audio Xpitch, Celemony Melodyne, Logic Flex Pitch / Pitch Correction, Cubase VariAudio / PitchCorrect, iZotope Nectar, Auburn Sounds Graillon, MeldaProduction MAutoPitch, Image-Line Pitcher, Cockos ReaTune, x42-Autotune.

## 1. Which problems recur, how often, how severe, and what causes them?

### Takeaway
In the sample I could reach (about 40 user threads, 12 read in full, plus vendor documentation and reviews), the most common user reports were software-reliability failures (crashes, analysis bugs, MIDI routing) and audible resynthesis artefacts. Next came warble/flutter, clicks and pops at attacks, silent analysis errors, latency while tracking, and octave errors. The vendors' own work from 2021 to 2026 (MetaTune's Note Stabilizer and Sustain, AutoTune 2026's Humanize and FlexTune, AutoTune Advanced's vibrato engine) shows that they see target flutter and the loss of vibrato and expressiveness as the main sound-quality complaint. Reddit could not be accessed and Gearspace was visible only through snippets. Sound-quality complaints are therefore probably under-counted compared with bug reports.

### Cited Findings

#### Method notes, labels and access limits (method notes, not claims)
- **Reddit:** every reddit.com-restricted query failed. The search tool reported that the domain is not accessible to its user agent. None of the subreddits in the brief is represented: r/audioengineering, r/WeAreTheMusicMakers, r/edmproduction, r/makinghiphop, r/mixingmastering, r/musicproduction, r/Reaper, r/FL_Studio, r/ableton and r/Logic_Studio.
- **Gearspace:** thread pages returned HTTP 403 to the fetch tool. All Gearspace evidence below comes from search-engine summaries.
- **Apple Support Community:** one thread (6856889) redirected to support.apple.com and was probably removed. The other Apple threads were seen only as search results.
- **Not reached:** VI-Control, the Celemony user forum, the Slate community and forum.cockos.com. YouTube was not used.
- **Labels:**
  - **F** = page opened and read. **S** = seen only through a search-engine summary. S claims are second-hand, their dates are mostly unverified, and the claim-to-thread mapping is sometimes inferred from the thread title.
  - **[USER REPORT xN]** = N distinct threads in this sample support the statement. "users=k" means k distinct users confirm it inside one thread.
  - All counts come from a convenience sample. They are not population statistics.
- **Severity:**
  - **S3:** ruins the take or session, or makes the tool unusable for the task (needs re-recording, manual repair or another tool).
  - **S2:** clearly audible degradation that experienced users can usually work around.
  - **S1:** cosmetic, or friction in the workflow.
- **Cause codes:**
  - **DSP:** limitation of the detection or shifting algorithm.
  - **CONFIG:** user settings.
  - **SOURCE:** performance or recording problems (pitchy singing, bleed, reverb, noise).
  - **EXPECT:** unrealistic expectation.
  - **SW:** software engineering or host integration (bugs, crashes, licensing, routing, latency compensation).

#### Tally of the convenience sample (sources for every count are in the category bullets below)

| ID | Complaint type | User threads in sample (F / S) | Vendor and review sources | Typical severity | Main attributed cause(s) | Products named |
|---|---|---|---|---|---|---|
| C1 | Unstable target: warble, flutter, trill between adjacent notes | 4 (2F incl. 1 magazine reader Q&A; 2S) | 2 | S2–S3 | CONFIG + SOURCE + DSP | Auto-Tune, Waves Tune RT, ReaTune, MetaTune |
| C2 | Octave errors | 3 (1F, 2S) | 2 | S3 per affected note | DSP + CONFIG | Auto-Tune (Graph), VariAudio, Melodyne |
| C3 | Silent pitch mis-measurement; stale or misaligned analysis | 4 (2F, 2S) | 1 (vendor-acknowledged bug) | S3 (silent) | SW | VariAudio, Waves Tune, Flex Pitch |
| C4 | Resynthesis artefacts (mechanical, "digital", ringing, chorus-like) | 6 (1F, 5S) | 1 | S2 (S3 when present without edits) | DSP + SOURCE + SW | VariAudio, Flex Pitch, Auto-Tune EFX 3, Auria ReTune |
| C5 | Unwanted robotic sound when a natural result was intended | 3, overlapping C1 (2F, 1S) | 4 | S2 | CONFIG + EXPECT | Auto-Tune, Waves Tune RT |
| C6 | Formant problems (missing control, formant crashes, image shift); no direct "chipmunk/thin/nasal" thread reachable | 4 (1F, 3S) | 5 | S2 (S3 for crashes) | DSP + SW | VariAudio, MAutoPitch, AutoTune 2026, Graillon |
| C7 | Damaged consonants and sibilants | 1 (F) | 3 | S2 | DSP | VariAudio, Melodyne |
| C8 | Clicks, pops, deformed attacks | 4 (3F, 1S), plus 1 title-only | 3 | S3 | DSP + CONFIG + SW | Auto-Tune Pro X, Melodyne, Waves Tune / Tune RT, Auto-Tune EFX 3 |
| C9 | Flattened vibrato, static long notes | 2 (1F, 1S) | 4 | S1–S2 (S3 for artist identity) | design + CONFIG | Auto-Tune, Flex Pitch, MetaTune |
| C10 | Runs and melismas, short notes, slides, transitions | 0 direct (Reddit inaccessible) | 5 | S2 | design + CONFIG | Auto-Tune, Waves Tune RT, MetaTune |
| C11 | Breathy, falsetto or quiet notes not tracked | 1 (S) | 2 | S2 | DSP + CONFIG | Auto-Tune |
| C12 | Very low or very high voices | 1 (S) | 3 | S2 | CONFIG + DSP | Auto-Tune, Nectar |
| C13 | Noisy or reverberant sources | 2 (1F, 1S) | 3 | S2 | SOURCE + DSP | Flex Pitch, several |
| C14 | Harmonies, doubles, polyphonic bleed | 2 (1F, 1S) | 2 | S2 | EXPECT + phase interaction | Waves Tune RT, Auto-Tune, Melodyne |
| C15 | Latency while tracking | 4 (1F with 7 users; 3S) | 7 | S3 for tracking and live use | DSP trade-off + SW | Nectar 3, Waves Tune RT, PitchCorrect, MetaTune, AutoTune 2026 |
| C16 | Crashes, CPU, instability, licensing, GPU | 9 (2F, 7S) | 2 | S3 | SW | Auto-Tune Unlimited / Pro / EFX+, VariAudio, Flex Pitch, MetaTune |
| C17 | Interface complexity, presets | 2 indirect (S); 0 complaints about presets | 2 | S1 | UX | Auto-Tune Graph mode, DAW-native tools |
| C18 | Unpredictable behaviour | 4 (3F, 1S) | 1 | S2–S3 | SW | VariAudio, Waves Tune / Tune RT, Flex Pitch, Auto-Tune in Mixcraft |
| C19 | Key/scale detection mistakes | 1 aggregated (S) | 3 | S1–S2 | DSP ambiguity + CONFIG | Auto-Key |
| C20 | MIDI target-mode problems | 4 (0F, 4S) | 1 | S2 | SW / host routing | Waves Tune RT, Pitcher, x42-Autotune, Auto-Tune |
| C21 | Stereo image wander | 1 (F) | 0 | S2 | design | MAutoPitch |

Ranking by number of user threads in the sample: C16 (9), then C4 (6). C1, C3, C6, C8, C15, C18 and C20 have 4 each. C2 and C5 have 3. C9, C13, C14 and C17 have 2. C7, C11, C12, C19 and C21 have 1, and C10 has none.

#### C1. Unstable target selection: warble, flutter, trilling between adjacent notes
- [USER REPORT x2, S] Two Gearspace threads titled "Autotune artifacts" discuss a warbling artefact. The visible reply says Auto mode works well only for singers who already pitch well, and recommends manual graphical tuning or Melodyne. Which of the two threads holds this reply is not confirmed, and the dates are not verified. Sources: [Gearspace 571828](https://gearspace.com/threads/autotune-artifacts.571828/); [Gearspace 1018137](https://gearspace.com/threads/autotune-artifacts.1018137/)
- [USER REPORT x1, F] A reader described their corrected male vocal as warbly and fake. Paul White blamed the chromatic scale: on vibrato-heavy or bend-heavy singing it makes the plug-in trill between adjacent semitones. He advised setting the real key and scale (Sound On Sound Q&A, February 2004). Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [USER REPORT x1, F; users=2] Distortion and artefacts grew as Waves Tune Real-Time's Note Transition approached 0.1, while changing Speed made no difference. The poster says the same happened with Antares Auto-Tune and ReaTune. The reply blames extreme settings and source problems (Waves forum, 20–24 February 2025). Source: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906)
- [REVIEW, F] Sound On Sound's MetaTune review (John Walden, December 2021) describes "fluttering" under hard real-time correction, as the engine struggles to choose a target. MetaTune's Note Stabilizer addresses this by ignoring pitch variations shorter than 40, 80 or 200 ms, at the cost of about 280 ms of extra latency. Source: [SOS MetaTune review](https://www.soundonsound.com/reviews/slate-digital-metatune)
- [VENDOR FAQ, S] Slate support says slower speeds make pitch warbles and quick note snaps less likely. Source: [Slate support](https://support.slatedigital.com/hc/en-us/articles/4410715588883-How-to-use-virtual-microphone-emulations-with-MetaTune)
- **Severity:** S2–S3 (sustained notes can become unusable).
- **Cause:**
  - CONFIG: chromatic scale, very fast speed or transition.
  - SOURCE: vibrato and bends.
  - DSP: real-time target selection has no hysteresis; the vendor fix costs latency.

#### C2. Octave errors
- [USER REPORT x1, S] Gearspace: in Graphical mode, certain notes were tracked an octave too high or too low. MIDI triggering and exporting the settings helped but did not cure it (date not verified). Source: [Gearspace 643174](https://gearspace.com/threads/autotune-tracking-error.643174/)
- [USER REPORT x1, F] VariAudio (thread tagged Cubase 10): some notes were detected an octave off. Dragging them moves the note by 12 semitones instead of fixing the detection, and leaving them causes audible artefacts. Posted 9 December 2019, with no replies visible. Source: [Steinberg forum 138354](https://forums.steinberg.net/t/incorrect-octave-detection-in-variaudio/138354)
- [USER REPORT x1, S] Cakewalk forum thread on vocal growl and tuning (Melodyne): some voices have such a pronounced octave component that the detector jumps to it (date not verified). Source: [Cakewalk forum 66217](https://discuss.cakewalk.com/topic/66217-the-joys-of-vocal-growl-and-vocal-tuning)
- [VENDOR FAQ, S] The Auto-Tune 7 manual says the design target is pitches up to C6. Above C6 the detector may occasionally read the pitch an octave low, because it interprets a two-cycle repetition as one cycle. The Bass Instrument input type detects down to 25 Hz. Source: [Auto-Tune 7 manual, Scribd copy](https://www.scribd.com/document/427349143/AT7-manual-pdf)
- [VENDOR FAQ, S] Celemony: a note detected in the wrong octave sounds unnatural when transposed. The fix is to correct the detection in Note Assignment mode rather than move the note, and entering that mode discards the undo history. Source: [Celemony Note Assignment Mode](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_1?env=live)
- **Severity:** S3 per affected note (a correction in the wrong octave is unusable), though offline tools allow manual repair.
- **Cause:**
  - DSP: ambiguity between halving and doubling the period; strong subharmonics in growl.
  - CONFIG: input type or range.

#### C3. Silent pitch mis-measurement; stale or misaligned analysis
- [USER REPORT x1, F; about 3 users confirming] Steinberg forum thread "Cubase VariAudio is a con", started 3 October 2024. Source: [Steinberg forum 940832](https://forums.steinberg.net/t/cubase-variaudio-is-a-con-it-doesnt-render-correctly-never-has-and-steinberg-know-it/940832)
  - Sine tones at known pitches read off-pitch in VariAudio.
  - After snapping to 0%, the rendered notes measured 15–40 cents off in WaveLab, and the outcome per note was unpredictable.
  - The poster tested Cubase 5 to 12. A later reply on Cubase 13 says the report was classified as out of scope.
  - Workarounds in the thread: null-test the render, or re-record it through the audio interface.
- [USER REPORT x1, F; users=3] Waves Tune: some notes were scanned into a different region from the rest of the vocal, which caused glitches and pops. A community reply explains that Waves Tune is not ARA-compatible, so moving audio after the scan misaligns the analysis (26–28 July 2020). Source: [Waves forum 1734](https://forum.waves.com/t/waves-tune-glitching/1734)
- [USER REPORT x2, S] Two Apple Support Community threads, titled "All notes on logic Flex Pitch are the Same" and "Logic Pro X: Flex Pitch issues since the update 10.7.6". Their contents were not opened. Sources: [Apple thread 254490684](https://discussions-jp-prz.apple.com/thread/254490684); [Apple thread 254532939](https://discussions-jp-prz.apple.com/thread/254532939)
- [VENDOR FAQ, S] Apple confirms that Logic Pro 10.7.5 and 10.7.6 on macOS Ventura can assign audio analysed with Flex Pitch to note C0. The fix is to update and re-analyse. Source: [Apple Support 101946](https://support.apple.com/en-by/101946)
- **Severity:** S3. These errors are silent: users can ship mistuned audio, or lose trust in the tool.
- **Cause:** SW (analysis caching and invalidation, or a render path that differs from the display), not an inherent DSP limit.

#### C4. Resynthesis artefacts: mechanical, "digital", metallic, ringing, chorus-like
- [USER REPORT x1, F; users=2] VariAudio produced audible artefacts immediately after analysis, before any edit (12 April 2021). A reply from 15 September 2023 (Cubase 12) lists tonal "zzz" sibilants, a roomy sound and distortion. That user keeps an uncorrected copy of each track to comp from. Source: [Steinberg forum 711694](https://forums.steinberg.net/t/variaudio-digital-sounding-artifacts-immediately-after-analyzing/711694)
- [USER REPORT x1, S] After updating to Cubase 11, VariAudio made everything sound mechanical, and the character remained even after the edits were undone (date not verified). Source: [Steinberg forum 159359](https://forums.steinberg.net/t/vari-audio-sound-mechanic/159359)
- [USER REPORT x2, S] Logic Flex Pitch. Thread 6856889 now redirects to support.apple.com. Sources: [Apple thread 6856889](https://discussions.apple.com/thread/6856889); [Apple thread 8465657](https://discussions.apple.com/thread/8465657)
  - One poster says artefacts appear roughly 25–30% of the time, especially on large octave jumps. A commenter suspects room reverb or background noise, since dry tracks sound fine.
  - A thread on Logic 10.4.1 reports vibrato being misread, plus artefacts.
- [USER REPORT x1, S] Auto-Tune EFX 3 on a lower vocal produced harsh ringing from about 8 kHz upward. A reply suggests isolating the line on a duplicate track (date not verified). Source: [Recording.org](https://recording.org/comment/problem-auto-tune)
- [USER REPORT x1, S] Auria's ReTune (a different product from Cockos ReaTune) produced harsh digital distortion on nearly all notes. Toggling an "invert" parameter was suggested. Source: [Auria forum](https://d4.drumagog.com/auria-forum/viewtopic.php?p=14943)
- [REVIEW, S] Mike Senior (Sound On Sound) says the most common artefacts on noisy material are a loss of high end and a coloured, softened, chorus-like tone. Source: [SOS technique article](https://www.soundonsound.com/techniques/pitch-correcting-vocals-melodyne)
- **Severity:** S2, or S3 when artefacts appear without any edits.
- **Cause:**
  - DSP: analysis-resynthesis is not transparent even at unity, and large shifts make it worse.
  - SOURCE: reverb and noise.
  - SW: regressions in particular versions.

#### C5. Unwanted robotic or artificial sound when a natural result was intended
- [USER REPORT x3, overlapping C1] Three of the C1 threads (links in C1):
  - The Gearspace Auto-mode reply (S).
  - The SOS reader's "fake" vocal (F).
  - The Waves forum reply that blames extreme settings (F).
- [REVIEW, F] Paul White: Auto-Tune corrects pitch errors, not wrong notes, so some poorly pitched singers cannot be fixed. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [VENDOR FAQ, S] Slate says retune speed is the single biggest cause of robotic vocals. It recommends keeping formant preservation on and correcting only where needed. Source: [Slate Digital article](https://slatedigital.com/?p=32014)
- [VENDOR FAQ, S] Antares recommends starting at 50 ms or slower for transparent correction. Source: [Antares guide](https://antarestech.com/blog/pitch-correction-the-complete-guide-to-tuning-vocals)
- [VENDOR FAQ, S] Waves says snapping a note flat onto its exact pitch centre sounds unnatural. Source: [Waves article](https://www.waves.com/how-to-correct-vocal-pitch-more-naturally)
- [VENDOR FAQ, S] Apple says the right Pitch Correction Response value depends on singing style, tempo, vibrato and accuracy. Source: [Apple MainStage/Logic guide](https://support.apple.com/en-am/guide/mainstage/lgcef2835c07/mac)
- **Severity:** S2.
- **Cause:** CONFIG plus EXPECT (Auto mode applied to a pitchy performance).

#### C6. Formant problems
- [USER REPORT x2, S] Moving the formant slider or handle in VariAudio 3 almost always caused a hard crash after the Cubase 10.0.10 patch. A Windows 10 thread reports formant-shift crashes too. Sources: [Steinberg 119706](https://forums.steinberg.net/t/formant-in-variaudio-3-crashes-cubase-10/119706); [Steinberg 126458](https://forums.steinberg.net/t/variaudio-formant-shift-cubase-crashes-windows-10/126458)
- [USER REPORT x1, S] An older Steinberg forum answer said VariAudio had no formant correction: Cubase's Elastique modes have it, but VariAudio does not use them. This predates VariAudio 3, which has the formant control mentioned in the crash threads above. Source: [Steinberg 638495](https://forums.steinberg.net/t/variaudio-and-formants/638495)
- [USER REPORT x1, F; 4 users including the developer] A user applied MAutoPitch to a stereo XY guitar to lower the formants slightly (15 May – 1 July 2024). Source: [KVR 8909236](https://www.kvraudio.com/forum/viewtopic.php?p=8909236)
  - The stereo image wandered over time even with the formant shift at 0.
  - Changing the Width setting slightly fixed most of it.
  - The developer said any pitch change inherently alters the sound, and that the plug-in runs in M/S by default to avoid image problems.
- [REVIEW, F] AutoTune 2026 has no formant control. The Throat/Formant option of AutoTune Artist is not included (SOS, January 2026). Source: [SOS AutoTune 2026 review](https://www.soundonsound.com/reviews/antares-autotune-2026)
- [VENDOR FAQ, S] Graillon added formant shifting only in version 3 (October 2024). Its formant contour can be disabled or scaled from 0 to 100%. Source: [Auburn Sounds blog](https://www.auburnsounds.com/blog/Introducing-Graillon-3.html)
- [VENDOR FAQ, S] Slate and Sonarworks both say naive shifting moves the formants with the pitch, which sounds chipmunk-like upward and dull downward, and that large upward moves need formant compensation. Sources: [Slate](https://slatedigital.com/?p=32014); [Sonarworks](https://www.sonarworks.com/blog/?p=10469)
- [REVIEW, S] Craig Anderton (Sound On Sound) says a small amount of formant compensation can bring the timbre of corrected notes back in line. Source: [SOS](https://www.soundonsound.com/node/4903987)
- I found no reachable user thread that specifically complains of "chipmunk", "thin" or "nasal" corrected vocals. Reddit, where such threads are likely, was inaccessible.
- **Severity:** S2, or S3 for the crashes.
- **Cause:**
  - DSP: envelope preservation is missing or limited for large shifts.
  - SW: crashes.
  - Product segmentation: formant control is left out of some editions.

#### C7. Damaged consonants and sibilants
- [USER REPORT x1, F] VariAudio produced tonal "zzz" sibilants. Source: [Steinberg forum 711694](https://forums.steinberg.net/t/variaudio-digital-sounding-artifacts-immediately-after-analyzing/711694)
- [VENDOR FAQ, S] Celemony: Melodyne's Melodic algorithm detects sibilants, including fricatives, stops such as t and k, and breath noise. It shows them hatched and treats them differently during pitch and timing edits. Source: [Celemony help](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_AudioAlgorithms)
- [REVIEW, S] Sound On Sound's Melodyne 5 review: sibilants are mostly noise, so pitch-shifting them only degrades them. Melodyne applies pitch, formant and time changes to the pitched part only. Source: [SOS Melodyne 5 review](https://www.soundonsound.com/reviews/celemony-melodyne-5)
- [REVIEW, S] MusicTech: earlier Melodyne versions could not tell sung vowels from consonants. Reducing sibilance by more than about 50% tends to turn it into an unvoiced "th". Source: [MusicTech review](https://www.musictech.com/reviews/plug-ins/the-big-review-celemony-melodyne-5/)
- **Severity:** S2.
- **Cause:** DSP (unvoiced noise treated as pitched). The fact that Celemony added explicit unvoiced handling suggests this was a known complaint.

#### C8. Clicks, pops and deformed attacks
- [USER REPORT x1, F] Studio One 5.5 on macOS (M1 and Intel machines), with Auto-Tune Pro X and Melodyne Essential 5.3. The poster gets random clicks and low-frequency pops on strong transients (the start of a chorus, powerful notes) and at fades. No replies (3 February 2025). Source: [Studio One forum](https://studiooneforum.com/threads/clicks-pops-auto-tune-and-melodyne-in-studio-one.456/)
- [USER REPORT x1, F; users=3] Waves Tune Real-Time on a live vocal in SuperRack SoundGrid (27 March – 14 April 2025). Source: [Waves forum 11189](https://forum.waves.com/t/waves-tune-real-time-artifacts/11189)
  - Rapid repeated popping and clicking plus ringing, only in the processed signal.
  - The community suspects buffer size, and suggests raising Speed and Note Transition and adding Tolerance.
- [USER REPORT x1, F] Waves Tune glitches and pops caused by misaligned scans. Source: [Waves forum 1734](https://forum.waves.com/t/waves-tune-glitching/1734)
- [USER REPORT, title only] A Waves forum thread titled "Waves Tune clicks and pops not present in Waves Tune Realtime" (not opened). Source: [Waves forum 5448](https://forum.waves.com/t/waves-tune-clicks-and-pops-not-present-in-waves-tune-realtime/5448)
- [USER REPORT x1, S] The Auto-Tune EFX 3 high-frequency ringing from C4. Source: [Recording.org](https://recording.org/comment/problem-auto-tune)
- [VENDOR FAQ, S] Sweetwater: if a waveform contains many otherwise inaudible spikes, Auto-Tune may try to tune them and create clicks. Source: [Sweetwater](https://www.sweetwater.com/sweetcare/articles/autotune-pc-add-clicks-audio/)
- [VENDOR FAQ, S] The Auto-Tune Realtime Advanced manual advises a "choosier" (lower) Tracking value against clicks and pops, and warns that a setting that is too relaxed may introduce distortion. Source: [UA-hosted manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- [VENDOR FAQ, S] Antares' AutoTune 2026 pitch-tracking post: on a clean signal, clicks, pops or erratic glitches in a sustained note point to the tracking setting. Source: [Antares blog](https://www.antarestech.com/blog/pitch-tracking-in-autotune-2026)
- **Severity:** S3 (clicks must be edited out).
- **Cause:**
  - DSP: decisions at voicing changes and onsets; discontinuities in the shift ratio.
  - CONFIG: tracking setting.
  - SW: buffers and the host.

#### C9. Flattened vibrato and static long notes
- [USER REPORT x1, F] The SOS reader's warble came from vibrato and bends trilling under the chromatic scale. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [USER REPORT x1, S] Flex Pitch on Logic 10.4.1 misread vibrato. Source: [Apple thread 8465657](https://discussions.apple.com/thread/8465657)
- [REVIEW, F] Sound On Sound's MetaTune review. Source: [SOS MetaTune review](https://www.soundonsound.com/reviews/slate-digital-metatune)
  - It is hard to find a single setting that handles both note onsets and natural vibrato in sustained notes.
  - Strong, wide vibrato on sustained notes still causes problems; this is the review's only listed Con.
  - MetaTune's Sustain control adapts Speed to note length, and negative values give harder tuning while keeping vibrato on sustained notes.
- [VENDOR FAQ, S] Antares Humanize: raise it when sustained notes sound unnaturally static. Source: [UA-hosted manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
- [VENDOR FAQ, F] Antares launched AutoTune Advanced on 24 September 2026. Source: [Music Business Worldwide, 28 Sep 2026](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
  - Its patent-pending DVA engine detects a singer's vibrato and leaves it intact.
  - The CEO describes the complaint about pitch correction since 1997 as the singer being taken out of the singing.
- [REVIEW, F] Paul White found Auto-Tune's built-in vibrato section mechanical and synth-like. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- **Severity:** S1–S2 sonically, but S3 for an artist's vocal identity.
- **Cause:** design (one time constant cannot separate vibrato from pitch error) plus CONFIG.

#### C10. Runs and melismas, short notes, slides and portamento, transitions
- I found no reachable user thread focused on this; the Reddit communities where such threads are likely were inaccessible. The evidence comes from reviews and vendors:
- [REVIEW, F] Paul White: the fastest Retune setting strips scoops, bends and vibrato. Halfway or slower lets them through while sustained notes are still pulled into pitch. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [REVIEW, F] The trade-off between onsets and vibrato in the MetaTune review (C9). Source: [SOS MetaTune review](https://www.soundonsound.com/reviews/slate-digital-metatune)
- [VENDOR FAQ, S] Antares' gospel and worship post. It recommends Flex-Tune. Source: [Antares blog](https://www.antarestech.com/blog/autotune-in-gospel-and-worship-music-getting-natural-sounding-correction-for-live-performance)
  - The wrong retune speed damages melisma.
  - A scale that is too narrow flags intentional blue notes and chromatic passing tones as errors.
- [VENDOR FAQ, S] Waves: the default 120 ms note transition reacts too slowly for fast vocal delivery. Source: [Waves tips](https://waves.com/vocal-pitch-correction-tips)
- [REVIEW, S] Nail The Mix: for quick, intricate runs, less correction is better. Source: [Nail The Mix](https://www.nailthemix.com/?p=10034)
- **Severity:** S2.
- **Cause:** design (fixed retune and transition constants) plus CONFIG.

#### C11. Breathy, falsetto and quiet notes
- [USER REPORT x1, S] On Gearspace, Auto-Tune ignored vocal notes until the user drove the preamp harder. Source: [Gearspace 1197068](https://gearspace.com/threads/auto-tune-issues.1197068/)
- [VENDOR FAQ, S] Antares: pitch detection needs a periodically repeating waveform. The default Tracking value is 50, and noisy or unusually breathy vocals may need a more relaxed setting. Source: [Antares help](https://help.antarestech.com/hc/en-us/articles/41115327742740-What-does-the-Tracking-knob-and-other-controls-do-in-Auto-Tune-Pro)
- **Severity:** S2.
- **Cause:**
  - DSP: low periodicity.
  - CONFIG: tracking setting and input gain.

#### C12. Very low and very high voices
- [USER REPORT x1, S] The high-frequency ringing on a lower vocal with Auto-Tune EFX 3. Source: [Recording.org](https://recording.org/comment/problem-auto-tune)
- [VENDOR FAQ, S] Auto-Tune 7's C6 design limit and 25 Hz Bass mode (C2). Source: [Auto-Tune 7 manual](https://www.scribd.com/document/427349143/AT7-manual-pdf)
- [VENDOR FAQ, S] Nectar 3: switch the vocal register to Low or High if pitch correction produces artefacts. Source: [iZotope Nectar 3 manual](https://s3.amazonaws.com/izotopedownloads/docs/nectar300/en/pitch/index.html)
- [VENDOR FAQ, S] Antares asks users to pick the input type that matches the source: Soprano, Alto/Tenor, Low Male, Instrument or Bass Instrument. Source: [Antares EFX+ guide, PDF](https://r2.gear4music.com/media/70/709346/download_709346.pdf)
- **Severity:** S2.
- **Cause:** CONFIG (register) plus DSP.

#### C13. Noisy and reverberant sources
- [USER REPORT x1, S] A commenter on the Flex Pitch artefacts thread blames reverb and background noise. Source: [Apple thread 6856889](https://discussions.apple.com/thread/6856889)
- [USER REPORT x1, F] A Waves forum reply lists interfering voices and aggressive denoising or de-reverb among the source causes of artefacts. Source: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906)
- [REVIEW, F] Paul White: spill, delay or reverb may pass through uncorrected or stop the plug-in from working, so use a clean, untreated take. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [VENDOR FAQ, S] Antares: when multiple voices or instruments overlap, no tracking setting can untangle the waveforms. Source: [Antares blog](https://www.antarestech.com/blog/pitch-tracking-in-autotune-2026)
- **Severity:** S2.
- **Cause:** SOURCE plus DSP.

#### C14. Harmonies, doubles and polyphonic bleed
- [USER REPORT x1, F] Artefacts appeared when iZotope Vocal Doubler (panned) was combined with auto-tune, including distortion in one headphone side. Source: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906)
- [USER REPORT x1, S] A Cakewalk user uses a note-centring slider to clean up artefacts when tuning vocal layers. Source: [Cakewalk forum 66217](https://discuss.cakewalk.com/topic/66217-the-joys-of-vocal-growl-and-vocal-tuning)
- [VENDOR FAQ, S] Antares requires a single voice or a monophonic instrument, with no chords or simultaneous pitches. Source: [Antares EFX+ guide](https://r2.gear4music.com/media/70/709346/download_709346.pdf)
- [REVIEW, S] A Real Recording School lesson stresses polarity and phase relationships when pitch-correcting doubles. Source: [LinkedIn Learning / Lynda](https://origin-www.lynda.com/Pro-Tools-tutorials/Do-Auto-Tune-your-vocal-doubles/622049/2818043-4.html)
- **Severity:** S2.
- **Cause:** EXPECT (polyphony) plus phase interaction between independently tuned layers.

#### C15. Latency while tracking
- [USER REPORT x1, F; users=7] Nectar 3's pitch correction is too laggy for live tracking (thread from 10 April 2020). Source: [KVR 7721761](https://www.kvraudio.com/forum/viewtopic.php?p=7721761)
  - One user saw Ableton report 194 ms of plug-in delay (2 June 2023).
  - iZotope replied that Nectar 3's algorithms are suited to mix production, not performance.
- [USER REPORT x1, S] A live-band user found Waves Tune Real-Time on Cubasis for iOS unusably laggy. Source: [Steinberg forum 736795](https://forums.steinberg.net/t/cubasis-ios-waves-real-time-autotune-latency/736795)
- [USER REPORT x1, S] A KVR loopback test found Waves Tune Real-Time's output a couple of samples late, although the plug-in reports zero latency. Source: [KVR 8046289](https://www.kvraudio.com/forum/viewtopic.php?p=8046289)
- [USER REPORT x1, S] Cubase PitchCorrect's latency of roughly 40 ms at 44.1 kHz is described as impossible to reduce for that type of algorithm. Source: [Steinberg forum 600951](https://forums.steinberg.net/t/pitchcorrect-a-simple-request-or-not/600951)
- [REVIEW, F] MetaTune: Note Stabilizer adds about 280 ms, while negative Speed values add no lookahead and suit live use. Source: [SOS MetaTune review](https://www.soundonsound.com/reviews/slate-digital-metatune)
- [REVIEW, F] AutoTune 2026: the highest-quality mode costs 58 ms. In low-latency mode Cubase reported 2.3 ms (Modern) and 0.8 ms (Classic). Source: [SOS AutoTune 2026 review](https://www.soundonsound.com/reviews/antares-autotune-2026)
- [VENDOR FAQ, S] Antares published a workaround article for Low Latency mode not working in Auto-Tune Pro X 10.6.0. Source: [Antares help](https://help.antarestech.com/hc/en-us/articles/47201781644948-Low-Latency-Mode-Not-Working)
- [VENDOR FAQ, F] Antares claims AutoTune Advanced's Live mode stays under 1 ms at every sample rate, with 0.84 ms at 44.1 kHz; the buffer size and host are not stated. Source: [Music Business Worldwide](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
- [VENDOR FAQ, S] Nectar 2: Mixing mode uses lookahead for better pitch results, while Tracking mode has very little latency but lower quality. Source: [iZotope help](https://help.izotope.com/nectar2/content/nectar%202%20help%20documentation/delay%20compensation.htm)
- [VENDOR FAQ, S] Waves Tune Real-Time is listed as zero or near-zero latency depending on pitch, and reports zero latency to the host. Source: [Waves product page](https://waves.com/plugins/waves-tune-real-time)
- [VENDOR FAQ, S] ReaTune's live-input mode trades latency against CPU. Source: [Cockos wiki](https://www.cockos.com/wiki/index.php/ReaTune)
- **Severity:** S3 for tracking and live use.
- **Cause:**
  - DSP trade-off: lookahead buys detection quality.
  - SW: mode switching, latency compensation, under-reported latency.

#### C16. Crashes, CPU, instability, licensing and GPU
- [USER REPORT x1, F; users=2] Auto-Tune Unlimited crashed Pro Tools, Studio One and Luna on an M1 Mac running Ventura (11 November 2023 – 8 February 2024). Source: [KVR 8785024](https://kvraudio.com/forum/viewtopic.php?p=8785024)
  - Antares support closed the tickets.
  - The fix was to uninstall CodeMeter, reboot and reinstall through Auto-Tune Central.
- [USER REPORT x1, F] FL Studio crashed when Auto-Tune Pro was loaded; a full reinstall solved it (30 December 2023 – 3 January 2024). Source: [Image-Line 1920284](https://forum.image-line.com/viewtopic.php?p=1920284)
- [USER REPORT x1, S] In Cakewalk, the VST3 version of Auto-Tune EFX+ crashed while the VST2 version worked. Source: [Cakewalk 8799](https://discuss.cakewalk.com/topic/8799-cakewalk-keeps-crashing-when-loading-in-plugin)
- [USER REPORT x1, S] Cubase 14 crashed during the ARA plug-in scan, with AutoTune Pro in the crash dump. Source: [Steinberg 1012037](https://forums.steinberg.net/t/cubase-14-pro-crash-on-ara-vst-scan-win-11/1012037)
- [USER REPORT x2, S] The VariAudio formant crashes listed in C6.
- [USER REPORT x3, S] Logic Flex Pitch. Sources: [Apple 255457154](https://discussions-jp-prz.apple.com/thread/255457154); [Apple 251404099](https://discussions-jp-prz.apple.com/thread/251404099); [Apple 256174206](https://discussions-jp-prz.apple.com/thread/256174206)
  - Major lag between commands and actions.
  - The playback position skips back to the start of the track during editing.
  - A 2025 report of regions and their subdivisions going haywire after a single adjustment.
- [VENDOR FAQ, S] Auto-Tune Pro X 10.5 release notes include a fix for a DAW crash when opening sessions saved with version 9.1.1.6. Source: [Antares help](https://help.antarestech.com/hc/en-us/articles/41115597486356)
- [VENDOR FAQ, S] Slate attributes most MetaTune graphical issues to GPU rendering. It suggests updating drivers or switching to CPU rendering, which leaves the sound unchanged. Source: [Slate support](https://support.slatedigital.com/hc/en-us/articles/25366445830547-Troubleshooting-Graphical-Issues-with-MetaTune)
- **Severity:** S3.
- **Cause:** SW, including copy-protection and licensing runtimes.

#### C17. Interface complexity and presets
- [USER REPORT x2, S, indirect] Ableton users ask for a native, Melodyne-like tuner, and a reply says this has been requested many times. An FL Studio Mobile user finds the existing autotune too limiting and wants manual note editing. Sources: [Ableton forum](https://forum.ableton.com/viewtopic.php?p=1813723); [Image-Line 2082445](https://forum.image-line.com/viewtopic.php?p=2082445)
- [REVIEW, F] Paul White says Auto-Tune's Graphical mode is not for beginners. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [REVIEW, F] AutoTune 2026 cuts the main controls to three (Speed, Humanize, Flex Tune). It adds artist presets for newcomers and a coloured meter showing the amount of correction. Source: [SOS AutoTune 2026 review](https://www.soundonsound.com/reviews/antares-autotune-2026)
- I found no reachable thread complaining specifically that presets are ineffective.
- **Severity:** S1.
- **Cause:** UX.

#### C18. Unpredictable behaviour
- [USER REPORT x1, F] VariAudio results vary per note: better, unchanged or worse. One user saw results shift between 48 kHz and 96 kHz projects. Source: [Steinberg 940832](https://forums.steinberg.net/t/cubase-variaudio-is-a-con-it-doesnt-render-correctly-never-has-and-steinberg-know-it/940832)
- [USER REPORT x1, F] A friend with the same plug-in and microphone hears no artefacts. Source: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906)
- [USER REPORT x1, F] The Waves Tune scan misalignment from C3. Source: [Waves forum 1734](https://forum.waves.com/t/waves-tune-glitching/1734)
- [USER REPORT x1, S] The Flex Pitch "havoc" thread from C16. Source: [Apple 256174206](https://discussions-jp-prz.apple.com/thread/256174206)
- [VENDOR FAQ, S] Acoustica (Mixcraft): changing the sample rate can put Auto-Tune's timing out or change the key. The fix is to mix down at the original sample rate. Source: [Acoustica support](https://acoustica.kayako.com/article/115-my-auto-tune-vocals-are-out-of-sync-or-the-key-is-off-when-i-mix-down)
- **Severity:** S2–S3.
- **Cause:** SW (hidden state, dependence on sample rate, analysis caches without ARA).

#### C19. Key/scale detection mistakes
- [USER REPORT x1, S, aggregated] A Thomann summary of user reviews says Auto-Key sometimes reports the relative minor instead of the intended major. Source: [Thomann](https://thomann.co.uk/antares_auto_key.htm)
- [VENDOR FAQ, S] The Auto-Key guide says it may report the "wrong" one of a relative major/minor pair, and that this does not matter because both share the same notes. Source: [Auto-Key guide, Scribd copy](https://www.scribd.com/document/564288115/Auto-Key-User-Guide)
- [VENDOR FAQ, S] Antares: Auto-Key's Send to Auto-Tune button works only after Auto-Key detection is enabled in Auto-Tune's preferences. Source: [Antares help](https://help.antarestech.com/hc/en-us/articles/41106408366740)
- The scale-too-narrow problem (C10) and the chromatic-scale warble (C1) are related configuration failures.
- **Severity:** S1–S2.
- **Cause:** DSP ambiguity between relative keys, plus CONFIG.

#### C20. MIDI target mode
- [USER REPORT x2, S] Waves Tune Real-Time in Cakewalk ignored MIDI track notes, because Target Pitch switched itself off during playback. The fix was to clear Target Pitch and re-enable it. Sources: [Cakewalk 53943](https://discuss.cakewalk.com/topic/53943-solved-waves-tune-real-time-not-using-midi-track-notes); [Cakewalk 53974](https://discuss.cakewalk.com/topic/53974-partially-solved-midi-input-issues)
- [USER REPORT x1, S] Pitcher's MIDI mode broke in a later FL Studio build, and Image-Line staff acknowledged it as a known issue. Source: [Image-Line 1844129](https://forum.image-line.com/viewtopic.php?p=1844129)
- [USER REPORT x1, S] x42-Autotune ignored MIDI input in Ardour even with MIDI mode and the right channel set. Source: [Ardour forum](https://discourse.ardour.org/t/x42-autotune-midi-how-to/108720)
- [VENDOR FAQ, S] Antares: Sources: [Antares 41109159792788](https://help.antarestech.com/hc/en-us/articles/41109159792788); [Antares 41108422611860](https://help.antarestech.com/hc/en-us/articles/41108422611860)
  - Enable Target Notes in the Advanced view.
  - Route the MIDI track in as the instrument input, with a side-chain from the vocal.
  - A DAW's own plug-in MIDI control can override Auto-Tune's MIDI assignments.
- **Severity:** S2.
- **Cause:** SW and host routing.

#### C21. Stereo image wander
- [USER REPORT x1, F] MAutoPitch on a stereo source shifted the image over time (details in C6). Source: [KVR 8909236](https://www.kvraudio.com/forum/viewtopic.php?p=8909236)

#### Products with little or no reachable complaint data
- [VENDOR FAQ, S] Xpitch (Nuro Audio). No independent review or user complaint thread was found. Sources: [Nuro Audio](https://nuroaudio.com/pages/xpitch); [KVR product page](https://www.kvraudio.com/product/xpitch-by-nuro-audio)
  - Vendor claims only: AU, VST3 and AAX formats; 48 semitones of independent pitch and formant shifting; a Realtime mode with no detectable latency; Groups for controlling many instances.
  - KVR lists version 1.5.1.
- Graillon: only product information was found (C6). Nectar: only latency complaints (C15). MAutoPitch: only the stereo-image thread (C6). ReaTune: only documentation (C15).

### Inferences
- **Sampling bias.** The reachable sample is dominated by support forums run by DAW and plug-in vendors (Steinberg, Apple, Waves, Image-Line, Cakewalk, KVR vendor subforums). These skew toward bugs. The venues where sound-quality debates happen, Reddit and Gearspace, were blocked. C16, C3 and C20 are therefore probably over-represented, and C1, C5, C9 and C10 under-represented. [HYPOTHESIS]
- **Vendor investment as a signal.** Vendors have built features against flutter, static sustains and lost vibrato: Slate's Note Stabilizer, Sustain and negative speed (2021); Antares' Humanize and FlexTune in AutoTune 2026; the DVA vibrato engine (September 2026). This, and Antares' CEO calling it the oldest complaint, suggests vendors treat loss of expressiveness and target flutter as the central sound-quality complaint (sources in C1 and C9).
- **One time constant cannot serve every note.** Sources point to the same structural problem: a single retune or transition time constant cannot suit onsets, sustains, vibrato and runs at once. These sources are the MetaTune review, Paul White's answer, Waves' note-transition advice and Antares' Humanize. Vendors patch this with secondary controls (Humanize, Sustain, Flex-Tune, Note Stabilizer) instead of a single model of musical intent (C1, C9, C10).
- **Real-time and offline tools fail differently.**
  - Real-time tools: flutter, latency, and clicks under live buffers (C1, C8, C15).
  - Offline and ARA editors: analysis errors (octave, C0), renders that differ from the display, misaligned caches, and laborious detection fixes (C2, C3, C18).
- **Silent failures do the most damage to trust.** Examples are rendered notes 15–40 cents off and whole files analysed as C0. They argue for built-in verification tools: measured output pitch and null tests (C3).
- **Much of what is labelled CONFIG is also a design failure.** Users fall into it because defaults and feedback do not prevent or explain it: the chromatic scale on vibrato, wrong input type, the Tracking knob, too-fast speed, input gain (C1, C2, C11, C12).
- **Expectation problems recur.** Examples are polyphonic or bleeding sources, wrong notes versus small pitch errors, and Auto mode on pitchy singers. Clear in-product messaging would prevent many of these complaints (C5, C13, C14).

### Gaps
- **Reddit is missing entirely.** The search tool refused the domain. This is the largest gap: the brief's ten subreddits are where everyday sound-quality complaints and wishes are most likely.
- **Gearspace:** 403 on every fetch, so the content is second-hand and undated.
- **Apple:** thread 6856889 redirected, and the other Apple threads were not opened.
- **Not reached:** VI-Control, the Celemony forum, the Slate community and the Cockos forum. YouTube was not used.
- **Snippet-only (S) evidence** may contain summarisation errors. Its dates are unverified, and some claims are mapped to threads only by title.
- **No normalisation** by user base or by thread age is possible, so the counts show presence, not prevalence.
- **Thin evidence on:**
  - complaints that formants sound chipmunk-like, thin or nasal;
  - presets;
  - runs and melismas, slides, short notes;
  - falsetto;
  - Xpitch, Graillon, Nectar beyond latency, and MAutoPitch beyond the stereo thread.
- **Not verified:** whether reported bugs persist in late-2026 versions (VariAudio in the newest Cubase, Flex Pitch in the current Logic, current MetaTune).

## 2. What workarounds do experienced engineers recommend, and what do vendor support/FAQ pages say?

### Takeaway
Advice converges on five things:
- Set the key and scale correctly (not chromatic), and match the input type or register to the singer.
- For natural results, use slower retune speeds and longer transitions, together with Humanize, Flex-Tune or Note Stabilizer-type controls.
- Start from dry, clean, well-comped takes.
- Correct problem notes manually or graphically, and handle sibilants and breaths separately.
- For bugs: update, re-analyse, reinstall or change plug-in format.

Vendor FAQs mostly reframe sound complaints as configuration or source problems.

### Cited Findings

#### Configuration
- **Key and scale:**
  - [REVIEW, F] Set the real key and scale. A chromatic scale on vibrato-heavy singing makes the corrector trill between semitones. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
  - [VENDOR FAQ, S] Do not make the scale too narrow for styles with blue notes or chromatic passing tones; use Flex-Tune for selective correction. Source: [Antares gospel post](https://www.antarestech.com/blog/autotune-in-gospel-and-worship-music-getting-natural-sounding-correction-for-live-performance)
- **Input type and register:**
  - [VENDOR FAQ, S] Match the input type to the singer. Source: [Antares EFX+ guide](https://r2.gear4music.com/media/70/709346/download_709346.pdf)
  - [VENDOR FAQ, S] Use Bass Instrument for very low sources; expect octave errors above C6. Source: [Auto-Tune 7 manual](https://www.scribd.com/document/427349143/AT7-manual-pdf)
  - [VENDOR FAQ, S] Switch Nectar's register to Low or High when artefacts appear. Source: [Nectar 3 manual](https://s3.amazonaws.com/izotopedownloads/docs/nectar300/en/pitch/index.html)
- **Tracking:**
  - [VENDOR FAQ, S] Leave it at the default of 50 in most cases, relax it for noisy or breathy vocals, and make it choosier against clicks and pops. A setting that is too relaxed can distort. Sources: [Antares help](https://help.antarestech.com/hc/en-us/articles/41115327742740-What-does-the-Tracking-knob-and-other-controls-do-in-Auto-Tune-Pro); [UA-hosted manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf); [Antares blog](https://www.antarestech.com/blog/pitch-tracking-in-autotune-2026)
  - [REVIEW, F] For fairly clean input, set Tracking about three-quarters of the way between "relaxed" and "choosy". Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- **Retune and transition:**
  - [REVIEW, F] Start from the slow end and go faster only as needed. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
  - [VENDOR FAQ, S] Start at 50 ms or slower for transparent correction. Source: [Antares guide](https://antarestech.com/blog/pitch-correction-the-complete-guide-to-tuning-vocals)
  - [VENDOR FAQ, S] Speed is the biggest cause of a robotic sound, and slower speeds reduce warbles. Sources: [Slate](https://slatedigital.com/?p=32014); [Slate support](https://support.slatedigital.com/hc/en-us/articles/4410715588883-How-to-use-virtual-microphone-emulations-with-MetaTune)
  - [VENDOR FAQ, S] Adjust note-transition time for fast delivery, because the 120 ms default is too slow. Source: [Waves tips](https://waves.com/vocal-pitch-correction-tips)
  - [USER REPORT x2, F] Back off Note Transition and Speed, and add Tolerance. Sources: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906); [Waves forum 11189](https://forum.waves.com/t/waves-tune-real-time-artifacts/11189)
- **Expressiveness controls:**
  - [VENDOR FAQ, S] Raise Humanize for static sustained notes. Source: [UA-hosted manual](https://media.uaudio.com/support/manuals/dd/Auto-Tune%20Realtime%20Advanced%20Manual.pdf)
  - [REVIEW, F] Humanize and FlexTune in AutoTune 2026. Source: [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
  - [REVIEW, F] MetaTune's Sustain control, Note Stabilizer (which adds latency) and negative Speed. Source: [SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune)
- **Formants:**
  - [VENDOR FAQ, S] Keep formant preservation on. Source: [Slate](https://slatedigital.com/?p=32014)
  - [REVIEW, S] Apply a small formant compensation where needed. Source: [SOS Anderton](https://www.soundonsound.com/node/4903987)

#### Source and performance
- [REVIEW, F] Tune a clean, untreated vocal and add reverb or delay afterwards. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [USER REPORT x1, F] Avoid aggressive denoising or de-reverb before tuning. Record several passes and comp the best parts before pitch processing. Source: [Waves forum 10906](https://forum.waves.com/t/vocal-causing-disortion-artifacts-when-using-vocaldoubler-auto-tune/10906)
- [USER REPORT x1, S] Raise the input level: tracking improved after driving the preamp harder. Source: [Gearspace 1197068](https://gearspace.com/threads/auto-tune-issues.1197068/)
- **Doubles:**
  - [REVIEW, S] Tune doubles less heavily than the lead. Source: [CreativeLive lesson](https://phoenix.creativelive.com/class/flawless-vocals-recording-editing-mixing-kris-crummett/lessons/tuning-doubles-and-harmonies-w-vocalign-and-autotune)
  - [REVIEW, S] Watch polarity and phase. Source: [Lynda](https://origin-www.lynda.com/Pro-Tools-tutorials/Do-Auto-Tune-your-vocal-doubles/622049/2818043-4.html)
  - [REVIEW, S] A small or modulated delay before Auto-Tune adds separation. Source: [Sweetwater inSync](https://www.sweetwater.com/insync/?p=203365)

#### Manual and clip-based editing
- **Graphical correction:**
  - [USER REPORT x1, S] Fix problem notes in graphical mode or Melodyne rather than relying on Auto mode. Source: [Gearspace 571828](https://gearspace.com/threads/autotune-artifacts.571828/)
  - [REVIEW, F] Learn Automatic mode before moving to Graphical mode. Source: [SOS Q&A](https://www.soundonsound.com/node/4915611)
- [VENDOR FAQ, S] Fix wrong-octave detections in Melodyne's Note Assignment mode before any other edit, because entering it loses the undo history. Source: [Celemony](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_1?env=live)
- [REVIEW, S] Cut breaths and sibilants into their own Melodyne blobs, so pitch shifts on neighbouring notes do not affect them. Source: [SOS Senior](https://www.soundonsound.com/techniques/pitch-correcting-vocals-melodyne)
- [USER REPORT x1, F] Keep an uncorrected copy of each VariAudio track and comp from it. Source: [Steinberg 711694](https://forums.steinberg.net/t/variaudio-digital-sounding-artifacts-immediately-after-analyzing/711694)
- [USER REPORT x1, S] Isolate the problem line on a duplicate track. Source: [Recording.org](https://recording.org/comment/problem-auto-tune)

#### Bugs, host and latency
- **Analysis and render problems:**
  - [VENDOR FAQ, S] Update Logic and re-analyse to clear C0 detections. Source: [Apple 101946](https://support.apple.com/en-by/101946)
  - [USER REPORT x1, F] Null-test the renders, re-record through the interface, or stay on an older Cubase. Source: [Steinberg 940832](https://forums.steinberg.net/t/cubase-variaudio-is-a-con-it-doesnt-render-correctly-never-has-and-steinberg-know-it/940832)
  - [USER REPORT x1, F] Scan Waves Tune only after the audio is in its final position (implied by the reply that Waves Tune is not ARA-compatible). Source: [Waves 1734](https://forum.waves.com/t/waves-tune-glitching/1734)
- **Crashes and installation:**
  - [USER REPORT x1, F] Uninstall and reinstall CodeMeter. Source: [KVR 8785024](https://kvraudio.com/forum/viewtopic.php?p=8785024)
  - [USER REPORT x1, F] Do a full reinstall. Source: [Image-Line 1920284](https://forum.image-line.com/viewtopic.php?p=1920284)
  - [USER REPORT x1, S] Use the VST2 version instead of VST3. Source: [Cakewalk 8799](https://discuss.cakewalk.com/topic/8799-cakewalk-keeps-crashing-when-loading-in-plugin)
  - [VENDOR FAQ, S] Update GPU drivers or switch to CPU rendering. Source: [Slate](https://support.slatedigital.com/hc/en-us/articles/25366445830547-Troubleshooting-Graphical-Issues-with-MetaTune)
- [USER REPORT x1, F] Check the buffer size in live rigs. Source: [Waves 11189](https://forum.waves.com/t/waves-tune-real-time-artifacts/11189)
- **MIDI:**
  - [USER REPORT x2, S] Clear Target Pitch and re-enable it. Source: [Cakewalk 53943](https://discuss.cakewalk.com/topic/53943-solved-waves-tune-real-time-not-using-midi-track-notes)
  - [VENDOR FAQ, S] Enable Target Notes and route MIDI correctly, and watch for the DAW overriding plug-in MIDI. Source: [Antares 41108422611860](https://help.antarestech.com/hc/en-us/articles/41108422611860)
- **Latency:**
  - [REVIEW, F] Use the low-latency modes for tracking. Source: [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
  - [USER REPORT x1, F] For live use, choose a real-time tuner (Waves Tune Real-Time, the VocalSynth 2 Polyvox module). iZotope itself calls Nectar 3 mix-only. Source: [KVR 7721761](https://www.kvraudio.com/forum/viewtopic.php?p=7721761)
  - [VENDOR FAQ, S] Use Nectar's Tracking mode while recording and Mixing mode afterwards. Source: [iZotope help](https://help.izotope.com/nectar2/content/nectar%202%20help%20documentation/delay%20compensation.htm)
- **Stereo:** [USER REPORT x1, F] Nudge MAutoPitch's Width setting slightly. The developer notes the plug-in already runs in M/S by default. Source: [KVR 8909236](https://www.kvraudio.com/forum/viewtopic.php?p=8909236)
- **Key:**
  - [VENDOR FAQ, S] Accept relative major/minor as equivalent. Source: [Auto-Key guide](https://www.scribd.com/document/564288115/Auto-Key-User-Guide)
  - [VENDOR FAQ, S] Enable Auto-Key detection in Auto-Tune's preferences. Source: [Antares help](https://help.antarestech.com/hc/en-us/articles/41106408366740)
  - [VENDOR FAQ, S] Mix down at the sample rate originally used. Source: [Acoustica](https://acoustica.kayako.com/article/115-my-auto-tune-vocals-are-out-of-sync-or-the-key-is-off-when-i-mix-down)

### Inferences
- **The expert workarounds could be the default behaviour.** Most of them are manual or depend on knowing how several controls interact: separate sibilant blobs, duplicate tracks, comping before tuning, tracking tweaks, automating retune speed. A tool could do these by default: bypass unvoiced segments, adapt transitions to note length, infer the register automatically.
- **Vendor FAQs rarely explain which cause applies.** They typically say "your settings" or "your source" without telling users which one it is. In-product diagnostics that classify the likely cause would cut confusion. [HYPOTHESIS]
- **Many workarounds trade latency for stability, or the reverse.** Note Stabilizer adds about 280 ms; AutoTune 2026 costs 58 ms in high quality versus 2.3 ms in low latency; Nectar offers Tracking versus Mixing mode. The latency/quality trade-off is central and should be explicit (C15).
- **The bug workarounds are not DSP.** CodeMeter, reinstalls and switching to VST2 point to copy protection, plug-in formats and ARA integration as reliability risks in their own right (C16).

### Gaps
- Antares help pages returned 403 to the fetch tool. Their content is second-hand (search summaries), as is most Celemony content.
- No independent test verified that any workaround works. The effectiveness claims are the users' own and the vendors' own.
- No YouTube creator documentation of reproducible issues was gathered.

## 3. What do users say they want but no tool does well?

### Takeaway
The unmet need is a combination: correction that is real-time and low-latency, keeps vibrato and gestures, and is safe on transients, with offline-grade detection reliability, honest diagnostics, and no licensing or host fragility. Vendors began marketing vibrato preservation as a headline feature only in September 2026, so this remains a contested frontier.

### Cited Findings
- [REVIEW, F] Keeping expressiveness under strong correction:
  - The MetaTune review says no single setting handles both onsets and vibrato well, and that wide vibrato remains a weakness. Source: [SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune)
  - Antares presents AutoTune Advanced's DVA engine as its answer to the oldest complaint about pitch correction. Source: [Music Business Worldwide](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
- [USER REPORT x1, F; users=7] Offline-grade quality at tracking latency: users wanted Nectar's tuning for live tracking, but the vendor says it is mix-only. Source: [KVR 7721761](https://www.kvraudio.com/forum/viewtopic.php?p=7721761)
- [REVIEW, F] AutoTune 2026's high-quality mode still costs 58 ms. Source: [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
- [REVIEW, F] Note-by-note control in a real-time tool: the reviewer notes MetaTune lacks Melodyne's per-note control. Source: [SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune)
- [USER REPORT x6, S] Graphical or key-based tuning built into platforms that lack it. Sources: [Ableton forum](https://forum.ableton.com/viewtopic.php?p=1813723); [Image-Line 2078805](https://forum.image-line.com/viewtopic.php?p=2078805); [n-Track](https://discussion.ntrack.com/t/feature-request-pitch-correction/10946); [NI Maschine+](https://community.native-instruments.com/discussion/comment/7736); [Allen & Heath dLive](https://community.allen-heath.com/forums/topic/dlive-effekt-live-pitch-correction-ala-autotune); [Behringer Wing](https://ideas.behringer.com/p/feature-request-key-based-pitch-correction-for-behringer-wing)
  - Ableton: a native, Melodyne-like editor, described as requested many times.
  - FL Studio Mobile: manual note editing, adjustable correction speed, key and scale.
  - n-Track, Maschine+ and the dLive console: pitch correction.
  - Behringer Wing: key-based snapping.
- [USER REPORT x1, F] Renders that match what the editor shows. Source: [Steinberg 940832](https://forums.steinberg.net/t/cubase-variaudio-is-a-con-it-doesnt-render-correctly-never-has-and-steinberg-know-it/940832)
- [VENDOR FAQ, S] Detection that does not need manual clean-up: Melodyne users still fix wrong-octave notes in a separate mode that erases the undo history. Source: [Celemony](https://helpcenter.celemony.com/M5/doc/melodyneEditor5/en/M5tour_NA_Mode_1?env=live)
- [REVIEW, F] Formant control in every edition: AutoTune 2026 dropped it. Source: [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
- [USER REPORT x1, F] Licensing that does not crash hosts. Source: [KVR 8785024](https://kvraudio.com/forum/viewtopic.php?p=8785024)
- [USER REPORT x1, F] A live rig free of pops. Source: [Waves 11189](https://forum.waves.com/t/waves-tune-real-time-artifacts/11189)
- [USER REPORT x4, S] MIDI targeting that keeps working (C20). Source: [Cakewalk 53943](https://discuss.cakewalk.com/topic/53943-solved-waves-tune-real-time-not-using-midi-track-notes)

### Inferences
- **Consonant handling in real-time tools.** Offline Melodyne treats sibilants explicitly, while real-time users are told to fix sibilance at the source. Real-time consonant handling looks like an open gap, although I did not verify it exhaustively. [HYPOTHESIS]
- **Confidence and explanation displays.** No reviewed product was described as showing per-frame detection confidence, or explaining why a note was corrected to a given target. This was not verified across all products. [HYPOTHESIS]
- **Demand for built-in tuning.** Requests for native or built-in tuning come from DAWs and consoles with no strong built-in tool, which suggests demand for a capable free or open tool. [HYPOTHESIS]

### Gaps
- Reddit wish-list threads, the likely richest source, were inaccessible.
- No survey data was found. Wishes are inferred from feature requests, reviews and vendor positioning.

## Implications for ZYGOTE TUNE

### Takeaway
An original design should rank highest the problems that are severe, recur in the sample or in vendor priorities, and can be solved with DSP:
1. Decide notes from musical intent (anti-warble, vibrato-aware, transition-aware).
2. Robust pitch tracking that publishes its own confidence.
3. Protect consonants and transients.
4. Render integrity and determinism.
5. A UX that prevents misconfiguration.
6. Honest latency modes.

Formant integrity is central to the product brief, but it appears less often in the reachable complaints, so the evidence places it seventh.

### Cited Findings
- Warble, flutter and loss of vibrato are reported by users and are what vendors are now investing against. Sources: [SOS Q&A](https://www.soundonsound.com/node/4915611); [SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune); [Music Business Worldwide](https://www.musicbusinessworldwide.com/antares-launches-autotune-advanced-a-pitch-correction-plugin-built-to-leave-a-singers-vibrato-alone/)
- Octave and detection errors are S3 for each affected note, and the manuals document the causes (C6 limit, period ambiguity). Sources: [Steinberg 138354](https://forums.steinberg.net/t/incorrect-octave-detection-in-variaudio/138354); [Auto-Tune 7 manual](https://www.scribd.com/document/427349143/AT7-manual-pdf)
- Clicks and pops on transients and sibilant damage. Sources: [Studio One forum](https://studiooneforum.com/threads/clicks-pops-auto-tune-and-melodyne-in-studio-one.456/); [Steinberg 711694](https://forums.steinberg.net/t/variaudio-digital-sounding-artifacts-immediately-after-analyzing/711694); [SOS Melodyne 5](https://www.soundonsound.com/reviews/celemony-melodyne-5)
- Silent render and analysis errors, and dependence on sample rate. Sources: [Steinberg 940832](https://forums.steinberg.net/t/cubase-variaudio-is-a-con-it-doesnt-render-correctly-never-has-and-steinberg-know-it/940832); [Apple 101946](https://support.apple.com/en-by/101946); [Acoustica](https://acoustica.kayako.com/article/115-my-auto-tune-vocals-are-out-of-sync-or-the-key-is-off-when-i-mix-down)
- Latency surprises: 194 ms in Nectar, +280 ms for Note Stabilizer, 58 ms for AutoTune 2026 in high quality. Sources: [KVR 7721761](https://www.kvraudio.com/forum/viewtopic.php?p=7721761); [SOS MetaTune](https://www.soundonsound.com/reviews/slate-digital-metatune); [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026)
- Configuration traps: chromatic scale, input type, tracking, input gain. Sources: [SOS Q&A](https://www.soundonsound.com/node/4915611); [Antares help](https://help.antarestech.com/hc/en-us/articles/41115327742740-What-does-the-Tracking-knob-and-other-controls-do-in-Auto-Tune-Pro); [Gearspace 1197068](https://gearspace.com/threads/auto-tune-issues.1197068/)
- Formants: missing controls, formant-control crashes, image shift. Sources: [SOS AutoTune 2026](https://www.soundonsound.com/reviews/antares-autotune-2026); [Steinberg 119706](https://forums.steinberg.net/t/formant-in-variaudio-3-crashes-cubase-10/119706); [KVR 8909236](https://www.kvraudio.com/forum/viewtopic.php?p=8909236)
- Reliability: crashes linked to licensing, plug-in format and ARA. Sources: [KVR 8785024](https://kvraudio.com/forum/viewtopic.php?p=8785024); [Cakewalk 8799](https://discuss.cakewalk.com/topic/8799-cakewalk-keeps-crashing-when-loading-in-plugin); [Steinberg 1012037](https://forums.steinberg.net/t/cubase-14-pro-crash-on-ara-vst-scan-win-11/1012037)
- Polyphony and bleed limits are acknowledged by the vendor. Source: [Antares blog](https://www.antarestech.com/blog/pitch-tracking-in-autotune-2026)
- MIDI target fragility and stereo-image wander. Sources: [Cakewalk 53943](https://discuss.cakewalk.com/topic/53943-solved-waves-tune-real-time-not-using-midi-track-notes); [KVR 8909236](https://www.kvraudio.com/forum/viewtopic.php?p=8909236)

### Inferences
These are ranked design priorities and countermeasures, all [HYPOTHESIS] (design proposals for verification, not evidence).

1. **Decide notes from musical intent: anti-warble, vibrato-aware, transition-aware.** Covers C1, C5, C9 and C10. Ranked first: S2–S3, vendor priority, and solvable with DSP.
   - Decompose the pitch contour, in cents, into three parts:
     - a slow note-intent component c(t);
     - a quasi-periodic vibrato component v(t), estimated in the 4–8 Hz band;
     - residual micro-variation j(t).
   - Correct only c(t) toward its target. Keep v(t) scaled by a user "vibrato keep" gain (0–200%), and j(t) scaled by a Humanize gain.
   - Choose targets with hysteresis. Switch target only when c(t) has been past a decision boundary by more than h cents for at least T_dwell ms. T_dwell adapts to the local note rate, so melismas get a short dwell and sustains a long one. This removes the chromatic trill without flattening vibrato, and does not need Note Stabilizer-style lookahead.
   - Make the retune envelope depend on note age and length class (short versus long notes).
   - Detect glides: when the contour moves monotonically and lands near a scale note, keep the slide's shape and correct only the landing.
   - Make transition time a separate parameter from retune speed.
   - In Studio mode, allow negative, anticipatory retune using declared lookahead, with fine steps.
   - Acceptance metrics, on synthetic and real corpora:
     - target-switch rate on sustained vibrato notes;
     - error in vibrato rate (Hz) and extent (cents);
     - time from onset to lock;
     - glide-shape correlation.
2. **Robust pitch tracking that publishes its confidence.** Covers C2, C11, C12 and C13. S3 errors.
   - Keep several pitch candidates per frame, including octave relatives, by combining a time-domain difference-function measure with harmonic-sum scoring.
   - Resolve them with a fixed-lag dynamic-programming tracker. The lag is tens of ms in Studio mode; Live mode uses a few ms with a stronger continuity prior. Octave jumps are penalised unless they persist.
   - Use a voice-range prior from the input type plus a range learned from the running pitch histogram.
   - Check subharmonics for growl and vocal fry.
   - Compute a per-frame confidence from periodicity, harmonicity and energy, and scale correction strength by it. Below a threshold, cross-fade to pass-through. This follows the brief's rules against correcting unvoiced or unreliable segments without reason.
   - Publish gross-pitch-error, octave-error and voicing-error rates against labelled singing datasets that include vibrato, breathy and fry techniques. The brief's rule 16 forbids claims of superiority without benchmarks.
3. **Protect consonants and transients.** Covers C7 and C8. S3 clicks.
   - Classify each frame as voiced, unvoiced or onset, using periodicity, spectral flatness, zero-crossing rate and energy flux.
   - Force the shift ratio to 1.0 on unvoiced frames (no pitch-shifting of noise), with short cross-fades.
   - Ramp correction in after each voicing onset, with a configurable guard window that is disabled in hard or robot style.
   - Slew-limit changes in the shift ratio to prevent discontinuities.
   - For small shifts on voiced frames, use pitch-synchronous time-domain overlap-add, which keeps transients and formants.
   - Metrics:
     - added high-frequency transient energy compared with the dry signal;
     - preservation of sibilant spectral centroid and flatness.
4. **Render integrity and determinism.** Covers C3 and C18. Silent S3 errors; inexpensive to guarantee.
   - Output is bit-identical for the same input and parameters, whatever the buffer size.
   - Humanisation is seeded by sample position, not random per run.
   - There is no analysis cache tied to timeline position.
   - The offline bounce equals real-time playback.
   - Run null tests and output-pitch tests in CI across buffer sizes from 32 to 2048 and sample rates from 44.1 to 192 kHz. For example, rendered sine targets must land within ±1 cent.
5. **A UX that prevents misconfiguration.** Covers the CONFIG share of C1, C2, C11, C12 and C19.
   - Detect the singer's range automatically and warn when the chosen input type does not match it.
   - Warn when a chromatic scale is used with vibrato-heavy input.
   - Show the key with confidence and its top alternatives, treat relative major/minor as the same note set, and never apply a key without confirmation. The brief's rule 11 forbids declaring a key without confidence.
   - Offer soft scale weights for blue notes and chromatic passing tones.
   - Show meters for the amount of correction and for detection confidence.
   - Add an inspector that explains each decision: detected pitch, chosen target, reason.
   - Give presets by intent (Natural, Tight Pop, Hard Robot, Formant FX), each documented.
6. **Honest latency modes.** Covers C15. S3 for tracking.
   - Live mode: causal, at a few ms.
   - Studio mode: lookahead selectable by the user.
   - Offline render: two passes.
   - Report the exact latency to the host, show it in ms and samples, and never change it silently. The brief's rule 13 forbids hiding latency.
7. **Formant integrity and control.** Covers C6. S2, but central to the product brief.
   - Estimate the spectral envelope separately from the harmonic fine structure (cepstral or LPC envelope), and re-apply the original envelope after shifting by default.
   - Provide an independent formant-shift control and a "formant follow" percentage for creative use, in every mode and edition.
   - Measure F1–F3 drift under ±12-semitone shifts.
8. **Reliability engineering.** Covers C16.
   - No copy-protection runtime.
   - Strict pluginval runs plus fuzzing of parameter automation (the VariAudio formant-slider crashes are the cautionary case).
   - A UI fallback that does not depend on the GPU.
   - Test in several DAWs on both x64 and ARM.
9. **Honesty about noise, bleed and polyphony.** Covers C13 and C14.
   - Detect polyphony and reverberant energy; warn the user and reduce correction. The brief's rule 12 forbids promising polyphonic correction.
   - Optional linking between instances, so doubles share key, scale and parameters, and optionally identical correction curves to avoid phase-related differences.
10. **Reliable MIDI targeting.** Covers C20.
    - A VST3 event input.
    - A visible MIDI-activity indicator.
    - An explicit, displayed fallback when MIDI is absent; no silent self-disable.
11. **Stereo linking.** Covers C21.
    - Analyse the mid (or the dominant) channel and apply the same time-varying shift to both channels.
    - Test that inter-channel correlation is preserved at unity.

### Gaps
- The ranking is weighted by a sample biased toward bug reports, with Reddit absent. A Reddit-inclusive pass might raise sound-quality items (formants, runs, slides) further.
- The countermeasures are untested proposals. Their benefit must be shown with the benchmark metrics listed, against at least one commercial reference.
- Vendor implementations (DVA, Note Stabilizer, Flex-Tune) are proprietary. Only their published behaviour is known, and ZYGOTE TUNE must not copy their algorithms (brief's rule 1).
