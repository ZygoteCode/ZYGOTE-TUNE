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
    constexpr double kHeld = 0.7;        // a note is asked of again and again over the same chord: chosen with the whole engine, on training songs
} // namespace

void BackingHarmony::prepare (double hopSeconds)
{
    hop = hopSeconds > 0.0 ? hopSeconds : 0.05;
    keepOne = std::exp (-hop / kMemory);
    past.assign (kRing, {});
    reset();
}

void BackingHarmony::reset() noexcept
{
    weight = scaleSure = 0.0;
    sums.fill (0.0);
    key.fill (-std::log ((float) kKeys));
    usualHere.fill (1.0f / 12.0f);
    likely = 0;
    restart();
}

void BackingHarmony::restart() noexcept
{
    count = 0;
    std::fill (past.begin(), past.end(), Past {});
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
    for (auto& s : sums)
        s *= keepOne;
    weight *= keepOne;
    if (! f.sounding)
        return;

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
    weight += 1.0;
    for (std::size_t n = 0; n < 12; ++n)
    {
        sums[n] += f.chroma[n];
        sums[12 + n] += f.bass[n];
        sums[24 + n] += triad[n];
        sums[36 + n] += triad[12 + n];
    }

    conclude();
}

BackingHarmony::Memory BackingHarmony::remember() const noexcept
{
    Memory m;
    m.seconds = (float) std::min (weight * hop, 20.0); // the track may be another one by then
    for (std::size_t k = 0; k < sums.size() && weight > 0.0; ++k)
        m.mean[k] = (float) (sums[k] / weight);
    return m;
}

void BackingHarmony::recall (const Memory& m) noexcept
{
    reset();
    if (! (m.seconds > 0.5f))
        return;
    weight = m.seconds / hop;
    for (std::size_t k = 0; k < sums.size(); ++k)
        sums[k] = m.mean[k] * weight;
    conclude();
}

void BackingHarmony::conclude() noexcept
{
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
    for (std::size_t k = 0; k < key.size(); ++k)
        key[k] = (float) (ln[k] - top - std::log (total));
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
    int frames = 0;
    for (long long i = count - 1; i >= std::max (0LL, count - kRing); --i)
    {
        const auto& p = past[(std::size_t) (i % kRing)];
        if (p.time < begin)
            break;
        if (p.time > end || ! p.sounding)
            continue;
        ++frames;
        for (std::size_t n = 0; n < 12; ++n)
            mean[n] += p.chroma[n];
        for (std::size_t k = 0; k < 24; ++k)
            mean[12 + k] += p.triads[k];
    }
    if (frames == 0)
        return false;
    const auto worth = (float) (kHeld * kBackingWorth * (1.0 - std::exp (-lasted / kBackingSoon)) / frames);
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
