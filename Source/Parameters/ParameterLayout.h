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
    inline constexpr const char* engine = "engine";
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
    inline constexpr const char* formantContrast = "formantContrast";
    inline constexpr const char* formantFreeze = "formantFreeze";
    inline constexpr const char* limiter = "limiter";
    inline constexpr const char* limiterCeiling = "limiterCeiling";
    inline constexpr const char* lowLatency = "lowLatency";
    inline constexpr const char* midiOut = "midiOut";
    inline constexpr const char* tuning = "tuning";
    inline constexpr const char* harmony1 = "harmony1";
    inline constexpr const char* harmony2 = "harmony2";
    inline constexpr const char* harmonyLevel1 = "harmonyLevel1";
    inline constexpr const char* harmonyLevel2 = "harmonyLevel2";
    inline constexpr const char* harmonyPan1 = "harmonyPan1";
    inline constexpr const char* harmonyPan2 = "harmonyPan2";
    inline constexpr const char* harmonyHumanize = "harmonyHumanize";
    inline constexpr const char* midiMode = "midiMode";
    inline constexpr const char* inputGain = "inputGain";
    inline constexpr const char* outputGain = "outputGain";
    inline constexpr const char* mix = "mix";
    inline constexpr const char* bypass = "bypass";
    inline constexpr const char* dynamicFlex = "dynamicFlex";
    inline constexpr const char* stabHysteresis = "stabHysteresis";
    inline constexpr const char* stabPersistence = "stabPersistence";
    inline constexpr const char* holdNote = "holdNote";
    inline constexpr const char* vibratoRateScale = "vibratoRateScale";
    inline constexpr const char* longNoteResponse = "longNoteResponse";
    inline constexpr const char* durationSensitivity = "durationSensitivity";
    inline constexpr const char* naturalness = "naturalness";
    inline constexpr const char* expressiveness = "expressiveness";
    inline constexpr const char* pitchVariation = "pitchVariation";
    inline constexpr const char* transitionHumanize = "transitionHumanize";
    inline constexpr const char* vibRelease = "vibRelease";
    inline constexpr const char* vibSync = "vibSync";
    inline constexpr const char* chordMode = "chordMode";
    inline constexpr const char* chordRoot = "chordRoot";
    inline constexpr const char* chordType = "chordType";
    inline constexpr const char* chordGravity = "chordGravity";
    inline constexpr const char* midiVelocity = "midiVelocity";
    inline constexpr const char* midiChannel = "midiChannel";
    inline constexpr const char* customMinHz = "customMinHz";
    inline constexpr const char* customMaxHz = "customMaxHz";
    inline constexpr const char* vibratoOn = "vibratoOn";
    inline constexpr const char* outOfControl = "outOfControl";
    inline constexpr const char* rescue = "rescue";
    inline constexpr const char* rescueAmount = "rescueAmount";
    inline constexpr const char* rescueHold = "rescueHold";
    inline constexpr const char* rescueLearn = "rescueLearn";
    inline constexpr const char* rescueGuide = "rescueGuide";
    inline constexpr const char* rescueAuto = "rescueAuto";
    inline constexpr const char* smartNotes = "smartNotes";
    inline constexpr const char* listenTrack = "listenTrack";
    inline constexpr const char* trackTuning = "trackTuning";
    inline constexpr std::array<const char*, 12> notes { "note0", "note1", "note2", "note3", "note4", "note5",
                                                         "note6", "note7", "note8", "note9", "note10", "note11" };
} // namespace id

inline constexpr int kStateVersion = 1;

/** Parameters that came with 0.8.0 and change what is played: off in a session saved before. */
inline constexpr std::array<const char*, 3> kSince080 { id::smartNotes, id::listenTrack, id::trackTuning };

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
inline constexpr std::array<VoiceProfile, 10> kVoiceProfiles {{
    { "Wide (Any Voice)", 65.0, 1200.0 },
    { "Bass", 55.0, 350.0 },
    { "Baritone", 70.0, 450.0 },
    { "Tenor", 90.0, 600.0 },
    { "Alto", 130.0, 850.0 },
    { "Soprano", 180.0, 1300.0 },
    { "Falsetto / Head", 200.0, 1400.0 },
    { "Rap / Spoken", 60.0, 500.0 },
    { "Experimental", 40.0, 1600.0 },
    { "Custom (Calibrated)", 0.0, 0.0 }, // uses customMinHz / customMaxHz
}};

juce::StringArray modeNames();
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** Parameters left out of presets (session-level settings). */
bool isExcludedFromPresets (const juce::String& parameterId);

/** Vibrato sync divisions (name, cycles per beat). */
inline constexpr std::array<std::pair<const char*, double>, 9> kVibratoSync {{
    { "Off", 0.0 }, { "1/1", 0.25 }, { "1/2", 0.5 }, { "1/4", 1.0 }, { "1/4T", 1.5 },
    { "1/8", 2.0 }, { "1/8T", 3.0 }, { "1/16", 4.0 }, { "1/16T", 6.0 },
}};

/** Correction strategy implied by each mode (docs/MATHEMATICAL_MODEL.md section 11). */
tune::Strategy strategyFor (Mode mode) noexcept;

/** Recommended settings of a mode, written as host-visible parameter changes (message thread). A mode is a way
    to correct: it never touches the Formant shift, the vibrato switch, Rescue or Out Of Control. */
void applyModeDefaults (juce::AudioProcessorValueTreeState& state, Mode mode);

/** Selects a named scale: writes its notes into the twelve note toggles. */
void applyScale (juce::AudioProcessorValueTreeState& state, int scaleIndex, int keyRoot);

/** Real-time parameter snapshot (atomic reads only). */
class ParameterReader
{
public:
    explicit ParameterReader (juce::AudioProcessorValueTreeState& state);

    /** bpm: host tempo (0 if unknown), used by the tempo-synced vibrato. */
    [[nodiscard]] tune::ZviaParameters read (double bpm = 0.0) const noexcept;
    [[nodiscard]] tune::ZviaConfiguration configuration() const noexcept;
    [[nodiscard]] int midiChannel() const noexcept { return juce::roundToInt (midiChannelValue->load()); }

    /** Index of the Tuning parameter (tune::kTunings; the last is the custom Scala table, filled in by the processor). */
    [[nodiscard]] int tuningIndex() const noexcept;

private:
    std::atomic<float>* get (juce::AudioProcessorValueTreeState& s, const char* pid);

    std::atomic<float> *quality, *voice, *key, *scale, *referenceHz, *transpose, *fineTune, *retune, *retuneCurve,
        *strength, *flex, *flexKnee, *confidenceGate, *transition, *transitionTime, *stabilizer, *vibrato, *micro,
        *sustainThreshold, *shortNoteResponse, *naturalSustain, *pitchSustain, *humanize, *releasePreservation,
        *vibDepth, *vibRate, *vibShape, *vibDelay, *vibAttack, *vibVariation, *formantShift, *formantPreserve,
        *midiMode, *inputGain, *outputGain, *mix, *bypass, *mode, *dynamicFlex, *stabHysteresis, *stabPersistence,
        *holdNote, *vibratoRateScale, *longNoteResponse, *durationSensitivity, *naturalness, *expressiveness,
        *pitchVariation, *transitionHumanize, *vibRelease, *vibSync, *chordMode, *chordRoot, *chordType, *chordGravity,
        *midiVelocity, *midiChannelValue, *customMinHz, *customMaxHz, *engineChoice, *formantContrast, *formantFreeze, *limiterOn, *limiterCeiling,
        *vibratoOn, *outOfControl, *rescue, *rescueAmount, *rescueHold, *rescueLearn, *rescueGuide, *rescueAuto, *smartNotes, *listenTrack, *trackTuning, *lowLatency, *midiOut, *tuning, *harmony1, *harmony2, *harmonyLevel1, *harmonyLevel2,
        *harmonyPan1, *harmonyPan2, *harmonyHumanize;
    std::array<std::atomic<float>*, 12> notes {};
};

} // namespace zygote::params
