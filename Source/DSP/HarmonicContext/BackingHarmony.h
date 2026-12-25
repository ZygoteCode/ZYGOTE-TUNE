#pragma once

#include "DSP/HarmonicContext/BackingListener.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** What a backing track says of the notes of a melody over it (docs/MATHEMATICAL_MODEL.md 4.4): in which key it is, from everything heard so
    far, and which notes agree with what sounds under a moment of the singing. The numbers were learned on the accompaniments of about 2,900
    public-domain songs (ML/zt_ml/backing.py). No allocation after prepare(). */
class BackingHarmony
{
public:
    static constexpr int kKeys = 24;
    using Chroma = std::array<float, 12>;
    using Keys = std::array<float, kKeys>;

    void prepare (double hopSeconds);
    void reset() noexcept;
    /** Playback starts again, perhaps from another place: the key stays known, what sounded at which moment is forgotten. Of a song that had changed key it is not
        known whether it goes on after the change or from the beginning. */
    void restart() noexcept;
    void push (const BackingFrame& f) noexcept;

    /** What was heard, for the session: as if `seconds` of it had been, in the key the song began in. */
    struct Memory
    {
        std::array<float, 48> mean {};
        float seconds = 0.0f;
    };
    [[nodiscard]] Memory remember() const noexcept;
    void recall (const Memory& m) noexcept;

    /** Something has been heard, at least half a second of it. */
    [[nodiscard]] bool heard() const noexcept { return weight * hop >= 0.5; }
    /** By how many semitones the song has gone up since it was first heard (0 to 11). */
    [[nodiscard]] int moved() const noexcept { return net; }
    /** log P (key | track): major on the twelve roots from C, then minor. */
    [[nodiscard]] const Keys& keys() const noexcept { return key; }
    /** The key with the largest probability, and how large the probability of its seven notes is (a major key and its relative minor). */
    [[nodiscard]] int best() const noexcept { return likely; }
    [[nodiscard]] double sure() const noexcept { return scaleSure; }

    /** What sounded from `begin` to `end` (input samples), as the logarithm of how much more usual every pitch class is in a melody because of it
        (0: no more and no less). `lasted`: seconds of the note heard so far; the longer it is, the more it agrees with the chord. usual: how usual
        the pitch classes are in the key, nullptr for the keys that are likely here. False when nothing sounded. */
    [[nodiscard]] bool agree (double begin, double end, double lasted, const Chroma* usual, Chroma& ln) const noexcept;

    /** The same for a stretch of singing, counted from the tonic when a key is set (keySet), from C when none is. rate: input samples a second. */
    [[nodiscard]] bool under (double begin, double end, double lasted, double rate, bool keySet, int root, bool minor, Chroma& ln) const noexcept;

    /** Pitch classes of a key's scale (natural minor), from C. */
    [[nodiscard]] static std::uint16_t scaleOf (int key) noexcept;

private:
    static constexpr int kFeatures = 48, kRing = 512; // half a minute: longer than any note
    using Features = std::array<double, kFeatures>;   // chroma, bass, major and minor triads
    /** A song may change key: the last seconds then sound like the song so far, moved by some semitones (ML/zt_ml/backing_fit.py, follow). */
    void compare() noexcept;  // old, blocks -> maybe; and when it is sure, old moved
    void conclude() noexcept; // everything heard -> sums, weight, key, likely, scaleSure, usualHere
    [[nodiscard]] static Features turned (const Features& f, int up) noexcept;
    struct Past
    {
        double time = 0.0;
        Chroma chroma {};
        std::array<float, 24> triads {}; // P (triad played), major on the twelve roots and then minor
        bool sounding = false;
    };
    struct Block
    {
        Features sums {};
        double frames = 0.0;
    };
    static constexpr int kBlocks = 20; // of half a second
    double hop = 0.05, keepOne = 1.0, weight = 0.0, scaleSure = 0.0;
    Features sums {};                    // all that was heard, what is long ago counting less
    Block old, going;                    // everything before the last seconds; the block that is not over
    std::vector<Block> blocks;           // the last kBlocks, the oldest first
    int filled = 0, inside = 0, frames = 10; // how many of them; frames in the one going on, and in a whole one
    std::array<double, 12> maybe {};     // P (the key went up by so many semitones among the last seconds), not followed yet
    int net = 0, doubtful = 0;           // moved so far; blocks for which it is not known whether playback went back to before that
    Keys key {};
    Chroma usualHere {};
    int likely = 0;
    std::vector<Past> past;
    long long count = 0;
};
} // namespace zygote::tune
