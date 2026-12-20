#pragma once

#include "UI/StudioView.h"

#include <array>

namespace zygote::ui
{
/** Right-hand panel of the Pitch Editing Studio: capture status, the selected notes and their
    per-note edits (strength = selective quantisation amount, drift correction, vibrato,
    transition into the note, onset handling, bypass) plus quantise, split and merge. Changes apply
    to every selected note as one undo step. */
class StudioInspector final : public juce::Component
{
public:
    StudioInspector (StudioHost host, StudioView& view);

    /** Re-reads the selection (after selection or model changes). */
    void update();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Row
    {
        juce::Label label;
        juce::Slider slider;
        tune::StudioModel::Param param;
    };

    void apply (Row& row);
    [[nodiscard]] std::vector<std::int32_t> ids() const { return view.selection(); }

    StudioHost host;
    StudioView& view;
    std::array<Row, 5> rows;
    juce::ToggleButton bypass { "Bypass correction" };
    juce::TextButton quantize { "QUANTIZE" }, reset { "RESET" }, split { "SPLIT AT PLAYHEAD" }, merge { "MERGE" };
    juce::Slider qAmount, qSpeed;
    juce::Label qLabel;
    bool updating = false;
};

} // namespace zygote::ui
