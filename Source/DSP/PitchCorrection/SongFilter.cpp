#include "DSP/PitchCorrection/SongFilter.h"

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
    constexpr float kRest = 0.01f, kFull = 0.15f, kStrange = 0.06f, kFloor = 0.06f, kPeak = 0.3796f;

    float longer (float seconds) noexcept { return std::pow (std::clamp (seconds, 0.06f, 4.0f) / 0.45f, -0.3f); }
    int pitchClass (int n) noexcept { return ((n % 12) + 12) % 12; }
}

void SongFilter::prepare()
{
    for (int none = 0; none < 2; ++none)
    {
        for (auto* v : { &offset[none], &factor[none], &error[none] })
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
                    for (int who = 0; who < 2; ++who)
                    {
                        // The offset is counted at the first note sung, not at the middle of the song: squeezed intervals move it.
                        double reach = 0.0;
                        for (int turn = none ? -3 : 0; turn <= (none ? 3 : 0); ++turn)
                            for (const auto& w : kCrowds[who].offset)
                            {
                                const double sd = std::sqrt (w[2] * w[2] + 12.25 * (1.0 - kFactor[s]) * (1.0 - kFactor[s]) + 0.0025), z = (o + turn - w[1]) / sd;
                                reach += w[0] * std::exp (-0.5 * z * z) / sd;
                            }
                        crowd[none][who].push_back (kCrowds[who].factor[s] * kCrowds[who].error[e] * reach + 1.0e-9);
                    }
                }
        }
    }
    sum.assign ((std::size_t) (kMelodyKinds * std::max (kSet, kKeys * kFree)), 0.0);
    post = sum;
    fit.assign (sum.size(), 0.0f);
    one.assign ((std::size_t) std::max (kSet, kFree), 0.0f);
    prior.assign (one.size(), 0.0);
    each = prior;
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
    {
        expectSinger();
        draw();
    }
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

void SongFilter::expectSinger() noexcept
{
    for (std::size_t k = 0; k < (std::size_t) singers(); ++k)
        prior[k] = std::log ((1.0 - (double) bold) * crowd[free][0][k] + (double) bold * crowd[free][1][k]);
    draw (nullptr, fresh);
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

void SongFilter::draw (const double* evidence, Some& some) noexcept
{
    const int S = singers(), P = melodies();
    double top = -1.0e30;
    for (int m = 0; m < P; ++m)
        for (int k = 0; k < S; ++k)
        {
            const auto i = (std::size_t) (m * S + k);
            top = std::max (top, post[i] = (double) usual[(std::size_t) m] + prior[(std::size_t) k] + (evidence != nullptr ? evidence[i] : 0.0));
        }
    double total = 0.0;
    for (int i = 0; i < P * S; ++i)
        total += post[(std::size_t) i] = std::exp (post[(std::size_t) i] - top);
    for (int i = 0; i < P * S; ++i)
        post[(std::size_t) i] /= total;
    if (free)
    {
        some.count = S;
        std::copy_n (offset[1].begin(), S, some.offset.begin());
        std::copy_n (factor[1].begin(), S, some.factor.begin());
        std::copy_n (error[1].begin(), S, some.error.begin());
        for (std::size_t n = 0; n < 12; ++n)
        {
            auto& p = some.notes[n];
            p.fill (0.0f);
            for (int m = 0; m < P; ++m)
            {
                const float d = profile[(std::size_t) m][n];
                const double* w = post.data() + m * S;
                for (int k = 0; k < S; ++k)
                    p[(std::size_t) k] += d * (float) w[k];
            }
        }
    }
    else
    {
        some.count = kDrawn;
        double passed = 0.0;
        std::size_t next = 0;
        for (int i = 0; i < P * S && next < (std::size_t) kDrawn; ++i)
        {
            passed += post[(std::size_t) i];
            const auto k = (std::size_t) (i % S);
            for (; next < (std::size_t) kDrawn && (passed >= ((double) next + 0.5) / kDrawn || i == P * S - 1); ++next)
            {
                some.offset[next] = offset[0][k];
                some.factor[next] = factor[0][k];
                some.error[next] = error[0][k];
                for (std::size_t n = 0; n < 12; ++n)
                    some.notes[n][next] = profile[(std::size_t) (i / S)][n] / (float) kDrawn;
            }
        }
    }
    for (std::size_t n = 0; n < 12; ++n)
        some.note[n] = std::accumulate (some.notes[n].begin(), some.notes[n].begin() + some.count, 0.0f);
}

void SongFilter::draw() noexcept
{
    const int S = singers(), P = melodies();
    draw (sum.data(), drawn);
    key.fill (0.0f);
    kind.fill (0.0f);
    std::fill_n (each.begin(), S, 0.0); // P (singer), whatever the melody
    for (int m = 0; m < P; ++m)
    {
        double share = 0.0;
        for (int k = 0; k < S; ++k)
        {
            const double p = post[(std::size_t) (m * S + k)];
            share += p;
            each[(std::size_t) k] += p;
        }
        kind[(std::size_t) (free ? m / kKeys : m)] += (float) share;
        if (free)
            key[(std::size_t) (m % kKeys)] += (float) share;
    }
    if (! free)
        key[minorKey ? 12 : 0] = 1.0f;
    double mean[3] {}, square[3] {}, calmly = 0.0;
    const double size[kErrors] { std::log ((double) kError[0]), std::log ((double) kError[1]), std::log ((double) kError[2]) };
    for (std::size_t k = 0; k < (std::size_t) S; ++k)
    {
        const double v[] { offset[free][k], factor[free][k] - 1.0, size[k % kErrors] };
        for (int i = 0; i < 3; ++i)
        {
            mean[i] += v[i] * each[k];
            square[i] += v[i] * v[i] * each[k];
        }
        if (error[free][k] < 0.2f && std::abs (offset[free][k]) < 0.3f && factor[free][k] > 0.93f)
            calmly += each[k];
    }
    inTune = (float) calmly;
    for (int i = 0; i < 3; ++i)
    {
        facts[(std::size_t) i] = (float) mean[i];
        facts[(std::size_t) (3 + i)] = (float) std::sqrt (std::max (square[i] - mean[i] * mean[i], 0.0));
    }
}

void SongFilter::weigh (const Some& some, float centre, float pitch, float length, float blur, Window& likelihood, Window& belief) const noexcept
{
    const float middle = std::nearbyint (pitch);
    const auto count = (std::size_t) some.count;
    std::array<float, kSome> sharp {}, put {};
    for (std::size_t k = 0; k < count; ++k)
        sharp[k] = 1.0f / std::sqrt (some.error[k] * some.error[k] * length * length + blur * blur);
    for (int a = -kReach; a <= kReach; ++a)
    {
        const float n = middle + (float) a, apart = pitch - n, far = n - centre;
        const auto chroma = (std::size_t) pitchClass ((int) n);
        const auto& notes = some.notes[chroma];
        for (std::size_t k = 0; k < count; ++k)
        {
            const float z = (apart - some.offset[k] + (1.0f - some.factor[k]) * far) * sharp[k], r = 1.0f / (1.0f + 0.2f * z * z);
            put[k] = r * r * r * sharp[k] * notes[k];
        }
        const float both = std::accumulate (put.begin(), put.begin() + some.count, 0.0f);
        const auto i = (std::size_t) (a + kReach);
        likelihood[i] = std::log (both / std::max (some.note[chroma], 1.0e-9f) + 1.0e-9f);
        belief[i] = std::log (both + 1.0e-9f);
    }
}

void SongFilter::look (float pitch, float seconds, bool over, Window& likelihood, Window& belief) const noexcept
{
    weigh (drawn, started ? pivot : pitch, pitch, longer (over ? std::max (seconds, 0.03f) : seconds + 0.12f), over ? kFloor : 0.08f + 0.50f * std::exp (-seconds / 0.11f), likelihood, belief);
}

void SongFilter::lookFresh (float pitch, float seconds, Window& belief) const noexcept
{
    Window likelihood {};
    weigh (fresh, pitch, pitch, longer (seconds + 0.12f), 0.08f + 0.50f * std::exp (-seconds / 0.11f), likelihood, belief);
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
