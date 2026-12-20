#pragma once

#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "UI/Theme.h"

#include <vector>

namespace zygote::ui
{
/** Scrolling pitch view: notes on the vertical axis, time on the horizontal one (newest at the
    right). Shows the original pitch, the corrected pitch, the target notes with their tolerance
    (Flex) band, allowed scale rows, confidence (line opacity) and vibrato markers. */
class PitchDisplay final : public juce::Component
{
public:
    PitchDisplay();

    void push (const tune::CorrectionFrame& frame, double sampleRate);
    void setContext (std::uint16_t allowedPitchClasses, double referenceOffsetCents, double flexCents);
    void tick();   // ~30 Hz: view follow and repaint
    void paint (juce::Graphics&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct Point
    {
        double time = 0.0;
        float input = 0.0f, output = 0.0f, target = 0.0f, confidence = 0.0f;
        bool voiced = false, vibrato = false;
    };

    [[nodiscard]] float yFor (double cents, juce::Rectangle<float> plot) const noexcept;

    std::vector<Point> history;
    std::size_t head = 0, count = 0;
    double latestTime = 0.0;
    double viewCentre = 6000.0, viewTarget = 6000.0, spanCents = 2600.0, windowSeconds = 6.0;
    std::uint16_t allowed = 0xFFF;
    double referenceOffset = 0.0, flex = 0.0;
};

} // namespace zygote::ui
