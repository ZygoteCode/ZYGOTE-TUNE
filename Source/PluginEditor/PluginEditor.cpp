#include "PluginEditor/PluginEditor.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote
{
namespace
{
    namespace pid = params::id;
    namespace col = ui::colours;
} // namespace

void ZygoteTuneEditor::Canvas::paint (juce::Graphics& g)
{
    g.fillAll (col::background);
    auto header = getLocalBounds().removeFromTop (56).toFloat();
    g.setColour (col::textPrimary);
    g.setFont (ui::displayFont (25.0f));
    g.drawText ("ZYGOTE TUNE", header.withTrimmedLeft (16.0f).withWidth (230.0f).withTrimmedBottom (14.0f), juce::Justification::bottomLeft);
    g.setColour (col::textMuted);
    g.setFont (ui::font (11.5f));
    g.drawText ("Vocal Pitch Intelligence  -  ZVIA  v" ZYGOTE_VERSION_STRING, header.withTrimmedLeft (17.0f).withWidth (260.0f).withTrimmedTop (36.0f),
                juce::Justification::topLeft);
}

ZygoteTuneEditor::ZygoteTuneEditor (ZygoteTuneProcessor& p)
    : AudioProcessorEditor (p), processor (p),
      presetBar (p.getPresetManager(), p.getState()),
      modes (p.getState(), pid::mode, [this] (int m) { params::applyModeDefaults (processor.getState(), (params::Mode) m); }),
      bypass (p.getState(), pid::bypass, "BYPASS", "Latency-compensated bypass (crossfaded)"),
      keyboard (p.getState())
{
    auto& s = p.getState();
    addAndMakeVisible (canvas);

    canvas.addAndMakeVisible (presetBar);
    canvas.addAndMakeVisible (modes);
    canvas.addAndMakeVisible (bypass);
    canvas.addAndMakeVisible (aboutButton);
    canvas.addAndMakeVisible (display);
    canvas.addAndMakeVisible (analysis);
    canvas.addAndMakeVisible (keyboard);
    aboutButton.setTooltip ("Version, licence and credits");
    aboutButton.onClick = [this] { showAbout(); };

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
    studioView = std::make_unique<ui::StudioView> (studioHost);
    studioInspector = std::make_unique<ui::StudioInspector> (studioHost, *studioView);
    studioView->onSelectionChanged = [this] { studioInspector->update(); };
    canvas.addChildComponent (*studioView);
    canvas.addChildComponent (*studioInspector);
    studioButton.setClickingTogglesState (true);
    studioButton.setColour (juce::TextButton::buttonOnColourId, col::targetNote.darker (0.35f));
    studioButton.setTooltip ("Pitch Editing Studio: capture the track's pitch on the host timeline, then edit notes (targets, selective quantisation, drift, vibrato, transitions, onsets) or draw pitch curves. Undo/redo with Ctrl+Z / Ctrl+Y.");
    studioButton.onClick = [this] { showStudio (studioButton.getToggleState()); };
    canvas.addAndMakeVisible (studioButton);

    quality = &addCombo (pid::quality, "Processing quality and latency: Live (~3 ms, formants follow pitch), Standard, High (100 ms lookahead), Ultra (200 ms, for mixing). Changing it re-prepares the engine.");
    voice = &addCombo (pid::voice, "Pitch-search range. A narrower range lowers latency and avoids octave errors.");
    key = &addCombo (pid::key, "Key root");
    scale = &addCombo (pid::scale, "Scale (Custom = the notes enabled on the keyboard)");
    transition = &addCombo (pid::transition, "Note transitions: Natural keeps your glides, Quantize steps, Glide and Steps shape the move over Transition Time");
    curve = &addCombo (pid::retuneCurve, "Shape of the correction response: Exponential, Smooth (no initial jerk) or Linear (reaches the note in exactly the Retune time)");
    midiMode = &addCombo (pid::midiMode, "MIDI: Target = nearest held note (any octave), Target (Octave) = held note as played, Scale = held notes define the allowed notes");
    vibShape = &addCombo (pid::vibShape, "Shape of the artificial vibrato");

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
    analysis.onApplyKey = [this] { processor.applyDetectedKey(); };
    analysis.onResetKey = [this] { processor.getEngine().resetKeyDetection(); };

    // Main controls
    addKnob (mainKnobs, canvas, pid::retune, "Retune", col::outputPitch,
             "Retune Speed. > 0: time to reach 90 % of the note (lag). 0: instant. < 0: anticipation - the correction ramps in before the note change and arrives exactly on it (uses the lookahead of the quality mode). Shift-drag fine, Ctrl+Shift-drag super-fine, double-click to reset, type a value in the read-out.");
    addKnob (mainKnobs, canvas, pid::strength, "Strength", col::outputPitch, "Fraction of the pitch error removed (0 % none, 100 % complete)");
    addKnob (mainKnobs, canvas, pid::flex, "Flex Tune", col::targetNote, "Tolerance zone in cents around the target: deviations inside it are left untouched");
    addKnob (mainKnobs, canvas, pid::stabilizer, "Stabilizer", col::targetNote, "Note Stabilizer: hysteresis (0-40 cents) and persistence (0-60 ms) before switching target notes; stops flutter between two notes");
    addKnob (mainKnobs, canvas, pid::transitionTime, "Transition", col::targetNote, "Transition time for Glide and Steps");
    addKnob (mainKnobs, canvas, pid::humanize, "Humanize", col::confidence, "Master amount of the humanisation components (HUMANIZE tab): gentler long notes, kept scoops, natural micro-variation, natural overshoot on artificial transitions. Seeded and reproducible.");
    addKnob (mainKnobs, canvas, pid::naturalSustain, "Nat. Sustain", col::vibrato, "Natural Sustain: restores vibrato and micro-variation on sustained notes");
    addKnob (mainKnobs, canvas, pid::pitchSustain, "Pitch Sustain", col::vibrato, "Pitch Sustain / Stabilizer: locks the centre of sustained notes to the target (reduces drift) without touching the vibrato");
    addKnob (mainKnobs, canvas, pid::vibrato, "Vibrato", col::vibrato, "Natural vibrato: 100 % keeps it, 0 % removes it, negative inverts it, 200 % doubles it - independent of the retune speed");
    addKnob (mainKnobs, canvas, pid::formantShift, "Formant", col::formant, "Formant shift in cents, independent of pitch (vocal-tract colour)");

    // Advanced pages
    addKnob (expressionKnobs, expressionPage, pid::micro, "Micro", col::vibrato, "Fine fluctuation and residual wobble: 100 % keeps, 0 % removes");
    addKnob (expressionKnobs, expressionPage, pid::shortNoteResponse, "Short Notes", col::outputPitch, "Faster correction of onsets and short notes (100 % = instant)");
    addKnob (expressionKnobs, expressionPage, pid::sustainThreshold, "Sustain Thr", col::vibrato, "Note age after which a note is treated as sustained");
    addKnob (expressionKnobs, expressionPage, pid::releasePreservation, "Release", col::confidence, "Keeps the natural fall-off at note ends (uses the lookahead)");
    addKnob (expressionKnobs, expressionPage, pid::confidenceGate, "Conf. Gate", col::confidence, "Correction fades out when the pitch confidence is below this value");
    addKnob (expressionKnobs, expressionPage, pid::flexKnee, "Flex Knee", col::targetNote, "Softness of the Flex Tune zone edge");
    addKnob (expressionKnobs, expressionPage, pid::dynamicFlex, "Dyn. Flex", col::targetNote, "Dynamic Flex: widens the tolerance when the pitch confidence is low and on passing notes (non-chord / non-tonic-triad), keeps stable notes tight");
    addKnob (expressionKnobs, expressionPage, pid::longNoteResponse, "Long Notes", col::vibrato, "Long Note Response: slower correction of sustained notes (up to 9x the retune time), so their natural movement survives");
    addKnob (expressionKnobs, expressionPage, pid::durationSensitivity, "Duration Sens.", col::vibrato, "How quickly a note is treated as sustained after the Sustain Threshold (high = immediately)");

    addKnob (humanizeKnobs, humanizePage, pid::naturalness, "Naturalness", col::confidence, "Share of Humanize that makes long notes gentler and lets their intonation wander up to 12 cents");
    addKnob (humanizeKnobs, humanizePage, pid::expressiveness, "Expressiveness", col::confidence, "Share of Humanize that keeps the singer's onset scoops instead of correcting them");
    addKnob (humanizeKnobs, humanizePage, pid::pitchVariation, "Pitch Variation", col::confidence, "Share of Humanize that adds seeded 10-20 Hz micro-variation where the output lacks it (adaptive: never doubles the natural one)");
    addKnob (humanizeKnobs, humanizePage, pid::transitionHumanize, "Trans. Human.", col::confidence, "Share of Humanize that adds a natural overshoot (13 % of the interval at ~107 ms) to quantised, glided and classic transitions");
    addKnob (humanizeKnobs, humanizePage, pid::stabHysteresis, "Stab. Hyst.", col::targetNote, "Note Stabilizer hysteresis at 100 % (cents beyond the half-way point before switching notes)");
    addKnob (humanizeKnobs, humanizePage, pid::stabPersistence, "Stab. Persist.", col::targetNote, "Note Stabilizer persistence at 100 % (time a new note must last before the target switches)");

    addKnob (vibratoKnobs, vibratoPage, pid::vibDepth, "Depth", col::vibrato, "Artificial vibrato depth in cents (0 = off)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibRate, "Rate", col::vibrato, "Artificial vibrato rate");
    addKnob (vibratoKnobs, vibratoPage, pid::vibDelay, "Delay", col::vibrato, "Time after the note start before the vibrato begins");
    addKnob (vibratoKnobs, vibratoPage, pid::vibAttack, "Attack", col::vibrato, "Fade-in time of the vibrato");
    addKnob (vibratoKnobs, vibratoPage, pid::vibRelease, "Release", col::vibrato, "Fade-out time of the vibrato before the note ends (uses the lookahead)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibVariation, "Variation", col::vibrato, "Seeded per-note variation of rate and depth (reproducible)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibratoRateScale, "Nat. Rate", col::vibrato, "Rate of the singer's own vibrato, resynthesised with its measured depth (1x = unchanged)");
    vibSync = &addCombo (pid::vibSync, "Locks the artificial vibrato rate to the host tempo", &vibratoPage);

    chordMode = &addCombo (pid::chordMode, "Chord context: MIDI = held notes are the chord (when MIDI Mode is Off), Manual = the chord below", &midiPage);
    chordRoot = &addCombo (pid::chordRoot, "Root of the manual chord", &midiPage);
    chordType = &addCombo (pid::chordType, "Type of the manual chord", &midiPage);
    addKnob (midiKnobs, midiPage, pid::chordGravity, "Chord Gravity", col::targetNote, "How strongly chord tones attract pitches between two notes (up to 50 cents)");
    addKnob (midiKnobs, midiPage, pid::midiChannel, "MIDI Ch.", col::textSecondary, "MIDI channel for target notes (Omni = all)");
    velocityToggle = std::make_unique<ui::Toggle> (s, pid::midiVelocity, "VELOCITY", "Held-note velocity scales the correction strength in the MIDI target modes");
    midiPage.addAndMakeVisible (*velocityToggle);
    holdToggle = std::make_unique<ui::Toggle> (s, pid::holdNote, "HOLD", "Hold Note: freeze the current target note (useful for wide bends and vibrato)");
    canvas.addAndMakeVisible (*holdToggle);

    addKnob (ioKnobs, ioPage, pid::formantPreserve, "Preserve", col::formant, "Formant preservation when the pitch moves: 100 % keeps the spectral envelope, 0 % lets it follow the pitch");
    addKnob (ioKnobs, ioPage, pid::formantContrast, "Contrast", col::formant, "Formant Contrast: flattens (negative) or sharpens (positive) the formant peaks of the spectral envelope. Uses the spectral engine: in Auto it takes over while this is not 0 or Freeze is on; no effect with the Voice and HNM engines or in Live quality.");
    addKnob (ioKnobs, ioPage, pid::transpose, "Transpose", col::outputPitch, "Transposition in semitones");
    addKnob (ioKnobs, ioPage, pid::fineTune, "Fine", col::outputPitch, "Fine offset in cents");
    addKnob (ioKnobs, ioPage, pid::referenceHz, "Ref A4", col::targetNote, "Concert pitch reference");
    addKnob (ioKnobs, ioPage, pid::inputGain, "Input", col::textSecondary, "Input gain");
    addKnob (ioKnobs, ioPage, pid::outputGain, "Output", col::textSecondary, "Output gain");
    addKnob (ioKnobs, ioPage, pid::mix, "Mix", col::textSecondary, "Latency-aligned dry/wet mix");
    addKnob (ioKnobs, ioPage, pid::limiterCeiling, "Ceiling", col::warning, "Ceiling of the safety limiter: no output sample exceeds it while LIMITER is on");
    limiterToggle = std::make_unique<ui::Toggle> (s, pid::limiter, "LIMITER", "Safety limiter on the output: stereo-linked, instant attack, 50 ms release, no added latency. Inactive (bit-transparent) while the output stays below the ceiling; the analysis panel shows the gain reduction.");
    ioPage.addAndMakeVisible (*limiterToggle);
    freezeToggle = std::make_unique<ui::Toggle> (s, pid::formantFreeze, "FREEZE", "Formant Freeze: holds the timbre (spectral envelope) of the next voiced moment while the pitch keeps moving. Spectral path only, like Contrast.");
    ioPage.addAndMakeVisible (*freezeToggle);
    engineBox = &addCombo (pid::engine, "Resynthesis engine. Auto: the voice engine (PSOLA) on clean singing and the phase-locked spectral engine on breathy, noisy, bleeding or polyphonic passages, crossfaded frame by frame. HNM: harmonic-plus-noise resynthesis that moves only the harmonics (breath and consonants stay untouched; ~10 ms more latency). Live quality always uses the low-latency engine. Changing it re-prepares the engine.", &ioPage);

    tabs.addTab ("EXPRESSION", col::panel, &expressionPage, false);
    tabs.addTab ("HUMANIZE", col::panel, &humanizePage, false);
    tabs.addTab ("VIBRATO SYNTH", col::panel, &vibratoPage, false);
    tabs.addTab ("MIDI & CHORDS", col::panel, &midiPage, false);
    tabs.addTab ("FORMANT & OUTPUT", col::panel, &ioPage, false);
    tabs.addTab ("FORMANT MONITOR", col::panel, &formantView, false);
    tabs.addTab ("VOICE", col::panel, &voicePanel, false);
    voicePanel.onCalibrate = [this] (double seconds) { processor.getEngine().requestCalibration (seconds); };
    voicePanel.onCancel = [this] { processor.getEngine().cancelCalibration(); };
    voicePanel.onApplyRange = [this] (double lo, double hi) {
        auto& st = processor.getState();
        for (auto [id, value] : { std::pair<const char*, float> { pid::customMinHz, (float) lo }, std::pair<const char*, float> { pid::customMaxHz, (float) hi },
                                  std::pair<const char*, float> { pid::voice, (float) (params::kVoiceProfiles.size() - 1) } })
            if (auto* p = st.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (value));
                p->endChangeGesture();
            }
    };
    tabs.setTabBarDepth (26);
    tabs.setOutline (0);
    canvas.addAndMakeVisible (tabs);

    setLookAndFeel (&lookAndFeel); // after children exist so every child picks it up
    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (kBaseWidth * 3 / 4, kBaseHeight * 3 / 4, kBaseWidth * 2, kBaseHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kBaseWidth / kBaseHeight);
    setSize (kBaseWidth, kBaseHeight);
    layoutCanvas();
    startTimerHz (30);
    (void) s;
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

void ZygoteTuneEditor::resized()
{
    const float sx = (float) getWidth() / kBaseWidth, sy = (float) getHeight() / kBaseHeight;
    canvas.setBounds (0, 0, kBaseWidth, kBaseHeight);
    canvas.setTransform (juce::AffineTransform::scale (juce::jmin (sx, sy)));
}

void ZygoteTuneEditor::layoutCanvas()
{
    // Header
    presetBar.setBounds (300, 12, 430, 32);
    quality->setBounds (748, 22, 110, 24);
    voice->setBounds (868, 22, 150, 24);
    bypass.setBounds (1030, 20, 86, 28);
    aboutButton.setBounds (1118, 20, 52, 28);

    modes.setBounds (12, 62, kBaseWidth - 24, 32);

    display.setBounds (12, 104, 820, 346);
    analysis.setBounds (842, 104, kBaseWidth - 854, 346);
    studioView->setBounds (display.getBounds());
    studioInspector->setBounds (analysis.getBounds());
    studioButton.setBounds (206, 20, 82, 28);

    // Musical context row
    key->setBounds (12, 478, 70, 24);
    scale->setBounds (90, 478, 170, 24);
    keyboard.setBounds (272, 458, 330, 64);
    holdToggle->setBounds (610, 478, 72, 24);
    midiMode->setBounds (688, 478, 86, 24);
    transition->setBounds (782, 478, 100, 24);
    curve->setBounds (890, 478, 116, 24);
    vibShape->setBounds (1014, 478, 154, 24);

    // Main knobs
    const int n = (int) mainKnobs.size();
    const int kw = (kBaseWidth - 24) / n;
    for (int i = 0; i < n; ++i)
        mainKnobs[(std::size_t) i]->setBounds (12 + i * kw, 532, kw, 150);

    // Advanced tabs
    tabs.setBounds (12, 690, kBaseWidth - 24, 160);
    auto layoutPage = [] (std::vector<std::unique_ptr<ui::Knob>>& knobs, int width) {
        const int w = juce::jmin (130, (width - 16) / juce::jmax (1, (int) knobs.size()));
        for (std::size_t i = 0; i < knobs.size(); ++i)
            knobs[i]->setBounds (8 + (int) i * w, 4, w, 122);
    };
    layoutPage (expressionKnobs, kBaseWidth - 24);
    layoutPage (humanizeKnobs, kBaseWidth - 24);
    layoutPage (vibratoKnobs, kBaseWidth - 24);
    layoutPage (ioKnobs, kBaseWidth - 24 - 190); // room for the engine choice and FREEZE
    vibSync->setBounds (8 + (int) vibratoKnobs.size() * 130 + 20, 40, 120, 24);
    engineBox->setBounds (kBaseWidth - 24 - 176, 30, 168, 24);
    freezeToggle->setBounds (kBaseWidth - 24 - 176, 72, 82, 24);
    limiterToggle->setBounds (kBaseWidth - 24 - 88, 72, 88, 24);
    chordMode->setBounds (16, 30, 110, 24);
    chordRoot->setBounds (140, 30, 70, 24);
    chordType->setBounds (224, 30, 130, 24);
    for (std::size_t i = 0; i < midiKnobs.size(); ++i)
        midiKnobs[i]->setBounds (380 + (int) i * 130, 4, 130, 122);
    velocityToggle->setBounds (650, 40, 120, 24);
}

void ZygoteTuneEditor::showStudio (bool on)
{
    studioButton.setToggleState (on, juce::dontSendNotification);
    studioView->setVisible (on);
    studioInspector->setVisible (on);
    display.setVisible (! on);
    analysis.setVisible (! on);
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

void ZygoteTuneEditor::timerCallback()
{
    if (studioView->isVisible())
    {
        studioView->refresh();
        studioInspector->repaint (0, 0, studioInspector->getWidth(), 90); // status lines
    }
    auto& engine = processor.getEngine();
    tune::CorrectionFrame f;
    bool any = false;
    while (engine.popFrame (f))
    {
        display.push (f, engine.getSampleRate());
        lastFrame = f;
        any = true;
    }
    if (any)
        analysis.setFrame (lastFrame);

    tune::ZviaStatus st;
    engine.readStatus (st);
    analysis.setStatus (st, engine.getSampleRate(), tune::qualityName (engine.getConfiguration().quality));

    const double ref = processor.getState().getRawParameterValue (pid::referenceHz)->load();
    const double offset = 1200.0 * std::log2 (ref / 440.0);
    auto pcOf = [offset] (double cents) { return (((int) std::lround ((cents - offset) / 100.0)) % 12 + 12) % 12; };
    keyboard.setLive (lastFrame.voiced ? pcOf (lastFrame.inputCents) : -1, lastFrame.voiced ? pcOf (lastFrame.targetCents) : -1,
                      processor.getHeldNotes() | processor.getVirtualNotes());
    display.setContext (keyboard.effectiveMask(), offset, processor.getState().getRawParameterValue (pid::flex)->load());
    if (tabs.getCurrentContentComponent() == &voicePanel)
    {
        tune::CalibrationResult cr;
        engine.readCalibration (cr);
        voicePanel.setResult (cr);
    }
    if (tabs.getCurrentContentComponent() == &formantView)
    {
        tune::FormantSnapshot fs;
        engine.readFormants (fs);
        formantView.setSnapshot (fs, processor.getState().getRawParameterValue (pid::formantShift)->load(),
                                 processor.getState().getRawParameterValue (pid::formantPreserve)->load());
    }
    display.tick();
    presetBar.update();
}

} // namespace zygote
