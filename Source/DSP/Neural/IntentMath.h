#pragma once

#include "DSP/Neural/IntentNet.h"

#include <array>
#include <vector>

namespace zygote::tune::intent
{
/** The pieces of a round (ML/zt_ml/intent.py), shared by the network that runs live (IntentNet) and by the one that reads a
    whole take (TakeReader). Internal. */
using M = IntentModel;
using Rows = std::array<float, M::kRows>;
using Sums = std::array<std::array<float, 6>, 2>; // of weighted least squares: over the song, and lately

inline constexpr float kNever = -1.0e4f;
inline constexpr int kEdge = 2 * M::kReach, kLine = M::kRows + 2 * kEdge;
inline constexpr std::array<float, 2> kMemories { 0.99f, 0.88f };
inline constexpr float kKeyMemory = 0.99f, kRunMemory = 0.985f;

struct Habits
{
    std::array<float, 2> centre {}, offset {}, factor {}, error {}, weight {};
};

/** What a round has decided for one place of the song. */
struct Place
{
    Habits habits;
    std::array<std::array<float, 12>, M::kKeys> degrees {}; // P (note of the octave | key) for the kind of melody it seems to be here
    std::array<float, M::kKeys> key {};
    std::array<float, 12> root {};
    std::array<float, M::kHead> out {};
    std::array<float, M::kPoint> ask {}, point {};
    std::array<float, kLine> known {}; // everything but the pitch, on all rows, kNever outside the key
};

/** The key the user set. */
struct Scale
{
    std::array<bool, 12> allowed {};
    std::array<float, 12> mask {};
    int state = 0; // 0 a major key, 1 a minor one, 2 none
    Scale() = default;
    Scale (std::uint16_t pitchClasses, bool minor) noexcept;
};

[[nodiscard]] int pitchClass (int n) noexcept;
[[nodiscard]] float sigmoid (float v) noexcept;
[[nodiscard]] float logSeconds (float s) noexcept;
[[nodiscard]] float logSteady (float s) noexcept;
[[nodiscard]] float logGap (float s) noexcept;
void normalise (const std::vector<float>& w, const float* x, float* y, int d) noexcept;

/** What the network reads of a stretch. step: from the one before (0 for the first); place: its distance from the usual pitch. */
void readStretch (const Scale& s, float pitch, float step, float seconds, float steady, float place, bool first, std::array<float, M::kRead>& in) noexcept;

/** Rotary position embedding of one place, in place. v: heads x size. */
void turn (float* v, int heads, int size, long long position) noexcept;

/** x += the second half of a transformer block. a, b, c: d, d and 2 d values to work in. */
void think (const IntentModel::Round& r, int d, float* x, float* a, float* b, float* c) noexcept;

/** M: habits in closed form, and as the network reads them. pitch: of the stretch before (live), or of this one (studio). */
void learnHabits (const Sums& sums, const IntentModel& net, float pitch, Habits& h, std::array<float, M::kHabits>& told) noexcept;
/** What a stretch adds to those sums. q: belief on the notes from `lowest` on. */
void addHabits (const IntentModel::Window& q, int lowest, float pitch, float seconds, float real, std::array<float, 6>& one) noexcept;

/** G: is it a note, or a piece of the way to the next one? */
[[nodiscard]] float realNote (const IntentModel& net, const std::array<float, 6>& times, const std::array<float, M::kBelief>& belief) noexcept;

/** The degrees of every key, for the kinds of melody the filter believes in. */
void setDegrees (const std::array<float, M::kKinds>& kinds, Place& p) noexcept;
/** What the network reads of the filter: the singer, whether a key was set, the kind of melody, what the user said of the singer. */
void readFilter (const std::array<float, 6>& singer, const std::array<float, M::kKinds>& kinds, int state, float bold, std::array<float, M::kExact>& in) noexcept;
/** K: how much every key gains from a stretch; and P (key) from all of it. found: the filter's P (key), used when none was set. */
void addKeys (const IntentModel& net, int state, const Place& p, const IntentModel::Window& q, int lowest, float seconds, float real, std::array<float, M::kKeys>& one) noexcept;
void findKey (const IntentModel& net, int state, const std::array<float, M::kKeys>& evidence, const std::array<float, M::kKeys>& found, Place& p) noexcept;

/** P: what is expected here. last, next: what the last real note was, and the next (null when nobody knows); copy: what was believed
    where the song went the same way; ahead: what the filter expects (inside). base: the note intervals are counted from; intervals:
    whether they count. */
void expectNotes (Place& p, const Scale& s, const Rows& last, const Rows* next, const Rows& copy, const Rows& ahead, int base, bool intervals) noexcept;
/** What the filter expects, inside the key, adding up to one. */
void inside (const Scale& s, Rows& p) noexcept;

/** E: log q for the notes around the pitch; returns the log of what they add up to. */
float weigh (const IntentModel& net, const Place& p, float pitch, float seconds, float steady, bool over, const IntentModel::Window& exact, IntentModel::Window& logp) noexcept;

/** The first belief: the filter's, inside the key. */
void firstBelief (const Scale& s, int lowest, const IntentModel::Window& filter, IntentModel::Window& q) noexcept;
/** The belief of a round, and what the next one is told of it. */
void handOn (const IntentModel::Window& logq, int lowest, float pitch, float surprise, const std::array<float, 12>& root, IntentModel::Window& q, std::array<float, M::kBelief>& belief,
             std::array<float, M::kWindow + 12 + M::kBelief>& told) noexcept;
} // namespace zygote::tune::intent
