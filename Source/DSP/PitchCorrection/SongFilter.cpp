#include "DSP/PitchCorrection/SongFilter.h"

#include "DSP/Core/SimdKernels.h"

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
    constexpr double kMemory = 0.993, kTurn = 6.283185307179586, kSure = 0.25, kKnown = 0.3;
    constexpr double kWalk = 0.07, kAnew[] { 0.01, 0.002 }; // semitones from stretch to stretch; how likely somebody else might as well sing from here on: live, in a take
    constexpr float kFirm = 0.6f;                           // how sure the notes of the key must be to be kept
    constexpr double kAfterAll = 0.25, kOften = 0.98, kAsFlat = 0.5; // a singer who is remembered: how likely it is somebody else; see filter.py
    constexpr float kLinked = 0.5f; // how much a note follows from the last one that rested; the rest is how usual it is
    constexpr float kRested = 0.06f, kBeyond = 2.0e-5f;
    constexpr double kRepeated = 0.25; // with a key set, how much a note says when it is the last one again
    // The memory of phrases: what a note that differs still counts; how much of a match new music is worth; how far a memory is trusted at most;
    // how much the lengths of two notes that agree may differ (one sigma of the logarithm).
    constexpr float kTolerant = 0.2f, kNovel = 0.2f, kTrust = 0.9f, kRhythm = 0.35f;
    constexpr float kRest = 0.01f, kFull = 0.15f, kStrange = 0.06f, kFloor = 0.06f, kPeak = 0.3796f;
    constexpr double kAgrees = 0.25;   // how much it counts, for the names of the notes, that they agree with a backing track: stretch after stretch says the same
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
        for (auto& v : offKey[none])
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
                        if (none)
                            for (int u = 0; u < kTurns; ++u)
                            {
                                double here = 0.0;
                                for (const auto& w : kCrowds[who].offset)
                                {
                                    const double sd = std::sqrt (w[2] * w[2] + 12.25 * (1.0 - kFactor[s]) * (1.0 - kFactor[s]) + 0.0025), z = (o + u - kTurns / 2 - w[1]) / sd;
                                    here += w[0] * std::exp (-0.5 * z * z) / sd;
                                }
                                offKey[who][(std::size_t) u].push_back (kCrowds[who].factor[s] * kCrowds[who].error[e] * here);
                            }
                    }
                }
        }
    }
    const auto most = (std::size_t) std::max (kMelodyKinds * padded (kSet), kMelodies * padded (kFree)), wide = (std::size_t) padded (kSet);
    sum.assign (most, 0.0);
    post = verdict = walks = onward = anybody = known_ = sum;
    for (std::size_t d = 0; d < strides.size(); ++d)
        strides[d] = std::exp (-0.5 * (double) (d * d) / (kFine * kFine * kWalk * kWalk));
    prior.assign (wide, 0.0);
    each = prior;
    near.assign (kWindow * wide, 0.0f);
    fit.assign (most, 0.0f);
    share = fit;
    pair.assign (wide, 0.0f);
    one = pair;
    table.assign ((std::size_t) (kAhead * padded (kFree)), 0.0f);
    last = { false, 0, 0.0f, near, fit };
    for (auto* v : { &common, &mass })
        for (auto& t : *v)
            t.assign ((std::size_t) padded (kFree), 0.0f);
    said.assign ((std::size_t) (12 * padded (kFree)), 0.0f);
    for (auto* some : { &drawn, &fresh })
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
    std::fill (sum.begin(), sum.end(), 0.0);
    std::fill (known_.begin(), known_.end(), 0.0);
    walks = anybody; // both have the same size: nothing is allocated
    started = last.known = false;
    pivot = 0.0f;
    circle = known = side = turned = 0.0;
    turnsNow = 0;
    anchor.fill (1.0f / kKeys);
    sungNotes = 0;
    agreed.fill (0.0);
    often.fill (0.0);
    usually_.fill (0.0);
    noted = sangFor = 0.0;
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
    m.key = key;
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
    const int S = singers(), P = melodies();
    double total = 0.0;
    for (int i = 0; i < P; ++i)
        for (int k = 0; k < S; ++k)
        {
            double place = 0.0;
            if (free)
            {
                for (int u = -2; u <= 2; ++u)
                    if (const int at = k / kLevel - kFine / 2 + kFine * u + 2 * kFine; at >= 0 && at < (int) wide.size())
                    {
                        const int first = i % kKeys, named = first - first % 12 + pitchClass (first - u);
                        place += (m.keyFound ? (double) m.key[(std::size_t) named] : (named < 12 ? 0.65 : 0.35) / 12.0) * wide[(std::size_t) at];
                    }
            }
            else
                place = wide[(std::size_t) (k / kLevel)];
            total += walks[(std::size_t) (i * S + k)] = place * (double) kKindShare[free ? i / kKeys : i] * (double) m.habit[(std::size_t) (k % kLevel)];
        }
    if (total <= 0.0)
    {
        walks = anybody;
        return;
    }
    for (std::size_t i = 0; i < (std::size_t) (P * S); ++i)
    {
        walks[i] = (1.0 - kAfterAll) * walks[i] / total + kAfterAll * anybody[i];
        known_[i] = std::log (std::max (walks[i], 1.0e-300) / std::max (anybody[i], 1.0e-300));
    }
    if (free && m.keyFound)
        anchor = m.key;
}

void SongFilter::noteSinger() noexcept
{
    for (auto& v : often)
        v *= kOften;
    for (auto& v : usually_)
        v *= kOften;
    noted = kOften * noted + 1.0;
    for (int u = 0; u < (free ? kTurns : 1); ++u)
        for (int k = 0; k < singers(); ++k)
        {
            const double p = free ? (double) mass[(std::size_t) u][(std::size_t) k] : each[(std::size_t) k];
            often[(std::size_t) std::clamp (k / kLevel + (free ? kFine * (u - kTurns / 2) + 2 * kFine - kFine / 2 : 0), 0, 28)] += p;
            usually_[(std::size_t) (k % kLevel)] += p;
        }
}

void SongFilter::reset() noexcept
{
    kept = {};
    forget();
    if (! sum.empty())
        draw();
}

void SongFilter::move (int semitones) noexcept
{
    pivot += (float) semitones;
    last.middle += semitones;
    last.pitch += (float) semitones;
    for (auto& n : past)
        n.lowest += semitones;
}

void SongFilter::setKey (std::uint16_t mask, bool minor) noexcept
{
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
    draw();
}

void SongFilter::setBoldness (float amount) noexcept
{
    amount = std::clamp (amount, 0.0f, 1.0f);
    if (amount == bold)
        return;
    bold = amount;
    if (! sum.empty())
    {
        expectSinger();
        draw();
    }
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
    expectSinger();
    draw();
}

void SongFilter::expectSinger() noexcept
{
    for (std::size_t k = 0; k < (std::size_t) singers(); ++k)
        prior[k] = std::log ((1.0 - (double) bold) * crowd[free][0][k] + (double) bold * crowd[free][1][k]);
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
    if (free)
    {
        for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
            for (std::size_t u = 0; u < (std::size_t) kTurns; ++u)
                common[u][k] = (float) (((1.0 - (double) bold) * offKey[0][u][k] + (double) bold * offKey[1][u][k]) / std::exp (prior[k]));
        for (std::size_t k = 0; k < foundKey.size(); ++k)
            foundKey[k] = std::log ((k < 12 ? 0.65f : 0.35f) / 12.0f);
        turnAll ({});
        chooseTurned (fresh, false);
    }
    else
        choose (fresh, false);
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
        for (int k = 0; k < S; ++k)
            verdict[(std::size_t) (m * S + k)] += weight * (double) one[(std::size_t) k];
    }
}

void SongFilter::learn (float pitch, float seconds, float steady, const Chroma* chord) noexcept
{
    Heard h { pitch, seconds, steady };
    if (chord != nullptr)
    {
        h.chorded = true;
        h.chord = *chord;
    }
    const auto states = (std::size_t) (melodies() * singers());
    noteSinger();
    sangFor += seconds;
    std::fill_n (verdict.begin(), states, 0.0);
    const bool rested = steady > kRested;
    if (! started && rested)
    {
        started = true; // the first stretch that rested is where the offset is counted
        pivot = pitch;
    }
    if (started && steady > kRest)
    {
        if (rested)
        {
            // What it is believed to be, before it teaches anything; and how alike it is to every note before it.
            Window likelihood {}, belief {};
            judge (drawn, sungNotes > 0 ? pivot : pitch, pitch, longer (std::max (seconds, 0.03f)), kFloor, likelihood, belief);
            if (h.chorded)
                for (int k = 0; k < kWindow; ++k)
                    belief[(std::size_t) k] += h.chord[(std::size_t) pitchClass ((int) std::nearbyint (pitch) - kReach + k)];
            const Sung now = sung (h, belief);
            float* to = compare.data() + (std::size_t) (sungNotes % kContext) * kPast;
            for (long long i = std::max<long long> (0, sungNotes - kPast + 1); i < sungNotes; ++i)
                to[(std::size_t) (i % kPast)] = alike (now, past[(std::size_t) (i % kPast)]);
            past[(std::size_t) (sungNotes % kPast)] = now;
            ++sungNotes;
        }
        if (byTrack() && h.chorded)
        {
            std::array<double, kTurns> tells {};
            witness (h, tells);
            for (std::size_t u = 0; u < agreed.size(); ++u)
                agreed[u] += tells[u];
        }
        explain (h, true, 1.0);
        if (rested)
            keep (pitch);
    }
    for (auto& a : agreed)
        a *= kMemory;
    if (free)
        for (std::size_t i = 0; i < states; ++i)
            sum[i] = (sum[i] + verdict[i]) * kMemory;
    hearOn (walks);
    move (walks, kAnew[0], false);
    draw();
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
    // The offset goes up or down by some sevenths of a semitone. With no key set over the edge of the circle too: a semitone up is the same song in the
    // next key. back: how well what comes after agrees with every state, one stretch before.
    constexpr int reachOf = 3;
    const int S = singers(), P = melodies(), offsets = free ? kFine : 4 * kFine + 1;
    std::fill_n (onward.begin(), P * S, 0.0);
    for (int from = 0; from < offsets; ++from)
    {
        double all = 0.0;
        for (int d = -reachOf; d <= reachOf; ++d)
            all += free || (from + d >= 0 && from + d < offsets) ? strides[(std::size_t) std::abs (d)] : 0.0;
        for (int d = -reachOf; d <= reachOf; ++d)
        {
            if (! free && (from + d < 0 || from + d >= offsets))
                continue;
            const int over = from + d < 0 ? -1 : (from + d >= offsets ? 1 : 0), to = from + d - over * offsets;
            const double w = strides[(std::size_t) std::abs (d)] / all;
            for (int m = 0; m < P; ++m)
            {
                const int tonic = m % 12, next = free ? m - tonic + (tonic + over + 12) % 12 : m;
                const double* a = q.data() + (back ? next * S + to * kLevel : m * S + from * kLevel);
                double* b = onward.data() + (back ? m * S + from * kLevel : next * S + to * kLevel);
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

void SongFilter::believe (const double* evidence) noexcept
{
    const int S = singers(), P = melodies();
    double top = -1.0e30, total = 0.0;
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
        {
            const auto i = (std::size_t) (m * S + k);
            top = std::max (top, post[i] = (double) usual[(std::size_t) m] + prior[(std::size_t) k] + (evidence != nullptr ? known_[i] + evidence[i] : 0.0));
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

void SongFilter::follow() noexcept
{
    double x = 0.0, y = 0.0;
    for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
    {
        x += each[k] * std::cos (kTurn * offset[1][k]);
        y += each[k] * std::sin (kTurn * offset[1][k]);
    }
    circle = std::atan2 (y, x) / kTurn;
    known = std::hypot (x, y);
}

void SongFilter::keepSide() noexcept
{
    const double here = circle > 0.0 ? 1.0 : (circle < 0.0 ? -1.0 : 0.0);
    if (std::abs (circle) < kSure || known < kKnown)
        side = 0.0;
    else if (side == 0.0)
        side = here;
    turned = side == 0.0 || side == here ? circle : circle - here;
}

void SongFilter::nameByOffset() noexcept
{
    for (auto& row : byName)
        row.fill (0.0f);
    for (int m = 0; m < kMelodies; ++m)
        for (int k = 0; k < kFree; ++k)
            byName[(std::size_t) (m % kKeys)][(std::size_t) (k / kLevel)] += (float) post[(std::size_t) (m * kFree + k)];
}

void SongFilter::nameKeys (double at, std::array<float, kKeys>& named) const noexcept
{
    named.fill (0.0f);
    for (int f = 0; f < kFine; ++f)
    {
        const int up = (int) std::nearbyint (at - (double) offset[1][(std::size_t) (f * kLevel)]);
        for (int k = 0; k < kKeys; ++k)
            named[(std::size_t) k] += byName[(std::size_t) (k - k % 12 + pitchClass (k + up))][(std::size_t) f];
    }
}

void SongFilter::findKey() noexcept
{
    // Once the notes have a key they keep it, wherever the singer goes: of the names a semitone lower and higher, those with which the song stays in it.
    const auto same = [] (const std::array<float, kKeys>& a, const std::array<float, kKeys>& b) { // a major key and its relative minor have the same notes
        float all = 0.0f;
        for (int k = 0; k < 12; ++k)
            all += (a[(std::size_t) k] + a[(std::size_t) (12 + (k + 9) % 12)]) * (b[(std::size_t) k] + b[(std::size_t) (12 + (k + 9) % 12)]);
        return all;
    };
    float firm = 0.0f;
    for (int k = 0; k < 12; ++k)
        firm = std::max (firm, anchor[(std::size_t) k] + anchor[(std::size_t) (12 + (k + 9) % 12)]);
    std::array<float, kKeys> named {};
    double at = turned;
    if (firm > kFirm)
    {
        float most = -1.0f;
        for (int d : { 0, -1, 1 })
        {
            nameKeys (circle + turnsNow + d, named);
            if (const float like = same (named, anchor) * (d == 0 ? 1.0f : 0.5f); like > most)
            {
                most = like;
                at = circle + turnsNow + d;
            }
        }
    }
    nameKeys (at, anchor);
    turnsNow = (int) std::nearbyint (at - circle);
    for (std::size_t k = 0; k < anchor.size(); ++k)
        foundKey[k] = std::log (anchor[k] + 1.0e-9f);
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
    const int S = singers(), P = melodies(), W = padded (S);
    for (int m = 0; m < P; ++m)
    {
        float* to = share.data() + m * W;
        for (int k = 0; k < S; ++k)
            to[k] = (float) post[(std::size_t) (m * S + k)];
        std::fill (to + S, to + W, 0.0f);
    }
    std::array<float, kMelodies> c {};
    for (int n = 0; n < 12; ++n)
    {
        for (std::size_t m = 0; m < c.size(); ++m)
            c[m] = profile[m][(std::size_t) n];
        simd::combine (said.data() + n * W, c.data(), share.data(), W, P, W);
    }
}

void SongFilter::witness (const Heard& h, std::array<double, kTurns>& says) noexcept
{
    says.fill (0.0);
    const double weight = kAgrees * std::clamp ((h.steady - kRest) / kFull, 0.0f, 1.0f);
    if (! h.chorded || weight == 0.0)
        return;
    put (h.pitch, h.seconds);
    const int W = padded (kFree), middle = (int) std::nearbyint (h.pitch);
    std::array<double, kTurns> with {};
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
            with[(std::size_t) u] += here * std::exp ((double) h.chord[(std::size_t) pitchClass (note - (u - kTurns / 2))]);
    }
    for (std::size_t u = 0; u < says.size(); ++u)
        says[u] = weight * std::log (std::max (with[u] / std::max (all, 1.0e-30), 1.0e-3));
}

void SongFilter::turnAll (const std::array<double, kTurns>& evidence) noexcept
{
    // P (melody, singer, turn): what the voice says, how usual so large an offset is, P (the key the song is in then | track), and how well what
    // was sung agreed with it.
    sayRaw();
    const int W = padded (kFree);
    float top = -1.0e30f;
    for (int u = 0; u < kTurns; ++u)
        for (int m = 0; m < kMelodies; ++m)
        {
            const int sungIn = m % kKeys, named = sungIn - sungIn % 12 + pitchClass (sungIn - (u - kTurns / 2));
            top = std::max (top, how[(std::size_t) u][(std::size_t) m] = (listening ? track : foundKey)[(std::size_t) named] - std::log ((sungIn < 12 ? 0.65f : 0.35f) / 12.0f) + (float) evidence[(std::size_t) u]);
        }
    float total = 0.0f;
    for (std::size_t u = 0; u < how.size(); ++u)
    {
        for (auto& h : how[u])
            h = std::exp (h - top);
        simd::combine (mass[u].data(), how[u].data(), share.data(), W, kMelodies, W);
        for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
            total += mass[u][k] *= common[u][k];
    }
    for (std::size_t u = 0; u < how.size(); ++u)
    {
        for (auto& h : how[u])
            h /= std::max (total, 1.0e-30f);
        for (auto& v : mass[u])
            v /= std::max (total, 1.0e-30f);
    }
}

void SongFilter::describeTurned() noexcept
{
    const int W = padded (kFree);
    key.fill (0.0f);
    kind.fill (0.0f);
    double mean[3] {}, square[3] {}, calmly = 0.0;
    const double size[kErrors] { std::log ((double) kError[0]), std::log ((double) kError[1]), std::log ((double) kError[2]) };
    for (int m = 0; m < kMelodies; ++m)
        kind[(std::size_t) (m / kKeys)] += std::accumulate (share.begin() + m * W, share.begin() + m * W + kFree, 0.0f);
    for (int u = 0; u < kTurns; ++u)
    {
        const auto& m_ = mass[(std::size_t) u];
        for (int m = 0; m < kMelodies; ++m)
        {
            float part = 0.0f;
            for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
                part += share[(std::size_t) (m * W) + k] * common[(std::size_t) u][k];
            key[(std::size_t) (m % kKeys - m % 12 + pitchClass (m - (u - kTurns / 2)))] += part * how[(std::size_t) u][(std::size_t) m];
        }
        for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
        {
            const double v[] { (double) offset[1][k] + u - kTurns / 2, factor[1][k] - 1.0, size[k % kErrors] };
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

void SongFilter::chooseTurned (Some& some, bool linked) noexcept
{
    const int W = padded (kFree);
    some.linked = linked = linked && last.known;
    some.lowest = last.middle - kReach - kFar / 2;
    some.count = kSome;
    const float plain = linked ? 1.0f - kLinked : 1.0f;
    some.usual.clear();
    some.ahead.clear();
    std::array<bool, kTurns> counts {}; // turns nobody believes in are left out
    std::array<float, kMelodies> c {};
    for (std::size_t u = 0; u < (std::size_t) kTurns; ++u)
    {
        const int up = (int) u - kTurns / 2;
        const auto at = u * (std::size_t) W;
        for (std::size_t k = 0; k < (std::size_t) W; ++k)
        {
            const auto of = std::min (k, (std::size_t) kFree - 1);
            some.offset[at + k] = offset[1][of] + (float) up;
            some.factor[at + k] = factor[1][of];
            some.error[at + k] = error[1][of];
        }
        counts[u] = std::accumulate (mass[u].begin(), mass[u].end(), 0.0f) > 1.0e-7f;
        for (int n = 0; n < 12 && counts[u]; ++n)
        {
            for (std::size_t m = 0; m < c.size(); ++m)
                c[m] = profile[m][(std::size_t) n] * how[u][m];
            simd::combine (one.data(), c.data(), share.data(), W, kMelodies, W);
            float* to = some.usual[(std::size_t) pitchClass (n - up)] + at;
            for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
                to[k] = plain * factor[1][k] * common[u][k] * one[k];
        }
    }
    if (linked)
        for (int i = 0; i < kMelodies * W; ++i)
            share[(std::size_t) i] /= last.whole[(std::size_t) i];
    for (std::size_t u = 0; u < (std::size_t) kTurns && linked; ++u)
    {
        if (! counts[u])
            continue;
        std::fill (table.begin(), table.end(), 0.0f);
        for (int b = kReach - reach(); b <= kReach + reach(); ++b)
        {
            const auto chroma = (std::size_t) pitchClass (last.middle + b - kReach);
            const float* was = last.near.data() + b * W;
            for (int f = 0; f < kFar; ++f)
            {
                for (std::size_t m = 0; m < c.size(); ++m)
                    c[m] = joint[m][chroma][(std::size_t) f] * how[u][m];
                simd::combine (one.data(), c.data(), share.data(), W, kMelodies, W);
                float* t = table.data() + (b + f) * W;
                for (int k = 0; k < W; ++k)
                    t[k] += was[k] * one[(std::size_t) k];
            }
        }
        for (int n = 0; n < kAhead; ++n)
            if (const int before = n + (int) u - kTurns / 2; before >= 0 && before < kAhead)
            {
                float* to = some.ahead[(std::size_t) n] + u * (std::size_t) W;
                const float* t = table.data() + before * W;
                for (std::size_t k = 0; k < (std::size_t) kFree; ++k)
                    to[k] = kLinked * root[1][k] * common[u][k] * t[k];
            }
    }
    for (std::size_t n = 0; n < 12; ++n)
        some.usualAll[n] = std::accumulate (some.usual[n], some.usual[n] + some.count, 0.0f);
    for (std::size_t n = 0; n < some.aheadAll.size(); ++n)
        some.aheadAll[n] = std::accumulate (some.ahead[n], some.ahead[n] + some.count, 0.0f);
}

void SongFilter::draw() noexcept
{
    if (free && ! listening)
    {
        believe (sum.data());
        follow();
        if (! started)
            circle = 0.0;
        keepSide();
        nameByOffset();
        findKey();
    }
    readBy (walks);
    if (free)
    {
        turnAll (listening ? agreed : std::array<double, kTurns> {});
        describeTurned();
        if (listening) // should the track fall silent for good, the song goes on in its key
        {
            anchor = key;
            turnsNow = 0;
        }
        chooseTurned (drawn, true);
    }
    else
    {
        describe();
        choose (drawn, true);
    }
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
        const float all = std::accumulate (both.begin(), both.begin() + some.count, 0.0f), alone = some.usualAll[chroma] + (within ? some.aheadAll[(std::size_t) at] : 0.0f);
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

std::vector<SongFilter::Reading> SongFilter::readTake (const std::vector<Heard>& take)
{
    forget();
    std::vector<Reading> out (take.size());
    if (take.empty())
        return out;
    const int size = (int) take.size();
    const auto states = (std::size_t) (melodies() * singers());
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
    const auto relate = [&] (int j) {
        last.known = j >= 0;
        if (last.known)
        {
            put (take[(std::size_t) j].pitch, take[(std::size_t) j].seconds);
            blend (take[(std::size_t) j]);
            keep (take[(std::size_t) j].pitch);
        }
    };
    const auto tell = [&] (int j) { // what stretch j says of every state -> verdict
        std::fill_n (verdict.begin(), states, 0.0);
        if (const auto& h = take[(std::size_t) j]; j >= first && h.steady > kRest)
            explain (h, true, 1.0);
    };
    // Read from both ends, and more than once: with no key set, first the one who stands still, who finds the key, or with a backing track what it says of
    // every stretch; then the singer who walks, who finds the notes. What is known from before a stretch is needed from the last one to the first: it
    // is kept every kEvery stretches and made again from there.
    enum class Pass { key, track, notes };
    constexpr int kEvery = 32;
    std::vector<std::vector<double>> marks ((std::size_t) (size - 1) / kEvery + 1), before ((std::size_t) kEvery);
    std::vector<double> after (states), state (states);
    std::vector<std::array<double, kTurns>> tells (byTrack() ? take.size() : 0), agrees = tells; // what sounded under every stretch, and under all the others
    std::vector<std::array<std::array<float, kFine>, kKeys>> names (free && ! listening ? take.size() : 0);
    std::vector<std::array<double, 2>> places (names.size()); // the offset on its circle, and how well it is known
    std::vector<std::array<float, kKeys>> keysFound (names.size());
    std::vector<Sung> notes (take.size());
    const auto run = [&] (Pass pass) {
        const bool still = pass == Pass::key;
        const auto forward = [&] (int j, std::vector<double>& q) {
            relate (from[(std::size_t) j]);
            tell (j);
            if (still)
                for (std::size_t k = 0; k < states; ++k)
                    q[k] = (q[k] + verdict[k]) * kMemory;
            else
            {
                hearOn (q);
                move (q, kAnew[1], false);
            }
        };
        if (still)
            std::fill (state.begin(), state.end(), 0.0);
        else
            std::copy_n (anybody.begin(), states, state.begin());
        for (int j = 0; j < size; ++j)
        {
            if (j % kEvery == 0)
                marks[(std::size_t) (j / kEvery)] = state;
            if (j < (size - 1) / kEvery * kEvery)
                forward (j, state);
        }
        std::fill (after.begin(), after.end(), still ? 0.0 : 1.0 / (double) states);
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
                const auto& h = take[(std::size_t) j];
                auto& known_ = before[(std::size_t) (j - begin)];
                // What comes after a stretch counts without the link to it, or its own pitch would come back that way.
                std::fill_n (verdict.begin(), states, 0.0);
                if (j + 1 < size && from[(std::size_t) j + 1] == j)
                {
                    relate (j);
                    double fade = kMemory;
                    for (int i = j + 1; i < size && from[(std::size_t) i] == j; ++i, fade *= kMemory)
                        if (const auto& next = take[(std::size_t) i]; i >= first && next.steady > kRest)
                        {
                            explain (next, false, fade);
                            explain (next, true, -fade);
                        }
                }
                if (still)
                    for (std::size_t k = 0; k < states; ++k)
                        known_[k] += after[k] + verdict[k];
                else
                {
                    hearOn (known_);
                    double total = 0.0;
                    for (std::size_t k = 0; k < states; ++k)
                        total += known_[k] *= after[k];
                    for (std::size_t k = 0; k < states; ++k)
                        known_[k] /= std::max (total, 1.0e-300);
                }
                relate (from[(std::size_t) j]);
                if (still)
                {
                    believe (known_.data());
                    follow();
                    nameByOffset();
                    names[(std::size_t) j] = byName;
                    places[(std::size_t) j] = { circle, known };
                }
                else
                    readBy (known_);
                if (pass == Pass::track)
                {
                    sayRaw();
                    if (j >= first)
                        witness (h, tells[(std::size_t) j]);
                }
                if (pass == Pass::notes)
                {
                    if (free)
                    {
                        if (! listening)
                            foundKey = keysFound[(std::size_t) j];
                        turnAll (listening ? agrees[(std::size_t) j] : std::array<double, kTurns> {});
                        describeTurned();
                        chooseTurned (drawn, true);
                    }
                    else
                    {
                        describe();
                        choose (drawn, true);
                    }
                    expectNext();
                    auto& r = out[(std::size_t) j];
                    judge (drawn, pivot, h.pitch, longer (std::max (h.seconds, 0.03f)), kFloor, r.likelihood, r.belief);
                    if (h.chorded)
                        for (int k = 0; k < kWindow; ++k)
                            r.belief[(std::size_t) k] += h.chord[(std::size_t) pitchClass ((int) std::nearbyint (h.pitch) - kReach + k)];
                    notes[(std::size_t) j] = sung (h, r.belief);
                    r.expected = coming;
                    r.keys = key;
                    r.kinds = kind;
                    r.singer = facts;
                    r.calm = inTune;
                }
                tell (j);
                if (still)
                    for (std::size_t k = 0; k < states; ++k)
                        after[k] = (after[k] + verdict[k]) * kMemory;
                else
                {
                    hearOn (after);
                    move (after, kAnew[1], true);
                }
            }
        }
    };
    if (free && ! listening)
    {
        run (Pass::key);
        for (std::size_t j = 0; j < names.size(); ++j)
        {
            circle = places[j][0];
            known = places[j][1];
            keepSide();
            byName = names[j];
            findKey();
            keysFound[j] = foundKey;
        }
    }
    else if (byTrack())
    {
        run (Pass::track);
        for (std::size_t u = 0; u < (std::size_t) kTurns; ++u)
            for (const bool back : { false, true })
            {
                double so = 0.0;
                for (std::size_t i = 0; i < tells.size(); ++i)
                {
                    const std::size_t j = back ? tells.size() - 1 - i : i;
                    agrees[j][u] += so;
                    so = kMemory * (so + tells[j][u]);
                }
            }
    }
    run (Pass::notes);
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
