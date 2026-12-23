#include "DSP/Neural/IntentNet.h"

#include "DSP/Core/SimdKernels.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zygote::tune
{
namespace
{
    constexpr std::uint64_t kHashStart = 14695981039346656037ull, kHashStep = 1099511628211ull;
    constexpr float kTwoPiF = 6.28318530718f;

    /** y = W x + bias (bias may be null); rows of n values. */
    void multiply (const std::vector<float>& w, const float* bias, const float* x, float* y, int rows, int n) noexcept
    {
        const int whole = n & ~7;
        for (int r = 0; r < rows; ++r)
        {
            const float* row = w.data() + (std::size_t) r * (std::size_t) n;
            float sum = whole > 0 ? simd::dot (row, x, whole) : 0.0f;
            for (int i = whole; i < n; ++i)
                sum += row[i] * x[i];
            y[r] = sum + (bias != nullptr ? bias[r] : 0.0f);
        }
    }

    void normalise (const std::vector<float>& w, const float* x, float* y, int d) noexcept
    {
        float mean = 0.0f, power = 0.0f;
        for (int i = 0; i < d; ++i)
            mean += x[i];
        mean /= (float) d;
        for (int i = 0; i < d; ++i)
            power += (x[i] - mean) * (x[i] - mean);
        const float g = 1.0f / std::sqrt (power / (float) d + 1.0e-5f);
        for (int i = 0; i < d; ++i)
            y[i] = (x[i] - mean) * g * w[(std::size_t) i] + w[(std::size_t) (d + i)];
    }

    float softplus (float x) noexcept { return x > 20.0f ? x : std::log1p (std::exp (x)); }
    float sigmoid (float x) noexcept { return 1.0f / (1.0f + std::exp (-x)); }
    float clampTo (float x, float limit) noexcept { return std::clamp (x, -limit, limit); }
}

std::shared_ptr<const IntentModel> IntentModel::load (const void* data, std::size_t size, std::string& error)
{
    const auto* p = static_cast<const unsigned char*> (data);
    std::int32_t head[8] {};
    if (data == nullptr || size < 4 + sizeof (head) + 8 || std::memcmp (p, "ZTN1", 4) != 0)
    {
        error = "not a network of ZYGOTE TUNE";
        return nullptr;
    }
    std::uint64_t hash = kHashStart, stored = 0;
    for (std::size_t i = 0; i + 8 < size; ++i)
        hash = (hash ^ p[i]) * kHashStep;
    std::memcpy (&stored, p + size - 8, 8);
    if (hash != stored)
    {
        error = "the network file is damaged";
        return nullptr;
    }
    std::memcpy (head, p + 4, sizeof (head));
    auto m = std::make_shared<IntentModel>();
    const auto [version, width, layers, heads, experts, words, count, checks] = head;
    if (version != 1 || width < 16 || width > 512 || width % 8 != 0 || layers < 1 || layers > 12 || heads < 1 || width % (8 * heads) != 0 || experts != kExperts
        || words < 0 || count < 0 || checks < 0 || (std::uint64_t) size != 4 + sizeof (head) + (std::uint64_t) words + 4 * ((std::uint64_t) count + (std::uint64_t) checks) + 8)
    {
        error = "a network this version does not know";
        return nullptr;
    }
    m->d = width;
    m->layers = layers;
    m->heads = heads;
    m->description.assign (reinterpret_cast<const char*> (p) + 4 + sizeof (head), (std::size_t) words);
    const unsigned char* w = p + 4 + sizeof (head) + words;
    std::size_t left = (std::size_t) count;
    bool good = true;
    auto take = [&] (std::vector<float>& v, int n) {
        if (! good || left < (std::size_t) n)
        {
            good = false;
            return;
        }
        v.resize ((std::size_t) n);
        std::memcpy (v.data(), w, 4 * (std::size_t) n);
        w += 4 * (std::size_t) n;
        left -= (std::size_t) n;
        for (float x : v)
            good = good && std::isfinite (x);
    };
    const int d = width;
    take (m->enter, d * kInputs);
    take (m->enterBias, d);
    take (m->start, d * 13);
    take (m->startBias, d);
    take (m->state, d * 4);
    m->core.resize ((std::size_t) layers);
    for (auto& l : m->core)
    {
        take (l.norm1, 2 * d);
        take (l.norm2, 2 * d);
        take (l.qkv, 3 * d * d);
        take (l.out, d * d);
        take (l.up, 2 * d * d);
        take (l.upBias, 2 * d);
        take (l.down, 2 * d * d);
        take (l.downBias, d);
    }
    take (m->norm, 2 * d);
    take (m->melody, (2 * kLeap + 1 + 12) * d);
    take (m->melodyBias, 2 * kLeap + 1 + 12);
    take (m->singer, (4 * kMixture + 1) * d);
    take (m->singerBias, 4 * kMixture + 1);
    take (m->trust, kExperts * d);
    take (m->trustBias, kExperts);
    if (! good || left != 0)
    {
        error = "the network file has the wrong size or values";
        return nullptr;
    }
    m->check.resize ((std::size_t) checks);
    std::memcpy (m->check.data(), w, 4 * (std::size_t) checks);
    return m;
}

void IntentNet::prepare (std::shared_ptr<const IntentModel> m)
{
    model = std::move (m);
    if (model == nullptr)
        return;
    const auto d = (std::size_t) model->d;
    keys.assign ((std::size_t) model->layers * kPast * d, 0.0f);
    values.assign (keys.size(), 0.0f);
    h.assign (d, 0.0f);
    a.assign (2 * d, 0.0f);
    b.assign (2 * d, 0.0f);
    q.assign (3 * d, 0.0f);
    begin (0x0FFF, false, {});
}

void IntentNet::begin (std::uint16_t mask, bool known, const Belief& now) noexcept
{
    if (model == nullptr)
        return;
    allowed = mask;
    keyKnown = known;
    position = 0;
    any = false;
    centreSum = centreWeight = 0.0f;
    float x[13] {};
    for (int k = 0; k < 12; ++k)
        x[k] = (float) ((mask >> k) & 1u);
    x[12] = known ? 1.0f : 0.0f;
    const int d = model->d;
    multiply (model->start, model->startBias.data(), x, h.data(), d, 13);
    const float s[4] { 2.0f * now.offset, 5.0f * (now.stretch - 1.0f), 2.0f * now.error - 0.8f, 2.0f * now.novelty - 1.0f };
    multiply (model->state, nullptr, s, a.data(), d, 4);
    for (int i = 0; i < d; ++i)
        h[(std::size_t) i] += a[(std::size_t) i];
    advance (h.data());
}

void IntentNet::push (float pitch, float seconds, float gap, const Belief& before, float missed, const Belief& now) noexcept
{
    if (model == nullptr)
        return;
    float x[IntentModel::kInputs] {};
    const float low = std::floor (pitch), part = pitch - low;
    const int k = ((int) low % 12 + 12) % 12;
    x[k] += 1.0f - part;
    x[(k + 1) % 12] += part;
    const float w = std::min (seconds, 0.6f), move = any ? pitch - lastPitch : 0.0f;
    centreSum = 0.97f * centreSum + w * pitch;
    centreWeight = 0.97f * centreWeight + w;
    float* one = x + 12;
    *one++ = std::sin (kTwoPiF * part);
    *one++ = std::cos (kTwoPiF * part);
    *one++ = (pitch - centreSum / centreWeight) / 6.0f;
    *one++ = std::log (std::clamp (seconds, 0.04f, 4.0f) / 0.3f);
    *one++ = std::log1p (std::clamp (gap, 0.0f, 2.0f) / 0.05f) - 1.0f;
    *one++ = any ? 0.0f : 1.0f;
    *one++ = 2.0f * before.offset;
    *one++ = 5.0f * (before.stretch - 1.0f);
    *one++ = 2.0f * before.error - 0.8f;
    *one++ = clampTo (pitch - before.pivot, 12.0f) / 6.0f;
    *one++ = 2.0f * clampTo (missed, 2.0f);
    *one++ = 2.0f * before.novelty - 1.0f;
    for (int s = -12; s <= 12; ++s)
    {
        const float z = (clampTo (move, 12.0f) - (float) s) / 0.6f;
        *one++ = std::exp (-0.5f * z * z);
    }
    for (int s = 0; s < 12; ++s)
        *one++ = (float) ((allowed >> s) & 1u);
    *one = keyKnown ? 1.0f : 0.0f;
    lastPitch = pitch;
    any = true;

    const int d = model->d;
    multiply (model->enter, model->enterBias.data(), x, h.data(), d, IntentModel::kInputs);
    const float s[4] { 2.0f * now.offset, 5.0f * (now.stretch - 1.0f), 2.0f * now.error - 0.8f, 2.0f * now.novelty - 1.0f };
    multiply (model->state, nullptr, s, a.data(), d, 4);
    for (int i = 0; i < d; ++i)
        h[(std::size_t) i] += a[(std::size_t) i];
    advance (h.data());
}

void IntentNet::advance (const float*) noexcept
{
    const auto& m = *model;
    const int d = m.d, wide = d / m.heads, seen = (int) std::min<long long> (position + 1, kPast), here = (int) (position % kPast);
    for (int l = 0; l < m.layers; ++l)
    {
        const auto& layer = m.core[(std::size_t) l];
        normalise (layer.norm1, h.data(), a.data(), d);
        multiply (layer.qkv, nullptr, a.data(), q.data(), 3 * d, d);
        float* kRing = keys.data() + (std::size_t) l * kPast * (std::size_t) d;
        float* vRing = values.data() + (std::size_t) l * kPast * (std::size_t) d;
        // Rotary position: pairs of neighbours turn with the position.
        for (float* part : { q.data(), q.data() + d })
            for (int head = 0; head < m.heads; ++head)
                for (int i = 0; i < wide; i += 2)
                {
                    const double angle = (double) position * std::pow (10000.0, -(double) i / wide);
                    const float s = (float) std::sin (angle), c = (float) std::cos (angle);
                    float *u = part + head * wide + i, *v = u + 1;
                    const float r = *u * c - *v * s;
                    *v = *u * s + *v * c;
                    *u = r;
                }
        std::copy_n (q.data() + d, d, kRing + here * d);
        std::copy_n (q.data() + 2 * d, d, vRing + here * d);
        const float scale = 1.0f / std::sqrt ((float) wide);
        for (int head = 0; head < m.heads; ++head)
        {
            float w[kPast], top = -1.0e30f, sum = 0.0f;
            for (int i = 0; i < seen; ++i)
                top = std::max (top, w[i] = scale * simd::dot (q.data() + head * wide, kRing + i * d + head * wide, wide));
            for (int i = 0; i < seen; ++i)
                sum += w[i] = std::exp (w[i] - top);
            float* y = a.data() + head * wide;
            std::fill (y, y + wide, 0.0f);
            for (int i = 0; i < seen; ++i)
            {
                const float g = w[i] / sum;
                const float* v = vRing + i * d + head * wide;
                for (int k = 0; k < wide; ++k)
                    y[k] += g * v[k];
            }
        }
        multiply (layer.out, nullptr, a.data(), b.data(), d, d);
        for (int i = 0; i < d; ++i)
            h[(std::size_t) i] += b[(std::size_t) i];
        normalise (layer.norm2, h.data(), a.data(), d);
        multiply (layer.up, layer.upBias.data(), a.data(), b.data(), 2 * d, d);
        for (int i = 0; i < 2 * d; ++i)
        {
            const float x = b[(std::size_t) i]; // GELU, the tanh form
            b[(std::size_t) i] = 0.5f * x * (1.0f + std::tanh (0.7978845608f * (x + 0.044715f * x * x * x)));
        }
        multiply (layer.down, layer.downBias.data(), b.data(), a.data(), d, 2 * d);
        for (int i = 0; i < d; ++i)
            h[(std::size_t) i] += a[(std::size_t) i];
    }
    ++position;

    normalise (m.norm, h.data(), a.data(), d);
    float out[2 * IntentModel::kLeap + 1 + 12];
    multiply (m.melody, m.melodyBias.data(), a.data(), out, 2 * IntentModel::kLeap + 1 + 12, d);
    std::copy_n (out, 2 * IntentModel::kLeap + 1, leap.begin());
    std::copy_n (out + 2 * IntentModel::kLeap + 1, 12, degree.begin());
    multiply (m.trust, m.trustBias.data(), a.data(), weights.data(), IntentModel::kExperts, d);
    constexpr int mix = IntentModel::kMixture;
    float s[4 * mix + 1];
    multiply (m.singer, m.singerBias.data(), a.data(), s, 4 * mix + 1, d);
    float sum = 0.0f, top = std::max ({ s[0], s[1], s[2] });
    for (int k = 0; k < mix; ++k)
        sum += share[(std::size_t) k] = std::exp (s[k] - top);
    for (int k = 0; k < mix; ++k)
    {
        share[(std::size_t) k] /= sum;
        shift[(std::size_t) k] = s[mix + k];
        spread[(std::size_t) k] = softplus (s[2 * mix + k]) + 0.03f;
        stretch[(std::size_t) k] = 1.0f + 0.5f * std::tanh (s[3 * mix + k]);
    }
    own = 1.2f * sigmoid (s[4 * mix]);
}

float IntentNet::score (int n, float pitch, float seconds, const float* experts) const noexcept
{
    if (model == nullptr)
        return 0.0f;
    constexpr int reach = IntentModel::kLeap;
    const float from = any ? lastPitch : pitch, centre = any ? centreSum / centreWeight : pitch;
    const int step = std::clamp (n - (int) std::nearbyint (from), -reach, reach);
    float total = leap[(std::size_t) (step + reach)] + degree[(std::size_t) ((n % 12 + 12) % 12)];
    for (int k = 0; k < IntentModel::kExperts; ++k)
        total += weights[(std::size_t) k] * experts[k];
    float like = 0.0f;
    const float unsure = 0.09f / (1.0f + seconds / 0.04f);
    for (int k = 0; k < IntentModel::kMixture; ++k)
    {
        const float wide = std::sqrt (spread[(std::size_t) k] * spread[(std::size_t) k] + unsure);
        const float z = (pitch - centre - stretch[(std::size_t) k] * ((float) n - centre) - shift[(std::size_t) k]) / wide, t = 1.0f + 0.25f * z * z;
        like += share[(std::size_t) k] / (wide * t * t * std::sqrt (t));
    }
    return total + own * std::log (std::max (like, 1.0e-30f));
}
} // namespace zygote::tune
