#include "DSP/PitchCorrection/SongFilter.h"

#include "DSP/Core/SimdKernels.h"
#include "DSP/PitchCorrection/SongKernels.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace zygote::tune
{
namespace
{
    // The same as in ML/zt_ml/filter.py, where they were chosen (on tunes that are in no exam) and are explained.
    constexpr float kFactor[] { 0.64f, 0.70f, 0.76f, 0.82f, 0.88f, 0.94f, 1.0f }, kError[] { 0.11f, 0.28f, 0.65f };
    /** How usual every singer is among anybody, and among those who need Rescue. Offsets: share, centre, spread. */
    struct Crowd
    {
        double factor[7], error[3], offset[6][3];
    };
    constexpr Crowd kCrowds[2] {
        { { 0.04, 0.05, 0.06, 0.07, 0.08, 0.12, 0.58 }, { 0.50, 0.32, 0.18 }, { { 0.20, 0.0, 0.14 }, { 0.20, 0.0, 0.50 }, { 0.10, 0.0, 0.90 }, { 0.325, -0.1, 0.12 }, { 0.125, -0.1, 0.40 }, { 0.05, -0.1, 0.90 } } },
        { { 0.07, 0.08, 0.09, 0.10, 0.10, 0.12, 0.44 }, { 0.25, 0.40, 0.35 }, { { 0.35, 0.0, 0.25 }, { 0.40, 0.0, 0.55 }, { 0.25, 0.0, 0.95 }, { 0.0, 0.0, 1.0 }, { 0.0, 0.0, 1.0 }, { 0.0, 0.0, 1.0 } } }
    };
    constexpr double kMemory = 0.993;
    constexpr double kWalk = 0.07, kAnew[] { 0.01, 0.002 }; // semitones from stretch to stretch; how likely somebody else might as well sing from here on: live, in a take
    // With no key set: how likely the reference is somewhere else from here on, in the same key, and how likely the key is another: live, in a take; how many
    // times likelier other names of the notes must be to take the place of those they have.
    constexpr double kMoves[] { 0.01, 0.002 }, kElse[] { 0.0001, 0.00005 }, kKeep = 4.0;
    constexpr double kSteadier[] { 0.1, 1.0, 1.0 };         // kMoves times this, by how much the singer errs: who sings precisely does not lose the key
    constexpr double kSlow = 0.04;                          // ... and drifts slowly: kWalk for them, with no key set
    // How likely the song changes key here, the singer staying where they are; and by how many semitones up songs do (0 to 11).
    constexpr double kChanges[] { 0.002, 0.0007 };
    constexpr float kUp[12] { 0.0f, 0.36f, 0.32f, 0.08f, 0.03f, 0.05f, 0.0f, 0.03f, 0.0f, 0.04f, 0.05f, 0.04f };
    // How much it counts, for the names, that so large a distance from the key is unusual: when nobody said anything of the singer, and from this
    // Rescue Amount on, when they may be anywhere.
    constexpr double kLeash[] { 1.0, 0.0 }, kLoose = 0.6;
    constexpr double kAfterAll = 0.25, kOften = 0.98, kAsFlat = 0.5; // a singer who is remembered: how likely it is somebody else; see filter.py
    constexpr float kLinked = 0.5f; // how much a note follows from the last one that rested; the rest is how usual it is
    constexpr float kRested = 0.06f, kBeyond = 2.0e-5f;
    constexpr double kRepeated = 0.25; // with a key set, how much a note says when it is the last one again
    // The memory of phrases: what a note that differs still counts; how much of a match new music is worth; how far a memory is trusted at most;
    // how much the lengths of two notes that agree may differ (one sigma of the logarithm).
    constexpr float kTolerant = 0.2f, kNovel = 0.2f, kTrust = 0.9f, kRhythm = 0.35f;
    constexpr float kRest = 0.01f, kFull = 0.15f, kStrange = 0.06f, kFloor = 0.06f, kPeak = 0.3796f;
    constexpr double kAgrees = 0.25;   // how much it counts, for the names of the notes, that they agree with a backing track: stretch after stretch says the same
    constexpr float kNothing = 1.0e-7f; // P under which a singer, or a melody, is left out when a note is judged
    constexpr float kNoSheet = 1.0e-5f; // and the same for a number of semitones between singer and key
    constexpr float kNewKey = 0.15f;   // the key heard in it counts at once when it has changed by so much

    float longer (float seconds) noexcept { return std::pow (std::clamp (seconds, 0.06f, 4.0f) / 0.45f, -0.3f); }
    int pitchClass (int n) noexcept { return ((n % 12) + 12) % 12; }
}

void SongFilter::prepare()
{
    for (int none = 0; none < 2; ++none)
    {
        for (auto* v : { &offset[none], &factor[none], &error[none], &root[none] })
            v->clear();
        for (auto& v : crowd[none])
            v.clear();
        const int count = none ? kFine : 4 * kFine + 1;
        for (int k = 0; k < count; ++k)
        {
            const double o = none ? (k + 0.5) / kFine - 0.5 : (double) (k - 2 * kFine) / kFine;
            for (int s = 0; s < kFactors; ++s)
                for (int e = 0; e < kErrors; ++e)
                {
                    offset[none].push_back ((float) o);
                    factor[none].push_back (kFactor[s]);
                    error[none].push_back (kError[e]);
                    root[none].push_back (std::sqrt (kFactor[s]));
                    for (int who = 0; who < 2; ++who)
                    {
                        // The offset is counted at the first note sung, not at the middle of the song: squeezed intervals move it.
                        double reach = 0.0;
                        for (int way = none ? -3 : 0; way <= (none ? 3 : 0); ++way)
                            for (const auto& w : kCrowds[who].offset)
                            {
                                const double sd = std::sqrt (w[2] * w[2] + 12.25 * (1.0 - kFactor[s]) * (1.0 - kFactor[s]) + 0.0025), z = (o + way - w[1]) / sd;
                                reach += w[0] * std::exp (-0.5 * z * z) / sd;
                            }
                        crowd[none][who].push_back (kCrowds[who].factor[s] * kCrowds[who].error[e] * reach + 1.0e-9);
                    }
                }
        }
    }
    const auto most = (std::size_t) std::max (kMelodyKinds * padded (kSet), kMelodies * padded (kFree)), wide = (std::size_t) padded (kSet);
    sum.assign ((std::size_t) (kMelodyKinds * padded (kSet)), 0.0);
    post = verdict = walks = onward = anybody = sum;
    for (std::size_t d = 0; d < strides.size(); ++d)
    {
        strides[d] = std::exp (-0.5 * (double) (d * d) / (kFine * kFine * kWalk * kWalk));
        // Steps much smaller than a seventh of a semitone: one now and then, so that on the whole it goes as far.
        const double small = 0.5 * kFine * kFine * kSlow * kSlow;
        steady_[d] = d == 0 ? 1.0 - 2.0 * small : d == 1 ? small : 0.0;
    }
    // With no key set: how much of what is believed at the places around one comes there, for every habit. The walk ends at the outermost places.
    for (int back = 0; back < 2; ++back)
        for (int which = 0; which < kEdges; ++which)
        {
            const int x = which <= kEdges / 2 ? which : kPlaces - kEdges + which;
            const auto leaves = [this] (int from, bool precise) {
                double all = 0.0;
                for (int d = -kPath; d <= kPath; ++d)
                    all += from + d >= 0 && from + d < kPlaces ? (precise ? steady_ : strides)[(std::size_t) std::abs (d)] : 0.0;
                return all;
            };
            for (int d = -kPath; d <= kPath; ++d)
                for (int l = 0; l < kLevel; ++l)
                {
                    const bool precise = l % kErrors == 0, inside = x + d >= 0 && x + d < kPlaces;
                    paths[(std::size_t) back][(std::size_t) which][(std::size_t) ((d + kPath) * kRow + l)] =
                        inside ? (float) ((precise ? steady_ : strides)[(std::size_t) std::abs (d)] / leaves (back != 0 ? x : x + d, precise)) : 0.0f;
                }
        }
    prior.assign (wide, 0.0);
    each = prior;
    near.assign (kWindow * wide, 0.0f);
    fit.assign (most, 0.0f);
    turned_.assign (1, Turned {});
    sungIn.assign ((std::size_t) (kMelodies * padded (kFree)), 0.0f);
    wanders.assign ((std::size_t) kWandering, 0.0f);
    ahead_ = wanders;
    lately.assign ((std::size_t) (kMelodies * kFine * kRow), 0.0f);
    saying = still = stood = mixed = packed = sungIn;
    everywhere.assign ((std::size_t) (kMelodies * kRow), 0.0f);
    before_.assign ((std::size_t) ((kPath + 2) * songmath::kGroup), 0.0f);
    priors.assign ((std::size_t) padded (kFree), 0.0f);
    atFirst.assign ((std::size_t) (kPlaces * kRow), 0.0f);
    anywhere = leash = atFirst;
    pair.assign (wide, 0.0f);
    one = pair;
    table.assign ((std::size_t) (kAhead * padded (kFree)), 0.0f);
    last = { false, 0, 0.0f, near, fit };
    for (auto& t : mass)
        t.assign ((std::size_t) padded (kFree), 0.0f);
    for (auto& t : named)
        t = sungIn;
    said.assign ((std::size_t) (12 * padded (kFree)), 0.0f);
    for (auto* some : { &drawn, &nextDrawn, &fresh })
    {
        for (auto* v : { &some->offset, &some->factor, &some->error })
            v->assign ((std::size_t) kSome, 1.0f);
        some->usual.prepare();
        some->ahead.prepare();
    }
    past.assign (kPast, {});
    compare.assign ((std::size_t) (kContext * kPast), 0.0f);
    forget();
    setKey (allowed, minorKey);
}

void SongFilter::forget() noexcept
{
    due = 0;
    std::fill (sum.begin(), sum.end(), 0.0);
    std::fill (still.begin(), still.end(), 0.0f);
    walks = anybody; // both have the same size: nothing is allocated
    begun (wanders);
    started = last.known = false;
    pivot = 0.0f;
    follows = followsBefore = -1;
    whereNow = whereSum = whereWeight = 0.0;
    sungNotes = 0;
    often.fill (0.0);
    usually_.fill (0.0);
    keyOften.fill (0.0);
    noted = sangFor = keyNoted = 0.0;
}

SongFilter::Memory SongFilter::remember() const noexcept
{
    if (sangFor < 5.0 || noted <= 0.0) // hardly anything new: who the song began with
        return kept;
    Memory m;
    for (std::size_t k = 0; k < often.size(); ++k)
        m.offset[k] = (float) (often[k] / noted);
    for (std::size_t k = 0; k < usually_.size(); ++k)
        m.habit[k] = (float) (usually_[k] / noted);
    for (std::size_t k = 0; k < m.key.size(); ++k)
        m.key[k] = (float) (keyOften[k] / std::max (keyNoted, 1.0e-30));
    m.keyFound = free;
    m.seconds = (float) sangFor;
    return m;
}

void SongFilter::begin (const Memory& m) noexcept
{
    kept = m.seconds >= 5.0f ? m : Memory {};
    forget();
    if (sum.empty())
        return;
    beginAs (kept);
    draw();
    finish();
}

void SongFilter::beginAs (const Memory& m) noexcept
{
    if (m.seconds <= 0.0f)
        return;
    // Who sings alone starts anew every time: how flat they were counts by half.
    std::array<double, 29> wide {};
    double all = 0.0, was = 0.0;
    for (std::size_t k = 0; k < wide.size(); ++k)
    {
        const double at = (double) k / kFine - 2.0;
        for (int who = 0; who < 2; ++who)
            for (const auto& w : kCrowds[who].offset)
            {
                const double sd = std::max (w[2], 0.05), z = (at - w[1]) / sd;
                wide[k] += (who == 0 ? 1.0 - (double) bold : (double) bold) * w[0] * std::exp (-0.5 * z * z) / sd;
            }
        all += wide[k];
        was += m.offset[k];
    }
    for (std::size_t k = 0; k < wide.size(); ++k)
        wide[k] = kAsFlat * m.offset[k] / std::max (was, 1.0e-9) + (1.0 - kAsFlat) * wide[k] / all;
    if (free)
    {
        std::array<double, kPlaces> at {};
        for (int x = 0; x < kPlaces; ++x)
        {
            const auto* first = atFirst.data() + x * kRow;
            at[(std::size_t) x] = (1.0 - kAsFlat) * (double) std::accumulate (first, first + kLevel, 0.0f);
            if (const int k = x - kPlaces / 2 + 2 * kFine; k >= 0 && k < (int) wide.size())
                at[(std::size_t) x] += kAsFlat * m.offset[(std::size_t) k] / std::max (was, 1.0e-9);
        }
        double total = 0.0, habits = 0.0;
        for (float h : m.habit)
            habits += h;
        for (double v : at)
            total += v;
        total *= std::max (habits, 1.0e-9);
        for (int i = 0; i < kMelodies; ++i)
        {
            const int named_ = i % kKeys;
            const double usually = (double) kKindShare[i / kKeys], of = named_ < 12 ? 0.65 / 12.0 : 0.35 / 12.0, k = m.keyFound ? (double) m.key[(std::size_t) named_] : of;
            for (int x = 0; x < kPlaces; ++x)
                for (int l = 0; l < kLevel; ++l)
                    wanders[rowAt (i, x) + (std::size_t) l] = (float) (usually * ((1.0 - kAfterAll) * k * at[(std::size_t) x] * m.habit[(std::size_t) l] / total
                                                                                                + kAfterAll * of * atFirst[(std::size_t) (x * kRow + l)]));
        }
        return;
    }
    const int S = singers(), P = melodies();
    double total = 0.0;
    for (int i = 0; i < P; ++i)
        for (int k = 0; k < S; ++k)
            total += walks[(std::size_t) (i * S + k)] = wide[(std::size_t) (k / kLevel)] * (double) kKindShare[i] * (double) m.habit[(std::size_t) (k % kLevel)];
    if (total <= 0.0)
    {
        walks = anybody;
        return;
    }
    for (std::size_t i = 0; i < (std::size_t) (P * S); ++i)
        walks[i] = (1.0 - kAfterAll) * walks[i] / total + kAfterAll * anybody[i];
}

void SongFilter::noteSinger() noexcept
{
    for (auto& v : often)
        v *= kOften;
    for (auto& v : usually_)
        v *= kOften;
    noted = kOften * noted + 1.0;
    // The key as it was over the song, where it was sure of it: a song that changed key begins in the first one again.
    float surely = 0.0f;
    for (std::size_t k = 0; k < 12; ++k)
        surely = std::max (surely, key[k] + key[12 + (k + 9) % 12]);
    const double w = std::pow ((double) surely, 4.0) + 1.0e-12;
    keyNoted += w;
    for (std::size_t k = 0; k < key.size(); ++k)
        keyOften[k] += w * key[k];
    for (int u = 0; u < (free ? kTurns : 1); ++u)
        for (int k = 0; k < (free && ! believed[(std::size_t) u] ? 0 : singers()); ++k)
        {
            const double p = free ? (double) mass[(std::size_t) u][(std::size_t) k] : each[(std::size_t) k];
            often[(std::size_t) std::clamp (k / kLevel + (free ? kFine * ups[(std::size_t) u][(std::size_t) (k / kLevel)] + 2 * kFine - kFine / 2 : 0), 0, 28)] += p;
            usually_[(std::size_t) (k % kLevel)] += p;
        }
}

void SongFilter::reset() noexcept
{
    kept = {};
    forget();
    if (! sum.empty())
        draw();
    finish();
}

void SongFilter::move (int semitones) noexcept
{
    finish();
    pivot += (float) semitones;
    last.middle += semitones;
    last.pitch += (float) semitones;
    for (auto& n : past)
        n.lowest += semitones;
}

void SongFilter::setKey (std::uint16_t mask, bool minor) noexcept
{
    finish();
    const bool none = (mask & 0x0FFF) == 0x0FFF;
    if (none != free)
        forget();
    allowed = mask;
    minorKey = minor;
    free = none;
    const auto inside = [mask, none] (int n) { return none || ((mask >> pitchClass (n)) & 1) != 0; };
    for (int m = 0; m < melodies(); ++m)
    {
        const int which = none ? m / kKeys : m, tonic = none ? m % 12 : 0, mode = none ? (m / 12) % 2 : (minor ? 1 : 0);
        auto& p = profile[(std::size_t) m];
        float total = 0.0f;
        for (int n = 0; n < 12; ++n)
            total += p[(std::size_t) n] = inside (n) ? kKindDegrees[which][mode][pitchClass (n - tonic)] : 0.0f;
        for (auto& v : p)
            v /= std::max (total, 1.0e-9f);
        usual[(std::size_t) m] = std::log (kKindShare[which] * (none ? (mode == 0 ? 0.65f : 0.35f) : 1.0f));
        // Where melodies go from every note: as counted for songs; for triads the same steps, as far as they lead to a note of the triad.
        for (int n = 0; n < 12; ++n)
        {
            auto& to = joint[(std::size_t) m][(std::size_t) n];
            float all = 0.0f, triad = 0.0f;
            for (int f = 0; f < kFar; ++f)
            {
                const int step = f - kFar / 2, degree = pitchClass (n - tonic);
                to[(std::size_t) f] = f == 0 || f == kFar - 1 ? kBeyond : kMelodySteps[mode][degree][f - 1];
                if (which == 1)
                    triad += to[(std::size_t) f] *= kKindDegrees[1][mode][pitchClass (degree + step)];
            }
            for (int f = 0; f < kFar; ++f)
            {
                if (which == 1)
                    to[(std::size_t) f] /= triad;
                all += to[(std::size_t) f] = inside (n + f - kFar / 2) ? to[(std::size_t) f] : 0.0f;
            }
            for (auto& v : to)
                v *= p[(std::size_t) n] / std::max (all, 1.0e-9f);
        }
    }
    if (sum.empty())
        return;
    if (last.known)
    {
        gather (last.near, last.middle, last.whole);
        for (auto& v : last.whole)
            v += 1.0e-6f;
    }
    expectSinger();
    expectFresh();
    draw();
    finish();
}

void SongFilter::setBoldness (float amount) noexcept
{
    amount = std::clamp (amount, 0.0f, 1.0f);
    if (amount == bold)
        return;
    bold = amount;
    if (! sum.empty())
        dueNow (dueSinger | dueNames | (free ? dueFresh : 0));
}

void SongFilter::hear (const std::array<float, kKeys>* t) noexcept
{
    const bool was = listening;
    float moved = 0.0f;
    if (t != nullptr)
        for (std::size_t k = 0; k < track.size(); ++k)
            moved += std::abs (std::exp ((*t)[k]) - (was ? std::exp (track[k]) : 0.0f));
    listening = t != nullptr;
    if (listening && (! was || moved > kNewKey))
        track = *t;
    if (sum.empty() || ! free || (listening == was && moved <= kNewKey))
        return;
    if (was && ! listening) // it falls silent for good: the song goes on in its key
        for (int i = 0; i < kMelodies; ++i)
        {
            const float by = (std::exp (track[(std::size_t) (i % kKeys)]) + 1.0e-9f) * (i % kKeys < 12 ? 12.0f / 0.65f : 12.0f / 0.35f);
            for (int x = 0; x < kPlaces; ++x)
                for (float *v = wanders.data() + rowAt (i, x), *end = v + kRow; v < end; ++v)
                    *v *= by;
        }
    dueNow (dueNames | dueFresh);
}

void SongFilter::dueNow (int what) noexcept
{
    due |= what;
    if (! (patient && free))
        finish();
}

int SongFilter::work() noexcept
{
    const int first = due & -due; // the lowest bit: they are in the order in which they are done
    due &= ~first;
    switch (first)
    {
        case dueEvidence:
            hearStretch();
            break;
        case dueStill:
            stand (still, 0, false);
            followsBefore = follows;
            whereSum = kMemory * (whereSum + whereNow);
            whereWeight = kMemory * (whereWeight + 1.0);
            heardAll = hearOn (wanders, agreed, false);
            break;
        case dueWalk:
            if (free)
                wander (wanders, 0, false, heardAll);
            else
            {
                hearOn (walks);
                move (walks, kAnew[0], false);
            }
            asRead = free;
            break;
        case dueSinger:
            expectSinger();
            break;
        case dueFresh: // in the room of the names: before them
            expectFresh();
            break;
        case dueNames:
            draw();
            break;
        case dueChoice:
            chooseOn();
            break;
        default:
            break;
    }
    return first;
}

void SongFilter::expectSinger() noexcept
{
    for (std::size_t k = 0; k < (std::size_t) singers(); ++k)
        prior[k] = std::log ((1.0 - (double) bold) * crowd[free][0][k] + (double) bold * crowd[free][1][k]);
    if (free)
    {
        // How usual it is to be so far from the key, with every habit; and what is thought of the singer now, had they begun with this.
        auto& was = lately; // room for it: nothing is allocated here
        std::copy (atFirst.begin(), atFirst.end(), was.begin());
        double total = 0.0;
        for (int x = 0; x < kPlaces; ++x)
            for (int l = 0; l < kLevel; ++l)
            {
                const double at = (double) (x - kPlaces / 2) / kFine, s = kFactor[l / kErrors];
                double p = 1.0e-9;
                for (int who = 0; who < 2; ++who)
                {
                    double reach_ = 0.0;
                    for (const auto& w : kCrowds[who].offset)
                    {
                        const double sd = std::sqrt (w[2] * w[2] + 12.25 * (1.0 - s) * (1.0 - s) + 0.0025), z = (at - w[1]) / sd;
                        reach_ += w[0] * std::exp (-0.5 * z * z) / sd;
                    }
                    p += (who == 0 ? 1.0 - (double) bold : (double) bold) * kCrowds[who].factor[l / kErrors] * kCrowds[who].error[l % kErrors] * reach_;
                }
                total += p;
                atFirst[(std::size_t) (x * kRow + l)] = (float) p;
            }
        for (auto& v : atFirst)
            v = (float) (v / total);
        for (int l = 0; l < kLevel; ++l)
        {
            float all = 0.0f;
            for (int x = 0; x < kPlaces; ++x)
                all += atFirst[(std::size_t) (x * kRow + l)];
            for (int x = 0; x < kPlaces; ++x)
                anywhere[(std::size_t) (x * kRow + l)] = atFirst[(std::size_t) (x * kRow + l)] / all;
        }
        for (int l = 0; l < kLevel; ++l)
        {
            usualHabits[(std::size_t) l] = 0.0f;
            for (int x = 0; x < kPlaces; ++x)
                usualHabits[(std::size_t) l] += atFirst[(std::size_t) (x * kRow + l)];
        }
        for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
            priors[k] = (float) prior[k];
        const double counts = kLeash[0] + (kLeash[1] - kLeash[0]) * std::min (1.0, (double) bold / kLoose);
        for (std::size_t k = 0; k < leash.size(); ++k)
            leash[k] = (float) std::pow ((double) anywhere[k], counts);
        if (started)
        {
            for (std::size_t k = 0; k < atFirst.size(); ++k)
                was[k] = atFirst[k] / std::max (was[k], 1.0e-30f);
            for (int i = 0; i < kMelodies; ++i)
                for (int x = 0; x < kPlaces; ++x)
                    for (int l = 0; l < kLevel; ++l)
                        wanders[rowAt (i, x) + (std::size_t) l] *= was[(std::size_t) (x * kRow + l)];
        }
        else
        {
            begun (wanders);
            beginAs (kept);
        }
        asRead = false;
        return;
    }
    believe (nullptr);
    // The walking singer began as anybody: another idea of anybody changes what is thought of them now.
    const auto states = (std::size_t) (melodies() * singers());
    double total = 0.0;
    for (std::size_t i = 0; i < states; ++i)
    {
        walks[i] = started && anybody[i] > 0.0 ? walks[i] * post[i] / anybody[i] : post[i];
        anybody[i] = post[i];
        total += walks[i];
    }
    for (std::size_t i = 0; i < states; ++i)
        walks[i] /= total;
    if (! started)
        beginAs (kept);
    choose (fresh, false);
}

void SongFilter::askFresh (bool shouldAnswer) noexcept
{
    if (shouldAnswer == freshAsked)
        return;
    freshAsked = shouldAnswer;
    if (freshAsked && free && ! sum.empty())
        dueNow (dueNames | dueFresh); // it needs the room of the names
}

void SongFilter::expectFresh() noexcept
{
    if (! free || ! freshAsked)
        return;
    // Somebody nobody has heard yet.
    begun (ahead_);
    readBy (ahead_);
    std::array<float, kKeys> byKey {};
    for (std::size_t k = 0; k < byKey.size(); ++k)
        byKey[k] = listening ? (std::exp (track[k]) + 1.0e-9f) * (k < 12 ? 12.0f / 0.65f : 12.0f / 0.35f) : 1.0f;
    decide (byKey, -1);
    chooseNamed (fresh, false);
    asRead = false;
}

void SongFilter::put (float pitch, float seconds) noexcept
{
    const int S = singers(), W = padded (S), middle = (int) std::nearbyint (pitch);
    const float *o = offset[free].data(), *s = factor[free].data(), *e = error[free].data();
    const float length = longer (std::max (seconds, 0.03f));
    for (int k = 0; k < S; ++k)
        one[(std::size_t) k] = 1.0f / std::sqrt (e[k] * e[k] * length * length + kFloor * kFloor);
    const float* sharp = one.data();
    for (int a = 0; a < kWindow; ++a)
    {
        const float n = (float) (middle + a - kReach), apart = pitch - n, far = n - pivot;
        float* to = near.data() + a * W;
        for (int k = 0; k < S; ++k)
        {
            const float z = (apart - o[k] + (1.0f - s[k]) * far) * sharp[k], r = 1.0f / (1.0f + 0.2f * z * z);
            to[k] = r * r * r * sharp[k]; // Student's t, 5 degrees of freedom
        }
        std::fill (to + S, to + W, 0.0f);
    }
    gather (near, middle, fit);
}

void SongFilter::gather (const std::vector<float>& from, int middle, std::vector<float>& to) const noexcept
{
    const int W = padded (singers());
    std::array<float, kWindow> d {};
    for (int m = 0; m < melodies(); ++m)
    {
        for (int a = 0; a < kWindow; ++a)
            d[(std::size_t) a] = profile[(std::size_t) m][(std::size_t) pitchClass (middle + a - kReach)];
        simd::combine (to.data() + m * W, d.data(), from.data(), W, kWindow, W);
    }
}

void SongFilter::keep (float pitch) noexcept
{
    const int W = padded (singers());
    std::fill_n (one.begin(), W, 1.0e-6f);
    for (int a = kReach - reach(); a <= kReach + reach(); ++a)
        for (int k = 0; k < W; ++k)
            one[(std::size_t) k] = std::max (one[(std::size_t) k], near[(std::size_t) (a * W + k)]);
    for (auto& v : one)
        v = 1.0f / std::max (v, 1.0e-6f);
    for (int a = 0; a < kWindow; ++a)
        for (int k = 0; k < W; ++k)
            last.near[(std::size_t) (a * W + k)] = near[(std::size_t) (a * W + k)] * one[(std::size_t) k];
    for (int m = 0; m < melodies(); ++m)
        for (int k = 0; k < W; ++k)
            last.whole[(std::size_t) (m * W + k)] = fit[(std::size_t) (m * W + k)] * one[(std::size_t) k] + 1.0e-6f;
    last.known = true;
    last.middle = (int) std::nearbyint (pitch);
    last.pitch = pitch;
}

void SongFilter::blend (const Heard& h) noexcept
{
    if (free || ! h.chorded)
        return;
    const int W = padded (singers()), middle = (int) std::nearbyint (h.pitch);
    for (int a = 0; a < kWindow; ++a)
    {
        const float by = std::exp (h.chord[(std::size_t) pitchClass (middle + a - kReach)]);
        for (float *v = near.data() + a * W, *end = v + W; v < end; ++v)
            *v *= by;
    }
    gather (near, middle, fit);
}

void SongFilter::explain (const Heard& h, bool linked, double scale) noexcept
{
    put (h.pitch, h.seconds);
    blend (h);
    // Twenty times the same note are not twenty witnesses that it is a usual one. With no key set the note that is repeated tells the key.
    const bool again = ! free && last.known && std::abs (h.pitch - last.pitch) < 0.5f;
    const double weight = scale * std::clamp ((h.steady - kRest) / kFull, 0.0f, 1.0f) * (again ? kRepeated : 1.0);
    if (weight == 0.0)
        return;
    const int S = singers(), W = padded (S), middle = (int) std::nearbyint (h.pitch), begin = kReach - reach(), end = kReach + reach() + 1;
    linked = linked && last.known;
    // Squeezed intervals bring more notes near any pitch: the factor itself for the profile, which is one an octave; its root for the steps.
    const float *s = factor[free].data(), *r = root[free].data(), plain = (1.0f - kStrange) * kPeak * (linked ? 1.0f - kLinked : 1.0f), step = (1.0f - kStrange) * kPeak * kLinked;
    std::array<float, kWindow> c {};
    for (int m = 0; m < melodies(); ++m)
    {
        const float* f = fit.data() + m * W;
        std::fill_n (pair.begin(), W, 0.0f);
        if (linked)
        {
            // What the last note was, how melodies go on from there, and how near this one comes.
            for (int b = begin; b < end; ++b)
            {
                const int from = last.middle + b - kReach;
                const auto& t = joint[(std::size_t) m][(std::size_t) pitchClass (from)];
                for (int a = begin; a < end; ++a)
                    c[(std::size_t) (a - begin)] = t[(std::size_t) (std::clamp (middle + a - kReach - from, -(kFar / 2), kFar / 2) + kFar / 2)];
                simd::combine (one.data(), c.data(), near.data() + begin * W, W, end - begin, W);
                const float* was = last.near.data() + b * W;
                for (int k = 0; k < W; ++k)
                    pair[(std::size_t) k] += was[k] * one[(std::size_t) k];
            }
            const float* whole = last.whole.data() + m * W;
            for (int k = 0; k < S; ++k)
                pair[(std::size_t) k] *= step * r[k] / whole[k];
        }
        for (int k = 0; k < S; ++k)
            one[(std::size_t) k] = plain * s[k] * f[k] + pair[(std::size_t) k] + kStrange / 12.0f;
        std::fill (one.begin() + S, one.begin() + W, 1.0f);
        simd::log (one.data(), one.data(), W);
        if (free)
            for (int k = 0; k < W; ++k)
                saying[(std::size_t) (m * W + k)] += (float) weight * one[(std::size_t) k];
        else
            for (int k = 0; k < S; ++k)
                verdict[(std::size_t) (m * S + k)] += weight * (double) one[(std::size_t) k];
    }
}

void SongFilter::learn (float pitch, float seconds, float steady, const Chroma* chord) noexcept
{
    finish();
    heard = { pitch, seconds, steady };
    if (chord != nullptr)
    {
        heard.chorded = true;
        heard.chord = *chord;
    }
    dueNow (dueEvidence | dueWalk | dueNames | (free ? dueStill : 0));
}

void SongFilter::hearStretch() noexcept
{
    const Heard& h = heard;
    agreed = {};
    noteSinger();
    sangFor += h.seconds;
    if (free)
        std::fill (saying.begin(), saying.end(), 0.0f);
    else
        std::fill (verdict.begin(), verdict.end(), 0.0);
    const bool rested = h.steady > kRested;
    if (! started && rested)
    {
        started = true; // the first stretch that rested is where the offset is counted
        pivot = h.pitch;
    }
    if (! started || h.steady <= kRest)
        return;
    if (rested)
    {
        // What it is believed to be, before it teaches anything; and how alike it is to every note before it.
        Window likelihood {}, belief {};
        judge (drawn, sungNotes > 0 ? pivot : h.pitch, h.pitch, longer (std::max (h.seconds, 0.03f)), kFloor, likelihood, belief);
        if (h.chorded)
            for (int k = 0; k < kWindow; ++k)
                belief[(std::size_t) k] += h.chord[(std::size_t) pitchClass ((int) std::nearbyint (h.pitch) - kReach + k)];
        const Sung now = sung (h, belief);
        float* to = compare.data() + (std::size_t) (sungNotes % kContext) * kPast;
        for (long long i = std::max<long long> (0, sungNotes - kPast + 1); i < sungNotes; ++i)
            to[(std::size_t) (i % kPast)] = alike (now, past[(std::size_t) (i % kPast)]);
        past[(std::size_t) (sungNotes % kPast)] = now;
        ++sungNotes;
    }
    if (byTrack() && h.chorded)
        witness (h, agreed);
    explain (h, true, 1.0);
    if (rested)
        keep (h.pitch);
}

void SongFilter::hearOn (std::vector<double>& q) noexcept
{
    const int states = melodies() * singers();
    double top = -1.0e300, total = 0.0;
    for (int i = 0; i < states; ++i)
        top = std::max (top, verdict[(std::size_t) i]);
    for (int i = 0; i < states; ++i)
        onward[(std::size_t) i] = verdict[(std::size_t) i] - top;
    simd::exp (onward.data(), onward.data(), states);
    for (std::size_t i = 0; i < (std::size_t) states; ++i)
        total += q[i] *= onward[i];
    for (std::size_t i = 0; i < (std::size_t) states; ++i)
        q[i] /= std::max (total, 1.0e-300);
}

void SongFilter::move (std::vector<double>& q, double renew, bool back) noexcept
{
    // The offset goes up or down by some sevenths of a semitone. back: how well what comes after agrees with every state, one stretch before.
    constexpr int reachOf = 3, offsets = 4 * kFine + 1;
    const int S = singers(), P = melodies();
    std::fill_n (onward.begin(), P * S, 0.0);
    for (int from = 0; from < offsets; ++from)
    {
        double all = 0.0;
        for (int d = -reachOf; d <= reachOf; ++d)
            all += from + d >= 0 && from + d < offsets ? strides[(std::size_t) std::abs (d)] : 0.0;
        for (int d = -reachOf; d <= reachOf; ++d)
        {
            const int to = from + d;
            if (to < 0 || to >= offsets)
                continue;
            const double w = strides[(std::size_t) std::abs (d)] / all;
            for (int m = 0; m < P; ++m)
            {
                const double* a = q.data() + m * S + (back ? to : from) * kLevel;
                double* b = onward.data() + m * S + (back ? from : to) * kLevel;
                for (int l = 0; l < kLevel; ++l)
                    b[l] += w * a[l];
            }
        }
    }
    double anew = 1.0;
    if (back)
        anew = std::inner_product (q.begin(), q.begin() + P * S, anybody.begin(), 0.0);
    for (std::size_t i = 0; i < (std::size_t) (P * S); ++i)
        q[i] = (1.0 - renew) * onward[i] + renew * anew * (back ? 1.0 : anybody[i]);
}

void SongFilter::readBy (const std::vector<double>& q) noexcept
{
    const int S = singers(), P = melodies();
    std::copy_n (q.begin(), P * S, post.begin());
    std::fill_n (each.begin(), S, 0.0);
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
            each[(std::size_t) k] += post[(std::size_t) (m * S + k)];
}

void SongFilter::begun (std::vector<float>& q) const noexcept
{
    for (int i = 0; i < kMelodies; ++i)
    {
        const float by = kKindShare[i / kKeys] * (i % kKeys < 12 ? 0.65f : 0.35f) / 12.0f;
        for (int x = 0; x < kPlaces; ++x)
            for (int l = 0; l < kRow; ++l)
                q[rowAt (i, x) + (std::size_t) l] = by * atFirst[(std::size_t) (x * kRow + l)];
    }
}

float SongFilter::hearOn (std::vector<float>& q, const Turns& agrees, bool back) noexcept
{
    const int W = padded (kFree);
    float top = -1.0e30f, total = 0.0f;
    for (int m = 0; m < kMelodies; ++m)
        top = std::max (top, *std::max_element (saying.begin() + m * W, saying.begin() + m * W + kFree));
    for (int m = 0; m < kMelodies; ++m)
        for (int o = 0; o < kFine; ++o)
            for (int l = 0; l < kRow; ++l)
                lately[(std::size_t) ((m * kFine + o) * kRow + l)] = l < kLevel ? saying[(std::size_t) (m * W + o * kLevel + l)] - top : 0.0f;
    simd::exp (lately.data(), lately.data(), (int) lately.size());
    std::fill (everywhere.begin(), everywhere.end(), 0.0f);
    std::array<float, kRow> once {};
    once.fill (1.0f);
    std::array<float, kTurns> by {};
    for (std::size_t u = 0; u < by.size(); ++u)
        by[u] = (float) std::exp (agrees[u]);
    std::array<const float*, songmath::kKeysOfGroup> says {};
    for (int m = 0; m < kMelodies; m += songmath::kKeysOfGroup)
        for (int x = 0; x < kPlaces; ++x)
        {
            for (int r = 0; r < songmath::kKeysOfGroup; ++r)
                says[(std::size_t) r] = lately.data() + (sungAs (m + r, x / kFine - kWinds) * kFine + x % kFine) * kRow;
            total += songmath::hear (q.data() + rowAt (m, x), says.data(), by[(std::size_t) (x / kFine)], back ? anywhere.data() + x * kRow : once.data(), everywhere.data() + m * kRow);
        }
    return total;
}

void SongFilter::wander (std::vector<float>& q, int how, bool back, float total) noexcept
{
    const float fair = 1.0f / std::max (total, 1.0e-30f);
    const auto other = (float) kElse[how], changes = (float) kChanges[how];
    std::array<float, kRow> moves {}, stays {}, jump {}, same {};
    for (int l = 0; l < kLevel; ++l)
    {
        const auto m = (float) (kMoves[how] * kSteadier[l % kErrors]);
        moves[(std::size_t) l] = m * fair;
        stays[(std::size_t) l] = (1.0f - m - changes - other) * fair;
        same[(std::size_t) l] = 1.0f;
    }
    std::array<float, 12> turn {}; // the song was in another key until here, or is from here on
    for (std::size_t up = 0; up < 12; ++up)
        turn[up] = changes * fair * kUp[back ? (12 - up) % 12 : up];
    std::array<std::array<float, songmath::kPaths * kRow>, kEdges> ways {};
    for (std::size_t which = 0; which < ways.size(); ++which)
        for (std::size_t k = 0; k < ways[which].size(); ++k)
            ways[which][k] = paths[back ? 1 : 0][which][k] * stays[k % (std::size_t) kRow];
    float agree = 0.0f; // how well all that comes after agrees with anybody
    for (int i = 0; back && i < kMelodies; ++i)
        for (int l = 0; l < kLevel; ++l)
            agree += fair * kKindShare[i / kKeys] * (i % kKeys < 12 ? 0.65f : 0.35f) / 12.0f * everywhere[(std::size_t) (i * kRow + l)] * usualHabits[(std::size_t) l];
    beginReading();
    float *none = before_.data(), *kept_ = none + songmath::kGroup; // the places below, as they were
    for (int m = 0; m < kMelodies; m += songmath::kKeysOfGroup)
    {
        songmath::Step s {};
        s.all = everywhere.data() + m * kRow;
        s.turn = turn.data();
        s.anew = back ? other * agree : other * kKindShare[m / kKeys] * (m % kKeys < 12 ? 0.65f : 0.35f) / 12.0f;
        for (int x = 0; x < kPlaces; ++x)
        {
            float* here = q.data() + rowAt (m, x);
            std::copy_n (here, songmath::kGroup, kept_ + x % (kPath + 1) * songmath::kGroup);
            for (int d = -kPath; d <= kPath; ++d)
                s.from[(std::size_t) (d + kPath)] = x + d < 0 || x + d >= kPlaces ? none : d <= 0 ? kept_ + (x + d) % (kPath + 1) * songmath::kGroup : q.data() + rowAt (m, x + d);
            s.way = ways[(std::size_t) (x < kEdges / 2 ? x : x >= kPlaces - kEdges / 2 ? x - kPlaces + kEdges : kEdges / 2)].data();
            for (std::size_t l = 0; l < jump.size(); ++l)
                jump[l] = moves[l] * (back ? 1.0f : anywhere[(std::size_t) (x * kRow) + l]);
            s.jump = jump.data();
            s.begin = back ? same.data() : atFirst.data() + x * kRow;
            songmath::step (s, here);
            if (! back)
                readGroup (m, x, here);
        }
    }
    if (back)
    {
        const float top = *std::max_element (q.begin(), q.end()), fairer = 1.0f / std::max (top, 1.0e-30f);
        for (auto& v : q)
            v *= fairer;
    }
    else
        endReading();
}

void SongFilter::stand (std::vector<float>& s, int how, bool back) noexcept
{
    const int W = padded (kFree);
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = (s[i] + saying[i]) * (float) kMemory;
    standing (s);
    // What was known, or the key is another from here on: again as the logarithm of how much likelier than at the beginning every state is.
    const auto changes = (float) kChanges[how];
    for (int m = 0; m < kMelodies; ++m)
    {
        const int r = m % 12;
        std::array<float, 12> from_ {};
        for (int i = 0; i < 12; ++i)
            from_[(std::size_t) i] = i == r ? 1.0f - changes : changes * kUp[(back ? i - r + 12 : r - i + 12) % 12];
        simd::combine (mixed.data() + m * W, from_.data(), stood.data() + (m - r) * W, W, 12, W);
    }
    nameByOffset (mixed);
    for (auto& v : mixed)
        v += 1.0e-30f;
    simd::log (mixed.data(), mixed.data(), (int) mixed.size());
    for (int m = 0; m < kMelodies; ++m)
        for (int k = 0; k < kFree; ++k)
            s[(std::size_t) (m * W + k)] = mixed[(std::size_t) (m * W + k)] - usual[(std::size_t) m] - priors[(std::size_t) k];
}

void SongFilter::standing (const std::vector<float>& s) noexcept
{
    const int W = padded (kFree);
    float top = -1.0e30f, total = 0.0f;
    for (int m = 0; m < kMelodies; ++m)
    {
        float* to = stood.data() + m * W;
        for (int k = 0; k < kFree; ++k)
            to[k] = usual[(std::size_t) m] + priors[(std::size_t) k] + s[(std::size_t) (m * W + k)];
        top = std::max (top, *std::max_element (to, to + kFree));
        std::fill (to + kFree, to + W, -1.0e4f);
    }
    for (auto& v : stood)
        v = std::max (v - top, -80.0f);
    simd::exp (stood.data(), stood.data(), (int) stood.size());
    for (int m = 0; m < kMelodies; ++m)
        std::fill_n (stood.begin() + m * W + kFree, W - kFree, 0.0f);
    for (float v : stood)
        total += v;
    for (auto& v : stood)
        v /= total;
}

void SongFilter::beginReading() noexcept
{
    std::fill (sungIn.begin(), sungIn.end(), 0.0f);
    places.fill (0.0);
    for (auto& v : wholeIn)
        v.fill (0.0f);
    readAll = readNear = 0.0;
}

void SongFilter::readGroup (int first, int x, const float* group) noexcept
{
    const int W = padded (kFree), u = x / kFine, o = x % kFine;
    std::array<float*, songmath::kKeysOfGroup> to {};
    std::array<float, songmath::kKeysOfGroup> some {}, counted {};
    for (int r = 0; r < songmath::kKeysOfGroup; ++r)
        to[(std::size_t) r] = sungIn.data() + sungAs (first + r, u - kWinds) * W + o * kLevel; // the last habits of a row are none
    songmath::gather (group, leash.data() + x * kRow, to.data(), some.data(), counted.data());
    for (int r = 0; r < songmath::kKeysOfGroup; ++r)
    {
        const auto m = (std::size_t) sungAs (first + r, u - kWinds);
        turned_[0][(std::size_t) u][m][(std::size_t) o] = counted[(std::size_t) r];
        wholeIn[m][(std::size_t) o] += some[(std::size_t) r];
        places[(std::size_t) x] += (double) counted[(std::size_t) r];
        readAll += (double) some[(std::size_t) r];
    }
}

void SongFilter::endReading() noexcept
{
    for (double v : places)
        readNear += v;
    const auto fair = (float) (1.0 / std::max (readAll, 1.0e-30));
    for (auto& v : sungIn)
        v *= fair;
    for (auto& v : places)
        v /= std::max (readNear, 1.0e-30);
    for (auto& of : turned_[0]) // given the key as it is sung and the offset, how many semitones it is away
        for (std::size_t m = 0; m < of.size(); ++m)
            for (std::size_t o = 0; o < (std::size_t) kFine; ++o)
                of[m][o] /= std::max (wholeIn[m][o], 1.0e-30f);
}

void SongFilter::readBy (const std::vector<float>& q) noexcept
{
    beginReading();
    for (int m = 0; m < kMelodies; m += songmath::kKeysOfGroup)
        for (int x = 0; x < kPlaces; ++x)
            readGroup (m, x, q.data() + rowAt (m, x));
    endReading();
}

int SongFilter::followed (const Places& mass, int before) noexcept
{
    // A singer half-way between two keys is as well in the one as in the other, and the names of the notes must not jump between the two: the reference that
    // was chosen is followed until another is kKeep times likelier.
    std::array<double, kPlaces> close {};
    for (int x = 0; x < kPlaces; ++x)
        for (int k = std::max (0, x - kFine / 2); k <= std::min (kPlaces - 1, x + kFine / 2); ++k)
            close[(std::size_t) x] += mass[(std::size_t) k];
    const int best = (int) (std::max_element (close.begin(), close.end()) - close.begin());
    if (before < 0)
        return best;
    int stay = before;
    for (int x = std::max (0, before - 2); x <= std::min (kPlaces - 1, before + 2); ++x)
        if (close[(std::size_t) x] - 1.0e-6 * std::abs (x - before) > close[(std::size_t) stay] - 1.0e-6 * std::abs (stay - before))
            stay = x;
    return close[(std::size_t) best] > kKeep * close[(std::size_t) stay] ? best : stay;
}

double SongFilter::placeIn (const Places& mass, int centre) noexcept
{
    double all = 0.0, at = 0.0;
    for (int x = centre < 0 ? 0 : std::max (0, centre - kFine / 2); x <= (centre < 0 ? kPlaces - 1 : std::min (kPlaces - 1, centre + kFine / 2)); ++x)
    {
        all += mass[(std::size_t) x];
        at += mass[(std::size_t) x] * (double) (x - kPlaces / 2) / kFine;
    }
    return at / std::max (all, 1.0e-30);
}

void SongFilter::believe (const double* evidence) noexcept
{
    const int S = singers(), P = melodies();
    double top = -1.0e30, total = 0.0;
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
        {
            const auto i = (std::size_t) (m * S + k);
            top = std::max (top, post[i] = (double) usual[(std::size_t) m] + prior[(std::size_t) k] + (evidence != nullptr ? evidence[i] : 0.0));
        }
    for (int i = 0; i < P * S; ++i)
        post[(std::size_t) i] -= top;
    simd::exp (post.data(), post.data(), P * S);
    for (int i = 0; i < P * S; ++i)
        total += post[(std::size_t) i];
    std::fill_n (each.begin(), S, 0.0); // P (singer), whatever the melody
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
            each[(std::size_t) k] += post[(std::size_t) (m * S + k)] /= total;
}

void SongFilter::nameByOffset (const std::vector<float>& p) noexcept
{
    const int W = padded (kFree);
    for (auto& row : byName)
        row.fill (0.0f);
    for (int m = 0; m < kMelodies; ++m)
        for (int o = 0; o < kFine; ++o)
            byName[(std::size_t) (m % kKeys)][(std::size_t) o] += std::accumulate (p.begin() + m * W + o * kLevel, p.begin() + m * W + (o + 1) * kLevel, 0.0f);
}

void SongFilter::nameKeys (double at, std::array<float, kKeys>& likelier) const noexcept
{
    likelier.fill (0.0f);
    for (int f = 0; f < kFine; ++f)
    {
        const int up = (int) std::nearbyint (at - (double) offset[1][(std::size_t) (f * kLevel)]);
        for (int k = 0; k < kKeys; ++k)
            likelier[(std::size_t) k] += byName[(std::size_t) (k - k % 12 + pitchClass (k + up))][(std::size_t) f];
    }
    for (int k = 0; k < kKeys; ++k)
        likelier[(std::size_t) k] = (likelier[(std::size_t) k] + 1.0e-9f) * (k < 12 ? 12.0f / 0.65f : 12.0f / 0.35f);
}

void SongFilter::describe() noexcept
{
    const int S = singers();
    key.fill (0.0f);
    key[minorKey ? 12 : 0] = 1.0f;
    kind.fill (0.0f);
    for (int m = 0; m < kMelodyKinds; ++m)
        kind[(std::size_t) m] = (float) std::accumulate (post.begin() + m * S, post.begin() + (m + 1) * S, 0.0);
    double mean[3] {}, square[3] {}, calmly = 0.0;
    const double size[kErrors] { std::log ((double) kError[0]), std::log ((double) kError[1]), std::log ((double) kError[2]) };
    for (std::size_t i = 0; i < (std::size_t) S; ++i)
    {
        const double v[] { (double) offset[0][i], factor[0][i] - 1.0, size[i % kErrors] };
        for (int n = 0; n < 3; ++n)
        {
            mean[n] += v[n] * each[i];
            square[n] += v[n] * v[n] * each[i];
        }
        if (error[0][i] < 0.2f && std::abs (v[0]) < 0.3 && factor[0][i] > 0.93f)
            calmly += each[i];
    }
    inTune = (float) calmly;
    for (int n = 0; n < 3; ++n)
    {
        facts[(std::size_t) n] = (float) mean[n];
        facts[(std::size_t) (3 + n)] = (float) std::sqrt (std::max (square[n] - mean[n] * mean[n], 0.0));
    }
}

void SongFilter::choose (Some& some, bool linked) noexcept
{
    const int S = singers(), P = melodies(), W = padded (S);
    some.linked = linked = linked && last.known;
    some.lowest = last.middle - kReach - kFar / 2;
    const float plain = linked ? 1.0f - kLinked : 1.0f;
    some.ahead.clear();
    some.count = kDrawn;
    double passed = 0.0;
    std::size_t next = 0;
    for (int i = 0; i < P * S && next < (std::size_t) kDrawn; ++i)
    {
        passed += post[(std::size_t) i];
        const auto k = (std::size_t) (i % S), m = (std::size_t) (i / S);
        for (; next < (std::size_t) kDrawn && (passed >= ((double) next + 0.5) / kDrawn || i == P * S - 1); ++next)
        {
            some.offset[next] = offset[0][k];
            some.factor[next] = factor[0][k];
            some.error[next] = error[0][k];
            for (std::size_t n = 0; n < 12; ++n)
                some.usual[n][next] = plain * factor[0][k] * profile[m][n] / (float) kDrawn;
            if (linked)
                for (std::size_t b = 0; b < (std::size_t) kWindow; ++b)
                {
                    const auto& t = joint[m][(std::size_t) pitchClass (last.middle + (int) b - kReach)];
                    const float w = kLinked * root[0][k] * last.near[b * (std::size_t) W + k] / last.whole[m * (std::size_t) W + k] / (float) kDrawn;
                    for (std::size_t f = 0; f < t.size(); ++f)
                        some.ahead[b + f][next] += w * t[f];
                }
        }
    }
    for (std::size_t n = 0; n < 12; ++n)
        some.usualAll[n] = std::accumulate (some.usual[n], some.usual[n] + some.count, 0.0f);
    for (std::size_t n = 0; n < some.aheadAll.size(); ++n)
        some.aheadAll[n] = std::accumulate (some.ahead[n], some.ahead[n] + some.count, 0.0f);
}

void SongFilter::sayRaw() noexcept
{
    const int W = padded (kFree);
    std::array<float, kMelodies> c {};
    for (int n = 0; n < 12; ++n)
    {
        for (std::size_t m = 0; m < c.size(); ++m)
            c[m] = profile[m][(std::size_t) n];
        simd::combine (said.data() + n * W, c.data(), sungIn.data(), W, kMelodies, W);
    }
}

void SongFilter::witness (const Heard& h, Turns& says) noexcept
{
    says.fill (0.0);
    const double weight = kAgrees * std::clamp ((h.steady - kRest) / kFull, 0.0f, 1.0f);
    if (! h.chorded || weight == 0.0)
        return;
    sayRaw();
    put (h.pitch, h.seconds);
    const int W = padded (kFree), middle = (int) std::nearbyint (h.pitch);
    Turns with {};
    double all = 0.0;
    for (int a = 0; a < kWindow; ++a)
    {
        const int note = middle + a - kReach;
        const float *way = near.data() + a * W, *usualHere = said.data() + pitchClass (note) * W;
        double here = 0.0;
        for (int k = 0; k < kFree; ++k)
            here += (double) (way[k] * usualHere[k]);
        all += here;
        for (int u = 0; u < kTurns; ++u)
            with[(std::size_t) u] += here * std::exp ((double) h.chord[(std::size_t) pitchClass (note - (u - kWinds))]);
    }
    for (std::size_t u = 0; u < says.size(); ++u)
        says[u] = weight * std::log (std::max (with[u] / std::max (all, 1.0e-30), 1.0e-3));
}

void SongFilter::decide (const std::array<float, kKeys>& byKey, int around) noexcept
{
    const int W = padded (kFree);
    double total = 0.0;
    for (int s = 0; s < kTurns; ++s)
    {
        auto& to = named[(std::size_t) s];
        auto& each_ = mass[(std::size_t) s];
        std::fill (each_.begin(), each_.end(), 0.0f);
        believed[(std::size_t) s] = around < 0 || s == 0;
        for (int o = 0; o < kFine; ++o)
        {
            int u = s; // semitones from the key, from the lowest
            if (around >= 0)
                for (u = 0; u < kTurns - 1 && std::abs (u * kFine + o - around) > kFine / 2;)
                    ++u;
            ups[(std::size_t) s][(std::size_t) o] = u - kWinds;
            if (! believed[(std::size_t) s])
                continue;
            const bool within = around < 0 || std::abs (u * kFine + o - around) <= kFine / 2;
            for (int m = 0; m < kMelodies; ++m)
            {
                const float by = within ? byKey[(std::size_t) (sungAs (m, kWinds - u) % kKeys)] * turned_[0][(std::size_t) u][(std::size_t) m][(std::size_t) o] : 0.0f;
                for (int k = o * kLevel; k < (o + 1) * kLevel; ++k)
                    each_[(std::size_t) k] += to[(std::size_t) (m * W + k)] = by * sungIn[(std::size_t) (m * W + k)];
            }
        }
        total += (double) std::accumulate (each_.begin(), each_.end(), 0.0f);
    }
    const auto fair = (float) (1.0 / std::max (total, 1.0e-30));
    for (std::size_t s = 0; s < (std::size_t) kTurns; ++s)
    {
        if (! believed[s])
            continue;
        float all = 0.0f;
        for (auto& v : mass[s])
            all += v *= fair;
        if (all <= kNoSheet)
            believed[s] = false;
        else
            for (auto& v : named[s])
                v *= fair;
    }
}

void SongFilter::describeNamed() noexcept
{
    const int W = padded (kFree);
    key.fill (0.0f);
    kind.fill (0.0f);
    double mean[3] {}, square[3] {}, calmly = 0.0;
    const double size[kErrors] { std::log ((double) kError[0]), std::log ((double) kError[1]), std::log ((double) kError[2]) };
    for (int m = 0; m < kMelodies; ++m)
        kind[(std::size_t) (m / kKeys)] += std::accumulate (sungIn.begin() + m * W, sungIn.begin() + m * W + kFree, 0.0f);
    for (int u = 0; u < kTurns; ++u)
    {
        if (! believed[(std::size_t) u])
            continue;
        const auto& from = named[(std::size_t) u];
        const auto& m_ = mass[(std::size_t) u];
        for (int m = 0; m < kMelodies; ++m)
            for (int o = 0; o < kFine; ++o)
                key[(std::size_t) (sungAs (m, -ups[(std::size_t) u][(std::size_t) o]) % kKeys)] += std::accumulate (from.begin() + m * W + o * kLevel, from.begin() + m * W + (o + 1) * kLevel, 0.0f);
        for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
        {
            const double v[] { (double) offset[1][k] + ups[(std::size_t) u][k / (std::size_t) kLevel], factor[1][k] - 1.0, size[k % kErrors] };
            for (int n = 0; n < 3; ++n)
            {
                mean[n] += v[n] * m_[k];
                square[n] += v[n] * v[n] * m_[k];
            }
            if (error[1][k] < 0.2f && std::abs (v[0]) < 0.3 && factor[1][k] > 0.93f)
                calmly += m_[k];
        }
    }
    inTune = (float) calmly;
    for (int n = 0; n < 3; ++n)
    {
        facts[(std::size_t) n] = (float) mean[n];
        facts[(std::size_t) (3 + n)] = (float) std::sqrt (std::max (square[n] - mean[n] * mean[n], 0.0));
    }
}

void SongFilter::chooseNamed (Some& some, bool linked) noexcept
{
    beginChoice (some, linked);
    for (int u = 0; u < kTurns; ++u)
        chooseSheet (some, (std::size_t) u);
    endChoice (some);
}

void SongFilter::beginChoice (Some& some, bool linked) const noexcept
{
    some.linked = linked && last.known;
    some.lowest = last.middle - kReach - kFar / 2;
    some.count = 0;
}

void SongFilter::chooseSheet (Some& some, std::size_t u) noexcept
{
    if (! believed[u])
        return;
    const int W = padded (kFree);
    const float plain = some.linked ? 1.0f - kLinked : 1.0f;
    std::array<float, kMelodies> c {};
    std::array<std::size_t, kMelodies> which {};
    std::array<std::size_t, kFree + 8> who {};
    std::array<int, kFree + 8> up {};
    // The singers and the melodies there is anything in, side by side.
    std::size_t count = 0, left = 0;
    for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
        if (mass[u][k] > kNothing)
            who[count++] = k;
    if (count == 0)
        return;
    const auto w = (std::size_t) padded ((int) count), at = (std::size_t) some.count;
    for (std::size_t j = count; j < w; ++j)
        who[j] = who[count - 1];
    some.count += (int) w;
    for (std::size_t j = 0; j < w; ++j)
    {
        up[j] = ups[u][who[j] / (std::size_t) kLevel];
        some.offset[at + j] = offset[1][who[j]] + (float) up[j];
        some.factor[at + j] = factor[1][who[j]];
        some.error[at + j] = error[1][who[j]];
    }
    for (std::size_t m = 0; m < c.size(); ++m)
    {
        const float* from = named[u].data() + m * (std::size_t) W;
        float *to = packed.data() + left * w, all = 0.0f;
        for (std::size_t j = 0; j < w; ++j)
            all += to[j] = j < count ? from[who[j]] : 0.0f;
        if (all > kNothing)
            which[left++] = m;
    }
    for (int n = 0; n < 12; ++n)
    {
        for (std::size_t m = 0; m < left; ++m)
            c[m] = profile[which[m]][(std::size_t) n];
        simd::combine (one.data(), c.data(), packed.data(), (int) w, (int) left, (int) w);
        for (std::size_t j = 0; j < w; ++j)
            some.usual[(std::size_t) pitchClass (n - up[j])][at + j] = plain * some.factor[at + j] * one[j];
    }
    if (! some.linked)
        return;
    for (std::size_t m = 0; m < left; ++m)
        for (std::size_t j = 0; j < w; ++j)
            packed[m * w + j] /= last.whole[which[m] * (std::size_t) W + who[j]];
    std::fill_n (table.begin(), (std::size_t) kAhead * w, 0.0f);
    for (int b = kReach - reach(); b <= kReach + reach(); ++b)
    {
        const auto chroma = (std::size_t) pitchClass (last.middle + b - kReach);
        for (std::size_t j = 0; j < w; ++j)
            pair[j] = last.near[(std::size_t) (b * W) + who[j]];
        for (int f = 0; f < kFar; ++f)
        {
            for (std::size_t m = 0; m < left; ++m)
                c[m] = joint[which[m]][chroma][(std::size_t) f];
            simd::combine (one.data(), c.data(), packed.data(), (int) w, (int) left, (int) w);
            float* t = table.data() + (std::size_t) (b + f) * w;
            for (std::size_t j = 0; j < w; ++j)
                t[j] += pair[j] * one[j];
        }
    }
    for (int n = 0; n < kAhead; ++n)
    {
        float* to = some.ahead[(std::size_t) n] + at;
        for (std::size_t j = 0; j < w; ++j)
        {
            const int before = n + up[j];
            to[j] = before >= 0 && before < kAhead ? kLinked * root[1][who[j]] * table[(std::size_t) before * w + j] : 0.0f;
        }
    }
}

void SongFilter::endChoice (Some& some) noexcept
{
    for (std::size_t n = 0; n < 12; ++n)
        some.usualAll[n] = simd::sum (some.usual[n], some.count);
    for (std::size_t n = 0; n < some.aheadAll.size(); ++n)
        some.aheadAll[n] = some.linked ? simd::sum (some.ahead[n], some.count) : 0.0f;
}

void SongFilter::draw() noexcept
{
    if (free)
    {
        // Which key it is: a backing track says it, or the notes sung so far do, read as if the reference stood still: walking, it would explain any key.
        // Who stands still has been, on the whole, where the reference was in the time he remembers.
        if (! asRead)
        {
            readBy (wanders);
            standing (still);
            nameByOffset (stood);
        }
        asRead = false; // what is read serves once: the names are given in place
        std::array<float, kKeys> byKey {};
        if (listening)
        {
            for (std::size_t k = 0; k < byKey.size(); ++k)
                byKey[k] = (std::exp (track[k]) + 1.0e-9f) * (k < 12 ? 12.0f / 0.65f : 12.0f / 0.35f);
            decide (byKey, -1); // a track holds the names by itself
            Places now {};
            for (int u = 0; u < kTurns; ++u)
                for (int k = 0; k < kFree; ++k)
                    now[(std::size_t) (u * kFine + k / kLevel)] += (double) mass[(std::size_t) u][(std::size_t) k]; // a sheet for every number of semitones
            follows = followed (now, -1);
            whereNow = placeIn (now, follows);
        }
        else
        {
            follows = followed (places, followsBefore);
            whereNow = placeIn (places, follows);
            nameKeys ((whereNow + whereSum) / (1.0 + whereWeight), byKey);
            decide (byKey, follows);
        }
        for (std::size_t k = 0; k < foundKey.size(); ++k)
            foundKey[k] = byKey[k] * (k < 12 ? 0.65f : 0.35f) / 12.0f;
        due &= ~dueChoice; // of the names that were
        beginChoice (nextDrawn, true);
        sheet = 0;
        chooseOn();
        return;
    }
    readBy (walks);
    describe();
    choose (drawn, true);
    expectNext();
    recall();
}

void SongFilter::chooseOn() noexcept
{
    // A sheet for every number of semitones there may be between the singer and the key: one without a track. Each is a piece of work.
    const bool all = ! patient;
    for (bool done = false; sheet < kTurns && (all || ! done); ++sheet)
        if (believed[(std::size_t) sheet])
        {
            chooseSheet (nextDrawn, (std::size_t) sheet);
            done = true;
        }
    if (std::any_of (believed.begin() + sheet, believed.end(), [] (bool b) { return b; }))
    {
        due |= dueChoice;
        return;
    }
    endChoice (nextDrawn);
    std::swap (drawn, nextDrawn);
    describeNamed();
    expectNext();
    recall();
}

void SongFilter::expectNext() noexcept
{
    float total = 0.0f;
    for (int n = 0; n < kRows; ++n)
    {
        const int at = n - drawn.lowest, chroma = n % 12;
        auto& p = coming[(std::size_t) n];
        p = free || ((allowed >> chroma) & 1) != 0 ? drawn.usualAll[(std::size_t) chroma] + (drawn.linked && at >= 0 && at < kAhead ? drawn.aheadAll[(std::size_t) at] : 0.0f) : 0.0f;
        total += p;
    }
    for (auto& p : coming)
        p /= std::max (total, 1.0e-9f);
}

SongFilter::Sung SongFilter::sung (const Heard& h, const Window& belief) const noexcept
{
    Sung s;
    s.lowest = (int) std::nearbyint (h.pitch) - kReach;
    s.length = std::log (std::clamp (h.seconds, 0.03f, 4.0f));
    float top = -1.0e30f, total = 0.0f;
    const auto inside = [this, &s] (int k) { return s.lowest + k >= 0 && s.lowest + k < kRows && (free || ((allowed >> pitchClass (s.lowest + k)) & 1) != 0); };
    for (int k = 0; k < kWindow; ++k)
        if (inside (k))
            top = std::max (top, belief[(std::size_t) k]);
    for (int k = 0; k < kWindow; ++k)
        total += s.q[(std::size_t) k] = inside (k) ? std::exp (belief[(std::size_t) k] - top) : 0.0f;
    for (auto& q : s.q)
        q /= std::max (total, 1.0e-30f);
    return s;
}

float SongFilter::alike (const Sung& a, const Sung& b) noexcept
{
    float same = 0.0f;
    const int shift = a.lowest - b.lowest;
    for (int k = std::max (0, -shift); k < std::min (kWindow, kWindow - shift); ++k)
        same += a.q[(std::size_t) k] * b.q[(std::size_t) (k + shift)];
    const float apart = (a.length - b.length) / kRhythm;
    return kTolerant + (1.0f - kTolerant) * same * std::exp (-0.5f * apart * apart);
}

void SongFilter::remember (Rows& again, float found) noexcept
{
    float total = 0.0f;
    for (int n = 0; n < kRows; ++n)
        total += again[(std::size_t) n] *= free || ((allowed >> (n % 12)) & 1) != 0 ? 1.0f : 0.0f;
    const float trust = kTrust * found / (found + kNovel);
    for (std::size_t n = 0; n < coming.size(); ++n)
        coming[n] = (1.0f - trust) * coming[n] + trust * again[n] / std::max (total, 1.0e-9f);
}

void SongFilter::recall() noexcept
{
    Rows again {};
    float found = 0.0f;
    const long long oldest = std::max<long long> (0, sungNotes - kPast);
    for (long long i = oldest; i < sungNotes; ++i)
    {
        float match = 1.0f;
        for (int c = 1; c <= kContext; ++c)
            match *= i - c >= oldest ? compare[(std::size_t) ((sungNotes - c) % kContext) * kPast + (std::size_t) ((i - c) % kPast)] : kTolerant;
        const auto& note = past[(std::size_t) (i % kPast)];
        found += match;
        for (int k = 0; k < kWindow; ++k)
            if (const int n = note.lowest + k; n >= 0 && n < kRows)
                again[(std::size_t) n] += match * note.q[(std::size_t) k];
    }
    remember (again, found);
}

void SongFilter::judge (const Some& some, float centre, float pitch, float length, float blur, Window& likelihood, Window& belief) const noexcept
{
    const int middle = (int) std::nearbyint (pitch);
    const auto count = (std::size_t) some.count;
    std::array<float, kSome> sharp {}, both {};
    for (std::size_t k = 0; k < count; ++k)
        sharp[k] = 1.0f / std::sqrt (some.error[k] * some.error[k] * length * length + blur * blur);
    for (int a = 0; a < kWindow; ++a)
    {
        const int note = middle + a - kReach, at = note - some.lowest;
        const float n = (float) note, apart = pitch - n, far = n - centre;
        const auto chroma = (std::size_t) pitchClass (note);
        const float* usually = some.usual[chroma];
        const bool within = some.linked && at >= 0 && at < kAhead;
        const float* next = some.ahead[(std::size_t) (within ? at : 0)];
        const float step = within ? 1.0f : 0.0f;
        for (std::size_t k = 0; k < count; ++k)
        {
            const float z = (apart - some.offset[k] + (1.0f - some.factor[k]) * far) * sharp[k], r = 1.0f / (1.0f + 0.2f * z * z);
            both[k] = r * r * r * sharp[k] * (usually[k] + step * next[k]);
        }
        const float all = simd::sum (both.data(), some.count), alone = some.usualAll[chroma] + (within ? some.aheadAll[(std::size_t) at] : 0.0f);
        likelihood[(std::size_t) a] = std::log (all / std::max (alone, 1.0e-9f) + 1.0e-9f);
        belief[(std::size_t) a] = std::log (all + 1.0e-9f);
    }
}

void SongFilter::look (float pitch, float seconds, bool over, Window& likelihood, Window& belief, const Chroma* chord) const noexcept
{
    judge (drawn, started ? pivot : pitch, pitch, longer (over ? std::max (seconds, 0.03f) : seconds + 0.12f), over ? kFloor : 0.08f + 0.50f * std::exp (-seconds / 0.11f), likelihood, belief);
    for (int k = 0; k < kWindow; ++k)
    {
        const int n = (int) std::nearbyint (pitch) - kReach + k;
        belief[(std::size_t) k] = likelihood[(std::size_t) k] + std::log ((n >= 0 && n < kRows ? coming[(std::size_t) n] : 0.0f) + 1.0e-9f) + (chord != nullptr ? (*chord)[(std::size_t) pitchClass (n)] : 0.0f);
    }
}

void SongFilter::lookFresh (float pitch, float seconds, Window& belief) const noexcept
{
    Window likelihood {};
    judge (fresh, pitch, pitch, longer (seconds + 0.12f), 0.08f + 0.50f * std::exp (-seconds / 0.11f), likelihood, belief);
}

void SongFilter::relate (const std::vector<Heard>& take, int j) noexcept
{
    last.known = j >= 0;
    if (! last.known)
        return;
    const auto& h = take[(std::size_t) j];
    put (h.pitch, h.seconds);
    blend (h);
    keep (h.pitch);
}

void SongFilter::unlink (const std::vector<Heard>& take, int j, int first, const std::vector<int>& from) noexcept
{
    const int size = (int) take.size();
    if (j + 1 >= size || from[(std::size_t) j + 1] != j)
        return;
    relate (take, j);
    double fade = kMemory;
    for (int i = j + 1; i < size && from[(std::size_t) i] == j; ++i, fade *= kMemory)
        if (const auto& next = take[(std::size_t) i]; i >= first && next.steady > kRest)
        {
            explain (next, false, fade);
            explain (next, true, -fade);
        }
}

void SongFilter::tell (const Heard& h, Reading& r, Sung& note) const noexcept
{
    judge (drawn, pivot, h.pitch, longer (std::max (h.seconds, 0.03f)), kFloor, r.likelihood, r.belief);
    if (h.chorded)
        for (int k = 0; k < kWindow; ++k)
            r.belief[(std::size_t) k] += h.chord[(std::size_t) pitchClass ((int) std::nearbyint (h.pitch) - kReach + k)];
    note = sung (h, r.belief);
    r.expected = coming;
    r.keys = key;
    r.kinds = kind;
    r.singer = facts;
    r.calm = inTune;
}

void SongFilter::nameTake (const std::vector<Heard>& take, int first, const std::vector<int>& from, std::vector<Reading>& out, std::vector<Sung>& notes)
{
    // Read from both ends. What is known from before a stretch is needed from the last one to the first: it is kept every kEvery stretches and made again from
    // there. With no track twice: who wanders says where the reference was, and who stands still finds the key; then, with both, the notes.
    constexpr int kEvery = 32;
    constexpr std::size_t kKept = 3000; // so many stretches are asked once what they say, and it is kept: 60 KB each
    const int size = (int) take.size();
    const std::size_t states = saying.size();
    struct State
    {
        std::vector<float> still; // who stands still
        std::vector<float> wanders;
    };
    std::vector<std::vector<float>> says (take.size() <= kKept ? take.size() : 0), links = says;
    const auto once = [this, states] (std::vector<std::vector<float>>& all, int j, const auto& ask) { // -> saying
        if (! all.empty() && ! all[(std::size_t) j].empty())
        {
            std::copy (all[(std::size_t) j].begin(), all[(std::size_t) j].end(), saying.begin());
            return;
        }
        std::fill (saying.begin(), saying.end(), 0.0f);
        ask();
        if (! all.empty())
            all[(std::size_t) j] = saying;
    };
    const auto listen = [&] (int j) {
        once (says, j, [&] {
            relate (take, from[(std::size_t) j]);
            if (const auto& h = take[(std::size_t) j]; j >= first && h.steady > kRest)
                explain (h, true, 1.0);
        });
    };
    std::vector<Turns> agrees (take.size());
    std::vector<char> asked (take.size(), 0);
    const auto compare_ = [&] (int j, const State& s) { // with what sounded under it: once, by what was known before it
        if (! listening || asked[(std::size_t) j])
            return;
        asked[(std::size_t) j] = 1;
        if (j >= first && take[(std::size_t) j].chorded)
        {
            readBy (s.wanders);
            witness (take[(std::size_t) j], agrees[(std::size_t) j]);
        }
    };
    const auto forward = [&] (int j, State& s) {
        compare_ (j, s);
        listen (j);
        if (! s.still.empty())
            stand (s.still, 1, false);
        const float all = hearOn (s.wanders, agrees[(std::size_t) j], false);
        wander (s.wanders, 1, false, all);
    };

    std::vector<ByName> names (listening ? 0 : take.size());
    std::vector<Places> masses (names.size());
    std::vector<int> around (take.size(), -1);
    std::vector<double> mean (take.size(), 0.0);
    std::array<float, kKeys> byKey {};
    for (std::size_t k = 0; k < byKey.size() && listening; ++k)
        byKey[k] = (std::exp (track[k]) + 1.0e-9f) * (k < 12 ? 12.0f / 0.65f : 12.0f / 0.35f);
    std::vector<State> marks ((std::size_t) (size - 1) / kEvery + 1), before ((std::size_t) kEvery);
    for (const bool deciding : { false, true })
    {
        if (listening && ! deciding)
            continue;
        State state { std::vector<float> (listening || deciding ? 0 : states, 0.0f), std::vector<float> (wanders.size()) };
        begun (state.wanders);
        for (int j = 0; j < size; ++j)
        {
            if (j % kEvery == 0)
                marks[(std::size_t) (j / kEvery)] = state;
            if (j < (size - 1) / kEvery * kEvery)
                forward (j, state);
        }
        State after { std::vector<float> (state.still.size(), 0.0f), std::vector<float> (wanders.size(), 1.0f) };
        for (int block = (size - 1) / kEvery; block >= 0; --block)
        {
            const int begin = block * kEvery, end = std::min (size, begin + kEvery);
            state = marks[(std::size_t) block];
            for (int j = begin; j < end; ++j)
            {
                before[(std::size_t) (j - begin)] = state;
                compare_ (j, state);
                if (j + 1 < end)
                    forward (j, state);
            }
            for (int j = end - 1; j >= begin; --j)
            {
                auto& here = before[(std::size_t) (j - begin)];
                once (links, j, [&] { unlink (take, j, first, from); });
                for (std::size_t k = 0; k < here.still.size(); ++k)
                    here.still[k] += after.still[k] + saying[k];
                const float fair = 1.0f / std::max (hearOn (here.wanders, {}, false), 1.0e-30f);
                for (std::size_t k = 0; k < here.wanders.size(); ++k)
                    here.wanders[k] *= fair * after.wanders[k];
                readBy (here.wanders);
                if (deciding)
                {
                    if (! listening)
                    {
                        byName = names[(std::size_t) j];
                        nameKeys (mean[(std::size_t) j], byKey);
                    }
                    decide (byKey, around[(std::size_t) j]);
                    relate (take, from[(std::size_t) j]);
                    describeNamed();
                    chooseNamed (drawn, true);
                    expectNext();
                    tell (take[(std::size_t) j], out[(std::size_t) j], notes[(std::size_t) j]);
                }
                else
                {
                    masses[(std::size_t) j] = places;
                    standing (here.still);
                    nameByOffset (stood);
                    names[(std::size_t) j] = byName;
                }
                listen (j);
                if (! after.still.empty())
                    stand (after.still, 1, true);
                const float all = hearOn (after.wanders, agrees[(std::size_t) j], true);
                wander (after.wanders, 1, true, all);
            }
        }
        if (deciding)
            break;
        // Where the reference was, and what it was on the whole around every stretch.
        std::vector<double> where (take.size()), sums (take.size()), weights (take.size());
        double so = 0.0, much = 0.0;
        for (std::size_t j = 0; j < take.size(); ++j)
        {
            around[j] = followed (masses[j], j > 0 ? around[j - 1] : -1);
            where[j] = placeIn (masses[j], around[j]);
            sums[j] = so = where[j] + kMemory * so;
            weights[j] = much = 1.0 + kMemory * much;
        }
        so = much = 0.0;
        for (std::size_t j = take.size(); j-- > 0;)
        {
            mean[j] = (sums[j] + so) / (weights[j] + much);
            so = kMemory * (so + where[j]);
            much = kMemory * (much + 1.0);
        }
    }
}

std::vector<SongFilter::Reading> SongFilter::readTake (const std::vector<Heard>& take)
{
    forget();
    std::vector<Reading> out (take.size());
    if (take.empty())
        return out;
    const int size = (int) take.size();
    int first = 0;
    while (first < size && take[(std::size_t) first].steady <= kRested)
        ++first;
    if (first == size)
        first = 0;
    pivot = take[(std::size_t) first].pitch;
    started = true;
    std::vector<int> from (take.size(), -1); // the last stretch before it that rested
    for (int j = 1; j < size; ++j)
        from[(std::size_t) j] = take[(std::size_t) j - 1].steady > kRested ? j - 1 : from[(std::size_t) j - 1];
    std::vector<Sung> notes (take.size());
    if (free)
        nameTake (take, first, from, out, notes);
    else
    {
        // With a key: read from both ends. What is known from before a stretch is needed from the last one to the first: it is kept every kEvery stretches and
        // made again from there.
        constexpr int kEvery = 32;
        const auto states = (std::size_t) (melodies() * singers());
        std::vector<std::vector<double>> marks ((std::size_t) (size - 1) / kEvery + 1), before ((std::size_t) kEvery);
        std::vector<double> after (states, 1.0 / (double) states), state (anybody.begin(), anybody.begin() + (std::ptrdiff_t) states);
        const auto listen = [&] (int j) { // what stretch j says of every state -> verdict
            std::fill_n (verdict.begin(), states, 0.0);
            if (const auto& h = take[(std::size_t) j]; j >= first && h.steady > kRest)
                explain (h, true, 1.0);
        };
        const auto forward = [&] (int j, std::vector<double>& q) {
            relate (take, from[(std::size_t) j]);
            listen (j);
            hearOn (q);
            move (q, kAnew[1], false);
        };
        for (int j = 0; j < size; ++j)
        {
            if (j % kEvery == 0)
                marks[(std::size_t) (j / kEvery)] = state;
            if (j < (size - 1) / kEvery * kEvery)
                forward (j, state);
        }
        for (int block = (size - 1) / kEvery; block >= 0; --block)
        {
            const int begin = block * kEvery, end = std::min (size, begin + kEvery);
            state = marks[(std::size_t) block];
            for (int j = begin; j < end; ++j)
            {
                before[(std::size_t) (j - begin)] = state;
                if (j + 1 < end)
                    forward (j, state);
            }
            for (int j = end - 1; j >= begin; --j)
            {
                auto& here = before[(std::size_t) (j - begin)];
                std::fill_n (verdict.begin(), states, 0.0);
                unlink (take, j, first, from);
                hearOn (here);
                double total = 0.0;
                for (std::size_t k = 0; k < states; ++k)
                    total += here[k] *= after[k];
                for (std::size_t k = 0; k < states; ++k)
                    here[k] /= std::max (total, 1.0e-300);
                relate (take, from[(std::size_t) j]);
                readBy (here);
                describe();
                choose (drawn, true);
                expectNext();
                tell (take[(std::size_t) j], out[(std::size_t) j], notes[(std::size_t) j]);
                listen (j);
                hearOn (after);
                move (after, kAnew[1], true);
            }
        }
    }
    // Where the song went the same way: three notes before and three after, against every other place.
    std::vector<int> rested;
    for (int j = 0; j < size; ++j)
        if (take[(std::size_t) j].steady > kRested)
            rested.push_back (j);
    const int R = (int) rested.size(), half = kContext / 2, ring = 2 * half + 2;
    std::vector<float> rows ((std::size_t) (ring * std::max (R, 1)));
    int filled = 0;
    for (int j = 0, already = 0; j < size; ++j)
    {
        const bool here = take[(std::size_t) j].steady > kRested;
        const int following = already + (here ? 1 : 0); // the first note after this place
        for (; filled < std::min (R, following + half); ++filled)
            for (int i = 0; i < R; ++i)
                rows[(std::size_t) ((filled % ring) * R + i)] = alike (notes[(std::size_t) rested[(std::size_t) filled]], notes[(std::size_t) rested[(std::size_t) i]]);
        const auto pairs = [&] (int a, int b) { return a >= 0 && a < R && b >= 0 && b < R ? rows[(std::size_t) ((a % ring) * R + b)] : kTolerant; };
        Rows again {};
        float found = 0.0f;
        for (int i = 0; i < R; ++i)
        {
            if (here && i == already)
                continue;
            float match = 1.0f;
            for (int c = 1; c <= half; ++c)
                match *= pairs (already - c, i - c) * pairs (following + c - 1, i + c);
            const auto& note = notes[(std::size_t) rested[(std::size_t) i]];
            found += match;
            for (int k = 0; k < kWindow; ++k)
                if (const int n = note.lowest + k; n >= 0 && n < kRows)
                    again[(std::size_t) n] += match * note.q[(std::size_t) k];
        }
        auto& r = out[(std::size_t) j];
        coming = r.expected;
        remember (again, found);
        r.expected = coming;
        for (int k = 0; k < kWindow; ++k)
        {
            const int n = (int) std::nearbyint (take[(std::size_t) j].pitch) - kReach + k;
            r.belief[(std::size_t) k] = r.likelihood[(std::size_t) k] + std::log ((n >= 0 && n < kRows ? coming[(std::size_t) n] : 0.0f) + 1.0e-9f) + (take[(std::size_t) j].chorded ? take[(std::size_t) j].chord[(std::size_t) pitchClass (n)] : 0.0f);
        }
        already = following;
    }
    reset();
    return out;
}
} // namespace zygote::tune
