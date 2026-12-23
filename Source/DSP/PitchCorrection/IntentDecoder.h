#pragma once

#include "DSP/Neural/IntentNet.h"
#include "DSP/PitchCorrection/SongFilter.h"

#include <array>
#include <cstdint>
#include <memory>

namespace zygote::tune
{
/** The note that was meant, read from everything sung so far (docs/NEURAL_DESIGN.md): this singer's habits and the key of the
    song, found together and exactly (SongFilter); and, when there is a model, the network that starts from there and adds how
    melodies move, which phrases come back and what the filter cannot see (IntentNet).

    decode() at any frame, learn() when a stretch is over. Scale left on Chromatic: the key is found by itself. */
class IntentDecoder
{
public:
    /** A piece of the performance between two moves of the pitch. */
    struct Stretch
    {
        double cents = 0.0;     // mean pitch on the note grid, moving frames and the first 40 ms counting little
        double seconds = 0.0;   // first to last frame; for the one going on: heard so far, lookahead included
        double gap = 1.0;       // from the end of the stretch learned before it: silence, consonants
        double steady = 0.0;    // how much of `seconds` counted for `cents`
        long long count = 0;    // filled by IntentDecoder: how many there were
    };
    struct Context
    {
        int root = 0;                 // pitch class of the tonic
        std::uint16_t mask = 0x0FFF;  // allowed pitch classes, from the tonic; all twelve: nobody set a key
        bool minor = false;
        std::uint16_t chord = 0;      // pitch classes being played (from C), 0 for none
        double amount = 0.6;          // Rescue Amount: 0 is the nearest note
        bool operator== (const Context&) const = default;
    };

    /** Allocates. model may be null: the filter alone. */
    void prepare (std::shared_ptr<const IntentModel> model = nullptr);
    void reset() noexcept;
    [[nodiscard]] bool ready() const noexcept { return prepared; }
    void setContext (const Context& c) noexcept;

    /** Most likely note for the stretch going on. ratio: how much more likely it is than `current` (1 for the same note). */
    [[nodiscard]] int decode (const Stretch& now, int current, double& ratio) noexcept;

    /** Log probabilities of the kAround notes from round (cents / 100) - kAround / 2 on, -1e4 for notes not allowed. */
    static constexpr int kAround = SongFilter::kWindow;
    void weigh (const Stretch& now, std::array<float, kAround>& logp) noexcept;

    /** The stretch is over, a passing one too. */
    void learn (const Stretch& s) noexcept;

    /** What learn() and decode() were last told (to compare with what the network was trained on). */
    [[nodiscard]] const Stretch& lastStretch() const noexcept { return last; }
    [[nodiscard]] const Stretch& lastLook() const noexcept { return look; }
    [[nodiscard]] const SongFilter& getFilter() const noexcept { return filter; }

private:
    [[nodiscard]] float above (double cents) const noexcept { return (float) (cents * 0.01 - origin); }

    static constexpr float kGuard = 2.0f; // of the filter alone (IntentModel::guard)
    void arrive (double gap) noexcept;

    SongFilter filter;
    IntentNet net;
    float guard = kGuard;
    bool arrived = false;     // the network knows of the stretch going on, which began this long after the one before:
    double arrivedAfter = 0.0;
    Context context;
    int origin = 24; // the note (MIDI) pitches are counted from: a tonic
    bool prepared = false;
    Stretch last, look;
};
} // namespace zygote::tune
