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

    quality = &addCombo (pid::quality, "Processing quality and latency: Live (~3 ms, formants follow pitch), Standard, High (100 ms lookahead), Ultra (200 ms, for mixing). Changing it re-prepares the engine.");
    voice = &addCombo (pid::voice, "Pitch-search range. A narrower range lowers latency and avoids octave errors.");
    key = &addCombo (pid::key, "Key root");
    scale = &addCombo (pid::scale, "Scale (Custom = the notes enabled on the keyboard)");
    transition = &addCombo (pid::transition, "Note transitions: Natural keeps your glides, Quantize steps, Glide and Steps shape the move over Transition Time");
    curve = &addCombo (pid::retuneCurve, "Shape of the correction response: Exponential, Smooth (no initial jerk) or Linear (reaches the note in exactly the Retune time)");
    midiMode = &addCombo (pid::midiMode, "MIDI: Target = nearest held note (any octave), Target (Octave) = held note as played, Scale = held notes define the allowed notes");
    vibShape = &addCombo (pid::vibShape, "Shape of the artificial vibrato");

    analysis.onApplyKey = [this] { processor.applyDetectedKey(); };
    analysis.onResetKey = [this] { processor.getEngine().resetKeyDetection(); };

    // Main controls
    addKnob (mainKnobs, canvas, pid::retune, "Retune", col::outputPitch,
             "Retune Speed. > 0: time to reach 90 % of the note (lag). 0: instant. < 0: anticipation - the correction ramps in before the note change and arrives exactly on it (uses the lookahead of the quality mode). Shift-drag fine, Ctrl+Shift-drag super-fine, double-click to reset, type a value in the read-out.");
    addKnob (mainKnobs, canvas, pid::strength, "Strength", col::outputPitch, "Fraction of the pitch error removed (0 % none, 100 % complete)");
    addKnob (mainKnobs, canvas, pid::flex, "Flex Tune", col::targetNote, "Tolerance zone in cents around the target: deviations inside it are left untouched");
    addKnob (mainKnobs, canvas, pid::stabilizer, "Stabilizer", col::targetNote, "Note Stabilizer: hysteresis (0-40 cents) and persistence (0-60 ms) before switching target notes; stops flutter between two notes");
    addKnob (mainKnobs, canvas, pid::transitionTime, "Transition", col::targetNote, "Transition time for Glide and Steps");
    addKnob (mainKnobs, canvas, pid::humanize, "Humanize", col::confidence, "On sustained notes: progressively gentler correction plus seeded natural micro-variation (reproducible)");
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

    addKnob (vibratoKnobs, vibratoPage, pid::vibDepth, "Depth", col::vibrato, "Artificial vibrato depth in cents (0 = off)");
    addKnob (vibratoKnobs, vibratoPage, pid::vibRate, "Rate", col::vibrato, "Artificial vibrato rate");
    addKnob (vibratoKnobs, vibratoPage, pid::vibDelay, "Delay", col::vibrato, "Time after the note start before the vibrato begins");
    addKnob (vibratoKnobs, vibratoPage, pid::vibAttack, "Attack", col::vibrato, "Fade-in time of the vibrato");
    addKnob (vibratoKnobs, vibratoPage, pid::vibVariation, "Variation", col::vibrato, "Seeded per-note variation of rate and depth (reproducible)");

    addKnob (ioKnobs, ioPage, pid::formantPreserve, "Preserve", col::formant, "Formant preservation when the pitch moves: 100 % keeps the spectral envelope, 0 % lets it follow the pitch");
    addKnob (ioKnobs, ioPage, pid::transpose, "Transpose", col::outputPitch, "Transposition in semitones");
    addKnob (ioKnobs, ioPage, pid::fineTune, "Fine", col::outputPitch, "Fine offset in cents");
    addKnob (ioKnobs, ioPage, pid::referenceHz, "Ref A4", col::targetNote, "Concert pitch reference");
    addKnob (ioKnobs, ioPage, pid::inputGain, "Input", col::textSecondary, "Input gain");
    addKnob (ioKnobs, ioPage, pid::outputGain, "Output", col::textSecondary, "Output gain");
    addKnob (ioKnobs, ioPage, pid::mix, "Mix", col::textSecondary, "Latency-aligned dry/wet mix");

    tabs.addTab ("EXPRESSION", col::panel, &expressionPage, false);
    tabs.addTab ("VIBRATO SYNTH", col::panel, &vibratoPage, false);
    tabs.addTab ("FORMANT & OUTPUT", col::panel, &ioPage, false);
    tabs.addTab ("FORMANT MONITOR", col::panel, &formantView, false);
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

juce::ComboBox& ZygoteTuneEditor::addCombo (const char* id, const juce::String& tip)
{
    auto box = std::make_unique<juce::ComboBox>();
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (processor.getState().getParameter (id)))
        box->addItemList (p->choices, 1);
    box->setTooltip (tip);
    box->setTitle (processor.getState().getParameter (id)->getName (64));
    box->setWantsKeyboardFocus (true);
    canvas.addAndMakeVisible (*box);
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

    // Musical context row
    key->setBounds (12, 478, 70, 24);
    scale->setBounds (90, 478, 170, 24);
    keyboard.setBounds (272, 458, 330, 64);
    midiMode->setBounds (620, 478, 140, 24);
    transition->setBounds (772, 478, 110, 24);
    curve->setBounds (894, 478, 120, 24);
    vibShape->setBounds (1026, 478, 142, 24);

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
    layoutPage (vibratoKnobs, kBaseWidth - 24);
    layoutPage (ioKnobs, kBaseWidth - 24);
}

bool ZygoteTuneEditor::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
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
                      processor.getHeldNotes());
    display.setContext (keyboard.effectiveMask(), offset, processor.getState().getRawParameterValue (pid::flex)->load());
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
