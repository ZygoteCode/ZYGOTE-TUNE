#include "DSP/HarmonicContext/BackingHarmony.h"

#include "DSP/HarmonicContext/BackingTables.h"
#include "DSP/PitchCorrection/MelodyTables.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace zygote::tune
{
namespace
{
    constexpr double kMemory = 90.0;     // seconds: a song may change key
    constexpr double kSharp = 8.0;       // how clearly one triad is told from the others
    // Changes of key: how usual every move up is (0 to 11 semitones); how likely one is, by the second, and how sure of it one must be to follow; how much of a
    // resemblance is chroma, bass, major and minor triads; what a difference of resemblance is worth, in nats. Learned on 260 songs of the training side.
    constexpr double kUp[12] { 0.0, 0.36, 0.32, 0.08, 0.03, 0.05, 0.0, 0.03, 0.0, 0.04, 0.05, 0.04 };
    constexpr double kRecent = 0.004, kSure = 0.8, kPart[4] { 0.20, 0.53, 0.10, 0.17 };
    struct Window
    {
        int blocks;
        double worth;
    };
    constexpr Window kWindows[] { { 6, 6.7 }, { 10, 7.5 }, { 20, 9.0 } }; // so many blocks of half a second are the last seconds
    constexpr double kBack = 0.5; // playback starts again: how likely a song that had changed key is back in the one before
    constexpr double kHeld = 0.7;        // a note is asked of again and again over the same chord: chosen with the whole engine, on training songs
} // namespace

void BackingHarmony::prepare (double hopSeconds)
{
    hop = hopSeconds > 0.0 ? hopSeconds : 0.05;
    keepOne = std::exp (-hop / kMemory);
    frames = std::max (1, (int) std::lround (0.5 / hop));
    past.assign (kRing, {});
    blocks.assign (kBlocks, {});
    reset();
}

void BackingHarmony::reset() noexcept
{
    weight = scaleSure = 0.0;
    sums.fill (0.0);
    key.fill (-std::log ((float) kKeys));
    usualHere.fill (1.0f / 12.0f);
    likely = 0;
    old = going = {};
    filled = inside = net = 0;
    restart();
}

void BackingHarmony::restart() noexcept
{
    count = 0;
    std::fill (past.begin(), past.end(), Past {});
    // The last seconds are the past now.
    const auto add = [this] (Block& b) {
        for (std::size_t k = 0; k < b.sums.size(); ++k)
            old.sums[k] += b.sums[k];
        old.frames += b.frames;
        b = {};
    };
    for (int k = 0; k < filled; ++k)
        add (blocks[(std::size_t) k]);
    add (going);
    filled = inside = 0;
    maybe.fill (0.0);
    doubtful = net != 0 ? 10 : 0;
    if (net != 0)
        maybe[(std::size_t) (12 - net)] = kBack;
}

BackingHarmony::Features BackingHarmony::turned (const Features& f, int up) noexcept
{
    Features g {};
    for (int k = 0; k < kFeatures; ++k)
        g[(std::size_t) (k - k % 12 + (k % 12 + up + 12) % 12)] = f[(std::size_t) k];
    return g;
}

std::uint16_t BackingHarmony::scaleOf (int k) noexcept
{
    const unsigned scale = k < 12 ? 0x0AB5u : 0x05ADu, root = (unsigned) (k % 12);
    return (std::uint16_t) (((scale << root) | (scale >> (12u - root))) & 0x0FFFu);
}

void BackingHarmony::push (const BackingFrame& f) noexcept
{
    auto& now = past[(std::size_t) (count++ % kRing)];
    now = { f.time, f.chroma, {}, f.sounding };
    for (auto& s : old.sums)
        s *= keepOne;
    old.frames *= keepOne;
    const auto over = [this] { // the frame has been counted
        if (++inside < frames)
            return;
        if (filled == kBlocks)
        {
            for (std::size_t k = 0; k < old.sums.size(); ++k)
                old.sums[k] += blocks[0].sums[k];
            old.frames += blocks[0].frames;
            std::move (blocks.begin() + 1, blocks.end(), blocks.begin());
            --filled;
        }
        blocks[(std::size_t) filled++] = going;
        going = {};
        inside = 0;
        compare();
        doubtful = std::max (0, doubtful - 1);
    };
    if (! f.sounding)
    {
        over();
        conclude();
        return;
    }

    // How much every pitch class sounds, how much in the bass, and which triads are played.
    double mean = 0.0, spread = 0.0;
    for (const float c : f.chroma)
        mean += c / 12.0;
    for (const float c : f.chroma)
        spread += (c - mean) * (c - mean) / 12.0;
    spread = std::sqrt (spread) + 1.0e-6;
    std::array<double, 24> triad {};
    const double hit = std::sqrt (3.0) / 12.0, miss = -1.0 / std::sqrt (3.0) / 12.0; // three notes of twelve, brought to mean 0 and deviation 1
    double top = -1.0e9, total = 0.0;
    for (int r = 0; r < 12; ++r)
        for (int minor = 0; minor < 2; ++minor)
        {
            double fit = 0.0;
            for (int n = 0; n < 12; ++n)
            {
                const int d = (n - r + 12) % 12;
                fit += (f.chroma[(std::size_t) n] - mean) / spread * (d == 0 || d == 7 || d == (minor != 0 ? 3 : 4) ? hit : miss);
            }
            top = std::max (top, triad[(std::size_t) (12 * minor + r)] = kSharp * fit);
        }
    for (auto& t : triad)
        total += t = std::exp (t - top);
    for (std::size_t k = 0; k < triad.size(); ++k)
        now.triads[k] = (float) (triad[k] /= total);
    going.frames += 1.0;
    for (std::size_t n = 0; n < 12; ++n)
    {
        going.sums[n] += f.chroma[n];
        going.sums[12 + n] += f.bass[n];
        going.sums[24 + n] += triad[n];
        going.sums[36 + n] += triad[12 + n];
    }
    over();
    conclude();
}

void BackingHarmony::compare() noexcept
{
    const bool back = net != 0 && doubtful > 0;
    if (! back)
        maybe.fill (0.0);
    double most = 0.0;
    int follow = 0, since = 0;
    for (const auto& [last, worth] : kWindows)
    {
        if (filled < last)
            continue;
        Block now, before = old;
        for (int k = 0; k < filled; ++k)
        {
            auto& to = k < filled - last ? before : now;
            for (std::size_t i = 0; i < to.sums.size(); ++i)
                to.sums[i] += blocks[(std::size_t) k].sums[i];
            to.frames += blocks[(std::size_t) k].frames;
        }
        if (now.frames < 0.6 * last * frames || before.frames * hop < 5.0) // hardly anything, or nothing to compare it with
            continue;
        // Correlation of the two, one moved against the other, part by part.
        const auto fair = [] (const Block& b) {
            Features z = b.sums;
            for (std::size_t part = 0; part < 4; ++part)
            {
                double mean = 0.0, spread = 0.0;
                for (std::size_t n = 0; n < 12; ++n)
                    mean += (z[12 * part + n] /= b.frames) / 12.0;
                for (std::size_t n = 0; n < 12; ++n)
                    spread += (z[12 * part + n] - mean) * (z[12 * part + n] - mean) / 12.0;
                for (std::size_t n = 0; n < 12; ++n)
                    z[12 * part + n] = (z[12 * part + n] - mean) / (std::sqrt (spread) + 1.0e-6);
            }
            return z;
        };
        const Features a = fair (now), b = fair (before);
        std::array<double, 12> z {};
        for (int up = 0; up < 12; ++up)
            for (int part = 0; part < 4; ++part)
                for (int n = 0; n < 12; ++n)
                    z[(std::size_t) up] += kPart[part] / 12.0 * a[(std::size_t) (12 * part + (n + up) % 12)] * b[(std::size_t) (12 * part + n)];
        const double stays = z[0];
        const double recent = kRecent * last * frames * hop;
        double total = 1.0 - recent;
        for (int up = 1; up < 12; ++up)
        {
            const double usual = back && up == 12 - net ? kBack : recent * kUp[up];
            total += z[(std::size_t) up] = usual * std::exp (worth * (z[(std::size_t) up] - stays));
        }
        z[0] = 0.0;
        double moves = 0.0;
        for (auto& p : z)
            moves += p /= total;
        if (moves > most || back)
        {
            most = moves;
            maybe = z;
        }
        const int best = (int) (std::max_element (z.begin(), z.end()) - z.begin());
        if ((last >= 10 || back) && follow == 0 && z[(std::size_t) best] > kSure)
        {
            follow = best;
            since = last;
        }
    }
    if (follow == 0)
        return;
    old.sums = turned (old.sums, follow); // what was before them is the same song, moved
    for (int k = 0; k < filled - since; ++k)
        blocks[(std::size_t) k].sums = turned (blocks[(std::size_t) k].sums, follow);
    net = (net + follow) % 12;
    maybe.fill (0.0);
    doubtful = 0;
}

BackingHarmony::Memory BackingHarmony::remember() const noexcept
{
    Memory m;
    m.seconds = (float) std::min (weight * hop, 20.0); // the track may be another one by then
    const Features first = turned (sums, 12 - net);
    for (std::size_t k = 0; k < sums.size() && weight > 0.0; ++k)
        m.mean[k] = (float) (first[k] / weight);
    return m;
}

void BackingHarmony::recall (const Memory& m) noexcept
{
    reset();
    if (! (m.seconds > 0.5f))
        return;
    old.frames = m.seconds / hop;
    for (std::size_t k = 0; k < sums.size(); ++k)
        old.sums[k] = m.mean[k] * old.frames;
    conclude();
}

void BackingHarmony::conclude() noexcept
{
    sums = old.sums;
    weight = old.frames;
    for (int k = 0; k <= filled; ++k)
    {
        const Block& b = k < filled ? blocks[(std::size_t) k] : going;
        for (std::size_t i = 0; i < sums.size(); ++i)
            sums[i] += b.sums[i];
        weight += b.frames;
    }
    if (weight <= 0.0)
        return;
    // log P (key): a weighted sum of all that, turned to every tonic; believed as much as the seconds heard deserve.
    const double seconds = weight * hop, at = std::log (std::max (seconds, 0.5));
    double gain = kBackingGain[0];
    constexpr int last = (int) std::size (kBackingSeconds) - 1;
    for (int k = 0; k < last; ++k)
        if (const double a = std::log ((double) kBackingSeconds[k]), b = std::log ((double) kBackingSeconds[k + 1]); at >= a)
            gain = kBackingGain[k] + std::min (1.0, (at - a) / (b - a)) * (kBackingGain[k + 1] - kBackingGain[k]);
    gain *= std::min (1.0, seconds);
    std::array<double, kKeys> ln {};
    double top = -1.0e9;
    for (int k = 0; k < kKeys; ++k)
    {
        double s = 0.0;
        for (int part = 0; part < 4; ++part)
            for (int d = 0; d < 12; ++d)
                s += kBackingKey[k / 12][12 * part + d] * sums[(std::size_t) (12 * part + (k + d) % 12)];
        top = std::max (top, ln[(std::size_t) k] = gain * s / weight);
    }
    double total = 0.0;
    for (const double v : ln)
        total += std::exp (v - top);
    for (auto& v : ln)
        v = std::exp (v - top) / total;
    const double moves = std::accumulate (maybe.begin(), maybe.end(), 0.0);
    for (int k = 0; k < kKeys; ++k) // not sure yet that the song changed key: both
    {
        double p = (1.0 - moves) * ln[(std::size_t) k];
        for (int up = 1; up < 12; ++up)
            p += maybe[(std::size_t) up] * ln[(std::size_t) (k - k % 12 + (k % 12 - up + 12) % 12)];
        key[(std::size_t) k] = (float) std::log (p + 1.0e-12);
    }
    likely = (int) std::distance (key.begin(), std::max_element (key.begin(), key.end()));
    const int relative = likely < 12 ? 12 + (likely + 9) % 12 : (likely + 3) % 12;
    scaleSure = std::exp ((double) key[(std::size_t) likely]) + std::exp ((double) key[(std::size_t) relative]);
    // How usual the notes of a melody are over it, whichever key it is.
    usualHere.fill (0.0f);
    for (int k = 0; k < kKeys; ++k)
        for (int d = 0; d < 12; ++d)
            usualHere[(std::size_t) ((k + d) % 12)] += std::exp (key[(std::size_t) k]) * kKindDegrees[0][k / 12][d];
    const float sum = std::accumulate (usualHere.begin(), usualHere.end(), 0.0f);
    for (auto& u : usualHere)
        u /= std::max (sum, 1.0e-9f);
}

bool BackingHarmony::under (double begin, double end, double lasted, double rate, bool keySet, int root, bool minor, Chroma& ln) const noexcept
{
    if (! heard())
        return false;
    Chroma usual {}, from {};
    if (keySet)
        for (int d = 0; d < 12; ++d)
            usual[(std::size_t) ((root + d) % 12)] = kKindDegrees[0][minor ? 1 : 0][d];
    if (! agree (begin - 0.03 * rate, end, lasted, keySet ? &usual : nullptr, from))
        return false;
    for (int d = 0; d < 12; ++d) // the filter counts from the tonic when a key is set
        ln[(std::size_t) d] = from[(std::size_t) ((d + (keySet ? root : 0)) % 12)];
    return true;
}

bool BackingHarmony::agree (double begin, double end, double lasted, const Chroma* usual, Chroma& ln) const noexcept
{
    ln.fill (0.0f);
    std::array<float, 36> mean {}; // chroma, triads
    int some = 0;
    for (long long i = count - 1; i >= std::max (0LL, count - kRing); --i)
    {
        const auto& p = past[(std::size_t) (i % kRing)];
        if (p.time < begin)
            break;
        if (p.time > end || ! p.sounding)
            continue;
        ++some;
        for (std::size_t n = 0; n < 12; ++n)
            mean[n] += p.chroma[n];
        for (std::size_t k = 0; k < 24; ++k)
            mean[12 + k] += p.triads[k];
    }
    if (some == 0)
        return false;
    const auto worth = (float) (kHeld * kBackingWorth * (1.0 - std::exp (-lasted / kBackingSoon)) / some);
    const Chroma& of = usual != nullptr ? *usual : usualHere;
    float total = 0.0f;
    for (int n = 0; n < 12; ++n)
    {
        for (int i = 0; i < 12; ++i)
            ln[(std::size_t) n] += worth * (kBackingAgrees[0][i] * mean[(std::size_t) ((n + i) % 12)] + kBackingAgrees[1][i] * mean[(std::size_t) (12 + (n - i + 12) % 12)]
                                            + kBackingAgrees[2][i] * mean[(std::size_t) (24 + (n - i + 12) % 12)]);
        total += of[(std::size_t) n] * std::exp (ln[(std::size_t) n]);
    }
    for (auto& v : ln)
        v -= std::log (std::max (total, 1.0e-6f));
    return true;
}
} // namespace zygote::tune
