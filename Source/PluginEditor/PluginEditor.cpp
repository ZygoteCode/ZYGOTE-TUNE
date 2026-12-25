#include "PluginEditor/PluginEditor.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote
{
namespace
{
    namespace pid = params::id;
    namespace col = ui::colours;

    constexpr const char* kSimpleHint = "Point at a control to read what it does. ADVANCED shows every parameter, the analysis and the note editor.";
    constexpr const char* kAdvancedHint = "Point at a control to read what it does. Double-click resets it, Shift-drag moves it finely.";
} // namespace

void ZygoteTuneEditor::Canvas::paint (juce::Graphics& g)
{
    g.fillAll (col::background);
    auto header = getLocalBounds().removeFromTop (56).toFloat();
    g.setColour (col::textPrimary);
    g.setFont (ui::displayFont (25.0f));
    g.drawText ("ZYGOTE TUNE", header.withTrimmedLeft (16.0f).withWidth (230.0f).withTrimmedBottom (18.0f), juce::Justification::bottomLeft);
    g.setColour (col::textMuted);
    g.setFont (ui::font (11.5f));
    g.drawText ("Vocal Pitch Intelligence  -  ZVIA  v" ZYGOTE_VERSION_STRING, header.withTrimmedLeft (17.0f).withWidth (260.0f).withTrimmedTop (38.0f),
                juce::Justification::topLeft);
    if (! knobPanel.isEmpty())
        ui::drawPanel (g, knobPanel.toFloat());
}

void ZygoteTuneEditor::Page::paint (juce::Graphics& g)
{
    g.setFont (ui::font (11.5f, true));
    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        const auto& group = groups[i];
        g.setColour (col::textMuted);
        g.drawText (group.title, group.area.withHeight (16).withTrimmedLeft (6), juce::Justification::centredLeft);
        if (i > 0)
        {
            g.setColour (col::panelEdge);
            g.drawVerticalLine (group.area.getX() - 5, 6.0f, (float) getHeight() - 8.0f);
        }
    }
}

ZygoteTuneEditor::ZygoteTuneEditor (ZygoteTuneProcessor& p)
    : AudioProcessorEditor (p), processor (p),
      presetBar (p.getPresetManager(), p.getState()),
      modes (p.getState(), pid::mode, [this] (int m) { params::applyModeDefaults (processor.getState(), (params::Mode) m); }),
      bypass (p.getState(), pid::bypass, "BYPASS", "Latency-compensated bypass (crossfaded)"),
      keyboard (p.getState()),
      vibratoSwitch (p.getState(), pid::vibratoOn, "VIBRATO ON", "Vibrato on or off. Off: no vibrato at all, neither the singer's nor an added one, on any note, however wide or high."),
      rescueCard (p.getState()), wildCard (p.getState())
{
    auto& s = p.getState();
    addAndMakeVisible (canvas);

    for (juce::Component* c : std::initializer_list<juce::Component*> { &presetBar, &modes, &viewSwitch, &bypass, &aboutButton, &display, &keyboard, &findKey, &rescueCard, &wildCard, &hint })
        canvas.addAndMakeVisible (c);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &noteReadout, &keyHelp, &analysis, &studioButton, &tabs, &legacyBanner })
        canvas.addChildComponent (c);
    aboutButton.setTooltip ("Version, licence and credits");
    aboutButton.onClick = [this] { showAbout(); };
    legacyBanner.button.onClick = [this] {
        processor.useNewCore(); // the engine is prepared again by the processor's timer
        legacyBanner.setVisible (false);
    };
    viewSwitch.onChange = [this] (bool on) {
        saveViewPreference (on);
        setAdvanced (on);
    };
    hint.setFont (ui::font (13.0f));
    hint.setColour (juce::Label::textColourId, col::textSecondary);
    hint.setMinimumHorizontalScale (0.85f);
    keyHelp.setFont (ui::font (13.5f));
    keyHelp.setColour (juce::Label::textColourId, col::textSecondary);
    keyHelp.setJustificationType (juce::Justification::centredLeft);
    keyHelp.setMinimumHorizontalScale (1.0f); // two lines rather than one that is squeezed
    findKey.setTooltip ("Finds the key by itself: press it, sing or play the melody (about 16 notes), and Key and Scale are set once. If the plug-in is already sure it sets them at once; press again to start over.");
    findKey.setColour (juce::TextButton::buttonOnColourId, col::targetNote.darker (0.25f));
    findKey.onClick = [this] { processor.setKeySearch (! processor.isSearchingKey()); };

    // Pitch Editing Studio: replaces the live pitch display and the analysis panel when active.
    ui::StudioHost studioHost;
    studioHost.model = &processor.getStudio();
    studioHost.snap = [this] { return processor.studioSnap(); };
    studioHost.edited = [this] { processor.studioChanged(); };
    studioHost.hostSeconds = [this] { return processor.getHostSeconds(); };
    studioHost.hostPlaying = [this] { return processor.isHostPlaying(); };
    studioHost.captureArmed = [this] { return processor.isCaptureArmed(); };
    studioHost.setCaptureArmed = [this] (bool on) { processor.setCaptureArmed (on); };
    studioHost.editsEnabled = [this] { return processor.isStudioEnabled(); };
    studioHost.setEditsEnabled = [this] (bool on) { processor.setStudioEnabled (on); };
    studioHost.readTake = [this] { processor.readTake(); };
    studioHost.readingTake = [this] { return processor.isReadingTake(); };
    studioHost.canReadTake = [this] { return ! processor.isLegacyCore(); };
    studioView = std::make_unique<ui::StudioView> (studioHost);
    studioInspector = std::make_unique<ui::StudioInspector> (studioHost, *studioView);
    studioView->onSelectionChanged = [this] { studioInspector->update(); };
    canvas.addChildComponent (*studioView);
    canvas.addChildComponent (*studioInspector);
    studioButton.setClickingTogglesState (true);
    studioButton.setColour (juce::TextButton::buttonOnColourId, col::targetNote.darker (0.35f));
    studioButton.setTooltip ("Pitch Editing Studio: capture the track's pitch on the host timeline, then edit notes (targets, selective quantisation, drift, vibrato, transitions, onsets) or draw pitch curves. Undo/redo with Ctrl+Z / Ctrl+Y.");
    studioButton.onClick = [this] { showStudio (studioButton.getToggleState()); };

    quality = &addCombo (pid::quality, "Quality and latency. Live: about 3 ms, to sing through it. Standard: a little lookahead. High: 100 ms of lookahead, for the mix. Ultra: 200 ms, for the final render.");
    for (auto [id, text] : { std::pair<int, const char*> { 1, "Live (recording)" }, std::pair<int, const char*> { 2, "Standard" },
                             std::pair<int, const char*> { 3, "High (mixing)" }, std::pair<int, const char*> { 4, "Ultra (render)" } })
        quality->changeItemText (id, text);
    quality->setText (quality->getItemText (juce::roundToInt (s.getRawParameterValue (pid::quality)->load())), juce::dontSendNotification);
    key = &addCombo (pid::key, "Key of the song. With the right key and scale a note sung half-way is never sent to a wrong one.");
    scale = &addCombo (pid::scale, "Scale: the notes that are allowed (Custom = the ones enabled on the keyboard, Chromatic = all)");

    keyboard.onTargetClick = [this] (int pc) {
        // Right-click: toggle a virtual MIDI target with this pitch class, in the octave nearest
        // to the voice (used by the MIDI target modes).
        const int base = lastFrame.voiced ? (int) std::lround (lastFrame.inputCents / 100.0) : 60;
        int best = pc, bestDist = 1000;
        for (int note = pc; note < 128; note += 12)
            if (std::abs (note - base) < bestDist)
            {
                bestDist = std::abs (note - base);
                best = note;
            }
        processor.toggleVirtualNote (best);
    };

    // The five main controls, in both views
    addKnob (mainKnobs, canvas, pid::retune, "Retune", col::outputPitch,
             "Retune Speed: how fast the voice reaches the note. 0 ms is instant (the effect), 10 to 30 ms sounds sung, more is gentler. Below 0 the correction starts before the note (uses the lookahead of High and Ultra).");
    addKnob (mainKnobs, canvas, pid::strength, "Strength", col::outputPitch, "How much of the pitch error is removed: 100 % is on the note, 0 % leaves the voice alone");
    addKnob (mainKnobs, canvas, pid::vibrato, "Vibrato", col::vibrato, "The singer's own vibrato: 100 % as sung, 0 % none, 200 % twice as deep, whatever the retune speed. Below 0 % it is off too (only Out Of Control turns it upside down).");
    addKnob (mainKnobs, canvas, pid::formantShift, "Formant", col::formant, "Voice colour, independent of the pitch: left is deeper and larger, right is brighter and smaller. Works in every quality, Live included.");
    addKnob (mainKnobs, canvas, pid::humanize, "Humanize", col::confidence, "Loosens the result: gentler long notes, kept scoops, natural micro-variation, a natural overshoot on artificial transitions. Seeded: a render can be repeated. Its parts are in NATURALNESS.");
    canvas.addAndMakeVisible (vibratoSwitch);
    auto& vibratoKnob = mainKnobs[2]->slider;
    vibratoKnob.textFromValueFunction = [&s] (double v) {
        const bool wild = s.getRawParameterValue (pid::outOfControl)->load() > 0.5f;
        return v <= 0.0 && ! wild ? juce::String ("off") : juce::String (juce::roundToInt (v)) + " %";
    };
    vibratoKnob.updateText();

    // CORRECTION
    addKnob (correctionKnobs, correctionPage, pid::flex, "Flex Tune", col::targetNote, "Tolerance zone in cents around the target: deviations inside it are left untouched");
    addKnob (correctionKnobs, correctionPage, pid::flexKnee, "Knee", col::targetNote, "Softness of the edge of the Flex Tune zone");
    addKnob (correctionKnobs, correctionPage, pid::dynamicFlex, "Dynamic", col::targetNote, "Dynamic Flex: widens the tolerance when the pitch confidence is low and on passing notes (non-chord / non-tonic-triad), keeps stable notes tight");
    addKnob (correctionKnobs, correctionPage, pid::stabilizer, "Stabilizer", col::targetNote, "Note Stabilizer: how much evidence a new note needs. Low follows every ornament, high holds the note through an unsteady voice");
    addKnob (correctionKnobs, correctionPage, pid::stabHysteresis, "Hysteresis", col::targetNote, "Share of the Note Stabilizer that depends on the distance from the note (cents at 100 %)");
    addKnob (correctionKnobs, correctionPage, pid::stabPersistence, "Persistence", col::targetNote, "Share of the Note Stabilizer that depends on how long a new note lasts (time at 100 %)");
    addKnob (correctionKnobs, correctionPage, pid::transitionTime, "Trans. Time", col::targetNote, "Transition time for Glide and Steps");
    addKnob (correctionKnobs, correctionPage, pid::shortNoteResponse, "Short Notes", col::outputPitch, "Faster correction of onsets and short notes (100 % = instant)");
    addKnob (correctionKnobs, correctionPage, pid::longNoteResponse, "Long Notes", col::outputPitch, "Long Note Response: slower correction of sustained notes (up to 9x the retune time), so their natural movement survives");
    addKnob (correctionKnobs, correctionPage, pid::confidenceGate, "Conf. Gate", col::confidence, "Correction fades out when the pitch confidence is below this value");
    transition = &addCombo (pid::transition, "Between two notes. Natural: your glides stay, cleanly; slurs go from note to note. Quantize: steps. Glide and Steps: shaped over the Transition Time", &correctionPage);
    curve = &addCombo (pid::retuneCurve, "Shape of the correction: Exponential, Smooth (no initial jerk) or Linear (reaches the note in exactly the Retune time)", &correctionPage);

    // VIBRATO
    vibratoPageSwitch = std::make_unique<ui::Toggle> (s, pid::vibratoOn, "VIBRATO ON", "Vibrato on or off. Off: no vibrato at all, neither the singer's nor an added one.");
    vibratoPage.addAndMakeVisible (*vibratoPageSwitch);
    addKnob (vibratoKnobs, vibratoPage, pid::naturalSustain, "Nat. Sustain", col::vibrato, "Natural Sustain: gives held notes back their vibrato and micro-variation when Vibrato or Micro are turned down (never when they are off)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibratoRateScale, "Rate", col::vibrato, "Rate of the singer's own vibrato, resynthesised with its measured depth (1x = unchanged)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibDepth, "Depth", col::vibrato, "Depth wanted on held notes, in cents (0 = nothing added). Where the singer already has a vibrato that one is deepened: there are never two at once");
    addKnob (vibratoKnobs, vibratoPage, pid::vibRate, "Rate", col::vibrato, "Rate of the added vibrato: singers are between 5 and 7 Hz");
    addKnob (vibratoKnobs, vibratoPage, pid::vibDelay, "Delay", col::vibrato, "Time after the note start before the vibrato begins");
    addKnob (vibratoKnobs, vibratoPage, pid::vibAttack, "Attack", col::vibrato, "How slowly the vibrato opens up");
    addKnob (vibratoKnobs, vibratoPage, pid::vibRelease, "Release", col::vibrato, "Fade-out before the note ends (uses the lookahead)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibVariation, "Variation", col::vibrato, "How irregular it is: 60 % varies like a trained singer, 0 % is a machine. Seeded: a render can be repeated");
    vibShape = &addCombo (pid::vibShape, "Shape of the added vibrato: Sine is sung, Triangle and Square are effects", &vibratoPage);
    vibSync = &addCombo (pid::vibSync, "Locks the rate of the added vibrato to the host tempo", &vibratoPage);

    // RESCUE
    rescueToggle = std::make_unique<ui::Toggle> (s, pid::rescue, "RESCUE", "Rescue, for singers who are far off key: every syllable goes to the note that was meant, not to the nearest one");
    guideToggle = std::make_unique<ui::Toggle> (s, pid::rescueGuide, "FOLLOW GUIDE", "Follow the melody of the Guide input: route a voice or an instrument that plays the melody to the plug-in's second input (side-chain). It is never heard. The octave is found by itself.");
    autoToggle = std::make_unique<ui::Toggle> (s, pid::rescueAuto, "AUTO", "Rescue Auto: Rescue waits while the singer shows to be in tune (within about 20 cents, true intervals) and steps in as soon as they are not. For takes where you do not know the singer yet.");
    rescuePage.addAndMakeVisible (*rescueToggle);
    rescuePage.addAndMakeVisible (*autoToggle);
    rescuePage.addAndMakeVisible (*guideToggle);
    addKnob (rescueKnobs, rescuePage, pid::rescueAmount, "Amount", col::plosive, "How far off key the singer is: low trusts the pitch, high trusts the key, the chords and what was learned");
    addKnob (rescueKnobs, rescuePage, pid::rescueHold, "Syllable Hold", col::plosive, "One syllable, one note: how firmly a note is held while the voice wanders inside a syllable");
    addKnob (rescueKnobs, rescuePage, pid::rescueLearn, "Learn", col::plosive, "How far the habits learned about the singer (always flat, squeezed intervals) are used");
    forgetSinger.setTooltip ("Forgets what was learned about the singer: press it when another voice comes in");
    forgetSinger.onClick = [this] { processor.getEngine().forgetSinger(); };
    rescuePage.addAndMakeVisible (forgetSinger);
    rescueStatus.setFont (ui::font (14.0f));
    rescueStatus.setJustificationType (juce::Justification::topLeft);
    rescueStatus.setColour (juce::Label::textColourId, col::textPrimary);
    rescuePage.addAndMakeVisible (rescueStatus);

    // SONG
    smartToggle = std::make_unique<ui::Toggle> (s, pid::smartNotes, "SMART NOTES", "Reads every note from the whole song: the habits of the singer, the key, how the melody moves and the phrases that come back. In Rescue it decides the note; otherwise the nearest one stays unless another is far more likely. Off: as up to version 0.7.");
    trackToggle = std::make_unique<ui::Toggle> (s, pid::listenTrack, "LISTEN TO TRACK", "Send the backing track to the plug-in's side-chain input: its key is found by itself when none is set, and the chord under every note says which notes are likelier. The track is never heard here.");
    tuningToggle = std::make_unique<ui::Toggle> (s, pid::trackTuning, "FOLLOW ITS TUNING", "The notes move to be in tune with the backing track when it is not at A = 440 Hz (old recordings, sped-up or slowed-down tracks). Off: the notes stay where Ref A4 puts them.");
    for (auto* t : { smartToggle.get(), trackToggle.get(), tuningToggle.get() })
        songPage.addAndMakeVisible (*t);
    forgetSong.setTooltip ("Forgets the singer, the key that was found and the backing track: press it for another song or another voice. They are saved with the session.");
    forgetSong.onClick = [this] { processor.forgetSong(); };
    songPage.addAndMakeVisible (forgetSong);
    for (auto* l : { &trackStatus, &songStatus })
    {
        l->setFont (ui::font (14.0f));
        l->setJustificationType (juce::Justification::topLeft);
        l->setColour (juce::Label::textColourId, col::textSecondary);
        songPage.addAndMakeVisible (*l);
    }

    // NATURALNESS
    addKnob (naturalKnobs, naturalPage, pid::micro, "Micro", col::vibrato, "Fine fluctuation of the voice: 100 % keeps it, 0 % irons it out");
    addKnob (naturalKnobs, naturalPage, pid::pitchSustain, "Pitch Sustain", col::vibrato, "Locks the centre of sustained notes to the target (less drift) without touching the vibrato");
    addKnob (naturalKnobs, naturalPage, pid::releasePreservation, "Release", col::confidence, "Keeps the natural fall-off at note ends (uses the lookahead)");
    addKnob (naturalKnobs, naturalPage, pid::sustainThreshold, "Sustain After", col::vibrato, "Note age after which a note is treated as sustained");
    addKnob (naturalKnobs, naturalPage, pid::durationSensitivity, "Sensitivity", col::vibrato, "How quickly a note is treated as sustained after that time (high = immediately)");
    addKnob (naturalKnobs, naturalPage, pid::naturalness, "Long Notes", col::confidence, "Share of Humanize that makes long notes gentler and lets their intonation wander up to 12 cents");
    addKnob (naturalKnobs, naturalPage, pid::expressiveness, "Scoops", col::confidence, "Share of Humanize that keeps the singer's onset scoops instead of correcting them");
    addKnob (naturalKnobs, naturalPage, pid::pitchVariation, "Variation", col::confidence, "Share of Humanize that adds seeded 10-20 Hz micro-variation where the output lacks it (never doubles the natural one)");
    addKnob (naturalKnobs, naturalPage, pid::transitionHumanize, "Overshoot", col::confidence, "Share of Humanize that adds a natural overshoot (13 % of the interval at ~107 ms) to quantised, glided and classic transitions");

    // FORMANT
    addKnob (formantKnobs, formantPage, pid::formantPreserve, "Preserve", col::formant, "Formant preservation when the pitch moves: 100 % keeps the spectral envelope, 0 % lets it follow the pitch");
    addKnob (formantKnobs, formantPage, pid::formantContrast, "Contrast", col::formant, "Formant Contrast: flattens (negative) or sharpens (positive) the formant peaks around the spectral tilt of the voice. Works with every engine and in every quality, without added latency.");
    freezeToggle = std::make_unique<ui::Toggle> (s, pid::formantFreeze, "FREEZE", "Formant Freeze: holds the timbre (spectral envelope) of the next voiced moment while the pitch keeps moving. Works with every engine and in every quality.");
    formantPage.addAndMakeVisible (*freezeToggle);
    formantPage.addAndMakeVisible (formantView);

    // MIDI & CHORDS
    midiMode = &addCombo (pid::midiMode, "MIDI: Target = nearest held note (any octave), Target (Octave) = held note as played, Scale = held notes define the allowed notes", &midiPage);
    addKnob (midiKnobs, midiPage, pid::midiChannel, "MIDI Ch.", col::textSecondary, "MIDI channel for target notes (Omni = all)");
    velocityToggle = std::make_unique<ui::Toggle> (s, pid::midiVelocity, "VELOCITY", "Held-note velocity scales the correction strength in the MIDI target modes");
    midiPage.addAndMakeVisible (*velocityToggle);
    midiOutToggle = std::make_unique<ui::Toggle> (s, pid::midiOut, "MIDI OUT", "Sends the melody as MIDI notes on channel 1: the note the voice is tuned to, with the velocity of its attack, at the sample where it is heard. Record the plug-in's MIDI output on a track to get the melody as notes.");
    midiPage.addAndMakeVisible (*midiOutToggle);
    tuningBox = &addCombo (pid::tuning, "Tuning of the notes, relative to the key: equal temperament, just intonation (pure thirds and fifths), Pythagorean, historical temperaments, maqam quarter tones, or a twelve-note Scala file (LOAD .SCL). The key's root never moves.", &midiPage);
    loadScala.setTooltip ("Loads a twelve-note Scala (.scl) file as the Custom tuning and selects it. The tuning is saved with the session.");
    loadScala.onClick = [this] {
        scalaChooser = std::make_unique<juce::FileChooser> ("Load a Scala tuning", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.scl");
        scalaChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
            const auto file = fc.getResult();
            if (! file.existsAsFile())
                return;
            juce::String message;
            const bool ok = processor.loadScala (file, message);
            loadScala.setTooltip (message);
            juce::AlertWindow::showMessageBoxAsync (ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "Tuning", message);
        });
    };
    if (processor.getCustomTuningName().isNotEmpty())
        loadScala.setTooltip ("Custom tuning: " + processor.getCustomTuningName());
    midiPage.addAndMakeVisible (loadScala);
    chordMode = &addCombo (pid::chordMode, "Chord context: MIDI = held notes are the chord (when MIDI Mode is Off), Manual = the chord below", &midiPage);
    chordRoot = &addCombo (pid::chordRoot, "Root of the manual chord", &midiPage);
    chordType = &addCombo (pid::chordType, "Type of the manual chord", &midiPage);
    addKnob (midiKnobs, midiPage, pid::chordGravity, "Chord Gravity", col::targetNote, "How strongly chord tones attract pitches between two notes (up to 50 cents)");

    // OUTPUT
    addKnob (outputKnobs, outputPage, pid::transpose, "Transpose", col::outputPitch, "Transposition in semitones");
    addKnob (outputKnobs, outputPage, pid::fineTune, "Fine", col::outputPitch, "Fine offset in cents");
    addKnob (outputKnobs, outputPage, pid::referenceHz, "Ref A4", col::targetNote, "Concert pitch reference");
    addKnob (outputKnobs, outputPage, pid::inputGain, "Input", col::textSecondary, "Input gain");
    addKnob (outputKnobs, outputPage, pid::outputGain, "Output", col::textSecondary, "Output gain");
    addKnob (outputKnobs, outputPage, pid::mix, "Mix", col::textSecondary, "Latency-aligned dry/wet mix");
    addKnob (outputKnobs, outputPage, pid::limiterCeiling, "Ceiling", col::warning, "Ceiling of the safety limiter: no output sample exceeds it while LIMITER is on");
    limiterToggle = std::make_unique<ui::Toggle> (s, pid::limiter, "LIMITER", "Safety limiter on the output: stereo-linked, true peak, 50 ms release, no added latency. Inactive (bit-transparent) while the output stays below the ceiling; the analysis panel shows the gain reduction.");
    outputPage.addAndMakeVisible (*limiterToggle);
    lowLatencyToggle = std::make_unique<ui::Toggle> (s, pid::lowLatency, "LOW LATENCY", "Live only: about 1 ms less latency (0.5 ms splices, no lookahead in the output stage). The safety limiter becomes an instantaneous soft clip that starts 1 dB under the ceiling; inter-sample peaks are not checked. Switching it restarts the engine and reports the new latency to the host.");
    outputPage.addAndMakeVisible (*lowLatencyToggle);
    engineBox = &addCombo (pid::engine, "Resynthesis engine. Auto: the voice engine (PSOLA) on clean singing and the phase-locked spectral engine on breathy, noisy or polyphonic passages. HNM moves only the harmonics (breath and consonants stay; ~10 ms more latency). Live always uses the low-latency engine.", &outputPage);

    // HARMONY
    harmonyBox1 = &addCombo (pid::harmony1, "First harmony voice: the interval it sings from the corrected note, counted in the degrees of the key (a third above E in C major is G). Off costs nothing.", &harmonyPage);
    harmonyBox2 = &addCombo (pid::harmony2, "Second harmony voice: another interval, for a three-part chord with the lead.", &harmonyPage);
    addKnob (harmonyKnobs, harmonyPage, pid::harmonyLevel1, "Level 1", col::targetNote, "Level of the first harmony voice");
    addKnob (harmonyKnobs, harmonyPage, pid::harmonyPan1, "Pan 1", col::textSecondary, "Position of the first harmony voice (stereo tracks)");
    addKnob (harmonyKnobs, harmonyPage, pid::harmonyLevel2, "Level 2", col::targetNote, "Level of the second harmony voice");
    addKnob (harmonyKnobs, harmonyPage, pid::harmonyPan2, "Pan 2", col::textSecondary, "Position of the second harmony voice (stereo tracks)");
    addKnob (harmonyKnobs, harmonyPage, pid::harmonyHumanize, "Humanize", col::vibrato, "A small constant detune and a slow drift of a few cents per voice, so the harmonies sound sung and not copied");

    // VOICE
    voice = &addCombo (pid::voice, "Pitch-search range. A narrower range lowers latency and avoids octave errors.", &voicePage);
    voicePage.addAndMakeVisible (voicePanel);
    voicePanel.onCalibrate = [this] (double seconds) { processor.getEngine().requestCalibration (seconds); };
    voicePanel.onCancel = [this] { processor.getEngine().cancelCalibration(); };
    voicePanel.onApplyRange = [this] (double lo, double hi) {
        auto& st = processor.getState();
        for (auto [id, value] : { std::pair<const char*, float> { pid::customMinHz, (float) lo }, std::pair<const char*, float> { pid::customMaxHz, (float) hi },
                                  std::pair<const char*, float> { pid::voice, (float) (params::kVoiceProfiles.size() - 1) } })
            if (auto* param = st.getParameter (id))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->convertTo0to1 (value));
                param->endChangeGesture();
            }
    };

    holdToggle = std::make_unique<ui::Toggle> (s, pid::holdNote, "HOLD NOTE", "Hold Note: freeze the current target note (useful for wide bends)");
    canvas.addChildComponent (*holdToggle);

    for (auto [name, page] : { std::pair<const char*, Page*> { "CORRECTION", &correctionPage }, std::pair<const char*, Page*> { "VIBRATO", &vibratoPage },
                               std::pair<const char*, Page*> { "RESCUE", &rescuePage }, std::pair<const char*, Page*> { "SONG", &songPage },
                               std::pair<const char*, Page*> { "NATURALNESS", &naturalPage },
                               std::pair<const char*, Page*> { "FORMANT", &formantPage }, std::pair<const char*, Page*> { "MIDI & CHORDS", &midiPage }, std::pair<const char*, Page*> { "HARMONY", &harmonyPage },
                               std::pair<const char*, Page*> { "OUTPUT", &outputPage }, std::pair<const char*, Page*> { "VOICE RANGE", &voicePage } })
        tabs.addTab (name, col::panel, page, false);
    tabs.setTabBarDepth (28);
    tabs.setOutline (0);

    setLookAndFeel (&lookAndFeel); // after children exist so every child picks it up
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (kBaseWidth * 3 / 4, kBaseHeight * 3 / 4, kBaseWidth * 2, kBaseHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kBaseWidth / kBaseHeight);
    setSize (kBaseWidth, kBaseHeight);
    layoutPages();
    setAdvanced (loadViewPreference());
    startTimerHz (30);
}

ZygoteTuneEditor::~ZygoteTuneEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

ui::Knob& ZygoteTuneEditor::addKnob (std::vector<std::unique_ptr<ui::Knob>>& into, juce::Component& parent, const char* id,
                                     const juce::String& name, juce::Colour colour, const juce::String& tip)
{
    into.push_back (std::make_unique<ui::Knob> (processor.getState(), id, name, colour, tip));
    parent.addAndMakeVisible (*into.back());
    return *into.back();
}

juce::ComboBox& ZygoteTuneEditor::addCombo (const char* id, const juce::String& tip, juce::Component* parent)
{
    auto box = std::make_unique<juce::ComboBox>();
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (processor.getState().getParameter (id)))
        box->addItemList (p->choices, 1);
    box->setTooltip (tip);
    box->setTitle (processor.getState().getParameter (id)->getName (64));
    box->setWantsKeyboardFocus (true);
    (parent != nullptr ? *parent : static_cast<juce::Component&> (canvas)).addAndMakeVisible (*box);
    comboAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.getState(), id, *box));
    auto label = std::make_unique<juce::Label> (juce::String(), processor.getState().getParameter (id)->getName (32).toUpperCase());
    label->setFont (ui::font (11.0f, true));
    label->setColour (juce::Label::textColourId, col::textMuted);
    label->attachToComponent (box.get(), false);
    comboLabels.push_back (std::move (label));
    combos.push_back (std::move (box));
    return *combos.back();
}

void ZygoteTuneEditor::paint (juce::Graphics& g)
{
    g.fillAll (col::background);
}

ZygoteTuneEditor::LegacyBanner::LegacyBanner()
{
    text.setFont (ui::font (14.0f));
    text.setColour (juce::Label::textColourId, ui::colours::textPrimary);
    text.setJustificationType (juce::Justification::centredLeft);
    button.setTooltip ("Plays this session with the core of this version: decisive notes, a vibrato that stays off when it is off, formants kept in Live. "
                       "It will sound different from before. To go back, reload the session without saving it.");
    addAndMakeVisible (text);
    addAndMakeVisible (button);
    setInterceptsMouseClicks (false, true);
}

void ZygoteTuneEditor::LegacyBanner::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (ui::colours::panelRaised.withAlpha (0.94f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (ui::colours::confidence);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void ZygoteTuneEditor::LegacyBanner::resized()
{
    auto r = getLocalBounds().reduced (10, 4);
    button.setBounds (r.removeFromRight (170));
    r.removeFromRight (10);
    text.setBounds (r);
}

void ZygoteTuneEditor::resized()
{
    const float sx = (float) getWidth() / kBaseWidth, sy = (float) getHeight() / kBaseHeight;
    canvas.setBounds (0, 0, kBaseWidth, kBaseHeight);
    canvas.setTransform (juce::AffineTransform::scale (juce::jmin (sx, sy)));
}

bool ZygoteTuneEditor::loadViewPreference()
{
    const auto v = juce::JSON::parse (presets::PresetManager::getRootDirectory().getChildFile ("interface.json"));
    return (bool) v.getProperty ("advanced", false);
}

void ZygoteTuneEditor::saveViewPreference (bool advanced)
{
    const auto root = presets::PresetManager::getRootDirectory();
    if (! root.createDirectory())
        return;
    auto* o = new juce::DynamicObject();
    o->setProperty ("advanced", advanced);
    root.getChildFile ("interface.json").replaceWithText (juce::JSON::toString (juce::var (o), false));
}

void ZygoteTuneEditor::setAdvanced (bool on)
{
    if (! on && studioView->isVisible())
        showStudio (false);
    advancedView = on;
    viewSwitch.setAdvanced (on);
    static constexpr const char* captions[] { "how fast it reaches the note", "how much is corrected", "100 % is as you sing it", "deeper  -  brighter", "looser, less perfect" };
    for (std::size_t i = 0; i < mainKnobs.size(); ++i)
        mainKnobs[i]->setCaption (on ? juce::String() : juce::String (captions[i]));
    modes.setShown (on ? std::vector<int> {} : std::vector<int> { 0, 1, 2, 3, 5, 6 });
    rescueCard.setCompact (on);
    noteReadout.setVisible (! on);
    keyHelp.setVisible (true);
    analysis.setVisible (on);
    studioButton.setVisible (on);
    holdToggle->setVisible (on);
    tabs.setVisible (on);
    layoutCanvas();
    updateHint();
    canvas.repaint();
}

void ZygoteTuneEditor::showAdvancedTab (int index)
{
    setAdvanced (true);
    tabs.setCurrentTabIndex (index);
}

void ZygoteTuneEditor::layoutCanvas()
{
    constexpr int W = kBaseWidth, m = 12;
    // Header
    presetBar.setBounds (250, 14, 400, 30);
    viewSwitch.setBounds (664, 14, 180, 30);
    quality->setBounds (858, 22, 146, 24);
    bypass.setBounds (1016, 18, 92, 26);
    aboutButton.setBounds (1112, 18, 56, 26);

    if (! advancedView)
    {
        modes.setBounds (m, 62, W - 2 * m, 52);
        display.setBounds (m, 122, W - 2 * m, 358);
        noteReadout.setBounds (62, 132, 190, 56);
        key->setBounds (m, 516, 84, 28);
        scale->setBounds (104, 516, 180, 28);
        findKey.setBounds (296, 516, 150, 28);
        keyboard.setBounds (464, 492, 420, 66);
        keyHelp.setBounds (896, 492, 272, 62);

        canvas.knobPanel = { m, 570, 728, 256 };
        for (std::size_t i = 0; i < mainKnobs.size(); ++i)
            mainKnobs[i]->setBounds (m + 6 + (int) i * 143, 578, 143, 208);
        vibratoSwitch.setBounds (m + 6 + 2 * 143 + 14, 792, 124, 24);
        rescueCard.setBounds (752, 570, 416, 168);
        wildCard.setBounds (752, 748, 416, 78);
        hint.setBounds (m, 830, W - 2 * m, 24);
        legacyBanner.setBounds (m + 10, 130, 760, 36);
        return;
    }
    legacyBanner.setBounds (m + 10, 110, 760, 36);

    modes.setBounds (m, 62, W - 2 * m, 32);
    display.setBounds (m, 102, 820, 328);
    analysis.setBounds (842, 102, W - 854, 328);
    studioView->setBounds (display.getBounds());
    studioInspector->setBounds (analysis.getBounds());
    key->setBounds (m, 462, 74, 24);
    scale->setBounds (94, 462, 160, 24);
    findKey.setBounds (264, 462, 124, 24);
    keyboard.setBounds (400, 440, 432, 60);
    keyHelp.setBounds (842, 438, 326, 62);

    canvas.knobPanel = {};
    for (std::size_t i = 0; i < mainKnobs.size(); ++i)
        mainKnobs[i]->setBounds (m + (int) i * 134, 506, 134, 128);
    vibratoSwitch.setBounds (m + 2 * 134 + 10, 634, 120, 20);
    rescueCard.setBounds (692, 508, 152, 146);
    wildCard.setBounds (854, 508, W - 866, 74);
    holdToggle->setBounds (866, 608, 130, 24);
    studioButton.setBounds (1008, 604, 160, 32);
    tabs.setBounds (m, 662, W - 2 * m, 168);
    hint.setBounds (m, 832, W - 2 * m, 24);
}

void ZygoteTuneEditor::layoutPages()
{
    constexpr int top = 17, h = 118, box = 46; // knobs, their height, combo boxes
    auto row = [&] (std::vector<std::unique_ptr<ui::Knob>>& knobs, std::size_t from, std::size_t n, int x, int w) {
        for (std::size_t i = 0; i < n; ++i)
            knobs[from + i]->setBounds (x + (int) i * w, top, w, h);
    };
    // Correction
    row (correctionKnobs, 0, 3, 4, 88);
    row (correctionKnobs, 3, 3, 284, 88);
    transition->setBounds (552, box, 104, 24);
    row (correctionKnobs, 6, 1, 660, 88);
    row (correctionKnobs, 7, 2, 764, 88);
    curve->setBounds (944, box, 108, 24);
    row (correctionKnobs, 9, 1, 1066, 86);
    correctionPage.groups = { { "TOLERANCE", { 0, 0, 270, h } }, { "NOTE CHANGES", { 280, 0, 470, h } }, { "SPEED BY NOTE LENGTH", { 760, 0, 290, h } }, { "TRUST", { 1066, 0, 90, h } } };
    // Vibrato
    vibratoPageSwitch->setBounds (8, box, 124, 24);
    row (vibratoKnobs, 0, 2, 138, 96);
    row (vibratoKnobs, 2, 6, 348, 90);
    vibShape->setBounds (900, box, 116, 24);
    vibSync->setBounds (1028, box, 116, 24);
    vibratoPage.groups = { { "THE SINGER'S VIBRATO", { 0, 0, 330, h } }, { "VIBRATO TO ADD", { 344, 0, 800, h } } };
    // Rescue
    rescueToggle->setBounds (8, 12, 130, 24);
    autoToggle->setBounds (8, 42, 130, 24);
    guideToggle->setBounds (8, 72, 140, 24);
    forgetSinger.setBounds (8, 104, 132, 26);
    row (rescueKnobs, 0, 3, 160, 104);
    rescueStatus.setBounds (490, 10, 650, 124);
    rescuePage.groups = { { "FOR SINGERS WHO ARE FAR OFF KEY", { 0, 0, 470, h } }, { {}, { 486, 0, 660, h } } };
    // Song
    smartToggle->setBounds (8, 14, 150, 24);
    songStatus.setBounds (174, 10, 330, 124);
    forgetSong.setBounds (8, 104, 132, 26);
    trackToggle->setBounds (524, 14, 170, 24);
    tuningToggle->setBounds (524, 46, 170, 24);
    trackStatus.setBounds (706, 10, 440, 124);
    songPage.groups = { { "WHAT WAS MEANT", { 0, 0, 500, h } }, { "THE BACKING TRACK", { 516, 0, 630, h } } };
    // Naturalness
    row (naturalKnobs, 0, 3, 4, 122);
    row (naturalKnobs, 3, 2, 386, 122);
    row (naturalKnobs, 5, 4, 646, 124);
    naturalPage.groups = { { "WHAT IS KEPT", { 0, 0, 372, h } }, { "HELD NOTES", { 382, 0, 250, h } }, { "HUMANIZE IS MADE OF", { 642, 0, 500, h } } };
    // Formant
    row (formantKnobs, 0, 2, 4, 100);
    freezeToggle->setBounds (212, box, 100, 24);
    formantView.setBounds (326, 2, 824, 134);
    formantPage.groups = { { "SHAPE OF THE VOICE", { 0, 0, 310, h } }, { {}, { 322, 0, 830, h } } };
    // MIDI and chords
    midiMode->setBounds (8, box, 140, 24);
    row (midiKnobs, 0, 1, 156, 100);
    velocityToggle->setBounds (268, box, 120, 24);
    midiOutToggle->setBounds (268, box + 34, 120, 24);
    chordMode->setBounds (412, box, 110, 24);
    chordRoot->setBounds (532, box, 72, 24);
    chordType->setBounds (614, box, 130, 24);
    row (midiKnobs, 1, 1, 756, 110);
    tuningBox->setBounds (900, box, 230, 24);
    loadScala.setBounds (900, box + 34, 120, 26);
    midiPage.groups = { { "MIDI", { 0, 0, 390, h } }, { "CHORDS", { 408, 0, 470, h } }, { "TUNING", { 890, 0, 252, h } } };
    // Harmony
    harmonyBox1->setBounds (8, box, 180, 24);
    row (harmonyKnobs, 0, 2, 196, 100);
    harmonyBox2->setBounds (418, box, 180, 24);
    row (harmonyKnobs, 2, 2, 606, 100);
    row (harmonyKnobs, 4, 1, 846, 100);
    harmonyPage.groups = { { "VOICE 1", { 0, 0, 400, h } }, { "VOICE 2", { 410, 0, 400, h } }, { "SOUND", { 820, 0, 160, h } } };
    // Output
    row (outputKnobs, 0, 3, 4, 100);
    row (outputKnobs, 3, 3, 318, 100);
    row (outputKnobs, 6, 1, 632, 100);
    limiterToggle->setBounds (740, box, 110, 24);
    engineBox->setBounds (876, box, 190, 24);
    lowLatencyToggle->setBounds (876, box + 34, 150, 24);
    outputPage.groups = { { "PITCH", { 0, 0, 304, h } }, { "LEVEL", { 314, 0, 304, h } }, { "SAFETY", { 628, 0, 230, h } }, { "ENGINE", { 872, 0, 270, h } } };
    // Voice
    voice->setBounds (8, box, 180, 24);
    voicePanel.setBounds (204, 0, 946, 138);
    voicePage.groups = { { "WHERE TO LOOK FOR THE PITCH", { 0, 0, 196, h } } };
}

void ZygoteTuneEditor::showStudioView (bool on)
{
    if (on)
        setAdvanced (true);
    showStudio (on);
}

void ZygoteTuneEditor::showStudio (bool on)
{
    studioButton.setToggleState (on, juce::dontSendNotification);
    studioView->setVisible (on);
    studioInspector->setVisible (on);
    display.setVisible (! on);
    analysis.setVisible (! on && advancedView);
    if (on)
    {
        studioInspector->update();
        studioView->grabKeyboardFocus();
    }
}

bool ZygoteTuneEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (studioView->isVisible() && mods.isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'Y'))
    {
        // Studio edits have their own history; parameter changes keep the host-side undo.
        const bool redo = k.getKeyCode() == 'Y' || mods.isShiftDown();
        if (redo ? studioView->redo() : studioView->undo())
            return true;
    }
    if (mods.isCommandDown() && k.getKeyCode() == 'Z')
    {
        mods.isShiftDown() ? processor.getUndoManager().redo() : processor.getUndoManager().undo();
        return true;
    }
    if (mods.isCommandDown() && k.getKeyCode() == 'Y')
    {
        processor.getUndoManager().redo();
        return true;
    }
    return false;
}

void ZygoteTuneEditor::showAbout()
{
    juce::AlertWindow::showAsync (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::InfoIcon)
            .withTitle ("ZYGOTE TUNE " ZYGOTE_VERSION_STRING)
            .withMessage ("Vocal Pitch Intelligence & Correction Engine (ZVIA).\n\n"
                          "Copyright (C) 2026 ZygoteCode. Free software under the GNU Affero General Public License v3.0; "
                          "it comes with ABSOLUTELY NO WARRANTY. Source code: https://github.com/ZygoteCode/ZYGOTE-TUNE\n\n"
                          "Built with JUCE (AGPLv3) and the Steinberg VST3 SDK (MIT). VST is a trademark of Steinberg Media Technologies GmbH.")
            .withButton ("OK", 1),
        nullptr);
}

void ZygoteTuneEditor::updateHint()
{
    juce::String text;
    for (auto* c = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse(); c != nullptr && c != this && isParentOf (c) && text.isEmpty(); c = c->getParentComponent())
        if (auto* tip = dynamic_cast<juce::TooltipClient*> (c))
            text = tip->getTooltip().upToFirstOccurrenceOf ("\n", false, false);
    if (text.isEmpty())
        text = advancedView ? kAdvancedHint : kSimpleHint;
    hint.setText (text, juce::dontSendNotification);
}

void ZygoteTuneEditor::updateKeySearch (const tune::ZviaStatus& status)
{
    const auto value = [this] (const char* id) { return juce::roundToInt (processor.getState().getRawParameterValue (id)->load()); };
    const bool searching = processor.isSearchingKey(), found = processor.secondsSinceKeyFound() < 4.0;
    juce::String text = "FIND KEY", help;
    if (searching)
    {
        const auto& guess = processor.getKeyGuess();
        const bool any = guess.notes > 3 || guess.sure > 0.5;
        text = any ? juce::String (tune::kNoteNames[(std::size_t) (guess.key % 12)]) + (guess.key < 12 ? " MAJ  " : " MIN  ") + juce::String (juce::jmin (99, juce::roundToInt (100.0 * guess.sure))) + " %"
                   : juce::String ("LISTENING...");
        help = "Sing or play the melody, or the backing track in the side-chain. It sets the key when it is sure, usually within half a minute. Click again to stop.";
    }
    else if (found)
    {
        text = juce::String (tune::kNoteNames[(std::size_t) juce::jlimit (0, 11, value (pid::key))]) + (value (pid::scale) == 2 ? " MINOR" : " MAJOR");
        help = "Key found and set. Click a note to add or remove it.";
    }
    else
    {
        const auto keyName = [] (int k) { return juce::String (tune::kNoteNames[(std::size_t) (k % 12)]) + (k < 12 ? " major" : " minor"); };
        if (value (pid::scale) != 0)
            help = "The bright notes are allowed. Click one to add or remove it.";
        else if (status.trackHeard && status.trackKeySure > 0.6)
            help = "The backing track is in " + keyName (status.trackKey) + ": it counts as the key, there is nothing to set.";
        else if (status.songRead && status.songKeySure > 0.6)
            help = "The song sounds like " + keyName (status.songKey) + ", and is read in it. FIND KEY sets the key for good.";
        else
            help = "Every note is allowed. Choose the key of the song, or let FIND KEY do it: the correction gets much surer.";
    }
    findKey.setButtonText (text);
    findKey.setToggleState (searching || found, juce::dontSendNotification);
    keyHelp.setText (help, juce::dontSendNotification);
}

void ZygoteTuneEditor::updateSongPage (const tune::ZviaStatus& st)
{
    const auto on = [this] (const char* id) { return processor.getState().getRawParameterValue (id)->load() > 0.5f; };
    const auto keyName = [] (int k) { return juce::String (tune::kNoteNames[(std::size_t) (k % 12)]) + (k < 12 ? " major" : " minor"); };
    juce::String song, track;
    bool warning = false;
    if (! on (pid::smartNotes))
        song = "Off: every note goes to the nearest one, or in Rescue to the one that fits the singer and the key, as up to version 0.7.";
    else if (st.trackHeard)
        song = "The key comes from the backing track.";
    else if (! st.songKeyFree)
        song = "The key is the one you set.";
    else if (st.songKeySure > 0.6)
        song = "Key found: " + keyName (st.songKey) + " (" + juce::String (juce::roundToInt (100.0 * st.songKeySure)) + " % sure of its notes). If the music is in another one, set it, or send the backing track to the side-chain.";
    else
        song = "Finding the key: sing on, or set it above.";
    if (on (pid::smartNotes))
        song += lastFrame.singerErrorCents > 0.0 ? "\n\nThis singer: " + ui::RescueCard::singer (lastFrame) : juce::String ("\n\nLearning the singer...");

    const bool guide = on (pid::rescueGuide) && on (pid::rescue);
    if (! on (pid::listenTrack))
        track = "Not listening.";
    else if (guide)
    {
        track = "The side-chain input is the Guide of Rescue: it is followed as a melody, not heard as a track.";
        warning = true;
    }
    else if (! processor.isGuideConnected())
        track = "Send the backing track to the plug-in's side-chain input. Its key is then found by itself, its chords help to tell the notes, and the notes move to its tuning. No other setting is needed.";
    else if (! st.trackHeard)
        track = "Connected. Play the song...";
    else
    {
        track = "Heard: " + keyName (st.trackKey) + " (" + juce::String (juce::roundToInt (100.0 * st.trackKeySure)) + " % sure of its notes)";
        track += st.songKeyFree ? ". It counts as the key." : ". You set the key yourself: yours counts.";
        if (on (pid::trackTuning))
            track += std::abs (st.trackCents) < 0.5 ? juce::String ("\n\nIn tune with A = 440 Hz.")
                                                    : "\n\nThe track is " + juce::String (std::abs (st.trackCents), 0) + (st.trackCents > 0.0 ? " cents sharp: the notes too." : " cents flat: the notes too.");
    }
    songStatus.setText (song, juce::dontSendNotification);
    trackStatus.setText (track, juce::dontSendNotification);
    trackStatus.setColour (juce::Label::textColourId, warning ? col::confidence : col::textSecondary);
}

void ZygoteTuneEditor::timerCallback()
{
    if (studioView->isVisible())
    {
        studioView->refresh();
        studioInspector->repaint (0, 0, studioInspector->getWidth(), 90); // status lines
    }
    auto& engine = processor.getEngine();
    auto& state = processor.getState();
    tune::CorrectionFrame f;
    bool any = false;
    while (engine.popFrame (f))
    {
        display.push (f, engine.getSampleRate());
        lastFrame = f;
        any = true;
    }
    if (any)
    {
        analysis.setFrame (lastFrame);
        noteReadout.setFrame (lastFrame);
    }
    if (const bool legacy = processor.isLegacyCore() || processor.isOlderSound(); legacy != legacyBanner.isVisible())
    {
        if (legacy)
        {
            const auto made = processor.getLegacyVersion();
            const bool core = processor.isLegacyCore();
            legacyBanner.text.setText ("Saved with ZYGOTE TUNE " + (made.isNotEmpty() ? made : juce::String ("0.4 or older"))
                                           + (core ? ": it plays as it did then (the old note logic, no formants in Live)." : ": it keeps the sound it had. The new one keeps the colour of the voice better."),
                                       juce::dontSendNotification);
            legacyBanner.button.setButtonText (core ? "USE THE NEW CORE" : "USE THE NEW SOUND");
        }
        legacyBanner.setVisible (legacy);
        if (legacy)
            legacyBanner.toFront (false);
    }

    tune::ZviaStatus st;
    engine.readStatus (st);
    analysis.setStatus (st, engine.getSampleRate(), tune::qualityName (engine.getConfiguration().quality));
    updateKeySearch (st);

    const double ref = state.getRawParameterValue (pid::referenceHz)->load();
    const double offset = 1200.0 * std::log2 (ref / 440.0);
    auto pcOf = [offset] (double cents) { return (((int) std::lround ((cents - offset) / 100.0)) % 12 + 12) % 12; };
    keyboard.setLive (lastFrame.voiced ? pcOf (lastFrame.inputCents) : -1, lastFrame.voiced ? pcOf (lastFrame.targetCents) : -1,
                      processor.getHeldNotes() | processor.getVirtualNotes());
    display.setContext (keyboard.effectiveMask(), offset, state.getRawParameterValue (pid::flex)->load());

    const bool vibrato = state.getRawParameterValue (pid::vibratoOn)->load() > 0.5f, keyIsSet = juce::roundToInt (state.getRawParameterValue (pid::scale)->load()) != 0 || st.songRead;
    mainKnobs[2]->slider.setAlpha (vibrato ? 1.0f : 0.4f);
    for (auto* b : { &vibratoSwitch.button, &vibratoPageSwitch->button })
        b->setButtonText (vibrato ? "VIBRATO ON" : "VIBRATO OFF");
    rescueCard.update (lastFrame, processor.isGuideConnected(), keyIsSet);
    if (tabs.isVisible())
    {
        const auto* page = tabs.getCurrentContentComponent();
        if (page == &rescuePage)
        {
            bool warning = false;
            const bool on = state.getRawParameterValue (pid::rescue)->load() > 0.5f;
            const auto status = ui::RescueCard::describe (lastFrame, on, state.getRawParameterValue (pid::rescueAuto)->load() > 0.5f,
                                                          state.getRawParameterValue (pid::rescueGuide)->load() > 0.5f, processor.isGuideConnected(), keyIsSet, warning);
            rescueStatus.setText (status
                                      + "\n\nThe nearest note is often not the one an off-key singer meant. Rescue reads every syllable through the habits of the singer and the key of the song."
                                        " When the voice alone is not enough, a guide is: sing or play the melody once on another track and send it to the plug-in's side-chain input.",
                                  juce::dontSendNotification);
            rescueStatus.setColour (juce::Label::textColourId, warning ? col::confidence : col::textSecondary);
        }
        else if (page == &songPage)
        {
            updateSongPage (st);
        }
        else if (page == &voicePage)
        {
            tune::CalibrationResult cr;
            engine.readCalibration (cr);
            voicePanel.setResult (cr);
        }
        else if (page == &formantPage)
        {
            tune::FormantSnapshot fs;
            engine.readFormants (fs);
            formantView.setSnapshot (fs, state.getRawParameterValue (pid::formantShift)->load(), state.getRawParameterValue (pid::formantPreserve)->load());
        }
    }
    updateHint();
    display.tick();
    presetBar.update();
}

} // namespace zygote
