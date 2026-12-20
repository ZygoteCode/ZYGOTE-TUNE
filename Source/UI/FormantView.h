#pragma once

#include "DSP/Formants/FormantAnalyzer.h"
#include "UI/Theme.h"

namespace zygote::ui
{
/** Formant monitor: input (grey) and processed (amber) spectral envelopes on a log-frequency axis,
    F1-F3 markers, formant displacement, envelope difference and estimate confidence. A visual aid
    only - it never replaces listening. */
class FormantView final : public juce::Component
{
public:
    FormantView();
    void setSnapshot (const tune::FormantSnapshot& s, double formantShiftCents, double preservePercent);
    void paint (juce::Graphics&) override;

private:
    tune::FormantSnapshot snap, smoothed;
    double shiftCents = 0.0, preserve = 100.0;
};

} // namespace zygote::ui
