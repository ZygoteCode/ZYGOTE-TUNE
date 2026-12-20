#include "DSP/HarmonicContext/KeyDetector.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    // Profiles, tonic first (values as in music21's analysis/discrete.py; docs/RESEARCH.md).
    constexpr std::array<std::array<double, 12>, 3> kMajor {{
        { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 },                     // Krumhansl-Kessler
        { 0.748, 0.060, 0.488, 0.082, 0.670, 0.460, 0.096, 0.715, 0.104, 0.366, 0.057, 0.400 },         // Temperley-Kostka-Payne
        { 17.7661, 0.145624, 14.9265, 0.160186, 19.8049, 11.3587, 0.291248, 22.062, 0.145624, 8.15494, 0.232998, 4.95122 }, // Aarden-Essen
    }};
    constexpr std::array<std::array<double, 12>, 3> kMinor {{
        { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 },
        { 0.712, 0.084, 0.474, 0.618, 0.049, 0.460, 0.105, 0.747, 0.404, 0.067, 0.133, 0.330 },
        { 18.2648, 0.737619, 14.0499, 16.8599, 0.702494, 14.4362, 0.702494, 18.6161, 4.56621, 1.93186, 7.37619, 1.75623 },
    }};

    double pearson (const std::array<double, 12>& h, const std::array<double, 12>& profile, int root) noexcept
    {
        double mh = 0.0, mp = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            mh += h[(std::size_t) i];
            mp += profile[(std::size_t) i];
        }
        mh /= 12.0;
        mp /= 12.0;
        double num = 0.0, dh = 0.0, dp = 0.0;
        for (int pc = 0; pc < 12; ++pc)
        {
            const double a = h[(std::size_t) pc] - mh;
            const double b = profile[(std::size_t) ((pc - root + 12) % 12)] - mp;
            num += a * b;
            dh += a * a;
            dp += b * b;
        }
        return (dh > 1.0e-18 && dp > 0.0) ? num / std::sqrt (dh * dp) : 0.0;
    }

    /** True when b is the same key, its dominant/subdominant (same mode), relative or parallel. */
    bool related (int rootA, bool minorA, int rootB, bool minorB) noexcept
    {
        if (minorA == minorB)
        {
            const int d = (rootB - rootA + 12) % 12;
            return d == 0 || d == 7 || d == 5;
        }
        if (rootA == rootB)
            return true; // parallel
        const int relative = minorA ? (rootA + 3) % 12 : (rootA + 9) % 12;
        return rootB == relative;
    }
} // namespace

void KeyDetector::reset() noexcept
{
    histogram.fill (0.0);
    notes = 0;
}

void KeyDetector::addEvidence (int pitchClass, double seconds, double weight, bool newNote) noexcept
{
    const int pc = ((pitchClass % 12) + 12) % 12;
    histogram[(std::size_t) pc] += std::max (0.0, seconds) * std::clamp (weight, 0.0, 1.0);
    if (newNote)
        ++notes;
}

void KeyDetector::decay (double seconds) noexcept
{
    const double a = std::exp (-std::max (0.0, seconds) / kMemorySeconds);
    for (auto& h : histogram)
        h *= a;
}

KeyDetector::Result KeyDetector::evaluate() const noexcept
{
    Result r;
    r.notes = notes;
    double total = 0.0;
    for (double h : histogram)
        total += h;
    if (total <= 1.0e-12)
        return r;
    for (int i = 0; i < 12; ++i)
        r.histogram[(std::size_t) i] = histogram[(std::size_t) i] / total;

    std::array<double, 24> score {};
    double best = -1.0e9;
    for (int k = 0; k < 24; ++k)
    {
        const bool minor = k >= 12;
        const int root = k % 12;
        double s = 0.0;
        for (int p = 0; p < 3; ++p)
            s += pearson (histogram, minor ? kMinor[(std::size_t) p] : kMajor[(std::size_t) p], root);
        score[(std::size_t) k] = s / 3.0;
        best = std::max (best, score[(std::size_t) k]);
    }
    std::array<double, 24> prob {};
    double z = 0.0;
    for (int k = 0; k < 24; ++k)
    {
        prob[(std::size_t) k] = std::exp ((score[(std::size_t) k] - best) / kTemperature);
        z += prob[(std::size_t) k];
    }
    std::array<int, 24> order {};
    for (int k = 0; k < 24; ++k)
    {
        prob[(std::size_t) k] /= z;
        order[(std::size_t) k] = k;
    }
    std::sort (order.begin(), order.end(), [&] (int a, int b) { return prob[(std::size_t) a] > prob[(std::size_t) b]; });
    for (int i = 0; i < 3; ++i)
    {
        const int k = order[(std::size_t) i];
        r.top[(std::size_t) i] = { k % 12, k >= 12, prob[(std::size_t) k] };
    }
    const int k0 = order[0];
    double bestUnrelated = 0.0;
    for (int i = 1; i < 24; ++i)
    {
        const int k = order[(std::size_t) i];
        if (! related (k0 % 12, k0 >= 12, k % 12, k >= 12))
        {
            bestUnrelated = prob[(std::size_t) k];
            break;
        }
    }
    r.margin = prob[(std::size_t) k0] - bestUnrelated;
    r.confident = prob[(std::size_t) k0] >= kMinProbability && r.margin >= kMinMargin && notes >= kMinNotes;
    return r;
}

} // namespace zygote::tune
