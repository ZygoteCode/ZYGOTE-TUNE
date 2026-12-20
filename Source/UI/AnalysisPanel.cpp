#include "UI/AnalysisPanel.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote::ui
{
namespace
{
    juce::String noteName (double cents)
    {
        const int n = (int) std::lround (cents / 100.0);
        return juce::String (tune::kNoteNames[(std::size_t) (((n % 12) + 12) % 12)]) + juce::String (n / 12 - 1);
    }

    const char* phaseName (tune::NotePhase p)
    {
        switch (p)
        {
            case tune::NotePhase::Silent:     return "silent";
            case tune::NotePhase::Onset:      return "onset";
            case tune::NotePhase::Body:       return "body";
            case tune::NotePhase::Sustain:    return "sustain";
            case tune::NotePhase::Release:    return "release";
            case tune::NotePhase::Transition: return "transition";
        }
        return "";
    }
} // namespace

AnalysisPanel::AnalysisPanel()
{
    applyKey.setTooltip ("Set Key and Scale to the detected key (only when the detection is confident)");
    resetKey.setTooltip ("Forget the key evidence collected so far and start listening again");
    applyKey.onClick = [this] { if (onApplyKey) onApplyKey(); };
    resetKey.onClick = [this] { if (onResetKey) onResetKey(); };
    addAndMakeVisible (applyKey);
    addAndMakeVisible (resetKey);
    setTitle ("Analysis");
}

void AnalysisPanel::setStatus (const tune::ZviaStatus& s, double sampleRate, const juce::String& quality)
{
    status = s;
    latencyMs = 1000.0 * s.latencySamples / std::max (1.0, sampleRate);
    qualityName = quality;
    applyKey.setEnabled (s.key.confident);
    repaint();
}

void AnalysisPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto row = r.removeFromBottom (26);
    applyKey.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (2, 0));
    resetKey.setBounds (row.reduced (2, 0));
}

void AnalysisPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPanel (g, r);
    auto c = r.reduced (12.0f);
    c.removeFromBottom (30.0f);

    // Note and deviation
    auto top = c.removeFromTop (62.0f);
    g.setFont (displayFont (34.0f));
    g.setColour (frame.voiced ? colours::textPrimary : colours::textMuted);
    g.drawText (frame.voiced ? noteName (frame.targetCents) : juce::String::fromUTF8 ("\xe2\x80\x94"), top.removeFromLeft (100.0f), juce::Justification::centredLeft);
    const double dev = frame.voiced ? frame.inputCents - frame.targetCents : 0.0;
    g.setFont (font (13.0f));
    g.setColour (colours::textSecondary);
    g.drawText ("input deviation", top.removeFromTop (18.0f), juce::Justification::centredRight);
    g.setFont (displayFont (24.0f));
    g.setColour (std::abs (dev) < 10.0 ? colours::targetNote : (std::abs (dev) < 30.0 ? colours::confidence : colours::warning));
    g.drawText (frame.voiced ? (dev >= 0 ? "+" : juce::String::fromUTF8 ("\xe2\x88\x92")) + juce::String (std::abs (dev), 1) + " ct" : "", top,
                juce::Justification::centredRight);

    auto line = [&] (const juce::String& label, const juce::String& value, juce::Colour col) {
        auto row = c.removeFromTop (19.0f);
        g.setFont (font (13.0f));
        g.setColour (colours::textSecondary);
        g.drawText (label, row, juce::Justification::centredLeft);
        g.setColour (col);
        g.drawText (value, row, juce::Justification::centredRight);
    };

    // Confidence bar
    {
        auto row = c.removeFromTop (20.0f);
        g.setFont (font (13.0f));
        g.setColour (colours::textSecondary);
        g.drawText ("confidence", row.removeFromLeft (80.0f), juce::Justification::centredLeft);
        auto bar = row.reduced (0.0f, 6.0f);
        g.setColour (colours::panelRaised);
        g.fillRoundedRectangle (bar, 3.0f);
        g.setColour (colours::confidence);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) juce::jlimit (0.0, 1.0, frame.confidence)), 3.0f);
    }
    {
        static constexpr const char* states[] { "voiced", "modal", "breathy", "head / falsetto", "fry (not corrected)" };
        const int st = juce::jlimit (0, 4, (int) frame.voiceState);
        line ("voice", frame.voiced ? juce::String (frame.ensemble ? "ensemble" : states[st]) + "  H1-H2 " + juce::String (frame.h1h2Db, 1) + "  HNR " + juce::String ((int) frame.hnrDb)
                                    : frame.polyphonic ? juce::String ("chord (") + juce::String (std::max (2, frame.notes)) + " notes): not corrected"
                                                       : juce::String ("unvoiced / silent"),
              ! frame.voiced ? colours::textMuted : frame.voiceState == tune::VoiceState::Fry ? colours::warning : colours::targetNote);
    }
    line ("note phase", juce::String (phaseName (frame.phase)) + (frame.voiced ? "  " + juce::String ((int) frame.noteAgeMs) + " ms" : "")
                            + (frame.melisma ? "  MELISMA" : "") + (frame.held ? "  HOLD" : ""),
          frame.melisma ? colours::confidence : colours::textPrimary);
    line ("vibrato", frame.vibrato ? juce::String (frame.vibratoRateHz, 1) + " Hz  " + juce::String::fromUTF8 ("\xc2\xb1") + juce::String ((int) frame.vibratoDepthCents) + " ct  asym "
                                         + juce::String (frame.vibratoAsymmetry, 2)
                                   : juce::String::fromUTF8 ("\xe2\x80\x94"),
          frame.vibrato ? colours::vibrato : colours::textMuted);
    line ("drift / stability", frame.voiced ? juce::String (frame.driftCentsPerSecond, 1) + " ct/s  " + juce::String (frame.stabilityCents, 1) + " ct" : "",
          colours::textPrimary);
    line ("correction", frame.voiced ? juce::String (frame.shiftCents, 1) + " ct" : "", colours::outputPitch);
    line ("latency", juce::String (latencyMs, 1) + " ms (" + qualityName + ")" + (status.limiterDb < -0.05 ? "  LIM " + juce::String (status.limiterDb, 1) + " dB" : ""),
          status.limiterDb < -0.05 ? colours::warning : colours::textPrimary);

    // Key detection
    c.removeFromTop (6.0f);
    g.setColour (colours::panelEdge);
    g.drawHorizontalLine ((int) c.getY(), c.getX(), c.getRight());
    c.removeFromTop (6.0f);
    const auto& k = status.key;
    g.setFont (font (13.0f, true));
    g.setColour (colours::textSecondary);
    g.drawText ("AUTO KEY", c.removeFromTop (18.0f), juce::Justification::centredLeft);
    if (k.notes == 0)
    {
        g.setFont (font (13.0f));
        g.setColour (colours::textMuted);
        g.drawText ("listening...", c.removeFromTop (18.0f), juce::Justification::centredLeft);
        return;
    }
    for (int i = 0; i < 3; ++i)
    {
        const auto& cand = k.top[(std::size_t) i];
        line (juce::String (tune::kNoteNames[(std::size_t) cand.root]) + (cand.minor ? " minor" : " major"),
              juce::String (juce::roundToInt (100.0 * cand.probability)) + " %",
              i == 0 ? (k.confident ? colours::targetNote : colours::confidence) : colours::textSecondary);
    }
    g.setFont (font (12.0f));
    g.setColour (k.confident ? colours::targetNote : colours::textMuted);
    g.drawText (k.confident ? "confident (" + juce::String (k.notes) + " notes)"
                            : "ambiguous - keep listening or set the key (" + juce::String (k.notes) + " notes)",
                c.removeFromTop (18.0f), juce::Justification::centredLeft);
}

} // namespace zygote::ui
