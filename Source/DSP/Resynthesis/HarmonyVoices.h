#pragma once

#include "DSP/Formants/EnvelopeFilter.h"
#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/Resynthesis/LiveShifter.h"
#include "DSP/Resynthesis/PsolaShifter.h"
#include "DSP/Resynthesis/Tracks.h"

#include <array>
#include <cstdint>
#include <memory>

namespace zygote::tune
{
/** One interval a harmony voice can sing: scale steps from the lead's note (in a key), or semitones (chromatic, and the
    octaves and the unison in any key). */
struct HarmonyInterval
{
    const char* name;
    int steps;      // degrees of the scale (0: not a scale interval)
    int semitones;  // without a key, and for the octaves and the unison
    bool fixed;     // always `semitones`
};

inline constexpr std::array<HarmonyInterval, 12> kHarmonyIntervals {{
    { "Off", 0, 0, true },
    { "Unison (double)", 0, 0, true },
    { "3rd above", 2, 4, false },
    { "4th above", 3, 5, false },
    { "5th above", 4, 7, false },
    { "6th above", 5, 9, false },
    { "Octave above", 0, 12, true },
    { "3rd below", -2, -4, false },
    { "4th below", -3, -5, false },
    { "5th below", -4, -7, false },
    { "6th below", -5, -9, false },
    { "Octave below", 0, -12, true },
}};

/** Harmony voices (0.7.0): up to two copies of the corrected voice at a scale interval from its note, each through its
    own formant-preserving engine (PSOLA, whose grains keep the envelope; in Live the resampling engine followed by its
    zero-latency formant filter), sung only where the lead is voiced, with its own level, pan and a little humanity (a
    constant detune and a slow drift). Off, they cost nothing. docs/MATHEMATICAL_MODEL.md 7.6. */
class HarmonyVoices
{
public:
    static constexpr int kVoices = 2;

    struct Voice
    {
        int interval = 0;   // index into kHarmonyIntervals (0 = off)
        double gain = 0.5;  // linear
        double pan = 0.0;   // -1 left .. 1 right
    };
    struct Settings
    {
        std::array<Voice, kVoices> voices {};
        double humanize = 0.3;        // 0..1: detune and drift
        double formantPreserve = 1.0; // Live: how far the formants are put back (as for the lead)
    };

    void prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples, bool live, bool shortSplices,
                  const LiveFormants& formants);
    /** The arithmetic of 0.7.0 (PsolaShifter::setExact). After prepare(). */
    void setExact (bool on) noexcept
    {
        if (engines != nullptr)
            for (auto& e : engines->psola)
                e.setExact (on);
    }
    void reset() noexcept;
    void setSettings (const Settings& s) noexcept { settings = s; }
    [[nodiscard]] bool active() const noexcept;

    /** For each planned frame (after the planner): the lead's real shift, its target on the planner's semitone grid
        (offset: the grid's reference offset), and the key the intervals are counted in. */
    void plan (long long time, bool voiced, double leadShiftCents, double gridTargetCents, double offsetCents, double formantRatio,
               double wet, int keyRoot, std::uint16_t scaleMask, const PitchWarp& warp) noexcept;

    /** Per input sample `sampleIndex` (as the lead's engine): adds the voices, gated by the lead's voiced weight, scaled
        and panned, into out[0..numChannels). A voice that is switched on starts from rest. */
    void process (const double* input, double monoAc, int numChannels, const F0Track& f0, long long sampleIndex, double* out) noexcept;

    /** The interval (cents on the semitone grid) from the lead's note `note` to the note voice `index` sings. */
    [[nodiscard]] static int intervalSemitones (int index, int note, int keyRoot, std::uint16_t scaleMask) noexcept;

private:
    void resetVoice (int v) noexcept;

    Settings settings {};
    bool live = false;
    double fs = 48000.0;
    int channels = 1, latency = 0;
    std::array<bool, kVoices> running {};
    LiveFormants liveFormants {};
    struct Engines // large: on the heap, allocated by prepare()
    {
        std::array<PsolaShifter, kVoices> psola;
        std::array<LiveShifter, kVoices> live;
        std::array<EnvelopeFilter, kVoices> formant;
    };
    std::unique_ptr<Engines> engines;
    std::array<ShiftTrack, kVoices> tracks;
    std::array<double, kVoices> drift {}, lastShift {};
    std::uint32_t noise = 0x1234567u;
};

} // namespace zygote::tune
