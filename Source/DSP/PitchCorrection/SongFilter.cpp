#include "DSP/PitchCorrection/SongFilter.h"

#include "DSP/PitchCorrection/MelodyTables.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    // The same as in ML/zt_ml/filter.py, where they were chosen (on tunes that are in no exam) and are explained.
    constexpr float kFactor[] { 0.64f, 0.70f, 0.76f, 0.82f, 0.88f, 0.94f, 1.0f }, kFactorShare[] { 0.04f, 0.05f, 0.06f, 0.07f, 0.08f, 0.12f, 0.58f };
    constexpr float kError[] { 0.11f, 0.28f, 0.65f }, kErrorShare[] { 0.42f, 0.35f, 0.23f };
    constexpr float kOffsets[6][3] { { 0.20f, 0.0f, 0.14f }, { 0.20f, 0.0f, 0.50f }, { 0.10f, 0.0f, 0.90f }, { 0.325f, -0.1f, 0.12f }, { 0.125f, -0.1f, 0.40f }, { 0.05f, -0.1f, 0.90f } };
    constexpr double kMemory = 0.993;
    constexpr float kRest = 0.01f, kFull = 0.25f, kStrange = 0.06f, kFloor = 0.06f, kPeak = 0.3796f;

    float longer (float seconds) noexcept { return std::pow (std::clamp (seconds, 0.06f, 4.0f) / 0.45f, -0.3f); }
    int pitchClass (int n) noexcept { return ((n % 12) + 12) % 12; }
}

void SongFilter::prepare()
{
    for (int mode = 0; mode < 2; ++mode)
        for (int root = 0; root < 12; ++root)
        {
            auto& d = degrees[(std::size_t) (12 * mode + root)];
            float total = 0.0f;
            for (int n = 0; n < 12; ++n)
                total += d[(std::size_t) n] = kMelodyDegrees[mode][pitchClass (n - root)] + 0.004f;
            for (auto& v : d)
                v /= total;
        }
    for (int none = 0; none < 2; ++none)
    {
        for (auto* v : { &offset[none], &factor[none], &error[none], &prior[none] })
            v->clear();
        const int count = none ? kFine : 4 * kFine + 1;
        for (int k = 0; k < count; ++k)
        {
            const double o = none ? (k + 0.5) / kFine - 0.5 : (double) (k - 2 * kFine) / kFine;
            for (int s = 0; s < kFactors; ++s)
                for (int e = 0; e < kErrors; ++e)
                {
                    // The offset is counted at the first note sung, not at the middle of the song: squeezed intervals move it.
                    double reach = 0.0;
                    for (int turn = none ? -3 : 0; turn <= (none ? 3 : 0); ++turn)
                        for (const auto& w : kOffsets)
                        {
                            const double sd = std::sqrt (w[2] * w[2] + 12.25 * (1.0 - kFactor[s]) * (1.0 - kFactor[s]) + 0.0025), z = (o + turn - w[1]) / sd;
                            reach += w[0] * std::exp (-0.5 * z * z) / sd;
                        }
                    offset[none].push_back ((float) o);
                    factor[none].push_back (kFactor[s]);
                    error[none].push_back (kError[e]);
                    prior[none].push_back ((float) std::log (kFactorShare[s] * kErrorShare[e] * reach + 1.0e-9));
                }
        }
    }
    const auto one24 = prior[1];
    prior[1].clear();
    for (int k = 0; k < kKeys; ++k)
        for (float p : one24)
            prior[1].push_back (p + std::log (k < 12 ? 0.65f : 0.35f));
    sum.assign ((std::size_t) std::max (kSet, kKeys * kFree), 0.0);
    post = sum;
    fit.assign (sum.size(), 0.0f);
    one.assign ((std::size_t) std::max (kSet, kFree), 0.0f);
    reset();
}

void SongFilter::reset() noexcept
{
    std::fill (sum.begin(), sum.end(), 0.0);
    started = false;
    pivot = 0.0f;
    setKey (allowed, minorKey);
}

void SongFilter::setKey (std::uint16_t mask, bool minor) noexcept
{
    const bool none = (mask & 0x0FFF) == 0x0FFF;
    if (none != free)
    {
        std::fill (sum.begin(), sum.end(), 0.0);
        started = false;
    }
    allowed = mask;
    minorKey = minor;
    free = none;
    float total = 0.0f;
    for (int n = 0; n < 12; ++n)
        total += profile[(std::size_t) n] = (mask >> n & 1) != 0 ? degrees[minor ? 12 : 0][(std::size_t) n] : 0.0f;
    for (auto& p : profile)
        p /= std::max (total, 1.0e-9f);
    if (! prior[0].empty())
        draw();
}

void SongFilter::learn (float pitch, float seconds, float steady) noexcept
{
    const int singers = free ? kFree : kSet, states = free ? kKeys * kFree : kSet;
    const float weight = std::clamp ((steady - kRest) / kFull, 0.0f, 1.0f);
    if (! started && steady > 0.06f)
    {
        started = true; // the first stretch that rested is where the offset is counted
        pivot = pitch;
    }
    if (started && weight > 0.0f)
    {
        const auto &o = offset[free], &s = factor[free], &e = error[free];
        const float length = longer (std::max (seconds, 0.03f)), away = pitch - pivot, middle = std::nearbyint (pitch);
        std::fill_n (fit.begin(), states, 0.0f);
        for (int a = -kReach; a <= kReach; ++a)
        {
            const float far = middle + (float) a - pivot;
            const int n = pitchClass ((int) middle + a);
            for (int k = 0; k < singers; ++k)
            {
                const auto i = (std::size_t) k;
                const float sharp = 1.0f / std::sqrt (e[i] * e[i] * length * length + kFloor * kFloor);
                const float z = (away - o[i] - s[i] * far) * sharp, r = 1.0f / (1.0f + 0.2f * z * z);
                one[i] = r * r * r * sharp; // Student's t, 5 degrees of freedom
            }
            for (int q = 0; q < (free ? kKeys : 1); ++q)
            {
                const float d = free ? degrees[(std::size_t) q][(std::size_t) n] : profile[(std::size_t) n];
                float* f = fit.data() + q * singers;
                for (int k = 0; k < singers; ++k)
                    f[k] += d * one[(std::size_t) k];
            }
        }
        for (int k = 0; k < states; ++k)
            sum[(std::size_t) k] += (double) (weight * std::log ((1.0f - kStrange) * kPeak * s[(std::size_t) (k % singers)] * fit[(std::size_t) k] + kStrange / 12.0f));
    }
    for (int k = 0; k < states; ++k)
        sum[(std::size_t) k] *= kMemory;
    draw();
}

void SongFilter::draw() noexcept
{
    const int singers = free ? kFree : kSet, states = free ? kKeys * kFree : kSet;
    const auto& p = prior[free];
    double top = -1.0e30;
    for (int k = 0; k < states; ++k)
        top = std::max (top, post[(std::size_t) k] = p[(std::size_t) k] + sum[(std::size_t) k]);
    double total = 0.0;
    for (int k = 0; k < states; ++k)
        total += post[(std::size_t) k] = std::exp (post[(std::size_t) k] - top);
    key.fill (0.0f);
    if (! free)
        key[minorKey ? 12 : 0] = 1.0f;
    double passed = 0.0;
    int next = 0;
    for (int k = 0; k < states; ++k)
    {
        const double share = post[(std::size_t) k] / total;
        passed += share;
        if (free)
            key[(std::size_t) (k / singers)] += (float) share;
        const auto i = (std::size_t) (k % singers);
        while (next < kDrawn && (passed >= (next + 0.5) / kDrawn || k == states - 1))
            drawn[(std::size_t) next++] = { offset[free][i], factor[free][i], error[free][i], k / singers };
    }
    double mean[3] {}, square[3] {};
    for (const auto& s : drawn)
    {
        const double v[] { s.offset, s.factor - 1.0, std::log (s.error) };
        for (int i = 0; i < 3; ++i)
        {
            mean[i] += v[i] / kDrawn;
            square[i] += v[i] * v[i] / kDrawn;
        }
    }
    for (int i = 0; i < 3; ++i)
    {
        facts[(std::size_t) i] = (float) mean[i];
        facts[(std::size_t) (3 + i)] = (float) std::sqrt (std::max (square[i] - mean[i] * mean[i], 0.0) * kDrawn / (kDrawn - 1.0));
    }
}

void SongFilter::look (float pitch, float seconds, bool over, std::array<float, kWindow>& likelihood, std::array<float, kWindow>& posterior) const noexcept
{
    const float length = longer (over ? std::max (seconds, 0.03f) : seconds + 0.12f), blur = over ? kFloor : 0.08f + 0.50f * std::exp (-seconds / 0.11f);
    const float c = started ? pivot : pitch, middle = std::nearbyint (pitch);
    std::array<float, kDrawn> sharp {};
    for (std::size_t k = 0; k < drawn.size(); ++k)
        sharp[k] = 1.0f / std::sqrt (drawn[k].error * drawn[k].error * length * length + blur * blur);
    for (int a = -kReach; a <= kReach; ++a)
    {
        const float n = middle + (float) a;
        const auto chroma = (std::size_t) pitchClass ((int) n);
        float both = 0.0f, alone = 0.0f;
        for (std::size_t k = 0; k < drawn.size(); ++k)
        {
            const float z = (pitch - c - drawn[k].offset - drawn[k].factor * (n - c)) * sharp[k], r = 1.0f / (1.0f + 0.2f * z * z);
            const float d = free ? degrees[(std::size_t) drawn[k].key][chroma] : 1.0f;
            both += r * r * r * sharp[k] * d / (float) kDrawn;
            alone += d / (float) kDrawn;
        }
        const auto i = (std::size_t) (a + kReach);
        likelihood[i] = std::log (both / std::max (alone, 1.0e-9f) + 1.0e-9f);
        posterior[i] = std::log (both * (free ? 1.0f : profile[chroma]) + 1.0e-9f);
    }
}
} // namespace zygote::tune
