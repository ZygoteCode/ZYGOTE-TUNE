#pragma once

#include "DSP/PitchCorrection/MelodyTables.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** What can be known exactly of the singer and of the key of a song from the notes sung so far (docs/NEURAL_DESIGN.md section 3;
    the same numbers as ML/zt_ml/filter.py).

    A singer is an offset, an interval factor and a typical error; a song has one of 24 keys and is of one of two kinds (songs,
    triads). Given these a note depends on the last one that rested and on nothing else, and what that one was is judged from
    its own pitch, so how well a state explains the song is a sum over the stretches. With a key set by the user there are
    2 x 609 states; with none (every semitone allowed) 2 x 3528, the key being one of the unknowns and the offset within
    half a semitone: a song sung a semitone lower is the same song in another key. Then the offset is only known on a circle:
    55 cents flat is as well 45 sharp in the next key. Under 25 cents, and as long as little is known of the singer, the nearest
    name of a note is the right one; beyond, the side from which the singer got there is kept, up to 75 cents, so that the song
    keeps one name for every note; once the key is known the song keeps the key, wherever the singer goes.

    The reference of a singer moves: people who sing alone drift by a semitone in a song. The notes are read by a singer whose offset walks
    from stretch to stretch. The key is found by one who stands still: walking, he would explain any key.

    Songs repeat themselves: wherever the last six notes that rested went the same way before, in pitch and rhythm, what came
    there is expected again.

    A backing track says more (hear): with no key set, P (key | track) decides by how many semitones the names of the notes move, from two
    down to two up, and what sounds under every note says whether it agrees; no key is taken for granted. With a key set only
    the second.

    When a note is judged, with a key 32 states drawn at even steps of the cumulative posterior stand for all of them; with
    none every singer is weighed, with the notes expected of them in all keys together. What is believed before a note is sung
    depends on what the user said of the singer (setBoldness).

    Pitches are semitones above a tonic (from C when no key is set). Nothing allocates after prepare(), but readTake(). */
class SongFilter
{
public:
    static constexpr int kReach = 8, kWindow = 2 * kReach + 1, kKeys = 24, kDrawn = 32, kFacts = 6, kRows = 72;
    using Window = std::array<float, kWindow>; // the notes from round (pitch) - kReach on
    using Rows = std::array<float, kRows>;     // six octaves from the lowest tonic
    using Chroma = std::array<float, 12>;      // log of how much more usual every pitch class is because of what sounds, from the same C or tonic

    void prepare();
    /** Forgets the singer and the song. */
    void reset() noexcept;
    /** mask: allowed pitch classes from the tonic, all twelve when nobody set a key. Another key keeps what is known of the
        singer; from a key to none or back everything starts again. */
    void setKey (std::uint16_t mask, bool minor) noexcept;
    /** How far off key the singer is said to be, 0 (nothing is said: anybody) to 1 (surely one of those who need Rescue). */
    void setBoldness (float amount) noexcept;
    [[nodiscard]] float boldness() const noexcept { return bold; }
    /** What a backing track says of the key: log P (key | track), nullptr when there is none. Only counts when nobody set a key. */
    void hear (const std::array<float, kKeys>* track) noexcept;
    [[nodiscard]] bool hearing() const noexcept { return listening; }
    /** Pitches will be counted from another note: `semitones` is what has to be added to those told so far. A key follows (setKey). */
    void move (int semitones) noexcept;

    /** A stretch is over: mean pitch, length, and how much of it rested (seconds). chord: what sounded under it. */
    void learn (float pitch, float seconds, float steady, const Chroma* chord = nullptr) noexcept;

    /** likelihood = log p (pitch | note); belief = log p (note, pitch), not normalised, -20 or less outside the key. over: the
        stretch is over; otherwise `seconds` were heard so far and its pitch is still settling. chord: what sounds under it. */
    void look (float pitch, float seconds, bool over, Window& likelihood, Window& belief, const Chroma* chord = nullptr) const noexcept;

    /** belief as in look(), of a singer nobody has heard yet. */
    void lookFresh (float pitch, float seconds, Window& belief) const noexcept;

    /** P (note) for what comes next, whoever sings and whatever the key. */
    [[nodiscard]] const Rows& expected() const noexcept { return coming; }

    /** P (key): major on the twelve roots, then minor. All on the user's key when one is set. */
    [[nodiscard]] const std::array<float, kKeys>& keys() const noexcept { return key; }
    /** P (kind of melody). */
    [[nodiscard]] const std::array<float, kMelodyKinds>& kinds() const noexcept { return kind; }
    /** Offset, interval factor - 1, log error (semitones): what is believed, then how unsure it is. */
    [[nodiscard]] const std::array<float, kFacts>& singer() const noexcept { return facts; }
    /** Seconds of singing what is said of the singer comes from, those of a memory too. */
    [[nodiscard]] double sungSeconds() const noexcept { return std::max ((double) kept.seconds, sangFor); }
    /** How sure it is that this singer sings in tune, 0 to 1. */
    [[nodiscard]] float calm() const noexcept { return inTune; }

    /** What is worth keeping when the song is over, to begin with the next time: how the singer is on the whole, and the key that was found. */
    struct Memory
    {
        std::array<float, 29> offset {}; // P (offset), sevenths of a semitone from -2 to 2
        std::array<float, 21> habit {};  // P (interval factor, error)
        std::array<float, kKeys> key {}; // P (key), with no key set
        float seconds = 0.0f;            // of singing it comes from: 0 for nothing
        bool keyFound = false;           // `key` says something
    };
    [[nodiscard]] Memory remember() const noexcept;
    /** The song begins (again), sung by somebody who may be known: reset() with a memory. One of less than five seconds says nothing. */
    void begin (const Memory& m) noexcept;

    struct Heard
    {
        float pitch = 0.0f, seconds = 0.0f, steady = 0.0f;
        bool chorded = false; // something sounded under it:
        Chroma chord {};
    };
    struct Reading
    {
        Window likelihood {}, belief {};
        Rows expected {};
        std::array<float, kKeys> keys {};
        std::array<float, kMelodyKinds> kinds {};
        std::array<float, kFacts> singer {};
        float calm = 0.0f;
    };
    /** A whole take, every stretch read from all the others, before and after it. Forgets what was learned. Allocates. */
    [[nodiscard]] std::vector<Reading> readTake (const std::vector<Heard>& take);

private:
    static constexpr int kTurns = 5; // names of the notes a backing track chooses from: two semitones lower to two higher
    static constexpr int kFactors = 7, kErrors = 3, kFine = 7, kLevel = kFactors * kErrors, kFar = 27, kAhead = kWindow + kFar - 1;
    static constexpr int kSet = (4 * kFine + 1) * kLevel, kFree = kFine * kLevel, kMelodies = kMelodyKinds * kKeys;
    [[nodiscard]] static constexpr int padded (int n) noexcept { return (n + 7) / 8 * 8; } // for the vector kernels
    static constexpr int kSome = kTurns * ((kFree + 7) / 8 * 8); // with a backing track every singer is weighed at every turn

    /** So many rows of a number for every singer; on the heap, from prepare() on. */
    template <int rows>
    struct Table
    {
        std::vector<float> data;
        void prepare() { data.assign ((std::size_t) (rows * kSome), 0.0f); }
        void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }
        [[nodiscard]] float* operator[] (std::size_t row) noexcept { return data.data() + row * (std::size_t) kSome; }
        [[nodiscard]] const float* operator[] (std::size_t row) const noexcept { return data.data() + row * (std::size_t) kSome; }
    };
    /** The singers that stand for all states when a note is judged, and the notes expected of each. */
    struct Some
    {
        int count = 0, lowest = 0; // lowest: the first note of `ahead`
        bool linked = false;       // there was a note before
        std::vector<float> offset, factor, error;
        Table<12> usual;     // P (this singer, that note of the octave)
        Table<kAhead> ahead; // P (this singer, that note), one step on from the last one
        std::array<float, 12> usualAll {};                     // and all singers together
        std::array<float, kAhead> aheadAll {};
    };
    /** The last stretch that rested: how near every singer would have put the notes around it, and all together for every state. */
    struct Note
    {
        bool known = false;
        int middle = 0;
        float pitch = 0.0f;
        std::vector<float> near, whole;
    };
    /** A note that was sung: what was believed of it, on the notes from `lowest` on, and the logarithm of its length. */
    struct Sung
    {
        Window q {};
        int lowest = 0;
        float length = 0.0f;
    };
    static constexpr int kPast = 512, kContext = 6;
    [[nodiscard]] int singers() const noexcept { return free ? kFree : kSet; }
    [[nodiscard]] int melodies() const noexcept { return free ? kMelodies : kMelodyKinds; }
    /** Notes on either side of a pitch that matter for a step: with no key set the offset is within half a semitone. */
    [[nodiscard]] int reach() const noexcept { return free ? 5 : kReach; }
    void put (float pitch, float seconds) noexcept;                       // -> near, fit
    void gather (const std::vector<float>& from, int middle, std::vector<float>& to) const noexcept; // notes -> melodies
    void explain (const Heard& h, bool linked, double scale) noexcept;    // log of how well every state explains it, times how much it counts, added to `sum`
    void keep (float pitch) noexcept;                                     // near, fit -> last
    void forget() noexcept;
    void beginAs (const Memory& m) noexcept;                              // m -> walks, sum, anchor
    void noteSinger() noexcept;                                           // post -> how they are on the whole
    void blend (const Heard& h) noexcept;                                 // near, fit: what sounds under a note makes it more usual or less
    [[nodiscard]] bool byTrack() const noexcept { return free && listening; }
    void sayRaw() noexcept;                                               // post -> said
    /** log of how much more usual than others the notes sung in this stretch are over what sounds, for every turn. */
    void witness (const Heard& h, std::array<double, kTurns>& says) noexcept;
    void turnAll (const std::array<double, kTurns>& evidence) noexcept;   // post, the track -> how, mass
    void describeTurned() noexcept;                                       // how, mass -> key, facts, inTune
    void chooseTurned (Some& some, bool linked) noexcept;                 // how, mass -> some
    void expectSinger() noexcept;                                         // what is believed before a note is sung -> prior, fresh
    void hearOn (std::vector<double>& q) noexcept;                        // P (state) with what the last stretch says: `verdict`
    void move (std::vector<double>& q, double renew, bool back) noexcept; // P (state), one stretch on, or back
    void readBy (const std::vector<double>& q) noexcept;                  // q -> post, each
    void nameByOffset() noexcept;                                         // post -> byName
    void nameKeys (double at, std::array<float, kKeys>& named) const noexcept; // byName -> P (key) when the notes are named by this offset
    void findKey() noexcept;                                              // byName, circle, turned -> anchor, turnsNow, foundKey
    void believe (const double* evidence) noexcept;                       // -> post, each
    void follow() noexcept;                                               // each -> circle, known: the offset, with no key set
    void keepSide() noexcept;                                             // circle, known -> side, turned
    void describe() noexcept;                                             // with a key set: post -> key, kind, facts, inTune
    void choose (Some& some, bool linked) noexcept;                       // and -> some
    void draw() noexcept;
    void expectNext() noexcept;                                           // drawn -> coming, before any memory
    void recall() noexcept;                                               // and where the song went the same way before
    /** Mixes what came there into `coming`. found: how alike all those places are, together. */
    void remember (Rows& again, float found) noexcept;
    [[nodiscard]] Sung sung (const Heard& h, const Window& belief) const noexcept;
    [[nodiscard]] static float alike (const Sung& a, const Sung& b) noexcept;
    /** belief: without the memory of phrases. */
    void judge (const Some& some, float centre, float pitch, float length, float blur, Window& likelihood, Window& belief) const noexcept;

    std::vector<float> offset[2], factor[2], error[2], root[2]; // the singers: [0] when a key is set, [1] when none is; root of the factor
    std::vector<double> crowd[2][2];                            // how usual each is: among anybody, among those who need Rescue
    std::vector<double> verdict;                                // what the last stretch says of every state
    std::vector<double> walks, onward, anybody;                 // P (state) of the singer who walks; a copy; before anything was sung
    std::array<double, 4> strides {};                              // P (so many sevenths of a semitone from one stretch to the next)
    std::array<std::array<float, kFine>, kKeys> byName {};      // with no key set: P (first name of the key, offset)
    std::array<float, kKeys> anchor {}, foundKey {};            // the key as the notes were named last; its logarithm now
    std::array<double, 29> often {};                            // P (offset) on the whole: sums over the stretches
    std::array<double, 21> usually_ {};                         // P (factor, error)
    double noted = 0.0, sangFor = 0.0;                          // their weight, and the seconds of singing
    Memory kept;                                                // who the song began with
    std::vector<double> known_;                                 // log of how much likelier than for anybody every state was before the song, for a singer who is remembered
    std::vector<double> sum, post, each;                        // logarithms of hundreds of notes: 32 bits are not enough to compare them
    std::vector<double> prior;                                  // log, for the key and the boldness that are set
    std::vector<float> near, fit, pair, one, share, table;
    Note last;
    std::array<std::array<float, 12>, kMelodies> profile {};                   // P (note of the octave) for every melody there may be: kind, then key
    std::array<std::array<std::array<float, kFar>, 12>, kMelodies> joint {};   // P (note, step to the next one)
    std::array<float, kMelodies> usual {};                                     // log prior of the melodies
    int turnsNow = 0;                                                          // times the singer went round the circle since the key was found
    double circle = 0.0, known = 0.0;                                          // the offset within half a semitone, and how well it is known (0 to 1)
    double side = 0.0, turned = 0.0;                                           // the side it is on, 0 near the middle; the offset as it is named
    bool listening = false;                                                    // a backing track is heard:
    std::array<float, kKeys> track {};                                         // log P (key | track)
    std::array<double, kTurns> agreed {};                                      // how well what was sung agreed with it so far, if the names move so
    std::array<std::vector<double>, kTurns> offKey[2];                         // how usual an offset of so many semitones more is, for every singer: in both crowds
    std::array<std::vector<float>, kTurns> common, mass;                       // the same with the boldness set, and of all offsets with the same fraction; P (turn, singer)
    std::array<std::array<float, kMelodies>, kTurns> how {};                   // what the track makes of every melody, by turn
    std::vector<float> said;                                                   // P (singer, note of the octave) by its first name
    Some drawn, fresh;
    std::vector<Sung> past;     // ring of the notes that rested
    std::vector<float> compare; // how alike the last kContext of them and all those before are, rings of rings
    long long sungNotes = 0;    // how many there were
    Rows coming {};             // P (note) for what comes next
    std::array<float, kKeys> key {};
    std::array<float, kMelodyKinds> kind {};
    std::array<float, kFacts> facts {};
    std::uint16_t allowed = 0x0AB5;
    bool minorKey = false, free = false, started = false;
    float pivot = 0.0f, inTune = 0.0f, bold = 0.6f;
};
} // namespace zygote::tune
