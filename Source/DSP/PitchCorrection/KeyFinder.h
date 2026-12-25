#pragma once

#include "DSP/PitchCorrection/SongFilter.h"

#include <array>

namespace zygote::tune
{
/** FIND KEY: the key a melody is sung in, whoever sings it and however off key, from the engine that reads whole songs (SongFilter), whatever
    key is set now; a backing track says it too. Allocates and takes about a millisecond a note: not for the audio thread. */
class KeyFinder
{
public:
    /** A stretch of singing that is over (IntentDecoder::Stretch): mean pitch on the note grid, length, how much of it rested. */
    struct Sung
    {
        float cents = 0.0f, seconds = 0.0f, steady = 0.0f;
    };
    struct Answer
    {
        int key = 0;       // the likeliest one: major from C, then minor
        double sure = 0.0; // how likely its notes are the right ones
        int notes = 0;     // told so far
        bool found = false;
    };

    /** From nothing. */
    void begin();
    void learn (const Sung& s) noexcept;
    /** What a backing track says: log P (key | track), and from how many seconds; nullptr for none. */
    void hear (const std::array<float, SongFilter::kKeys>* track, double seconds) noexcept;
    [[nodiscard]] Answer answer() const noexcept;

    // When it is sure enough (docs/VALIDATION.md): right to a semitone in 95 and 82 % of two songs sung by people who were never trained, half a minute
    // of each. A track says it alone sooner.
    static constexpr double kSure = 0.99, kTrackSure = 0.85, kTrackSeconds = 10.0;
    static constexpr int kNotes = 16;

private:
    [[nodiscard]] static Answer best (const std::array<float, SongFilter::kKeys>& p) noexcept;
    SongFilter filter;
    std::array<float, SongFilter::kKeys> track {};
    double trackSeconds = 0.0;
    int told = 0;
    bool prepared = false;
};
} // namespace zygote::tune
