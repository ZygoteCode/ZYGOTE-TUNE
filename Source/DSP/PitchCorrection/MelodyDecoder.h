#pragma once

#include "DSP/PitchCorrection/NoteTracker.h"

#include <array>
#include <cstdint>

namespace zygote::tune
{
/** Which note a singer who is far off key MEANT (docs/MATHEMATICAL_MODEL.md section 5.12).

    Poor-pitch singers mostly hear well and produce badly: some sing everything too high or too low, many
    squeeze the intervals, some miss every note by a different amount, and their inner reference moves slowly
    from note to note (Berkowska & Dalla Bella 2013; Mauch, Frieler & Dixon 2014). The decoder keeps a joint
    posterior over the singer's offset, interval squeeze and precision, learned note by note, and reads every
    new note through it, with the tonal weight of the notes in the key (Krumhansl & Kessler 1982) and of the
    current chord as prior: a precise singer with an offset is moved as a whole, an erratic one leans on the
    key. No machine learning, no allocation; the posterior starts at "no error" and forgets slowly. */
class MelodyDecoder
{
public:
    struct Settings
    {
        double amount = 0.6;  // 0..1: how far off key the singer is expected to be
        bool tonal = true;    // the notes have a key: its degrees weigh differently
        double learn = 1.0;   // 0..1: how far the singer's offset and squeeze are believed
        bool thorough = false; // no shortcuts: unlikely singers are followed too (IntentDecoder; the network was trained so)
    };

    void reset() noexcept;

    /** Notes that can be meant, their key (root, minor) and the pitch classes of the current chord (0 = none). */
    void setContext (const NoteTracker::NoteSet& allowed, int keyRoot, bool minorKey, std::uint16_t chord) noexcept;
    void setSettings (const Settings& s) noexcept
    {
        settings = s;
        if (pivotWeight <= 0.0) // nothing learned yet: start from what these settings expect
            resetBelief();
    }

    /** Most likely note meant by a stretch whose pitch is `cents` on average (note grid). ratio: how much more
        likely it is than `current` (1 when it is the same note). */
    [[nodiscard]] int decode (double cents, int current, double& ratio) const noexcept;

    /** A sung pitch with the singer's habits taken out. */
    [[nodiscard]] double straighten (double cents) const noexcept;

    /** The stretch is over: learn from it. Long notes teach more, up to a point. */
    void learn (double cents, double seconds) noexcept;

    /** What has been learned: mean offset in cents (sharp > 0), interval factor (1 = right, < 1 squeezed) and
        typical error of a note in cents. */
    [[nodiscard]] double getOffset() const noexcept { return offsetMean; }
    [[nodiscard]] double getSqueeze() const noexcept { return 1.0 / stretchMean; }
    [[nodiscard]] double getError() const noexcept { return errorMean; }

    // For IntentDecoder, which weighs what this decoder knows with more.
    /** out[r] = log p (cents | note lowest + r) for this singer as believed now, -12 far away; missed: cents from the note
        it most likely was, on average over the notes of the key. */
    void likelihood (double cents, int lowest, std::array<float, 72>& out, double& missed) const noexcept;
    /** Weight of a note in the key and chord, relative to the mean allowed note (0: not allowed). */
    [[nodiscard]] double priorOf (int note) const noexcept { return note >= 0 && note < NoteTracker::kNotes ? prior[(std::size_t) note] : 0.0; }
    [[nodiscard]] bool isAllowed (int note) const noexcept { return notes.test ((std::size_t) note); }
    [[nodiscard]] double getPivot() const noexcept { return pivot; }
    [[nodiscard]] bool hasLearned() const noexcept { return pivotWeight > 0.0; }

private:
    static constexpr int kOffsets = 21;    // -200 .. 200 cents in steps of 20
    static constexpr int kStretches = 4;   // 1, 1.15, 1.3, 1.45
    static constexpr int kErrors = 4;      // 18, 32, 58, 100 cents
    using Belief = std::array<std::array<std::array<double, kOffsets>, kErrors>, kStretches>;

    /** Likelihood of every state for a pitch, per note: calls add (stretch, error, offset, note, density). */
    template <typename Add>
    void visit (double cents, Add&& add) const noexcept;
    void resetBelief() noexcept;
    void summarise() noexcept;

    Settings settings;
    Belief belief {};
    std::array<double, NoteTracker::kNotes> prior {};
    NoteTracker::NoteSet notes;
    int root = 0;
    bool minor = false;
    std::uint16_t chordNotes = 0;
    double priorPull = -1.0;
    [[nodiscard]] double keyPull() const noexcept;
    double pivot = 0.0, pivotWeight = 0.0; // mean pitch of the singer, the point the intervals stretch around
    double offsetMean = 0.0, stretchMean = 1.0, errorMean = 30.0;
};
} // namespace zygote::tune
