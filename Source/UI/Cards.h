#pragma once

#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "UI/Controls.h"

namespace zygote::ui
{
/** Rescue: the switch, how far off key, the guide, and what has been learned about the singer. */
class RescueCard final : public juce::Component
{
public:
    explicit RescueCard (juce::AudioProcessorValueTreeState& state);

    /** compact: the switch and the Amount only (the Advanced view has a page for the rest). */
    void setCompact (bool compact);
    void update (const tune::CorrectionFrame& frame, bool guideConnected, bool keyIsSet);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** One line for the state of Rescue; warning: something is missing. */
    static juce::String describe (const tune::CorrectionFrame& frame, bool on, bool autoOn, bool guideOn, bool guideConnected, bool keyIsSet, bool& warning);

    /** What has been learned about the singer, in a few words (learned with Rescue on or off). */
    static juce::String singer (const tune::CorrectionFrame& frame);

private:
    juce::AudioProcessorValueTreeState& state;
    Toggle power, guide, autoMode;
    Knob amount;
    bool small = false, warning = false;
    juce::String status;
};

/** Out Of Control: the switch and a word of warning. */
class WildCard final : public juce::Component
{
public:
    explicit WildCard (juce::AudioProcessorValueTreeState& state);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    juce::AudioProcessorValueTreeState& state;
    Toggle power;
};

/** The note being corrected to and how far the voice is from it, in large type over the pitch display. */
class NoteReadout final : public juce::Component
{
public:
    NoteReadout();
    void setFrame (const tune::CorrectionFrame& f);
    void paint (juce::Graphics&) override;

private:
    tune::CorrectionFrame frame;
    double shown = 0.0; // smoothed distance (cents)
};

juce::String noteName (double cents);
} // namespace zygote::ui
