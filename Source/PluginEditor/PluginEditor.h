#pragma once

#include "PluginProcessor/PluginProcessor.h"
#include "UI/ZygoteLookAndFeel.h"

namespace zygote
{
/** ZYGOTE TUNE editor. Scaffold stage: shares the ZYGOTE visual identity (graphite panels,
    machined controls) with ZYGOTE COMP; the full interface arrives with milestone 9. */
class ZygoteTuneEditor final : public juce::AudioProcessorEditor
{
public:
    explicit ZygoteTuneEditor (ZygoteTuneProcessor&);
    ~ZygoteTuneEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override {}

private:
    ui::ZygoteLookAndFeel lookAndFeel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteTuneEditor)
};

} // namespace zygote
