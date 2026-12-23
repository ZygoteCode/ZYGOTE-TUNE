#pragma once

#include "DSP/PitchCorrection/MelodyTables.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** What can be known exactly of the singer and of the key of a song from the notes sung so far (docs/NEURAL_DESIGN.md section 3;
    the same numbers as ML/zt_ml/filter.py).

    A singer is an offset, an interval factor and a typical error; a song has one of 24 keys and is of one of two kinds (songs,
    triads). Given these, the notes are taken as independent, so how well a state explains the song is a sum over the
    stretches. With a key set by the user there are 2 x 609 states; with none (every semitone allowed) 2 x 3528, the key
    being one of the unknowns and the offset within half a semitone: a song sung a semitone lower is the same song in
    another key. In look(), with a key 32 states drawn at even steps of the cumulative posterior stand for all of them; with
    none every singer is weighed, with the notes expected of them in all keys together. What is believed before a note is sung
    depends on what the user said of the singer (setBoldness).

    Pitches are semitones above a tonic (from C when no key is set). Nothing allocates after prepare(), but readTake(). */
class SongFilter
{
public:
    static constexpr int kReach = 8, kWindow = 2 * kReach + 1, kKeys = 24, kDrawn = 32, kFacts = 6;
    using Window = std::array<float, kWindow>; // the notes from round (pitch) - kReach on

    void prepare();
    /** Forgets the singer and the song. */
    void reset() noexcept;
    /** mask: allowed pitch classes from the tonic, all twelve when nobody set a key. Another key keeps what is known of the
        singer; from a key to none or back everything starts again. */
    void setKey (std::uint16_t mask, bool minor) noexcept;
    /** How far off key the singer is said to be, 0 (nothing is said: anybody) to 1 (surely one of those who need Rescue). */
    void setBoldness (float amount) noexcept;
    [[nodiscard]] float boldness() const noexcept { return bold; }
    /** Pitches will be counted from another note: `semitones` is what has to be added to those told so far. */
    void move (float semitones) noexcept { pivot += semitones; }

    /** A stretch is over: mean pitch, length, and how much of it rested (seconds). */
    void learn (float pitch, float seconds, float steady) noexcept;

    /** likelihood = log p (pitch | note); belief = log p (note, pitch) before any melody, not normalised, -20 or less outside the key.
        over: the stretch is over; otherwise `seconds` were heard so far and its pitch is still settling. */
    void look (float pitch, float seconds, bool over, Window& likelihood, Window& belief) const noexcept;

    /** belief as in look(), of a singer nobody has heard yet. */
    void lookFresh (float pitch, float seconds, Window& belief) const noexcept;

    /** P (key): major on the twelve roots, then minor. All on the user's key when one is set. */
    [[nodiscard]] const std::array<float, kKeys>& keys() const noexcept { return key; }
    /** P (kind of melody). */
    [[nodiscard]] const std::array<float, kMelodyKinds>& kinds() const noexcept { return kind; }
    /** Offset, interval factor - 1, log error (semitones): what is believed, then how unsure it is. */
    [[nodiscard]] const std::array<float, kFacts>& singer() const noexcept { return facts; }
    /** How sure it is that this singer sings in tune, 0 to 1. */
    [[nodiscard]] float calm() const noexcept { return inTune; }

    struct Heard
    {
        float pitch = 0.0f, seconds = 0.0f, steady = 0.0f;
    };
    struct Reading
    {
        Window likelihood {}, belief {};
        std::array<float, kKeys> keys {};
        std::array<float, kMelodyKinds> kinds {};
        std::array<float, kFacts> singer {};
        float calm = 0.0f;
    };
    /** A whole take, every stretch read from all the others, before and after it. Forgets what was learned. Allocates. */
    [[nodiscard]] std::vector<Reading> readTake (const std::vector<Heard>& take);

private:
    static constexpr int kFactors = 7, kErrors = 3, kFine = 7;
    static constexpr int kSet = (4 * kFine + 1) * kFactors * kErrors, kFree = kFine * kFactors * kErrors, kSome = kFree > kDrawn ? kFree : kDrawn;
    /** The singers that stand for all states when a note is weighed. */
    struct Some
    {
        int count = 0;
        std::array<float, kSome> offset {}, factor {}, error {};
        std::array<std::array<float, kSome>, 12> notes {}; // P (this singer, that note of the octave)
        std::array<float, 12> note {};                     // P (that note of the octave)
    };
    [[nodiscard]] int singers() const noexcept { return free ? kFree : kSet; }
    [[nodiscard]] int melodies() const noexcept { return free ? kMelodyKinds * kKeys : kMelodyKinds; }
    /** How well every state explains a stretch (log, times how much the stretch counts), added to `sum`. */
    void explain (const Heard& h) noexcept;
    void forget() noexcept;
    void expectSinger() noexcept; // what is believed before a note is sung -> prior, fresh
    void draw() noexcept;         // posterior -> key, kind, facts, drawn
    void draw (const double* evidence, Some& some) noexcept;
    void weigh (const Some& some, float centre, float pitch, float length, float blur, Window& likelihood, Window& belief) const noexcept;

    std::vector<float> offset[2], factor[2], error[2]; // the singers: [0] when a key is set, [1] when none is
    std::vector<double> crowd[2][2];                   // how usual each is: among anybody, among those who need Rescue
    std::vector<double> sum, post, each;               // logarithms of hundreds of notes: 32 bits are not enough to compare them
    std::vector<double> prior;                         // log, for the key and the boldness that are set
    std::vector<float> fit, one;
    std::array<std::array<float, 12>, kMelodyKinds * kKeys> profile {}; // P (note of the octave) for every melody there may be: kind, then key
    std::array<float, kMelodyKinds * kKeys> usual {};                   // and its log prior
    Some drawn, fresh;
    std::array<float, kKeys> key {};
    std::array<float, kMelodyKinds> kind {};
    std::array<float, kFacts> facts {};
    std::uint16_t allowed = 0x0AB5;
    bool minorKey = false, free = false, started = false;
    float pivot = 0.0f, inTune = 0.0f, bold = 0.6f;
};
} // namespace zygote::tune
