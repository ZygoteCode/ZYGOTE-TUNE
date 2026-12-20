#pragma once

#include "UI/Theme.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <bitset>

namespace zygote::ui
{
/** One-octave keyboard of the allowed notes. Shows the effective scale, the detected input note
    (blue ring), the target note (green) and held MIDI notes (dot). Clicking a key toggles that note:
    the current scale is copied into the twelve note toggles and the scale switches to Custom. */
class NoteKeyboard final : public juce::Component
{
public:
    explicit NoteKeyboard (juce::AudioProcessorValueTreeState& state);

    void setLive (int inputPitchClass, int targetPitchClass, const std::bitset<128>& held);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Effective absolute mask (named scale on its key, or the Custom toggles). */
    [[nodiscard]] std::uint16_t effectiveMask() const;

private:
    [[nodiscard]] juce::Rectangle<float> keyBounds (int pitchClass) const;
    [[nodiscard]] static bool isBlack (int pc) noexcept { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }

    juce::AudioProcessorValueTreeState& state;
    int inputPc = -1, targetPc = -1;
    std::bitset<12> heldPc;
};

} // namespace zygote::ui
