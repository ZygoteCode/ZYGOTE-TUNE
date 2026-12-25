#pragma once

#include "DSP/HarmonicContext/BackingHarmony.h"
#include "DSP/Neural/IntentNet.h"
#include "DSP/PitchCorrection/SongFilter.h"

#include <array>
#include <cstdint>
#include <memory>
#include <utility>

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
        long long begin = 0, end = 0; // first and last input sample it speaks of: for what a backing track played there
        long long count = 0;    // filled by IntentDecoder: how many there were
    };
    struct Context
    {
        int root = 0;                 // pitch class of the tonic
        std::uint16_t mask = 0x0FFF;  // allowed pitch classes, from the tonic; all twelve: nobody set a key
        bool minor = false;
        std::uint16_t chord = 0;      // pitch classes being played (from C), 0 for none
        bool rescue = true;           // false: the normal mode, where nobody said anything of the singer
        double amount = 0.6;          // Rescue Amount: how far off key the singer is said to be
        double learn = 1.0;           // Rescue Learn: how far what was learned about them counts
        bool operator== (const Context&) const = default;
    };

    /** Allocates. model may be null: the filter alone. */
    void prepare (std::shared_ptr<const IntentModel> model = nullptr);
    void reset() noexcept;
    /** The song begins, sung by somebody who may be known; and what to know of them the next time. */
    void begin (const SongFilter::Memory& m) noexcept;
    [[nodiscard]] SongFilter::Memory remember() const noexcept { return filter.remember(); }
    [[nodiscard]] bool ready() const noexcept { return prepared; }
    void setContext (const Context& c) noexcept;
    /** What is heard in a backing track, nullptr when there is none; it must live as long as it is set. rate: input samples a second. */
    void setBacking (const BackingHarmony* harmony, double rate) noexcept;

    /** The note to play for the stretch going on: when it is unsure, one where a mistake would be small. gain: how much less it is
        expected to cost than `current`, from 0 (the same note) to 1 (surely right, and `current` far off). */
    [[nodiscard]] int decode (const Stretch& now, int current, double& gain) noexcept;

    /** The normal mode: `nearest`, the note the tracker plays, unless another one is so much more likely that a singer in tune
        loses next to nothing by it (kMargin). holding: what was played for this stretch until now, -1 at its start; a note that was
        put in place of the nearest is given up less easily than it is taken. The filter alone answers: a network adds nothing here. */
    [[nodiscard]] int overrule (const Stretch& now, int nearest, int holding) noexcept;

    /** Log probabilities of the kAround notes from round (cents / 100) - kAround / 2 on, -1e4 for notes not allowed. */
    static constexpr int kAround = SongFilter::kWindow;
    void weigh (const Stretch& now, std::array<float, kAround>& logp) noexcept;

    /** The stretch is over, a passing one too. */
    void learn (const Stretch& s) noexcept;

    /** With no key set what is learned from a stretch is a lot of work for a small audio block. Patient, learn() leaves it to work(), which does one piece of some
        tens of microseconds every time it is called, the network last; until then the answers are those of before. */
    void setPatient (bool shouldWait) noexcept;
    void work() noexcept;
    /** A stretch begins so long after the last one, before anything is asked of it: the network can think of it. */
    void begins (double gap) noexcept
    {
        began = true;
        gapNow = gap;
    }
    /** Not everything has been understood. */
    [[nodiscard]] bool pondering() const noexcept { return filter.busy() || (patient && began && thinks() && ! (arrived && gapNow == arrivedAfter)); }
    /** Everything was understood since this was last asked: the question may have another answer now. */
    [[nodiscard]] bool hasNews() noexcept { return std::exchange (understood, false); }

    /** What learn() and decode() were last told (to compare with what the network was trained on). */
    [[nodiscard]] const Stretch& lastStretch() const noexcept { return last; }
    [[nodiscard]] const Stretch& lastLook() const noexcept { return look; }
    [[nodiscard]] const SongFilter& getFilter() const noexcept { return filter; }

private:
    [[nodiscard]] float above (double cents) const noexcept { return (float) (cents * 0.01 - origin); }

    // Of the filter alone, with a key set and with none (ML/zt_ml/calibrate.py): IntentModel::guard, and how many times more likely, as a
    // logarithm, another note than the nearest must be in the normal mode.
    static constexpr std::array<float, 2> kGuard { 0.0f, 0.0f }, kMargin { 3.5f, 3.25f };
    void arrive (double gap) noexcept;
    static constexpr float kGross = 0.5f; // how much more than another a mistake of over two semitones costs
    struct Reading
    {
        int note = 0;      // the one with the least expected cost
        float gain = 0.0f; // how much less it costs than the note it is compared with, as a share of the largest cost
        float odds = 0.0f; // log of how much more likely it is
    };
    [[nodiscard]] Reading read (const Stretch& now, int other) noexcept;
    /** The network answers: in Rescue, on songs like those it was made for, with a key set or with none and no backing track. */
    [[nodiscard]] bool thinks() const noexcept { return context.rescue && ! filter.hearing() && deep[(context.mask & 0x0FFF) == 0x0FFF ? 1 : 0]; }

    /** What sounded under `s`, for the filter: false when nothing did. */
    [[nodiscard]] bool chordOf (const Stretch& s, SongFilter::Chroma& ln) const noexcept;
    void listen() noexcept; // the key heard in the track -> filter

    SongFilter filter;
    IntentNet net;
    const BackingHarmony* backing = nullptr;
    double inputRate = 48000.0;
    std::array<bool, 2> deep { false, false };
    std::array<float, 2> guard = kGuard;
    bool arrived = false;     // the network knows of the stretch going on, which began this long after the one before:
    double arrivedAfter = -1.0;
    bool patient = false, understood = false;
    bool began = false;       // a stretch is going on, and began so long after the last one:
    double gapNow = 0.0;
    Context context;
    int origin = 24; // the note (MIDI) pitches are counted from: a tonic
    bool prepared = false;
    Stretch last, look;
};
} // namespace zygote::tune
