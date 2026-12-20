#include "UI/FormantView.h"

namespace zygote::ui
{
FormantView::FormantView()
{
    setTitle ("Formant monitor");
    setDescription ("Input and processed spectral envelopes with formant markers and integrity measures");
}

void FormantView::setSnapshot (const tune::FormantSnapshot& s, double formantShiftCents, double preservePercent)
{
    shiftCents = formantShiftCents;
    preserve = preservePercent;
    if (s.valid)
    {
        snap = s;
        for (std::size_t i = 0; i < smoothed.inputDb.size(); ++i)
        {
            smoothed.inputDb[i] += 0.35f * (s.inputDb[i] - smoothed.inputDb[i]);
            smoothed.outputDb[i] += 0.35f * (s.outputDb[i] - smoothed.outputDb[i]);
        }
        smoothed.valid = true;
    }
    repaint();
}

void FormantView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    auto info = r.removeFromRight (250.0f);
    auto plot = r.reduced (6.0f, 4.0f);
    g.setColour (colours::panelRaised.withAlpha (0.5f));
    g.fillRoundedRectangle (plot, 4.0f);

    auto xFor = [&] (double hz) { return plot.getX() + (float) (std::log (hz / 100.0) / std::log (50.0)) * plot.getWidth(); };
    auto yFor = [&] (float db) { return plot.getCentreY() - juce::jlimit (-30.0f, 30.0f, db) / 30.0f * plot.getHeight() * 0.48f; };

    g.setFont (font (10.5f));
    for (double hz : { 200.0, 500.0, 1000.0, 2000.0, 4000.0 })
    {
        const float x = xFor (hz);
        g.setColour (colours::panelEdge);
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (colours::textMuted);
        g.drawText (hz >= 1000.0 ? juce::String (hz / 1000.0, 0) + "k" : juce::String ((int) hz), juce::Rectangle<float> (x - 16.0f, plot.getBottom() - 13.0f, 32.0f, 12.0f), juce::Justification::centred);
    }

    if (! smoothed.valid)
    {
        g.setColour (colours::textMuted);
        g.setFont (font (13.0f));
        g.drawText ("Formant monitor: waiting for voiced input...", plot, juce::Justification::centred);
    }
    else
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            const auto& env = pass == 0 ? smoothed.inputDb : smoothed.outputDb;
            juce::Path p;
            for (int i = 0; i < tune::FormantSnapshot::kBins; ++i)
            {
                const float x = xFor (tune::FormantSnapshot::binHz (i)), y = yFor (env[(std::size_t) i]);
                i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
            }
            g.setColour (pass == 0 ? colours::inputPitch : colours::formant);
            g.strokePath (p, juce::PathStrokeType (pass == 0 ? 1.5f : 2.0f));
        }
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k < 3; ++k)
            {
                const float hz = (pass == 0 ? snap.inputHz : snap.outputHz)[(std::size_t) k];
                if (hz <= 0.0f)
                    continue;
                const float x = xFor (hz);
                g.setColour ((pass == 0 ? colours::inputPitch : colours::formant).withAlpha (0.7f));
                g.drawLine (x, plot.getY() + (pass == 0 ? 2.0f : 14.0f), x, plot.getY() + (pass == 0 ? 12.0f : 24.0f), 2.0f);
                g.setFont (font (10.0f, true));
                g.drawText ("F" + juce::String (k + 1), juce::Rectangle<float> (x + 2.0f, plot.getY() + (pass == 0 ? 0.0f : 12.0f), 20.0f, 12.0f), juce::Justification::centredLeft);
            }
    }

    // Read-outs
    auto line = [&] (const juce::String& label, const juce::String& value, juce::Colour c) {
        auto row = info.removeFromTop (15.5f);
        g.setFont (font (12.0f));
        g.setColour (colours::textSecondary);
        g.drawText (label, row, juce::Justification::centredLeft);
        g.setColour (c);
        g.drawText (value, row, juce::Justification::centredRight);
    };
    info.removeFromTop (1.0f);
    line ("formant shift", juce::String (shiftCents, 0) + " ct", colours::formant);
    line ("preserve", juce::String ((int) preserve) + " %", colours::formant);
    line ("F1 / F2 in", snap.valid ? juce::String ((int) snap.inputHz[0]) + " / " + juce::String ((int) snap.inputHz[1]) + " Hz" : "-", colours::inputPitch);
    line ("F1 / F2 out", snap.valid ? juce::String ((int) snap.outputHz[0]) + " / " + juce::String ((int) snap.outputHz[1]) + " Hz" : "-", colours::formant);
    line ("displacement", snap.valid ? juce::String (snap.displacementPct, 1) + " %" : "-", colours::textPrimary);
    line ("envelope difference", snap.valid ? juce::String (snap.differenceDb, 1) + " dB" : "-", colours::textPrimary);
    auto row = info.removeFromTop (16.0f);
    g.setFont (font (12.0f));
    g.setColour (colours::textSecondary);
    g.drawText ("confidence", row.removeFromLeft (80.0f), juce::Justification::centredLeft);
    auto bar = row.reduced (0.0f, 4.5f);
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (bar, 3.0f);
    g.setColour (colours::confidence);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, snap.confidence)), 3.0f);
}

} // namespace zygote::ui
