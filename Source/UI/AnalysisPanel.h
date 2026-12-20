#pragma once

#include "DSP/ZviaProcessor.h"
#include "UI/Theme.h"

#include <functional>

namespace zygote::ui
{
/** Live analysis read-out: target note and deviation, confidence, voicing, vibrato, note phase and
    duration, key detection with alternatives and confidence (APPLY only when confident), latency. */
class AnalysisPanel final : public juce::Component
{
public:
    AnalysisPanel();

    void setFrame (const tune::CorrectionFrame& f) { frame = f; }
    void setStatus (const tune::ZviaStatus& s, double sampleRate, const juce::String& quality);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onApplyKey, onResetKey;

private:
    tune::CorrectionFrame frame;
    tune::ZviaStatus status;
    double latencyMs = 0.0;
    juce::String qualityName;
    juce::TextButton applyKey { "APPLY KEY" }, resetKey { "RESET" };
};

} // namespace zygote::ui
