#include "UI/VoicePanel.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote::ui
{
namespace
{
    juce::String noteOf (double hz)
    {
        if (hz <= 0.0)
            return "-";
        const int n = (int) std::lround (tune::hzToCents (hz) / 100.0);
        return juce::String (tune::kNoteNames[(std::size_t) (((n % 12) + 12) % 12)]) + juce::String (n / 12 - 1);
    }

    juce::var toVar (const tune::CalibrationResult& r, const juce::String& name)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("schema", "zygote-tune-voice");
        o->setProperty ("schemaVersion", 1);
        o->setProperty ("name", name);
        o->setProperty ("lowHz", r.lowHz);
        o->setProperty ("typicalHz", r.typicalHz);
        o->setProperty ("highHz", r.highHz);
        o->setProperty ("suggestedMinHz", r.suggestedMinHz);
        o->setProperty ("suggestedMaxHz", r.suggestedMaxHz);
        o->setProperty ("intonationCents", r.intonationCents);
        o->setProperty ("vibratoRateHz", r.vibratoRateHz);
        o->setProperty ("vibratoDepthCents", r.vibratoDepthCents);
        o->setProperty ("vibratoShare", r.vibratoShare);
        o->setProperty ("brightnessDb", r.brightnessDb);
        o->setProperty ("f1Hz", r.f1Hz);
        o->setProperty ("f2Hz", r.f2Hz);
        o->setProperty ("voicedSeconds", r.voicedSeconds);
        return juce::var (o);
    }
} // namespace

VoicePanel::VoicePanel()
{
    calibrate.setTooltip ("Sing normally for a few seconds (your usual range and style): the engine measures range, intonation, vibrato and timbre");
    cancel.setTooltip ("Stop the calibration");
    apply.setTooltip ("Set Voice to Custom with the suggested search range (lower latency, fewer octave errors)");
    save.setTooltip ("Save the measured voice profile");
    load.setTooltip ("Load a saved voice profile and apply its range");
    calibrate.onClick = [this] { showingLoaded = false; if (onCalibrate) onCalibrate (8.0); };
    cancel.onClick = [this] { if (onCancel) onCancel(); };
    apply.onClick = [this] {
        const auto& r = showingLoaded ? loaded : result;
        if (r.complete && onApplyRange)
            onApplyRange (r.suggestedMinHz, r.suggestedMaxHz);
    };
    save.onClick = [this] { saveProfile(); };
    load.onClick = [this] { loadProfile(); };
    for (auto* b : { &calibrate, &cancel, &apply, &save, &load })
        addAndMakeVisible (b);
    setTitle ("Voice calibration");
}

VoicePanel::~VoicePanel() = default;

juce::File VoicePanel::getVoiceDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ZYGOTE TUNE").getChildFile ("Voices");
}

void VoicePanel::setResult (const tune::CalibrationResult& r)
{
    result = r;
    const auto& shown = showingLoaded ? loaded : result;
    apply.setEnabled (shown.complete);
    save.setEnabled (result.complete);
    cancel.setEnabled (result.running);
    calibrate.setEnabled (! result.running);
    repaint();
}

void VoicePanel::resized()
{
    auto r = getLocalBounds().reduced (8, 6);
    auto column = r.removeFromLeft (150);
    for (auto* b : { &calibrate, &cancel, &apply, &save, &load })
    {
        b->setBounds (column.removeFromTop (22));
        column.removeFromTop (3);
    }
}

void VoicePanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().reduced (8, 6).withTrimmedLeft (166).toFloat();
    const auto& v = showingLoaded ? loaded : result;
    g.setFont (font (12.5f, true));
    g.setColour (colours::textSecondary);
    juce::String status = v.running ? "Calibrating... sing in your usual range" : v.complete ? (showingLoaded ? "Profile: " + loadedName : "Calibration complete")
                                                                                            : "Not calibrated: press CALIBRATE and sing for about 8 seconds";
    g.drawText (status, r.removeFromTop (18.0f), juce::Justification::centredLeft);
    auto bar = r.removeFromTop (8.0f).withWidth (juce::jmin (r.getWidth(), 420.0f));
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (colours::accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) (v.complete ? 1.0 : v.progress)), 3.0f);
    r.removeFromTop (6.0f);
    if (! v.complete)
        return;

    auto cell = [&] (juce::Rectangle<float> area, const juce::String& label, const juce::String& value, juce::Colour c) {
        g.setFont (font (11.0f, true));
        g.setColour (colours::textMuted);
        g.drawText (label, area.removeFromTop (14.0f), juce::Justification::centredLeft);
        g.setFont (font (14.0f));
        g.setColour (c);
        g.drawText (value, area, juce::Justification::topLeft);
    };
    const float w = r.getWidth() / 4.0f, h = (r.getHeight()) / 2.0f;
    auto row1 = r.removeFromTop (h), row2 = r;
    cell (row1.removeFromLeft (w), "RANGE (5-95 %)", noteOf (v.lowHz) + " - " + noteOf (v.highHz) + "  (" + juce::String ((int) v.lowHz) + "-" + juce::String ((int) v.highHz) + " Hz)", colours::outputPitch);
    cell (row1.removeFromLeft (w), "TYPICAL PITCH", noteOf (v.typicalHz) + "  (" + juce::String ((int) v.typicalHz) + " Hz)", colours::outputPitch);
    cell (row1.removeFromLeft (w), "SUGGESTED SEARCH RANGE", juce::String ((int) v.suggestedMinHz) + " - " + juce::String ((int) v.suggestedMaxHz) + " Hz", colours::targetNote);
    cell (row1, "INTONATION (median)", juce::String (v.intonationCents, 1) + " ct from the nearest note", colours::confidence);
    cell (row2.removeFromLeft (w), "VIBRATO", v.vibratoShare > 0.05 ? juce::String (v.vibratoRateHz, 1) + " Hz, " + juce::String ((int) v.vibratoDepthCents) + " ct, " + juce::String ((int) (100.0 * v.vibratoShare)) + " % of the time" : "little or none", colours::vibrato);
    cell (row2.removeFromLeft (w), "BRIGHTNESS", juce::String (v.brightnessDb, 1) + " dB (above 2 kHz vs below 1 kHz)", colours::formant);
    cell (row2.removeFromLeft (w), "FORMANTS (mean)", v.f1Hz > 0.0 ? "F1 " + juce::String ((int) v.f1Hz) + "  F2 " + juce::String ((int) v.f2Hz) + " Hz" : "-", colours::formant);
    cell (row2, "ANALYSED", juce::String (v.voicedSeconds, 1) + " s of voiced singing", colours::textSecondary);
}

void VoicePanel::saveProfile()
{
    if (! result.complete)
        return;
    const auto dir = getVoiceDirectory();
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save voice profile", dir.getChildFile ("My Voice.json"), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc) {
                              const auto file = fc.getResult();
                              if (file == juce::File())
                                  return;
                              file.replaceWithText (juce::JSON::toString (toVar (result, file.getFileNameWithoutExtension())));
                          });
}

void VoicePanel::loadProfile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load voice profile", getVoiceDirectory(), "*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (! file.existsAsFile())
            return;
        const auto v = juce::JSON::parse (file.loadFileAsString());
        if (v["schema"].toString() != "zygote-tune-voice")
            return;
        tune::CalibrationResult r;
        r.complete = true;
        r.progress = 1.0;
        r.lowHz = v["lowHz"];
        r.typicalHz = v["typicalHz"];
        r.highHz = v["highHz"];
        r.suggestedMinHz = v["suggestedMinHz"];
        r.suggestedMaxHz = v["suggestedMaxHz"];
        r.intonationCents = v["intonationCents"];
        r.vibratoRateHz = v["vibratoRateHz"];
        r.vibratoDepthCents = v["vibratoDepthCents"];
        r.vibratoShare = v["vibratoShare"];
        r.brightnessDb = v["brightnessDb"];
        r.f1Hz = v["f1Hz"];
        r.f2Hz = v["f2Hz"];
        r.voicedSeconds = v["voicedSeconds"];
        loaded = r;
        loadedName = v["name"].toString();
        showingLoaded = true;
        if (onApplyRange && r.suggestedMinHz > 0.0)
            onApplyRange (r.suggestedMinHz, r.suggestedMaxHz);
        apply.setEnabled (true);
        repaint();
    });
}

} // namespace zygote::ui
