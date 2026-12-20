#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace zygote
{
/** ZYGOTE TUNE plugin processor. Scaffold stage: audio passes through unchanged while the ZVIA
    engine is built milestone by milestone (docs/DEVELOPMENT_ROADMAP.md). */
class ZygoteTuneProcessor final : public juce::AudioProcessor
{
public:
    ZygoteTuneProcessor();
    ~ZygoteTuneProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "ZYGOTE TUNE"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }

private:
    juce::AudioProcessorEditor* createEditor() override;

    juce::AudioProcessorValueTreeState state;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteTuneProcessor)
};

} // namespace zygote
