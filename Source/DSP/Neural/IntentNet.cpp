#include "DSP/Neural/IntentNet.h"

#include "DSP/Core/SimdKernels.h"
#include "DSP/PitchCorrection/MelodyTables.h"
#include "DSP/PitchCorrection/SongFilter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zygote::tune
{
namespace
{
    using M = IntentModel;
    constexpr std::uint64_t kHashStart = 14695981039346656037ull, kHashStep = 1099511628211ull;
    constexpr float kTwoPiF = 6.28318530718f, kNever = -1.0e4f;
    constexpr int kFar = 27; // steps from -13 (anything beyond an octave) to 13
    constexpr std::array<float, 2> kMemories { 0.99f, 0.88f };
    constexpr std::array<float, M::kMixture> kUsual { 0.45f, 0.25f, 0.20f, 0.10f }, kWider { 1.0f, 1.0f, 1.0f, 4.0f };
    constexpr std::array<float, 3> kSources { 0.85f, 0.10f, 0.05f };
    constexpr float kFirst = 2.5f; // the filter's share before any training (a logit)

    int pitchClass (int n) noexcept { return ((n % 12) + 12) % 12; }
    float sigmoid (float v) noexcept { return 1.0f / (1.0f + std::exp (-v)); }
    float logSigmoid (float v) noexcept { return v > 0.0f ? -std::log1p (std::exp (-v)) : v - std::log1p (std::exp (v)); }
    float longer (float seconds) noexcept { return std::pow (std::clamp (seconds, 0.06f, 4.0f) / 0.45f, -0.45f); }
    float logSeconds (float s) noexcept { return std::log (std::clamp (s, 0.01f, 4.0f) / 0.2f); }
    float logSteady (float s) noexcept { return std::log (std::min (s + 0.01f, 4.0f) / 0.08f); }
    float logGap (float s) noexcept { return std::log1p (std::clamp (s, 0.0f, 2.0f) / 0.05f) - 1.0f; }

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

    /** P (note of the octave | key) + a little, and P (step | key, note of the octave before), as in intent.py. */
    struct Tables
    {
        std::array<std::array<float, 12>, M::kKeys> degrees {}, says {};
        std::array<std::array<float, 12 * kFar>, M::kKeys> steps {};
        Tables()
        {
            for (int mode = 0; mode < 2; ++mode)
                for (int root = 0; root < 12; ++root)
                {
                    const auto k = (std::size_t) (12 * mode + root);
                    for (int n = 0; n < 12; ++n)
                    {
                        const int degree = pitchClass (n - root);
                        degrees[k][(std::size_t) n] = kMelodyDegrees[mode][degree] + 0.004f;
                        says[k][(std::size_t) n] = std::log (12.0f * degrees[k][(std::size_t) n]);
                        for (int f = 0; f < kFar; ++f)
                            steps[k][(std::size_t) (n * kFar + f)] = f == 0 || f == kFar - 1 ? 2.0e-5f : kMelodySteps[mode][degree][f - 1];
                    }
                }
        }
    };
    const Tables& tables()
    {
        static const Tables t;
        return t;
    }
}

void IntentModel::Dense::operator() (const float* x, float* y) const noexcept
{
    const int whole = in & ~7;
    for (int r = 0; r < out; ++r)
    {
        const float* row = weights.data() + (std::size_t) r * (std::size_t) in;
        float sum = whole > 0 ? simd::dot (row, x, whole) : 0.0f;
        for (int i = whole; i < in; ++i)
            sum += row[i] * x[i];
        y[r] = sum + (bias.empty() ? 0.0f : bias[(std::size_t) r]);
    }
}

std::shared_ptr<const IntentModel> IntentModel::load (const void* data, std::size_t size, std::string& error)
{
    const auto* p = static_cast<const unsigned char*> (data);
    std::int32_t header[6] {};
    if (data == nullptr || size < 4 + sizeof (header) + 8 || std::memcmp (p, "ZTN2", 4) != 0)
    {
        error = "not a network of this version of ZYGOTE TUNE";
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
    std::memcpy (header, p + 4, sizeof (header));
    const auto [width, rounds, heads, words, count, checks] = header;
    if (width < 16 || width > 512 || width % 8 != 0 || rounds < 1 || rounds > 12 || heads < 1 || width % (8 * heads) != 0 || words < 0 || count < 0 || checks < 0
        || (std::uint64_t) size != 4 + sizeof (header) + (std::uint64_t) words + 4 * ((std::uint64_t) count + (std::uint64_t) checks) + 8)
    {
        error = "a network this version does not know";
        return nullptr;
    }
    auto m = std::make_shared<IntentModel>();
    m->d = width;
    m->rounds = rounds;
    m->heads = heads;
    m->description.assign (reinterpret_cast<const char*> (p) + 4 + sizeof (header), (std::size_t) words);
    const unsigned char* w = p + 4 + sizeof (header) + words;
    std::size_t left = (std::size_t) count;
    bool good = true;
    auto take = [&] (float* to, std::size_t n) {
        good = good && left >= n;
        if (! good)
            return;
        std::memcpy (to, w, 4 * n);
        w += 4 * n;
        left -= n;
        for (std::size_t i = 0; i < n; ++i)
            good = good && std::isfinite (to[i]);
    };
    auto values = [&] (std::vector<float>& v, int n) {
        v.assign ((std::size_t) n, 0.0f);
        take (v.data(), v.size());
    };
    auto dense = [&] (Dense& l, int in, int out, bool bias) {
        l.in = in;
        l.out = out;
        values (l.weights, in * out);
        if (bias)
            values (l.bias, out);
    };
    const int d = width;
    for (auto& row : m->set)
        take (row.data(), row.size());
    take (m->tonal.data(), m->tonal.size());
    take (m->prior.data(), m->prior.size());
    dense (m->enter, kRead, d, true);
    dense (m->start, 12, d, true);
    dense (m->pause, 2, d, true);
    dense (m->exact, kExact, d, true);
    dense (m->head, d, kHead, true);
    dense (m->ask, d, kPoint, false);
    dense (m->point, d, kPoint, false);
    dense (m->note1, 6 + kBelief, kSmall, true);
    dense (m->note2, kSmall, 1, true);
    dense (m->sure1, 4, kSmall, true);
    dense (m->sure2, kSmall, 2 * kMixture + 3, true);
    m->core.resize ((std::size_t) rounds);
    for (int l = 0; l < rounds; ++l)
    {
        auto& r = m->core[(std::size_t) l];
        values (r.norm1, 2 * d);
        values (r.norm2, 2 * d);
        values (r.norm, 2 * d);
        dense (r.qkv, d, 3 * d, false);
        dense (r.out, d, d, false);
        dense (r.up, d, 2 * d, true);
        dense (r.down, 2 * d, d, true);
        dense (r.habits, kHabits, d, true);
        if (l + 1 < rounds)
            dense (r.told, kWindow + 12 + kBelief, d, true);
    }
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
    memory.clear();
    if (model == nullptr)
        return;
    (void) tables();
    const auto d = (std::size_t) model->d;
    memory.resize ((std::size_t) model->rounds);
    for (auto& r : memory)
    {
        r.keys.assign (kPast * d, 0.0f);
        r.values.assign (kPast * d, 0.0f);
        r.points.assign ((std::size_t) kPast * M::kPoint, 0.0f);
        r.copies.assign ((std::size_t) kPast * M::kWindow, 0.0f);
        r.logReal.assign (kPast, 0.0f);
        r.base.assign (kPast, 0);
        r.back.assign (d, 0.0f);
    }
    x.assign (d, 0.0f);
    a.assign (3 * d, 0.0f);
    b.assign (std::max<std::size_t> (3 * d, d + kPast), 0.0f);
    c.assign (2 * d, 0.0f);
    begin (0x0AB5, false);
}

void IntentNet::begin (std::uint16_t pitchClasses, bool minor) noexcept
{
    for (int n = 0; n < 12; ++n)
    {
        allowed[(std::size_t) n] = ((pitchClasses >> n) & 1) != 0;
        mask[(std::size_t) n] = allowed[(std::size_t) n] ? 1.0f : 0.0f;
    }
    state = (pitchClasses & 0x0FFF) == 0x0FFF ? 2 : (minor ? 1 : 0);
    place = 0;
    pitchBefore = pitchTwo = runWeight = runPitch = 0.0f;
    for (auto& m : memory)
    {
        m.sums = {};
        m.evidence = {};
        m.last = {};
        std::fill (m.back.begin(), m.back.end(), 0.0f);
    }
}

void IntentNet::arrive (float gap, const SongFilter& filter) noexcept
{
    if (model == nullptr)
        return;
    const auto& net = *model;
    const int d = net.d, size = d / net.heads;
    gapNow = gap;
    if (place == 0)
        net.start (mask.data(), x.data());
    else
    {
        // The stretch before this one, as the network reads it.
        std::array<float, M::kRead> in {};
        const float low = std::floor (pitchBefore), part = pitchBefore - low, step = place > 1 ? std::clamp (pitchBefore - pitchTwo, -12.0f, 12.0f) : 0.0f;
        in[(std::size_t) pitchClass ((int) low)] += 1.0f - part;
        in[(std::size_t) pitchClass ((int) low + 1)] += part;
        in[12] = std::sin (kTwoPiF * pitchBefore);
        in[13] = std::cos (kTwoPiF * pitchBefore);
        in[14] = register_;
        in[15] = place == 1 ? 1.0f : 0.0f;
        in[16] = step / 4.0f;
        in[17] = logSeconds (secondsBefore);
        in[18] = logSteady (steadyBefore);
        for (int k = 0; k < 25; ++k)
        {
            const float z = (step - (float) (k - 12)) / 0.6f;
            in[(std::size_t) (19 + k)] = std::exp (-0.5f * z * z);
        }
        std::copy (mask.begin(), mask.end(), in.begin() + 44);
        net.enter (in.data(), x.data());
    }
    const float silence[2] { logGap (gap), 0.0f };
    net.pause (silence, a.data());
    const auto& f = filter.singer();
    const float facts[M::kExact] { f[0], 3.0f * f[1], f[2] + 1.5f, 2.0f * f[3], 2.0f * f[4], 2.0f * f[5], state == 2 ? 1.0f : 0.0f };
    net.exact (facts, b.data());
    for (int i = 0; i < d; ++i)
        x[(std::size_t) i] += a[(std::size_t) i] + b[(std::size_t) i];

    const auto slot = (int) (place % kPast), seen = (int) std::min<long long> (place + 1, kPast);
    for (std::size_t l = 0; l < memory.size(); ++l)
    {
        auto& m = memory[l];
        const auto& r = net.core[l];
        // M: this singer's habits, weighted least squares in closed form.
        const float shrink = std::exp (net.prior[0]), stiff = std::exp (net.prior[1]), usual = std::exp (net.prior[2]), worth = std::exp (net.prior[3]);
        std::array<float, M::kHabits> told {};
        for (std::size_t k = 0; k < 2; ++k)
        {
            const auto [W, wn, wy, wnn, wny, wyy] = m.sums[k];
            const float W1 = std::max (W, 1.0e-6f), mn = wn / W1, my = wy / W1;
            const float cnn = std::max (wnn / W1 - mn * mn, 0.0f), cny = wny / W1 - mn * my, cyy = std::max (wyy / W1 - my * my, 0.0f);
            const float factor = (W * cny + stiff) / (W * cnn + stiff), offset = W * (my - mn) / (W + shrink);
            const float left = std::max (cyy - 2.0f * factor * cny + factor * factor * cnn, 0.0f) + (my - mn - offset) * (my - mn - offset);
            const float error = std::sqrt ((W * left + worth * usual * usual) / (W + worth) + 1.0e-4f), known = W > 1.0e-5f ? 1.0f : 0.0f;
            m.habits.centre[k] = mn;
            m.habits.offset[k] = offset;
            m.habits.factor[k] = factor;
            m.habits.error[k] = error;
            m.habits.weight[k] = W;
            told[k] = offset;
            told[2 + k] = 3.0f * (factor - 1.0f);
            told[4 + k] = std::log (error) + 1.5f;
            told[6 + k] = std::log1p (W) - 1.5f;
            told[8 + k] = std::clamp (pitchBefore - mn, -12.0f, 12.0f) / 6.0f * known;
            told[10 + k] = known;
        }
        r.habits (told.data(), a.data());
        for (int i = 0; i < d; ++i)
            x[(std::size_t) i] += a[(std::size_t) i];

        // The transformer block, one place.
        normalise (r.norm1, x.data(), a.data(), d);
        r.qkv (a.data(), b.data());
        float* key = m.keys.data() + (std::size_t) slot * (std::size_t) d;
        std::copy_n (b.data() + 2 * d, d, m.values.data() + (std::size_t) slot * (std::size_t) d);
        for (int h = 0; h < net.heads; ++h)
            for (int i = 0; i < size / 2; ++i)
            {
                const double turn = (double) place * std::pow (1000.0, -2.0 * i / (double) size);
                const float s = (float) std::sin (turn), co = (float) std::cos (turn);
                float *q = b.data() + h * size + i, *k = b.data() + d + h * size + i;
                const float qu = q[0], qv = q[size / 2], ku = k[0], kv = k[size / 2];
                q[0] = qu * co - qv * s;
                q[size / 2] = qu * s + qv * co;
                key[h * size + i] = ku * co - kv * s;
                key[h * size + i + size / 2] = ku * s + kv * co;
            }
        std::fill (a.begin(), a.begin() + d, 0.0f);
        const float scale = 1.0f / std::sqrt ((float) size);
        for (int h = 0; h < net.heads; ++h)
        {
            float* weight = b.data() + d; // keys and values were copied: the rest of b is free
            float top = -1.0e30f, sum = 0.0f;
            for (int j = 0; j < seen; ++j)
                top = std::max (top, weight[j] = scale * simd::dot (b.data() + h * size, m.keys.data() + (std::size_t) j * (std::size_t) d + h * size, size));
            for (int j = 0; j < seen; ++j)
                sum += weight[j] = std::exp (weight[j] - top);
            for (int j = 0; j < seen; ++j)
            {
                const float w = weight[j] / sum;
                const float* v = m.values.data() + (std::size_t) j * (std::size_t) d + h * size;
                for (int i = 0; i < size; ++i)
                    a[(std::size_t) (h * size + i)] += w * v[i];
            }
        }
        r.out (a.data(), b.data());
        for (int i = 0; i < d; ++i)
            x[(std::size_t) i] += b[(std::size_t) i];
        normalise (r.norm2, x.data(), a.data(), d);
        r.up (a.data(), c.data());
        for (int i = 0; i < 2 * d; ++i)
        {
            const float v = c[(std::size_t) i];
            c[(std::size_t) i] = 0.5f * v * (1.0f + std::tanh (0.7978845608f * (v + 0.044715f * v * v * v)));
        }
        r.down (c.data(), b.data());
        for (int i = 0; i < d; ++i)
            x[(std::size_t) i] += b[(std::size_t) i];

        normalise (r.norm, x.data(), a.data(), d);
        net.head (a.data(), m.out.data());
        std::array<float, M::kPoint> ask {};
        net.ask (a.data(), ask.data());
        net.point (a.data(), m.point.data());

        // K: the key.
        float top = -1.0e30f, sum = 0.0f;
        for (std::size_t k = 0; k < m.key.size(); ++k)
            top = std::max (top, m.key[k] = net.set[(std::size_t) state][k] + (state == 2 ? std::log (filter.keys()[k] + 1.0e-5f) : 0.0f) + m.evidence[k]);
        for (auto& k : m.key)
            sum += k = std::exp (k - top);
        for (auto& k : m.key)
            k /= sum;
        for (std::size_t n = 0; n < 12; ++n)
            m.root[n] = m.key[n] + m.key[12 + n];
        expect (m, ask.data());
        if (l + 1 < memory.size())
            for (int i = 0; i < d; ++i)
                x[(std::size_t) i] += m.back[(std::size_t) i];
    }
}

void IntentNet::expect (Memory& m, const float* ask) noexcept
{
    const auto& t = tables();
    // The degrees of the keys.
    std::array<float, 12> tune {};
    float total = 0.0f;
    for (std::size_t k = 0; k < m.key.size(); ++k)
        for (std::size_t n = 0; n < 12; ++n)
            tune[n] += m.key[k] * t.degrees[k][n];
    for (std::size_t n = 0; n < 12; ++n)
        total += tune[n] *= mask[n];
    for (auto& p : tune)
        p /= total * (float) (M::kRows / 12);

    // One step on from the likely readings of the last real note.
    Rows walk {}, copy {};
    float lastMass = 0.0f, copyMass = 0.0f;
    int base = 0;
    for (int n = 0; n < M::kRows; ++n)
    {
        lastMass += m.last[(std::size_t) n];
        if (m.last[(std::size_t) n] > m.last[(std::size_t) base])
            base = n;
    }
    if (lastMass > 0.0f)
    {
        std::array<float, 12 * kFar> table {};
        for (std::size_t k = 0; k < m.key.size(); ++k)
            if (const float p = m.key[k]; p > 1.0e-7f)
                for (std::size_t i = 0; i < table.size(); ++i)
                    table[i] += p * t.steps[k][i];
        Rows left = m.last;
        for (int again = 0; again < 4; ++again)
        {
            const int n = (int) (std::max_element (left.begin(), left.end()) - left.begin());
            const float mass = left[(std::size_t) n];
            left[(std::size_t) n] = -1.0f;
            for (int f = 0; f < kFar; ++f)
                if (const int to = n + f - 13; to >= 0 && to < M::kRows)
                    walk[(std::size_t) to] += mass * table[(std::size_t) (pitchClass (n) * kFar + f)];
        }
        float sum = 0.0f;
        for (int n = 0; n < M::kRows; ++n)
            sum += walk[(std::size_t) n] *= mask[(std::size_t) (n % 12)];
        for (auto& p : walk)
            p *= lastMass / std::max (sum, 1.0e-9f);
    }

    // What was believed where the song went the same way.
    if (const int seen = (int) std::min<long long> (place, kPast - 1); seen > 0)
    {
        float top = -1.0e30f, sum = 0.0f;
        for (int back = 1; back <= seen; ++back)
        {
            const auto j = (std::size_t) ((place - back) % kPast);
            top = std::max (top, b[j] = simd::dot (ask, m.points.data() + j * M::kPoint, M::kPoint) / std::sqrt ((float) M::kPoint) + m.logReal[j]);
        }
        for (int back = 1; back <= seen; ++back)
        {
            const auto j = (std::size_t) ((place - back) % kPast);
            sum += b[j] = std::exp (b[j] - top);
        }
        for (int back = 1; back <= seen; ++back)
        {
            const auto j = (std::size_t) ((place - back) % kPast);
            const float w = b[j] / sum;
            for (int k = 0; k < M::kWindow; ++k)
                if (const int n = m.base[j] + k; n >= 0 && n < M::kRows)
                    copy[(std::size_t) n] += w * m.copies[j * M::kWindow + (std::size_t) k];
        }
        for (float p : copy)
            copyMass += p;
    }

    const bool have[3] { true, lastMass >= 1.0e-3f, copyMass >= 1.0e-3f };
    float weight[3] {}, sum = 0.0f;
    for (std::size_t k = 0; k < 3; ++k)
        sum += weight[k] = have[k] ? kSources[k] * std::exp (m.out[(std::size_t) M::kSource + k] - m.out[(std::size_t) M::kSource]) : 0.0f;
    std::array<float, 12> degree {};
    for (int n = 0; n < 12; ++n)
        for (int r = 0; r < 12; ++r)
            degree[(std::size_t) n] += m.root[(std::size_t) r] * m.out[(std::size_t) (M::kDegree + pitchClass (n - r))];
    m.known.fill (kNever);
    for (int n = 0; n < M::kRows; ++n)
    {
        const auto i = (std::size_t) n, chroma = (std::size_t) (n % 12);
        if (! allowed[chroma])
            continue;
        const float p = 1.0e-4f * tune[chroma] + 1.0e-9f + (weight[0] * tune[chroma] + weight[1] * walk[i] + weight[2] * copy[i]) / sum;
        m.known[i + kEdge] = std::log (p) + degree[chroma] + (lastMass > 1.0e-3f ? m.out[(std::size_t) (std::clamp (n - base, -M::kLeap, M::kLeap) + M::kLeap)] : 0.0f);
    }
}

float IntentNet::weigh (const Memory& m, float pitch, float seconds, float steady, bool over, const Window& exact, Window& logp) const noexcept
{
    const auto& net = *model;
    const auto& h = m.habits;
    const float middle = std::nearbyint (pitch);
    std::array<float, M::kSmall> small {};
    std::array<float, 2 * M::kMixture + 3> more {};
    const float in[4] { logSeconds (seconds), logSteady (steady), over ? 0.0f : 1.0f, std::log (h.error[0]) };
    net.sure1 (in, small.data());
    for (auto& v : small)
        v = std::tanh (v);
    net.sure2 (small.data(), more.data());

    // Four ways this singer may treat a note: as learned over the song, as learned lately, in tune, anything.
    std::array<float, M::kMixture> u {}, v {}, g {};
    const float length = longer (over ? seconds : seconds + 0.12f), loose = over ? 0.06f : std::exp (net.prior[4]) * (0.08f + 0.50f * std::exp (-seconds / 0.11f));
    float total = 0.0f;
    for (std::size_t k = 0; k < g.size(); ++k)
        total += g[k] = kUsual[k] * std::exp (m.out[(std::size_t) M::kWeight + k] + more[(std::size_t) M::kMixture + k]);
    for (std::size_t k = 0; k < g.size(); ++k)
    {
        const std::size_t from = k < 2 ? k : 0;
        const float at = (k < 2 ? h.offset[k] : 0.0f) + m.out[(std::size_t) M::kShift + k], slope = (k < 2 ? h.factor[k] : 1.0f) + 0.5f * std::tanh (m.out[(std::size_t) M::kBend + k]);
        const float spread = kWider[k] * std::exp (std::clamp (m.out[(std::size_t) M::kWide + k], -3.0f, 3.0f)) * h.error[from], blur = loose * std::exp (std::clamp (more[k], -3.0f, 3.0f));
        const float centre = h.weight[from] > 1.0e-5f ? h.centre[from] : pitch, sharp = 1.0f / std::sqrt (spread * length * spread * length + blur * blur);
        u[k] = (pitch - centre - at - slope * (middle - centre)) * sharp;
        v[k] = slope * sharp;
        g[k] = g[k] / total * sharp;
    }
    const float part = kFirst + m.out[(std::size_t) M::kPart] + more[2 * M::kMixture], mine = logSigmoid (part), other = logSigmoid (-part);
    const float trust = 2.0f * sigmoid (m.out[(std::size_t) M::kTrust] + more[2 * M::kMixture + 1]), belief = 2.0f * sigmoid (m.out[(std::size_t) M::kTrust + 1] + more[2 * M::kMixture + 2]);
    float top = kNever, sum = 0.0f;
    for (int a_ = -M::kReach; a_ <= M::kReach; ++a_)
    {
        const auto i = (std::size_t) (a_ + M::kReach);
        const float known = m.known[(std::size_t) std::clamp ((int) middle + a_ + kEdge, 0, kLine - 1)];
        logp[i] = kNever;
        if (known <= 0.5f * kNever)
            continue;
        float fits = 1.0e-30f;
        for (std::size_t k = 0; k < g.size(); ++k)
        {
            const float z = u[k] - v[k] * (float) a_, r = 1.0f / (1.0f + 0.2f * z * z);
            fits += g[k] * r * r * r;
        }
        const float one = mine + exact[i], two = other + std::log (fits), larger = std::max (one, two);
        logp[i] = trust * known + belief * (larger + std::log1p (std::exp (std::min (one, two) - larger)));
        top = std::max (top, logp[i]);
    }
    if (top <= kNever)
        return kNever;
    for (float p : logp)
        sum += std::exp (std::max (p - top, -80.0f));
    const float all = top + std::log (sum);
    for (float& p : logp)
        p = p > 0.5f * kNever ? p - all : kNever;
    return all;
}

void IntentNet::look (float pitch, float seconds, float steady, const Window& exact, Window& logp) const noexcept
{
    (void) weigh (memory.back(), pitch, seconds, steady, false, exact, logp);
}

void IntentNet::depart (float pitch, float seconds, float steady, const Window& exact, const Window& first) noexcept
{
    if (model == nullptr)
        return;
    const auto& net = *model;
    const auto& t = tables();
    const int middle = (int) std::nearbyint (pitch), slot = (int) (place % kPast);
    std::array<float, 6> times { logSeconds (seconds), logSteady (steady), logGap (gapNow), 0.0f, std::min (std::abs (pitch - pitchBefore), 6.0f) / 3.0f, steady / std::max (seconds, 0.01f) };
    std::array<float, M::kBelief> belief {};
    // The first belief is the filter's.
    Window q {};
    float top = -1.0e30f, sum = 0.0f;
    for (int k = 0; k < M::kWindow; ++k)
    {
        const int n = middle + k - M::kReach;
        q[(std::size_t) k] = n >= 0 && n < M::kRows && allowed[(std::size_t) pitchClass (n)] ? first[(std::size_t) k] : kNever;
        top = std::max (top, q[(std::size_t) k]);
    }
    for (auto& p : q)
        sum += p = std::exp (std::max (p - top, -80.0f));
    for (auto& p : q)
        p /= sum;

    for (std::size_t l = 0; l < memory.size(); ++l)
    {
        auto& m = memory[l];
        // G: a note, or a piece of the way to the next one?
        std::array<float, 6 + M::kBelief> in {};
        std::copy (times.begin(), times.end(), in.begin());
        std::copy (belief.begin(), belief.end(), in.begin() + 6);
        std::array<float, M::kSmall> small {};
        float extra = 0.0f;
        net.note1 (in.data(), small.data());
        for (auto& v : small)
            v = std::tanh (v);
        net.note2 (small.data(), &extra);
        const float real = sigmoid (1.5f + 2.0f * times[1] + 3.0f * extra);
        // What it adds to the habits of the singer, to the key, to the melody.
        float note = 0.0f, doubt = 0.0f;
        for (int k = 0; k < M::kWindow; ++k)
            note += q[(std::size_t) k] * (float) (middle + k - M::kReach);
        for (int k = 0; k < M::kWindow; ++k)
            doubt += q[(std::size_t) k] * ((float) (middle + k - M::kReach) - note) * ((float) (middle + k - M::kReach) - note);
        const float length = longer (std::max (seconds, 0.05f)), w = real / (length * length + 4.0f * doubt);
        const float one[6] { w, w * note, w * pitch, w * note * note, w * note * pitch, w * pitch * pitch };
        for (std::size_t k = 0; k < 2; ++k)
            for (std::size_t i = 0; i < 6; ++i)
                m.sums[k][i] = kMemories[k] * (m.sums[k][i] + one[i]);
        std::array<float, 12> chroma {};
        for (auto& p : m.last)
            p *= 1.0f - real;
        for (int k = 0; k < M::kWindow; ++k)
            if (const int n = middle + k - M::kReach; n >= 0 && n < M::kRows)
            {
                m.last[(std::size_t) n] += real * q[(std::size_t) k];
                chroma[(std::size_t) (n % 12)] += q[(std::size_t) k];
            }
        const float counts = real * std::sqrt (std::clamp (seconds / 0.3f, 0.1f, 2.0f)) * std::exp (net.tonal[(std::size_t) state]);
        for (std::size_t k = 0; k < m.evidence.size(); ++k)
        {
            float says = 0.0f;
            for (std::size_t n = 0; n < 12; ++n)
                says += chroma[n] * t.says[k][n];
            m.evidence[k] = 0.99f * (m.evidence[k] + counts * says);
        }
        std::copy (m.point.begin(), m.point.end(), m.points.begin() + slot * M::kPoint);
        std::copy (q.begin(), q.end(), m.copies.begin() + slot * M::kWindow);
        m.base[(std::size_t) slot] = middle - M::kReach;
        m.logReal[(std::size_t) slot] = std::log (std::max (real, 1.0e-4f));

        // E: what this round believes of it, handed to the next.
        Window logq {};
        const float surprise = weigh (m, pitch, seconds, steady, true, exact, logq);
        if (l + 1 == memory.size())
            break;
        float mean = 0.0f, spread = 0.0f, entropy = 0.0f;
        for (int k = 0; k < M::kWindow; ++k)
        {
            const auto i = (std::size_t) k;
            q[i] = std::exp (std::max (logq[i], -80.0f)) * (logq[i] > 0.5f * kNever ? 1.0f : 0.0f);
            mean += q[i] * (float) (middle + k - M::kReach);
            entropy -= q[i] * std::max (logq[i], -20.0f);
        }
        for (int k = 0; k < M::kWindow; ++k)
            spread += q[(std::size_t) k] * ((float) (middle + k - M::kReach) - mean) * ((float) (middle + k - M::kReach) - mean);
        belief = { pitch - mean, std::sqrt (std::max (spread, 1.0e-6f)), entropy, std::clamp (surprise, -12.0f, 4.0f) / 4.0f };
        std::array<float, M::kWindow + 12 + M::kBelief> told {};
        std::copy (q.begin(), q.end(), told.begin());
        for (int k = 0; k < M::kWindow; ++k)
            for (int r = 0; r < 12; ++r)
                told[(std::size_t) (M::kWindow + pitchClass (middle + k - M::kReach - r))] += m.root[(std::size_t) r] * q[(std::size_t) k];
        std::copy (belief.begin(), belief.end(), told.begin() + M::kWindow + 12);
        net.core[l].told (told.data(), m.back.data());
    }

    register_ = runWeight > 1.0e-5f ? std::clamp (pitch - runPitch / std::max (runWeight, 1.0e-5f), -18.0f, 18.0f) / 6.0f : 0.0f;
    const float w = std::clamp (steady, 0.005f, 0.6f);
    runWeight = 0.985f * (runWeight + w);
    runPitch = 0.985f * (runPitch + w * pitch);
    pitchTwo = pitchBefore;
    pitchBefore = pitch;
    secondsBefore = seconds;
    steadyBefore = steady;
    ++place;
}
} // namespace zygote::tune
