#pragma once

#include "DSP/ZviaProcessor.h"
#include "Parameters/ParameterLayout.h"
#include "Presets/PresetManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>
#include <memory>

namespace zygote
{
/** ZYGOTE TUNE plugin processor: parameters, MIDI target notes, state, presets and the ZVIA engine.

    Quality and voice range define the engine's buffers and latency, so changing them re-prepares
    the engine on the message thread (processing briefly suspended) and reports the new latency to
    the host; every other parameter is read lock-free each block. */
class ZygoteTuneProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    ZygoteTuneProcessor();
    ~ZygoteTuneProcessor() override;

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
    juce::AudioProcessorParameter* getBypassParameter() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return state; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    tune::ZviaProcessor& getEngine() noexcept { return zvia; }
    presets::PresetManager& getPresetManager();

    /** Held MIDI notes as seen by the audio thread (GUI display). */
    std::bitset<128> getHeldNotes() const noexcept;

    /** Virtual keyboard targets from the GUI (toggled by right-click), merged with host MIDI. */
    void toggleVirtualNote (int note) noexcept;
    std::bitset<128> getVirtualNotes() const noexcept;

    /** Applies the detected key (if confident) to the key/scale parameters. Message thread. */
    bool applyDetectedKey();

private:
    juce::AudioProcessorEditor* createEditor() override;
    void timerCallback() override;
    void reconfigure (const tune::ZviaConfiguration& c);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    tune::ZviaProcessor zvia;
    std::unique_ptr<presets::PresetManager> presetManager;

    tune::ZviaConfiguration activeConfig;
    double currentRate = 48000.0;
    int currentBlock = 512;
    bool preparedOnce = false;

    std::bitset<128> held;
    std::array<float, 128> velocities {};
    std::atomic<std::uint64_t> heldLo { 0 }, heldHi { 0 }, virtualLo { 0 }, virtualHi { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteTuneProcessor)
};

} // namespace zygote
