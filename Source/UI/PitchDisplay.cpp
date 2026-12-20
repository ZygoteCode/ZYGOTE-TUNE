#include "UI/PitchDisplay.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote::ui
{
PitchDisplay::PitchDisplay()
{
    history.resize (4096);
    setOpaque (false);
    setTitle ("Pitch display");
    setDescription ("Original pitch (grey), corrected pitch (blue), target notes (green) and tolerance band over time");
}

void PitchDisplay::push (const tune::CorrectionFrame& f, double sampleRate)
{
    Point p;
    p.time = (double) f.time / std::max (1.0, sampleRate);
    p.voiced = f.voiced;
    p.input = (float) f.inputCents;
    p.output = (float) f.outputCents;
    p.target = (float) f.targetCents;
    p.confidence = (float) f.confidence;
    p.vibrato = f.vibrato;
    history[head] = p;
    head = (head + 1) % history.size();
    count = std::min (count + 1, history.size());
    latestTime = p.time;
    if (f.voiced && f.confidence > 0.3)
        viewTarget = f.outputCents;
}

void PitchDisplay::setContext (std::uint16_t allowedPitchClasses, double referenceOffsetCents, double flexCents)
{
    allowed = allowedPitchClasses;
    referenceOffset = referenceOffsetCents;
    flex = flexCents;
}

void PitchDisplay::tick()
{
    viewCentre += 0.12 * (viewTarget - viewCentre);
    repaint();
}

void PitchDisplay::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    spanCents = juce::jlimit (600.0, 6000.0, spanCents * (w.deltaY > 0 ? 0.85 : 1.18));
    repaint();
}

float PitchDisplay::yFor (double cents, juce::Rectangle<float> plot) const noexcept
{
    const double top = viewCentre + 0.5 * spanCents;
    return plot.getY() + (float) ((top - cents) / spanCents) * plot.getHeight();
}

void PitchDisplay::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawPanel (g, r);
    auto plot = r.reduced (8.0f);
    const auto gutter = plot.removeFromLeft (38.0f);

    // Note rows: allowed notes tinted, C rows labelled.
    const double lo = viewCentre - 0.5 * spanCents, hi = viewCentre + 0.5 * spanCents;
    for (int n = (int) std::floor ((lo - referenceOffset) / 100.0) - 1; n <= (int) std::ceil ((hi - referenceOffset) / 100.0) + 1; ++n)
    {
        const double c = 100.0 * n + referenceOffset;
        const float y0 = yFor (c + 50.0, plot), y1 = yFor (c - 50.0, plot);
        if (y1 < plot.getY() || y0 > plot.getBottom())
            continue;
        const int pc = ((n % 12) + 12) % 12;
        const bool on = (allowed >> pc) & 1u;
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        g.setColour (on ? colours::targetNote.withAlpha (black ? 0.05f : 0.08f) : juce::Colours::black.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float> (plot.getX(), y0, plot.getWidth(), y1 - y0).getIntersection (plot));
        g.setColour (colours::panelEdge.withAlpha (pc == 0 ? 0.9f : 0.35f));
        g.drawHorizontalLine ((int) std::round (y1), plot.getX(), plot.getRight());
        if (pc == 0 || (spanCents < 1500.0))
        {
            g.setColour (pc == 0 ? colours::textSecondary : colours::textMuted);
            g.setFont (font (11.0f, pc == 0));
            g.drawText (juce::String (tune::kNoteNames[(std::size_t) pc]) + juce::String (n / 12 - 1),
                        juce::Rectangle<float> (gutter.getX(), 0.5f * (y0 + y1) - 7.0f, gutter.getWidth() - 4.0f, 14.0f),
                        juce::Justification::centredRight);
        }
    }

    if (count == 0)
    {
        g.setColour (colours::textMuted);
        g.setFont (font (14.0f));
        g.drawText ("Waiting for voice...", plot, juce::Justification::centred);
        return;
    }

    auto xFor = [&] (double t) { return plot.getRight() - (float) ((latestTime - t) / windowSeconds) * plot.getWidth(); };
    g.saveState();
    g.reduceClipRegion (plot.toNearestInt());

    // Target notes and their Flex band.
    for (std::size_t k = 0; k + 1 < count; ++k)
    {
        const auto& a = history[(head + history.size() - count + k) % history.size()];
        const auto& b = history[(head + history.size() - count + k + 1) % history.size()];
        if (! a.voiced || ! b.voiced || latestTime - a.time > windowSeconds)
            continue;
        const float x0 = xFor (a.time), x1 = xFor (b.time);
        if (flex > 0.5)
        {
            g.setColour (colours::targetNote.withAlpha (0.10f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0, yFor (a.target + flex, plot), x1, yFor (a.target - flex, plot)));
        }
        g.setColour (colours::targetNote.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0, yFor (a.target, plot) - 1.5f, x1, yFor (a.target, plot) + 1.5f));
    }

    // Original and corrected pitch curves (opacity follows confidence).
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool corrected = pass == 1;
        for (std::size_t k = 0; k + 1 < count; ++k)
        {
            const auto& a = history[(head + history.size() - count + k) % history.size()];
            const auto& b = history[(head + history.size() - count + k + 1) % history.size()];
            if (! a.voiced || ! b.voiced || latestTime - a.time > windowSeconds)
                continue;
            const float alpha = juce::jlimit (0.25f, 1.0f, 0.3f + a.confidence);
            g.setColour ((corrected ? colours::outputPitch : colours::inputPitch).withAlpha (corrected ? alpha : 0.75f * alpha));
            g.drawLine (xFor (a.time), yFor (corrected ? a.output : a.input, plot), xFor (b.time), yFor (corrected ? b.output : b.input, plot),
                        corrected ? 2.2f : 1.4f);
        }
    }
    g.restoreState();

    // Legend
    auto legend = plot.removeFromTop (16.0f).removeFromRight (290.0f);
    g.setFont (font (11.5f));
    for (auto [c, t] : { std::pair<juce::Colour, const char*> { colours::inputPitch, "original" },
                         std::pair<juce::Colour, const char*> { colours::outputPitch, "corrected" },
                         std::pair<juce::Colour, const char*> { colours::targetNote, "target / flex" } })
    {
        auto cell = legend.removeFromLeft (96.0f);
        g.setColour (c);
        g.fillRect (cell.removeFromLeft (14.0f).withSizeKeepingCentre (14.0f, 3.0f));
        g.setColour (colours::textSecondary);
        g.drawText (t, cell.withTrimmedLeft (4.0f), juce::Justification::centredLeft);
    }
}

} // namespace zygote::ui
