#include "Parameters/ParameterLayout.h"

#include "DSP/HarmonicContext/Scales.h"
#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/Resynthesis/HarmonyVoices.h"

namespace zygote::params
{
namespace
{
    using Apvts = juce::AudioProcessorValueTreeState;

    juce::ParameterID pid (const char* name) { return { name, 1 }; }

    /** Retune: -200..+1000 ms. The first fifth of the travel covers the anticipatory (negative)
        range, the rest the lag range; both are dense near 0 ms. Snaps to 0.01 ms. */
    juce::NormalisableRange<float> retuneRange()
    {
        constexpr float neg = 200.0f, pos = 1000.0f, split = 0.2f;
        return juce::NormalisableRange<float> (
            -neg, pos,
            [=] (float, float, float x) {
                if (x < split)
                {
                    const float u = (split - x) / split;
                    return -neg * u * u;
                }
                const float u = (x - split) / (1.0f - split);
                return pos * std::pow (u, 2.5f);
            },
            [=] (float, float, float v) {
                if (v < 0.0f)
                    return split - split * std::sqrt (juce::jlimit (0.0f, 1.0f, -v / neg));
                return split + (1.0f - split) * std::pow (juce::jlimit (0.0f, 1.0f, v / pos), 0.4f);
            },
            [] (float, float, float v) { return std::round (v * 100.0f) / 100.0f; });
    }

    juce::String msText (float v, int)
    {
        if (std::abs (v) < 0.005f)
            return "0 ms";
        return (v < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") : juce::String()) + juce::String (std::abs (v), std::abs (v) < 10.0f ? 2 : 1) + " ms";
    }

    juce::AudioParameterFloatAttributes percent()
    {
        return juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; }).withLabel ("%");
    }

    juce::AudioParameterFloatAttributes unit (const char* label, int decimals)
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction ([label, decimals] (float v, int) { return juce::String (v, decimals) + " " + label; })
            .withLabel (label);
    }

    juce::StringArray namesOf (const auto& table)
    {
        juce::StringArray s;
        for (const auto& e : table)
            s.add (e.name);
        return s;
    }

    void set (Apvts& state, const char* id, float value)
    {
        if (auto* p = state.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }
} // namespace

tune::Strategy strategyFor (Mode mode) noexcept
{
    switch (mode)
    {
        case Mode::Classic:
        case Mode::HardTune:
        case Mode::Robot:  return tune::Strategy::Classic;
        case Mode::Manual: return tune::Strategy::Manual;
        default:           return tune::Strategy::Decoupled;
    }
}

juce::StringArray modeNames()
{
    return { "Natural", "Studio", "Live", "Modern", "Classic", "Hard Tune", "Robot", "Electronic", "Natural Vibrato", "Manual" };
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using F = juce::AudioParameterFloat;
    using C = juce::AudioParameterChoice;
    using B = juce::AudioParameterBool;
    using R = juce::NormalisableRange<float>;
    Apvts::ParameterLayout layout;

    juce::StringArray scaleNames;
    for (const auto& s : tune::kScales)
        scaleNames.add (s.name);
    juce::StringArray keys;
    for (const auto* n : tune::kNoteNames)
        keys.add (n);

    layout.add (std::make_unique<C> (pid (id::mode), "Mode", modeNames(), 1));
    layout.add (std::make_unique<C> (pid (id::quality), "Quality", juce::StringArray { "Live", "Standard", "High", "Ultra" }, 1,
                                     juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<C> (pid (id::voice), "Voice", namesOf (kVoiceProfiles), 0,
                                     juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<C> (pid (id::engine), "Engine", juce::StringArray { "Auto (Hybrid)", "Voice (PSOLA)", "Spectral (PV)", "HNM (Harmonic+Noise)" }, 0,
                                     juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<C> (pid (id::key), "Key", keys, 0));
    layout.add (std::make_unique<C> (pid (id::scale), "Scale", scaleNames, 0));
    layout.add (std::make_unique<F> (pid (id::referenceHz), "Reference A4", R (415.0f, 466.0f, 0.1f), 440.0f, unit ("Hz", 1)));
    layout.add (std::make_unique<juce::AudioParameterInt> (pid (id::transpose), "Transpose", -24, 24, 0,
                                                           juce::AudioParameterIntAttributes().withLabel ("st")));
    layout.add (std::make_unique<F> (pid (id::fineTune), "Fine Tune", R (-100.0f, 100.0f, 0.1f), 0.0f, unit ("ct", 1)));

    layout.add (std::make_unique<F> (pid (id::retune), "Retune Speed", retuneRange(), 15.0f,
                                     juce::AudioParameterFloatAttributes().withStringFromValueFunction (msText).withLabel ("ms")));
    layout.add (std::make_unique<C> (pid (id::retuneCurve), "Retune Curve", juce::StringArray { "Exponential", "Smooth", "Linear" }, 1));
    layout.add (std::make_unique<F> (pid (id::strength), "Strength", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::flex), "Flex Tune", R (0.0f, 100.0f, 0.1f, 0.6f), 0.0f, unit ("ct", 1)));
    layout.add (std::make_unique<F> (pid (id::flexKnee), "Flex Knee", R (0.0f, 50.0f, 0.1f), 10.0f, unit ("ct", 1)));
    layout.add (std::make_unique<F> (pid (id::confidenceGate), "Confidence Gate", R (0.0f, 100.0f, 1.0f), 35.0f, percent()));
    layout.add (std::make_unique<C> (pid (id::transition), "Transition", juce::StringArray { "Natural", "Quantize", "Glide", "Steps" }, 0));
    layout.add (std::make_unique<F> (pid (id::transitionTime), "Transition Time", R (0.0f, 500.0f, 0.1f, 0.5f), 80.0f, unit ("ms", 1)));
    layout.add (std::make_unique<F> (pid (id::stabilizer), "Note Stabilizer", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::vibrato), "Vibrato", R (-100.0f, 200.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::micro), "Micro Variation", R (-100.0f, 200.0f, 0.1f), 80.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::sustainThreshold), "Sustain Threshold", R (100.0f, 2000.0f, 1.0f, 0.5f), 400.0f, unit ("ms", 0)));
    layout.add (std::make_unique<F> (pid (id::shortNoteResponse), "Short Note Response", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::naturalSustain), "Natural Sustain", R (0.0f, 100.0f, 0.1f), 0.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::pitchSustain), "Pitch Sustain", R (0.0f, 100.0f, 0.1f), 30.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::humanize), "Humanize", R (0.0f, 100.0f, 0.1f), 0.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::releasePreservation), "Release Preservation", R (0.0f, 100.0f, 0.1f), 0.0f, percent()));

    layout.add (std::make_unique<F> (pid (id::vibDepth), "Vibrato Depth", R (0.0f, 200.0f, 0.1f, 0.6f), 0.0f, unit ("ct", 1)));
    layout.add (std::make_unique<F> (pid (id::vibRate), "Vibrato Rate", R (1.0f, 10.0f, 0.01f), 5.5f, unit ("Hz", 2)));
    layout.add (std::make_unique<C> (pid (id::vibShape), "Vibrato Shape", juce::StringArray { "Sine", "Triangle", "Square" }, 0));
    layout.add (std::make_unique<F> (pid (id::vibDelay), "Vibrato Delay", R (0.0f, 2000.0f, 1.0f, 0.5f), 250.0f, unit ("ms", 0)));
    layout.add (std::make_unique<F> (pid (id::vibAttack), "Vibrato Attack", R (0.0f, 2000.0f, 1.0f, 0.5f), 350.0f, unit ("ms", 0)));
    layout.add (std::make_unique<F> (pid (id::vibVariation), "Vibrato Variation", R (0.0f, 100.0f, 0.1f), 60.0f, percent()));

    layout.add (std::make_unique<F> (pid (id::formantShift), "Formant Shift", R (-1200.0f, 1200.0f, 0.1f), 0.0f, unit ("ct", 1)));
    layout.add (std::make_unique<F> (pid (id::formantPreserve), "Formant Preserve", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::formantContrast), "Formant Contrast", R (-100.0f, 100.0f, 0.1f), 0.0f, percent()));
    layout.add (std::make_unique<B> (pid (id::formantFreeze), "Formant Freeze", false));
    layout.add (std::make_unique<B> (pid (id::limiter), "Safety Limiter", true));
    layout.add (std::make_unique<F> (pid (id::limiterCeiling), "Limiter Ceiling", R (-12.0f, 0.0f, 0.1f), -0.3f, unit ("dB", 1)));
    layout.add (std::make_unique<C> (pid (id::midiMode), "MIDI Mode", juce::StringArray { "Off", "Target", "Target (Octave)", "Scale" }, 0));

    layout.add (std::make_unique<F> (pid (id::inputGain), "Input Gain", R (-24.0f, 24.0f, 0.01f), 0.0f, unit ("dB", 2)));
    layout.add (std::make_unique<F> (pid (id::outputGain), "Output Gain", R (-24.0f, 24.0f, 0.01f), 0.0f, unit ("dB", 2)));
    layout.add (std::make_unique<F> (pid (id::mix), "Mix", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<B> (pid (id::bypass), "Bypass", false));

    for (int n = 0; n < 12; ++n)
        layout.add (std::make_unique<B> (pid (id::notes[(std::size_t) n]), juce::String ("Note ") + tune::kNoteNames[(std::size_t) n], true));

    // Version 0.1 additions (round 2)
    layout.add (std::make_unique<F> (pid (id::dynamicFlex), "Dynamic Flex", R (0.0f, 100.0f, 0.1f), 0.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::stabHysteresis), "Stabilizer Hysteresis", R (0.0f, 80.0f, 0.1f), 40.0f, unit ("ct", 1)));
    layout.add (std::make_unique<F> (pid (id::stabPersistence), "Stabilizer Persistence", R (0.0f, 200.0f, 0.1f, 0.6f), 60.0f, unit ("ms", 1)));
    layout.add (std::make_unique<B> (pid (id::holdNote), "Hold Note", false));
    layout.add (std::make_unique<F> (pid (id::vibratoRateScale), "Natural Vibrato Rate", R (0.5f, 2.0f, 0.01f, 0.63f), 1.0f,
                                     juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2) + "x"; })));
    layout.add (std::make_unique<F> (pid (id::longNoteResponse), "Long Note Response", R (0.0f, 100.0f, 0.1f), 0.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::durationSensitivity), "Duration Sensitivity", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::naturalness), "Naturalness", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::expressiveness), "Expressiveness", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::pitchVariation), "Pitch Variation", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::transitionHumanize), "Transition Humanize", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::vibRelease), "Vibrato Release", R (0.0f, 1000.0f, 1.0f, 0.5f), 80.0f, unit ("ms", 0)));
    juce::StringArray syncNames;
    for (const auto& d : kVibratoSync)
        syncNames.add (d.first);
    layout.add (std::make_unique<C> (pid (id::vibSync), "Vibrato Sync", syncNames, 0));
    layout.add (std::make_unique<C> (pid (id::chordMode), "Chord Mode", juce::StringArray { "Off", "MIDI", "Manual" }, 0));
    layout.add (std::make_unique<C> (pid (id::chordRoot), "Chord Root", keys, 0));
    juce::StringArray chordNames;
    for (const auto* c : tune::kChordNames)
        chordNames.add (c);
    layout.add (std::make_unique<C> (pid (id::chordType), "Chord Type", chordNames, 0));
    layout.add (std::make_unique<F> (pid (id::chordGravity), "Chord Gravity", R (0.0f, 100.0f, 0.1f), 50.0f, percent()));
    layout.add (std::make_unique<B> (pid (id::midiVelocity), "MIDI Velocity", false));
    layout.add (std::make_unique<juce::AudioParameterInt> (pid (id::midiChannel), "MIDI Channel", 0, 16, 0,
                                                           juce::AudioParameterIntAttributes().withStringFromValueFunction ([] (int v, int) { return v == 0 ? juce::String ("Omni") : juce::String (v); })));
    layout.add (std::make_unique<F> (pid (id::customMinHz), "Custom Range Min", R (40.0f, 1000.0f, 0.1f, 0.5f), 80.0f,
                                     unit ("Hz", 1).withAutomatable (false)));
    layout.add (std::make_unique<F> (pid (id::customMaxHz), "Custom Range Max", R (100.0f, 2500.0f, 0.1f, 0.5f), 1000.0f,
                                     unit ("Hz", 1).withAutomatable (false)));

    // Version 0.5 additions
    layout.add (std::make_unique<B> (pid (id::vibratoOn), "Vibrato On", true));
    layout.add (std::make_unique<B> (pid (id::outOfControl), "Out Of Control", false));
    layout.add (std::make_unique<B> (pid (id::rescue), "Rescue", false));
    layout.add (std::make_unique<F> (pid (id::rescueAmount), "Rescue Amount", R (0.0f, 100.0f, 0.1f), 60.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::rescueHold), "Rescue Syllable Hold", R (0.0f, 100.0f, 0.1f), 60.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::rescueLearn), "Rescue Learn", R (0.0f, 100.0f, 0.1f), 100.0f, percent()));
    layout.add (std::make_unique<B> (pid (id::rescueGuide), "Rescue Guide", false));
    layout.add (std::make_unique<B> (pid (id::rescueAuto), "Rescue Auto", false));
    layout.add (std::make_unique<B> (pid (id::lowLatency), "Low Latency", false));
    layout.add (std::make_unique<B> (pid (id::midiOut), "MIDI Out", false));
    {
        juce::StringArray tunings;
        for (const auto& t : tune::kTunings)
            tunings.add (t.name);
        layout.add (std::make_unique<C> (pid (id::tuning), "Tuning", tunings, 0));
    }
    {
        juce::StringArray intervals;
        for (const auto& iv : tune::kHarmonyIntervals)
            intervals.add (iv.name);
        layout.add (std::make_unique<C> (pid (id::harmony1), "Harmony 1", intervals, 0));
        layout.add (std::make_unique<C> (pid (id::harmony2), "Harmony 2", intervals, 0));
    }
    layout.add (std::make_unique<F> (pid (id::harmonyLevel1), "Harmony 1 Level", R (-30.0f, 6.0f, 0.1f), -6.0f, unit ("dB", 1)));
    layout.add (std::make_unique<F> (pid (id::harmonyLevel2), "Harmony 2 Level", R (-30.0f, 6.0f, 0.1f), -6.0f, unit ("dB", 1)));
    layout.add (std::make_unique<F> (pid (id::harmonyPan1), "Harmony 1 Pan", R (-100.0f, 100.0f, 1.0f), -50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::harmonyPan2), "Harmony 2 Pan", R (-100.0f, 100.0f, 1.0f), 50.0f, percent()));
    layout.add (std::make_unique<F> (pid (id::harmonyHumanize), "Harmony Humanize", R (0.0f, 100.0f, 0.1f), 30.0f, percent()));

    // Version 0.8 additions
    layout.add (std::make_unique<B> (pid (id::smartNotes), "Smart Notes", true));
    layout.add (std::make_unique<B> (pid (id::listenTrack), "Listen To Track", true));
    layout.add (std::make_unique<B> (pid (id::trackTuning), "Follow Track Tuning", true));
    return layout;
}

bool isExcludedFromPresets (const juce::String& parameterId)
{
    // Bypass; the calibrated search range, which belongs to the singer; and what belongs to the song: how it is read, and its backing track.
    return parameterId == id::bypass || parameterId == id::customMinHz || parameterId == id::customMaxHz
           || std::any_of (kSince080.begin(), kSince080.end(), [&parameterId] (const char* p) { return parameterId == p; });
}

void applyScale (juce::AudioProcessorValueTreeState& state, int scaleIndex, int keyRoot)
{
    if (scaleIndex < 0 || scaleIndex >= (int) tune::kScales.size() || scaleIndex == tune::kCustomScale)
        return;
    const auto mask = tune::absoluteMask (tune::kScales[(std::size_t) scaleIndex].mask, keyRoot);
    for (int n = 0; n < 12; ++n)
        set (state, id::notes[(std::size_t) n], (mask >> n) & 1u ? 1.0f : 0.0f);
}

void applyModeDefaults (juce::AudioProcessorValueTreeState& state, Mode mode)
{
    struct Values
    {
        float retune, curve, strength, flex, stabilizer, transition, transitionTime, vibrato, micro, shortResp,
            naturalSustain, pitchSustain, humanize, release, vibDepth, vibShape, vibVariation;
    };
    // retune curve str flex stab trans tTime vib  micro short natS pitS  hum  rel  vDep vShp vVar
    Values v {};
    switch (mode)
    {
        case Mode::Natural:        v = { 50, 1, 85, 10, 50, 0, 80, 100, 100, 30, 40, 0, 20, 50, 0, 0, 60 }; break;
        case Mode::Studio:         v = { 15, 1, 100, 0, 50, 0, 80, 100, 80, 50, 0, 30, 0, 0, 0, 0, 60 }; break;
        case Mode::Live:           v = { 15, 0, 100, 0, 50, 0, 60, 100, 80, 50, 0, 0, 0, 0, 0, 0, 60 }; break;
        case Mode::Modern:         v = { 8, 1, 100, 0, 60, 1, 0, 60, 50, 60, 0, 50, 0, 0, 0, 0, 60 }; break;
        case Mode::Classic:        v = { 5, 0, 100, 0, 50, 1, 0, 30, 30, 0, 0, 0, 0, 0, 0, 0, 0 }; break;
        case Mode::HardTune:       v = { 0, 0, 100, 0, 70, 1, 0, 0, 0, 100, 0, 100, 0, 0, 0, 0, 0 }; break;
        case Mode::Robot:          v = { 0, 0, 100, 0, 90, 1, 0, 0, 0, 100, 0, 100, 0, 0, 0, 0, 0 }; break;
        case Mode::Electronic:     v = { 0, 0, 100, 0, 80, 3, 60, 0, 0, 100, 0, 100, 0, 0, 35, 2, 0 }; break;
        case Mode::NaturalVibrato: v = { 20, 1, 100, 0, 50, 0, 80, 100, 100, 40, 100, 50, 10, 30, 0, 0, 60 }; break;
        case Mode::Manual:         v = { 20, 0, 100, 0, 0, 0, 80, 100, 100, 0, 0, 0, 0, 0, 0, 0, 0 }; break;
        case Mode::Count:          return;
    }
    set (state, id::retune, v.retune);
    set (state, id::retuneCurve, v.curve);
    set (state, id::strength, v.strength);
    set (state, id::flex, v.flex);
    set (state, id::stabilizer, v.stabilizer);
    set (state, id::transition, v.transition);
    set (state, id::transitionTime, v.transitionTime);
    set (state, id::vibrato, v.vibrato);
    set (state, id::micro, v.micro);
    set (state, id::shortNoteResponse, v.shortResp);
    set (state, id::naturalSustain, v.naturalSustain);
    set (state, id::pitchSustain, v.pitchSustain);
    set (state, id::humanize, v.humanize);
    set (state, id::releasePreservation, v.release);
    set (state, id::vibDepth, v.vibDepth);
    set (state, id::vibShape, v.vibShape);
    set (state, id::vibVariation, v.vibVariation);
    set (state, id::formantPreserve, 100.0f);
    if (mode == Mode::Live)
        set (state, id::quality, 0.0f);
    else if (mode == Mode::Natural || mode == Mode::Studio || mode == Mode::NaturalVibrato)
        set (state, id::quality, 2.0f);
    else
        set (state, id::quality, 1.0f);
}

//==================================================================================================
std::atomic<float>* ParameterReader::get (juce::AudioProcessorValueTreeState& s, const char* p)
{
    auto* v = s.getRawParameterValue (p);
    jassert (v != nullptr);
    return v;
}

ParameterReader::ParameterReader (juce::AudioProcessorValueTreeState& s)
    : quality (get (s, id::quality)), voice (get (s, id::voice)), key (get (s, id::key)), scale (get (s, id::scale)),
      referenceHz (get (s, id::referenceHz)), transpose (get (s, id::transpose)), fineTune (get (s, id::fineTune)),
      retune (get (s, id::retune)), retuneCurve (get (s, id::retuneCurve)), strength (get (s, id::strength)),
      flex (get (s, id::flex)), flexKnee (get (s, id::flexKnee)), confidenceGate (get (s, id::confidenceGate)),
      transition (get (s, id::transition)), transitionTime (get (s, id::transitionTime)), stabilizer (get (s, id::stabilizer)),
      vibrato (get (s, id::vibrato)), micro (get (s, id::micro)), sustainThreshold (get (s, id::sustainThreshold)),
      shortNoteResponse (get (s, id::shortNoteResponse)), naturalSustain (get (s, id::naturalSustain)),
      pitchSustain (get (s, id::pitchSustain)), humanize (get (s, id::humanize)), releasePreservation (get (s, id::releasePreservation)),
      vibDepth (get (s, id::vibDepth)), vibRate (get (s, id::vibRate)), vibShape (get (s, id::vibShape)),
      vibDelay (get (s, id::vibDelay)), vibAttack (get (s, id::vibAttack)), vibVariation (get (s, id::vibVariation)),
      formantShift (get (s, id::formantShift)), formantPreserve (get (s, id::formantPreserve)), midiMode (get (s, id::midiMode)),
      inputGain (get (s, id::inputGain)), outputGain (get (s, id::outputGain)), mix (get (s, id::mix)), bypass (get (s, id::bypass)),
      mode (get (s, id::mode)), dynamicFlex (get (s, id::dynamicFlex)), stabHysteresis (get (s, id::stabHysteresis)),
      stabPersistence (get (s, id::stabPersistence)), holdNote (get (s, id::holdNote)), vibratoRateScale (get (s, id::vibratoRateScale)),
      longNoteResponse (get (s, id::longNoteResponse)), durationSensitivity (get (s, id::durationSensitivity)),
      naturalness (get (s, id::naturalness)), expressiveness (get (s, id::expressiveness)), pitchVariation (get (s, id::pitchVariation)),
      transitionHumanize (get (s, id::transitionHumanize)), vibRelease (get (s, id::vibRelease)), vibSync (get (s, id::vibSync)),
      chordMode (get (s, id::chordMode)), chordRoot (get (s, id::chordRoot)), chordType (get (s, id::chordType)),
      chordGravity (get (s, id::chordGravity)), midiVelocity (get (s, id::midiVelocity)), midiChannelValue (get (s, id::midiChannel)),
      customMinHz (get (s, id::customMinHz)), customMaxHz (get (s, id::customMaxHz)), engineChoice (get (s, id::engine)),
      formantContrast (get (s, id::formantContrast)), formantFreeze (get (s, id::formantFreeze)),
      limiterOn (get (s, id::limiter)), limiterCeiling (get (s, id::limiterCeiling)),
      vibratoOn (get (s, id::vibratoOn)), outOfControl (get (s, id::outOfControl)), rescue (get (s, id::rescue)),
      rescueAmount (get (s, id::rescueAmount)), rescueHold (get (s, id::rescueHold)), rescueLearn (get (s, id::rescueLearn)),
      rescueGuide (get (s, id::rescueGuide)), rescueAuto (get (s, id::rescueAuto)),
      smartNotes (get (s, id::smartNotes)), listenTrack (get (s, id::listenTrack)), trackTuning (get (s, id::trackTuning)),
      lowLatency (get (s, id::lowLatency)), midiOut (get (s, id::midiOut)), tuning (get (s, id::tuning)),
      harmony1 (get (s, id::harmony1)), harmony2 (get (s, id::harmony2)), harmonyLevel1 (get (s, id::harmonyLevel1)),
      harmonyLevel2 (get (s, id::harmonyLevel2)), harmonyPan1 (get (s, id::harmonyPan1)), harmonyPan2 (get (s, id::harmonyPan2)),
      harmonyHumanize (get (s, id::harmonyHumanize))
{
    for (int n = 0; n < 12; ++n)
        notes[(std::size_t) n] = get (s, id::notes[(std::size_t) n]);
}

tune::ZviaConfiguration ParameterReader::configuration() const noexcept
{
    tune::ZviaConfiguration c;
    c.quality = (tune::QualityMode) juce::jlimit (0, 3, juce::roundToInt (quality->load()));
    c.engine = (tune::ResynthesisEngine) juce::jlimit (0, 3, juce::roundToInt (engineChoice->load()));
    c.lowestLatency = lowLatency->load() > 0.5f;
    const auto& v = kVoiceProfiles[(std::size_t) juce::jlimit (0, (int) kVoiceProfiles.size() - 1, juce::roundToInt (voice->load()))];
    c.minHz = v.minHz;
    c.maxHz = v.maxHz;
    if (v.minHz <= 0.0) // Custom (Calibrated)
    {
        c.minHz = customMinHz->load();
        c.maxHz = std::max ((double) customMaxHz->load(), 2.0 * c.minHz);
    }
    return c;
}

tune::ZviaParameters ParameterReader::read (double bpm) const noexcept
{
    tune::ZviaParameters p;
    auto& c = p.correction;
    c.strategy = strategyFor ((Mode) juce::jlimit (0, (int) Mode::Count - 1, juce::roundToInt (mode->load())));
    c.dynamicFlex = dynamicFlex->load() * 0.01;
    c.stabilizerHysteresisMax = stabHysteresis->load();
    c.stabilizerPersistenceMax = stabPersistence->load();
    c.holdNote = holdNote->load() > 0.5f;
    c.vibratoRateScale = vibratoRateScale->load();
    c.longNoteResponse = longNoteResponse->load() * 0.01;
    c.durationSensitivity = durationSensitivity->load() * 0.01;
    c.naturalness = naturalness->load() * 0.01;
    c.expressiveness = expressiveness->load() * 0.01;
    c.pitchVariation = pitchVariation->load() * 0.01;
    c.transitionHumanize = transitionHumanize->load() * 0.01;
    c.vibratoReleaseMs = vibRelease->load();
    const int sync = juce::jlimit (0, (int) kVibratoSync.size() - 1, juce::roundToInt (vibSync->load()));
    c.vibratoRateSyncHz = (sync > 0 && bpm > 0.0) ? bpm / 60.0 * kVibratoSync[(std::size_t) sync].second : 0.0;
    c.chordMode = (tune::ChordMode) juce::jlimit (0, 2, juce::roundToInt (chordMode->load()));
    c.chordRoot = juce::jlimit (0, 11, juce::roundToInt (chordRoot->load()));
    c.chordType = juce::jlimit (0, (int) tune::kChordMasks.size() - 1, juce::roundToInt (chordType->load()));
    c.chordGravity = chordGravity->load() * 0.01;
    c.midiVelocity = midiVelocity->load() > 0.5f;
    c.keyRoot = juce::jlimit (0, 11, juce::roundToInt (key->load()));
    const int scaleIndex = juce::jlimit (0, (int) tune::kScales.size() - 1, juce::roundToInt (scale->load()));
    if (scaleIndex == tune::kCustomScale)
    {
        std::uint16_t absolute = 0;
        for (int n = 0; n < 12; ++n)
            if (notes[(std::size_t) n]->load() > 0.5f)
                absolute = (std::uint16_t) (absolute | (1u << n));
        // relative to the key root
        c.scaleMask = tune::absoluteMask (absolute, 12 - c.keyRoot);
    }
    else
    {
        c.scaleMask = tune::kScales[(std::size_t) scaleIndex].mask;
    }
    c.referenceHz = referenceHz->load();
    c.transposeCents = 100.0 * std::round (transpose->load()) + fineTune->load();
    c.retuneMs = retune->load();
    c.retuneCurve = (tune::RetuneCurve) juce::jlimit (0, 2, juce::roundToInt (retuneCurve->load()));
    c.strength = strength->load() * 0.01;
    c.flexCents = flex->load();
    c.flexKneeCents = flexKnee->load();
    c.confidenceGate = confidenceGate->load() * 0.01;
    c.transition = (tune::TransitionStyle) juce::jlimit (0, 3, juce::roundToInt (transition->load()));
    c.transitionMs = transitionTime->load();
    c.stabilizer = stabilizer->load() * 0.01;
    c.vibratoAmount = vibrato->load() * 0.01;
    c.microAmount = micro->load() * 0.01;
    c.sustainThresholdMs = sustainThreshold->load();
    c.shortNoteResponse = shortNoteResponse->load() * 0.01;
    c.naturalSustain = naturalSustain->load() * 0.01;
    c.sustainLock = pitchSustain->load() * 0.01;
    c.humanize = humanize->load() * 0.01;
    c.releasePreservation = releasePreservation->load() * 0.01;
    c.vibratoDepthCents = vibDepth->load();
    c.vibratoRateHz = vibRate->load();
    c.vibratoShape = (tune::VibratoShape) juce::jlimit (0, 2, juce::roundToInt (vibShape->load()));
    c.vibratoDelayMs = vibDelay->load();
    c.vibratoAttackMs = vibAttack->load();
    c.vibratoVariation = vibVariation->load() * 0.01;
    c.formantShiftCents = formantShift->load();
    c.formantPreserve = formantPreserve->load() * 0.01;
    c.midiMode = (tune::MidiMode) juce::jlimit (0, 3, juce::roundToInt (midiMode->load()));
    c.vibratoEnabled = vibratoOn->load() > 0.5f;
    c.outOfControl = outOfControl->load() > 0.5f;
    c.rescue = rescue->load() > 0.5f;
    c.rescueAmount = rescueAmount->load() * 0.01;
    c.rescueHold = rescueHold->load() * 0.01;
    c.rescueLearn = rescueLearn->load() * 0.01;
    c.rescueGuide = rescueGuide->load() > 0.5f;
    c.rescueAuto = rescueAuto->load() > 0.5f;
    c.smartNotes = c.rescueMemory = smartNotes->load() > 0.5f;
    c.listenTrack = listenTrack->load() > 0.5f;
    c.trackTuning = trackTuning->load() > 0.5f;
    p.inputGainDb = inputGain->load();
    p.outputGainDb = outputGain->load();
    p.mix = mix->load() * 0.01;
    p.bypass = bypass->load() > 0.5f;
    p.formantContrast = std::clamp (formantContrast->load() * 0.01, -1.0, 1.0);
    p.formantFreeze = formantFreeze->load() > 0.5f;
    p.limiter = limiterOn->load() > 0.5f;
    p.limiterCeilingDb = limiterCeiling->load();
    p.melodyOut = midiOut->load() > 0.5f;
    p.tuning.cents = tune::kTunings[(std::size_t) tuningIndex()].cents;
    const int lastInterval = (int) tune::kHarmonyIntervals.size() - 1;
    p.harmony.voices[0] = { juce::jlimit (0, lastInterval, juce::roundToInt (harmony1->load())), std::pow (10.0, harmonyLevel1->load() / 20.0), harmonyPan1->load() * 0.01 };
    p.harmony.voices[1] = { juce::jlimit (0, lastInterval, juce::roundToInt (harmony2->load())), std::pow (10.0, harmonyLevel2->load() / 20.0), harmonyPan2->load() * 0.01 };
    p.harmony.humanize = harmonyHumanize->load() * 0.01;
    return p;
}

int ParameterReader::tuningIndex() const noexcept
{
    return juce::jlimit (0, (int) tune::kTunings.size() - 1, juce::roundToInt (tuning->load()));
}

} // namespace zygote::params
