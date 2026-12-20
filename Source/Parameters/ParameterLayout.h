#pragma once

#include "DSP/ZviaProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace zygote::params
{
/** Stable parameter identifiers (automation and presets depend on them: never rename). */
namespace id
{
    inline constexpr const char* mode = "mode";
    inline constexpr const char* quality = "quality";
    inline constexpr const char* voice = "voice";
    inline constexpr const char* key = "key";
    inline constexpr const char* scale = "scale";
    inline constexpr const char* referenceHz = "referenceHz";
    inline constexpr const char* transpose = "transpose";
    inline constexpr const char* fineTune = "fineTune";
    inline constexpr const char* retune = "retune";
    inline constexpr const char* retuneCurve = "retuneCurve";
    inline constexpr const char* strength = "strength";
    inline constexpr const char* flex = "flex";
    inline constexpr const char* flexKnee = "flexKnee";
    inline constexpr const char* confidenceGate = "confidenceGate";
    inline constexpr const char* transition = "transition";
    inline constexpr const char* transitionTime = "transitionTime";
    inline constexpr const char* stabilizer = "stabilizer";
    inline constexpr const char* vibrato = "vibrato";
    inline constexpr const char* micro = "micro";
    inline constexpr const char* sustainThreshold = "sustainThreshold";
    inline constexpr const char* shortNoteResponse = "shortNoteResponse";
    inline constexpr const char* naturalSustain = "naturalSustain";
    inline constexpr const char* pitchSustain = "pitchSustain";
    inline constexpr const char* humanize = "humanize";
    inline constexpr const char* releasePreservation = "releasePreservation";
    inline constexpr const char* vibDepth = "vibDepth";
    inline constexpr const char* vibRate = "vibRate";
    inline constexpr const char* vibShape = "vibShape";
    inline constexpr const char* vibDelay = "vibDelay";
    inline constexpr const char* vibAttack = "vibAttack";
    inline constexpr const char* vibVariation = "vibVariation";
    inline constexpr const char* formantShift = "formantShift";
    inline constexpr const char* formantPreserve = "formantPreserve";
    inline constexpr const char* midiMode = "midiMode";
    inline constexpr const char* inputGain = "inputGain";
    inline constexpr const char* outputGain = "outputGain";
    inline constexpr const char* mix = "mix";
    inline constexpr const char* bypass = "bypass";
    inline constexpr std::array<const char*, 12> notes { "note0", "note1", "note2", "note3", "note4", "note5",
                                                         "note6", "note7", "note8", "note9", "note10", "note11" };
} // namespace id

inline constexpr int kStateVersion = 1;

/** Operating modes: documented strategies applied as recommended settings (docs/USER_MANUAL.md). */
enum class Mode : int
{
    Natural = 0, Studio, Live, Modern, Classic, HardTune, Robot, Electronic, NaturalVibrato, Manual, Count
};

struct VoiceProfile
{
    const char* name;
    double minHz, maxHz;
};

/** Pitch-search ranges. Names are technical starting points, not classifications of the singer. */
inline constexpr std::array<VoiceProfile, 9> kVoiceProfiles {{
    { "Wide (Any Voice)", 65.0, 1200.0 },
    { "Bass", 55.0, 350.0 },
    { "Baritone", 70.0, 450.0 },
    { "Tenor", 90.0, 600.0 },
    { "Alto", 130.0, 850.0 },
    { "Soprano", 180.0, 1300.0 },
    { "Falsetto / Head", 200.0, 1400.0 },
    { "Rap / Spoken", 60.0, 500.0 },
    { "Experimental", 40.0, 1600.0 },
}};

juce::StringArray modeNames();
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** Parameters left out of presets (session-level settings). */
bool isExcludedFromPresets (const juce::String& parameterId);

/** Recommended settings of a mode, written as host-visible parameter changes (message thread). */
void applyModeDefaults (juce::AudioProcessorValueTreeState& state, Mode mode);

/** Selects a named scale: writes its notes into the twelve note toggles. */
void applyScale (juce::AudioProcessorValueTreeState& state, int scaleIndex, int keyRoot);

/** Real-time parameter snapshot (atomic reads only). */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);

    [[nodiscard]] tune::ZviaParameters read() const noexcept;
    [[nodiscard]] tune::ZviaConfiguration configuration() const noexcept;

private:
    std::atomic<float>* get (juce::AudioProcessorValueTreeState& s, const char* pid);

    std::atomic<float> *quality, *voice, *key, *scale, *referenceHz, *transpose, *fineTune, *retune, *retuneCurve,
        *strength, *flex, *flexKnee, *confidenceGate, *transition, *transitionTime, *stabilizer, *vibrato, *micro,
        *sustainThreshold, *shortNoteResponse, *naturalSustain, *pitchSustain, *humanize, *releasePreservation,
        *vibDepth, *vibRate, *vibShape, *vibDelay, *vibAttack, *vibVariation, *formantShift, *formantPreserve,
        *midiMode, *inputGain, *outputGain, *mix, *bypass;
    std::array<std::atomic<float>*, 12> notes {};
};

} // namespace zygote::params
