#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>

namespace zygote::ui
{
/** Slider with three drag resolutions: normal, fine (Shift, velocity mode) and super-fine
    (Ctrl/Cmd + Shift, 1/50 of the normal sensitivity). Values can also be typed in the read-out. */
class FineSlider final : public juce::Slider
{
public:
    void mouseDown (const juce::MouseEvent& e) override
    {
        // Shift swaps to velocity mode (see Knob); with Ctrl/Cmd as well its sensitivity drops 20x.
        const bool superFine = e.mods.isShiftDown() && (e.mods.isCtrlDown() || e.mods.isCommandDown());
        setVelocityModeParameters (superFine ? 0.04 : 0.8, 1, superFine ? 0.0 : 0.05, true, juce::ModifierKeys::shiftModifier);
        juce::Slider::mouseDown (e);
    }
};

/** Rotary control bound to a parameter: name label, value read-out, tooltip, keyboard focus,
    double-click to reset to the parameter's default. */
class Knob final : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
          juce::Colour accent, const juce::String& tooltip);

    void resized() override;

    FineSlider slider;

private:
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** Toggle bound to a boolean parameter. */
class Toggle final : public juce::Component
{
public:
    Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& text,
            const juce::String& tooltip);
    void resized() override { button.setBounds (getLocalBounds()); }

    juce::ToggleButton button;

private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> attachment;
};

/** Segmented selector for the operating mode. Click: switch mode and load its recommended
    settings. Ctrl/Cmd-click: switch the DSP strategy only. */
class ModeSelector final : public juce::Component
{
public:
    ModeSelector (juce::AudioProcessorValueTreeState& state, const char* parameterId,
                  std::function<void (int)> onLoadRecommended);
    void resized() override;

private:
    void select (int index, bool loadRecommended);
    void refresh (int index);

    juce::AudioProcessorValueTreeState& state;
    juce::RangedAudioParameter* parameter = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::OwnedArray<juce::TextButton> buttons;
    std::function<void (int)> loadRecommended;
};

} // namespace zygote::ui
