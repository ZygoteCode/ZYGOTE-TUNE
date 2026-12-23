#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** What can be known exactly of the singer and of the key of a song from the notes sung so far (docs/NEURAL_DESIGN.md section 3;
    the same numbers as ML/zt_ml/filter.py).

    A singer is an offset, an interval factor and a typical error; a key is one of 24. Given both, the notes of a song are
    taken as independent, so how well a state explains the song is a sum over the stretches. With a key set by the user
    there are 609 states; with none (every semitone allowed) 3528, the key being one of the unknowns and the offset within
    half a semitone: a song sung a semitone lower is the same song in another key. 32 states drawn at even steps of the
    cumulative posterior stand for all of them in look().

    Pitches are semitones above a tonic (from C when no key is set). Nothing allocates after prepare(). */
class SongFilter
{
public:
    static constexpr int kReach = 8, kWindow = 2 * kReach + 1, kKeys = 24, kDrawn = 32, kFacts = 6;

    void prepare();
    /** Forgets the singer and the song. */
    void reset() noexcept;
    /** mask: allowed pitch classes from the tonic, all twelve when nobody set a key. Another key keeps what is known of the
        singer; from a key to none or back everything starts again. */
    void setKey (std::uint16_t mask, bool minor) noexcept;
    /** Pitches will be counted from another note: `semitones` is what has to be added to those told so far. */
    void move (float semitones) noexcept { pivot += semitones; }

    /** A stretch is over: mean pitch, length, and how much of it rested (seconds). */
    void learn (float pitch, float seconds, float steady) noexcept;

    /** For the notes from round (pitch) - kReach on: likelihood = log p (pitch | note); posterior = log p (note, pitch) before any
        melody, not normalised, notes outside the key at -20 or less. over: the stretch is over; otherwise `seconds` were heard
        so far and its pitch is still settling. */
    void look (float pitch, float seconds, bool over, std::array<float, kWindow>& likelihood, std::array<float, kWindow>& posterior) const noexcept;

    /** P (key): major on the twelve roots, then minor. All on the user's key when one is set. */
    [[nodiscard]] const std::array<float, kKeys>& keys() const noexcept { return key; }
    /** Offset, interval factor - 1, log error (semitones): what is believed, then how unsure it is. */
    [[nodiscard]] const std::array<float, kFacts>& singer() const noexcept { return facts; }
    /** A stretch that rested was heard: the offset has a place to be counted from. */
    [[nodiscard]] bool begun() const noexcept { return started; }

private:
    struct State
    {
        float offset = 0.0f, factor = 1.0f, error = 0.0f;
        int key = 0;
    };
    void draw() noexcept; // posterior -> key, facts, drawn

    static constexpr int kFactors = 7, kErrors = 3, kFine = 7;
    static constexpr int kSet = (4 * kFine + 1) * kFactors * kErrors, kFree = kFine * kFactors * kErrors;
    std::vector<float> offset[2], factor[2], error[2], prior[2]; // [0] a key is set, [1] none: the singers of one key, prior of all states
    std::vector<double> sum, post; // logarithms of hundreds of notes: 32 bits are not enough to compare them
    std::vector<float> fit, one;
    std::array<std::array<float, 12>, kKeys> degrees {};
    std::array<float, 12> profile {};
    std::array<State, kDrawn> drawn {};
    std::array<float, kKeys> key {};
    std::array<float, kFacts> facts {};
    std::uint16_t allowed = 0x0AB5;
    bool minorKey = false, free = false, started = false;
    float pivot = 0.0f;
};
} // namespace zygote::tune
