#pragma once

#include "DSP/Studio/StudioModel.h"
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
    bool producesMidi() const override { return true; } // MIDI Out: the notes the voice is tuned to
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

    /** Sets key and scale once, as soon as they are known (message thread): from everything sung so far, whatever key is set now, and from the
        backing track. */
    void setKeySearch (bool on);
    [[nodiscard]] bool isSearchingKey() const noexcept { return keySearch; }
    /** The likeliest key while it is searched. */
    [[nodiscard]] const tune::KeyFinder::Answer& getKeyGuess() const noexcept { return keyGuess; }
    /** Looks whether the key has been found (the 10 Hz timer; public for tools and tests). */
    void pollKeySearch();
    /** Another song or another voice: forgets the singer, the key that was found, what was sung and the backing track. */
    void forgetSong();
    /** Seconds since a search set the key (large: never). */
    [[nodiscard]] double secondsSinceKeyFound() const noexcept { return (juce::Time::getMillisecondCounterHiRes() - keyFoundAt) * 1.0e-3; }

    // Pitch Editing Studio (message thread) ------------------------------------------------------
    tune::StudioModel& getStudio() noexcept { return studio; }
    /** Snapping context from the current key, scale and reference. */
    [[nodiscard]] tune::StudioModel::Snap studioSnap();
    /** Publishes the edit plan to the audio thread after an edit. */
    void studioChanged();
    [[nodiscard]] bool isStudioEnabled() const noexcept { return studioEnabled; }
    void setStudioEnabled (bool on);
    [[nodiscard]] bool isCaptureArmed() const noexcept { return captureArmed; }
    void setCaptureArmed (bool on);
    [[nodiscard]] double getHostSeconds() const noexcept { return hostSeconds.load (std::memory_order_relaxed); }
    [[nodiscard]] bool isHostPlaying() const noexcept { return hostPlaying.load (std::memory_order_relaxed); }
    /** The host feeds the Guide input. */
    [[nodiscard]] bool isGuideConnected() const noexcept { return guideConnected.load (std::memory_order_relaxed); }

    /** A session saved before 0.5.0 plays with the engine of 0.4.1 until the user moves it to the new core
        (message thread; the engine is prepared again by the timer). */
    [[nodiscard]] bool isLegacyCore() const noexcept { return legacyCore.load (std::memory_order_relaxed); }
    /** A session saved by 0.5.0 - 0.7.0 keeps the sound of 0.7.0 in the same way. */
    [[nodiscard]] bool isOlderSound() const noexcept { return olderSound.load (std::memory_order_relaxed); }
    [[nodiscard]] juce::String getLegacyVersion() const { return legacyVersion; }
    void useNewCore() noexcept
    {
        legacyCore.store (false, std::memory_order_relaxed);
        olderSound.store (false, std::memory_order_relaxed);
    }

    /** True when a state saved by this plug-in version predates 0.5.0 (an empty version is older still), or 0.8.0. */
    static bool isBefore050 (const juce::String& version) { return isBefore (version, 5); }
    static bool isBefore080 (const juce::String& version) { return isBefore (version, 8); }
    /** Drains the capture, segments and publishes (the 10 Hz timer; public for tools and tests). */
    void pollStudio();
    /** READ TAKE (tune::StudioReader): reads the captured take in the background; pollStudio() puts the answer in the Studio. */
    void readTake();
    [[nodiscard]] bool isReadingTake() const noexcept { return readingTake.load (std::memory_order_acquire); }

    /** Loads a twelve-note Scala file as the Custom tuning and selects it. False, with the reason, when it cannot. */
    bool loadScala (const juce::File& file, juce::String& message);
    [[nodiscard]] juce::String getCustomTuningName() const { return customTuningName; }

private:
    static bool isBefore (const juce::String& version, int minor);
    [[nodiscard]] tune::ZviaConfiguration wantedConfiguration() const;
    [[nodiscard]] double trackCents(); // how far the engine moved the note grid to follow the backing track
    juce::AudioProcessorEditor* createEditor() override;
    void timerCallback() override;
    void reconfigure (const tune::ZviaConfiguration& c);
    void publishStudio();
    void refreshStudioCache (bool force);
    void applyStudioBlob (const juce::MemoryBlock& compressed, bool enabled);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState state;
    params::ParameterReader reader;
    std::array<std::atomic<float>, 12> customTuning {}; // the Custom (Scala) tuning: cents per degree of the key
    juce::String customTuningName;                        // its description (message thread)
    tune::ZviaProcessor zvia;
    std::unique_ptr<presets::PresetManager> presetManager;

    tune::ZviaConfiguration activeConfig;
    double currentRate = 48000.0;
    int currentBlock = 512;
    bool preparedOnce = false;
    void applyKey (int key); // major from C, then minor
    bool keySearch = false;
    std::unique_ptr<tune::KeyFinder> keyFinder;     // while it searches
    std::vector<tune::KeyFinder::Sung> sungNotes;   // the last ones heard
    std::size_t sungTold = 0, sungBefore = 0;       // how many of them it knows; how many there were when the search began
    tune::KeyFinder::Answer keyGuess;
    double keyFoundAt = -1.0e9;

    tune::StudioModel studio;
    std::unique_ptr<tune::SnapshotBuffer<tune::StudioPlan>> studioPlans;
    std::vector<tune::CaptureFrame> captureScratch;
    bool studioEnabled = true, captureArmed = false, publishedEnabled = true;
    std::uint64_t publishedRevision = 0, cachedRevision = 0;
    int cacheCountdown = 0;
    juce::CriticalSection memoryLock;        // one reader of the engine's memory at a time
    juce::CriticalSection studioCacheLock;   // guards the cached blob and the pending state below
    juce::MemoryBlock studioCache;            // gzip of the serialised model (host state requests)
    juce::MemoryBlock pendingStudio;          // state restored off the message thread, applied by the timer
    bool pendingStudioValid = false, pendingStudioEnabled = true;
    std::atomic<double> hostSeconds { 0.0 };
    std::atomic<bool> hostPlaying { false }, guideConnected { false };
    std::atomic<bool> legacyCore { false }, olderSound { false };
    std::shared_ptr<const tune::IntentModel> liveModel; // the network that reads the song, shared by all instances
    juce::String legacyVersion;

    std::bitset<128> held;
    std::array<float, 128> velocities {};
    std::atomic<std::uint64_t> heldLo { 0 }, heldHi { 0 }, virtualLo { 0 }, virtualHi { 0 };

    std::atomic<bool> readingTake { false };
    juce::CriticalSection takeLock;            // guards the answer below
    std::vector<tune::StudioReading> takeAnswer;
    double takeOffset = 0.0;                   // of the note grid it was read on
    bool takeAnswered = false;
    juce::ThreadPool takeReader { juce::ThreadPoolOptions().withThreadName ("ZYGOTE TUNE take").withNumberOfThreads (1) }; // last: it waits for its job when destroyed

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZygoteTuneProcessor)
};

} // namespace zygote
