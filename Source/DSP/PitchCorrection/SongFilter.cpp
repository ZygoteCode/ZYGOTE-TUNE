#include "DSP/PitchCorrection/SongFilter.h"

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
    sum.assign ((std::size_t) (kMelodyKinds * std::max (kSet, kKeys * kFree)), 0.0);
    post = sum;
    fit.assign (sum.size(), 0.0f);
    one.assign ((std::size_t) std::max (kSet, kFree), 0.0f);
    forget();
    setKey (allowed, minorKey);
}

void SongFilter::forget() noexcept
{
    std::fill (sum.begin(), sum.end(), 0.0);
    started = false;
    pivot = 0.0f;
}

void SongFilter::reset() noexcept
{
    forget();
    if (! sum.empty())
        draw();
}

void SongFilter::setKey (std::uint16_t mask, bool minor) noexcept
{
    const bool none = (mask & 0x0FFF) == 0x0FFF;
    if (none != free)
        forget();
    allowed = mask;
    minorKey = minor;
    free = none;
    for (int m = 0; m < melodies(); ++m)
    {
        const int which = none ? m / kKeys : m, root = none ? m % 12 : 0, mode = none ? (m / 12) % 2 : (minor ? 1 : 0);
        auto& p = profile[(std::size_t) m];
        float total = 0.0f;
        for (int n = 0; n < 12; ++n)
            total += p[(std::size_t) n] = none || ((mask >> n) & 1) != 0 ? kKindDegrees[which][mode][pitchClass (n - root)] : 0.0f;
        for (auto& v : p)
            v /= std::max (total, 1.0e-9f);
        usual[(std::size_t) m] = std::log (kKindShare[which] * (none ? (mode == 0 ? 0.65f : 0.35f) : 1.0f));
    }
    if (! sum.empty())
        draw();
}

void SongFilter::explain (const Heard& h) noexcept
{
    const float weight = std::clamp ((h.steady - kRest) / kFull, 0.0f, 1.0f);
    if (weight <= 0.0f)
        return;
    const int S = singers(), P = melodies();
    const float *o = offset[free].data(), *s = factor[free].data(), *e = error[free].data();
    const float length = longer (std::max (h.seconds, 0.03f)), middle = std::nearbyint (h.pitch);
    std::fill_n (fit.begin(), P * S, 0.0f);
    for (int a = -kReach; a <= kReach; ++a)
    {
        const float apart = h.pitch - middle - (float) a, far = middle + (float) a - pivot;
        const auto chroma = (std::size_t) pitchClass ((int) middle + a);
        for (int k = 0; k < S; ++k)
        {
            const float sharp = 1.0f / std::sqrt (e[k] * e[k] * length * length + kFloor * kFloor);
            const float z = (apart - o[k] + (1.0f - s[k]) * far) * sharp, r = 1.0f / (1.0f + 0.2f * z * z);
            one[(std::size_t) k] = r * r * r * sharp; // Student's t, 5 degrees of freedom
        }
        for (int m = 0; m < P; ++m)
            if (const float d = profile[(std::size_t) m][chroma]; d > 0.0f)
            {
                float* f = fit.data() + m * S;
                for (int k = 0; k < S; ++k)
                    f[k] += d * one[(std::size_t) k];
            }
    }
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
        {
            const auto i = (std::size_t) (m * S + k);
            sum[i] += (double) (weight * std::log ((1.0f - kStrange) * kPeak * s[k] * fit[i] + kStrange / 12.0f));
        }
}

void SongFilter::learn (float pitch, float seconds, float steady) noexcept
{
    if (! started && steady > 0.06f)
    {
        started = true; // the first stretch that rested is where the offset is counted
        pivot = pitch;
    }
    if (started)
        explain ({ pitch, seconds, steady });
    for (int k = 0; k < melodies() * singers(); ++k)
        sum[(std::size_t) k] *= kMemory;
    draw();
}

void SongFilter::draw() noexcept
{
    const int S = singers(), P = melodies();
    const auto& p = prior[free];
    double top = -1.0e30, total = 0.0;
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
        {
            const auto i = (std::size_t) (m * S + k);
            top = std::max (top, post[i] = (double) (usual[(std::size_t) m] + p[(std::size_t) k]) + sum[i]);
        }
    for (int i = 0; i < P * S; ++i)
        total += post[(std::size_t) i] = std::exp (post[(std::size_t) i] - top);
    key.fill (0.0f);
    kind.fill (0.0f);
    double passed = 0.0;
    int next = 0;
    for (int m = 0; m < P; ++m)
    {
        double share = 0.0;
        for (int k = 0; k < S; ++k)
        {
            const double here = post[(std::size_t) (m * S + k)] / total;
            share += here;
            passed += here;
            const auto i = (std::size_t) k;
            while (next < kDrawn && (passed >= (next + 0.5) / kDrawn || (m == P - 1 && k == S - 1)))
                drawn[(std::size_t) next++] = { offset[free][i], factor[free][i], error[free][i], m };
        }
        kind[(std::size_t) (free ? m / kKeys : m)] += (float) share;
        if (free)
            key[(std::size_t) (m % kKeys)] += (float) share;
    }
    if (! free)
        key[minorKey ? 12 : 0] = 1.0f;
    double mean[3] {}, square[3] {};
    int calm_ = 0;
    for (const auto& s : drawn)
    {
        const double v[] { s.offset, s.factor - 1.0, std::log (s.error) };
        for (int i = 0; i < 3; ++i)
        {
            mean[i] += v[i] / kDrawn;
            square[i] += v[i] * v[i] / kDrawn;
        }
        calm_ += s.error < 0.2f && std::abs (s.offset) < 0.3f && s.factor > 0.93f ? 1 : 0;
    }
    inTune = (float) calm_ / (float) kDrawn;
    for (int i = 0; i < 3; ++i)
    {
        facts[(std::size_t) i] = (float) mean[i];
        facts[(std::size_t) (3 + i)] = (float) std::sqrt (std::max (square[i] - mean[i] * mean[i], 0.0) * kDrawn / (kDrawn - 1.0));
    }
}

void SongFilter::look (float pitch, float seconds, bool over, Window& likelihood, Window& belief) const noexcept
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
            const float z = (pitch - n - drawn[k].offset + (1.0f - drawn[k].factor) * (n - c)) * sharp[k], r = 1.0f / (1.0f + 0.2f * z * z);
            const float d = profile[(std::size_t) drawn[k].melody][chroma];
            both += r * r * r * sharp[k] * d / (float) kDrawn;
            alone += d / (float) kDrawn;
        }
        const auto i = (std::size_t) (a + kReach);
        likelihood[i] = std::log (both / std::max (alone, 1.0e-9f) + 1.0e-9f);
        belief[i] = std::log (both + 1.0e-9f);
    }
}

std::vector<SongFilter::Reading> SongFilter::readTake (const std::vector<Heard>& take)
{
    forget();
    std::vector<Reading> out (take.size());
    if (take.empty())
        return out;
    const auto states = (std::size_t) (melodies() * singers());
    std::size_t first = 0;
    while (first < take.size() && take[first].steady <= 0.06f)
        ++first;
    if (first == take.size())
        first = 0;
    pivot = take[first].pitch;
    started = true;
    // What every stretch is told by those before it; then the same from the end, and both together.
    std::vector<float> before (take.size() * states);
    for (std::size_t j = 0; j < take.size(); ++j)
    {
        for (std::size_t k = 0; k < states; ++k)
            before[j * states + k] = (float) sum[k];
        if (j >= first)
            explain (take[j]);
        for (std::size_t k = 0; k < states; ++k)
            sum[k] *= kMemory;
    }
    std::vector<double> after (states, 0.0);
    for (std::size_t j = take.size(); j-- > 0;)
    {
        for (std::size_t k = 0; k < states; ++k)
            sum[k] = after[k] + (double) before[j * states + k];
        draw();
        look (take[j].pitch, take[j].seconds, true, out[j].likelihood, out[j].belief);
        out[j].keys = key;
        out[j].kinds = kind;
        out[j].singer = facts;
        out[j].calm = inTune;
        std::copy (after.begin(), after.end(), sum.begin());
        if (j >= first)
            explain (take[j]);
        for (std::size_t k = 0; k < states; ++k)
            after[k] = sum[k] * kMemory;
    }
    reset();
    return out;
}
} // namespace zygote::tune
