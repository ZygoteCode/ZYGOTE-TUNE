#include "DSP/Neural/IntentNet.h"

#include "DSP/Core/SimdKernels.h"
#include "DSP/Neural/IntentMath.h"
#include "DSP/PitchCorrection/SongFilter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zygote::tune
{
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
    std::int32_t header[7] {};
    float safety[4] {};
    constexpr std::size_t start = 4 + sizeof (header) + sizeof (safety);
    if (data == nullptr || size < start + 8 || std::memcmp (p, "ZTN3", 4) != 0)
    {
        error = "not a network of this version of ZYGOTE TUNE";
        return nullptr;
    }
    std::uint64_t hash = 14695981039346656037ull, stored = 0;
    for (std::size_t i = 0; i + 8 < size; ++i)
        hash = (hash ^ p[i]) * 1099511628211ull;
    std::memcpy (&stored, p + size - 8, 8);
    if (hash != stored)
    {
        error = "the network file is damaged";
        return nullptr;
    }
    std::memcpy (header, p + 4, sizeof (header));
    std::memcpy (safety, p + 4 + sizeof (header), sizeof (safety));
    const auto [width, rounds, heads, whole, words, count, checks] = header;
    if (width < 16 || width > 512 || width % 8 != 0 || rounds < 1 || rounds > 12 || heads < 1 || width % (8 * heads) != 0 || (whole != 0 && whole != 1) || words < 0 || count < 0 || checks < 0
        || (std::uint64_t) size != start + (std::uint64_t) words + 4 * ((std::uint64_t) count + (std::uint64_t) checks) + 8)
    {
        error = "a network this version does not know";
        return nullptr;
    }
    auto m = std::make_shared<IntentModel>();
    m->d = width;
    m->rounds = rounds;
    m->heads = heads;
    m->studio = whole == 1;
    m->guard = { safety[0], safety[1] };
    m->use = { safety[2] > 0.5f, safety[3] > 0.5f };
    m->description.assign (reinterpret_cast<const char*> (p) + start, (std::size_t) words);
    const unsigned char* w = p + start + words;
    std::size_t left = (std::size_t) count;
    bool good = std::all_of (std::begin (safety), std::end (safety), [] (float v) { return std::isfinite (v) && v >= 0.0f; });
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

struct IntentNet::Memory
{
    // Of the stretches that are over
    intent::Sums sums {};
    std::array<float, IntentModel::kKeys> evidence {};
    intent::Rows last {};
    std::vector<float> keys, values, points, copies, logReal; // rings of kPast: attention, pointer, beliefs; keys and points number by number
    std::vector<int> base;
    std::vector<float> back;                                  // what the last one tells the next round
    // Of the one going on
    intent::Place here;
};

struct IntentNet::Song
{
    intent::Scale scale;
    long long place = 0;
    float gap = 1.0f, pitch = 0.0f, pitchBefore = 0.0f, seconds = 0.0f, steady = 0.0f, position = 0.0f; // of the last stretch; its distance from the usual pitch
    float runWeight = 0.0f, runPitch = 0.0f;
};

IntentNet::IntentNet() : song (std::make_unique<Song>()) {}
IntentNet::~IntentNet() = default;

const std::array<float, IntentModel::kKeys>& IntentNet::keys() const noexcept { return memory.empty() ? none : memory.back().here.key; }

void IntentNet::prepare (std::shared_ptr<const IntentModel> m)
{
    model = m != nullptr && ! m->studio ? std::move (m) : nullptr;
    memory.clear();
    if (model == nullptr)
        return;
    const auto d = (std::size_t) model->d;
    memory.resize ((std::size_t) model->rounds);
    for (auto& r : memory)
    {
        r.keys.assign (kPast * d, 0.0f);
        r.values.assign (kPast * d, 0.0f);
        r.points.assign ((std::size_t) kPast * IntentModel::kPoint, 0.0f);
        r.copies.assign ((std::size_t) kPast * IntentModel::kWindow, 0.0f);
        r.logReal.assign (kPast, 0.0f);
        r.base.assign (kPast, 0);
        r.back.assign (d, 0.0f);
    }
    x.assign (d, 0.0f);
    a.assign (d, 0.0f);
    b.assign (std::max<std::size_t> (3 * d, d + kPast), 0.0f); // three vectors, or one and a weight for every place
    c.assign (2 * d, 0.0f);
    begin (0x0AB5, false);
}

void IntentNet::begin (std::uint16_t pitchClasses, bool minor) noexcept
{
    next = 0;
    *song = Song {};
    song->scale = intent::Scale (pitchClasses, minor);
    for (auto& m : memory)
    {
        m.sums = {};
        m.evidence = {};
        m.last = {};
        std::fill (m.back.begin(), m.back.end(), 0.0f);
    }
}

bool IntentNet::arrive (float gap, const SongFilter& filter) noexcept
{
    if (model == nullptr)
        return true;
    if (next == 0)
        enter (gap, filter);
    think (next, filter);
    next = next + 1 < memory.size() ? next + 1 : 0;
    return next == 0;
}

void IntentNet::enter (float gap, const SongFilter& filter) noexcept
{
    const auto& net = *model;
    auto& s = *song;
    s.gap = gap;
    if (s.place == 0)
        net.start (s.scale.mask.data(), x.data());
    else
    {
        std::array<float, IntentModel::kRead> in {};
        intent::readStretch (s.scale, s.pitch, s.place > 1 ? s.pitch - s.pitchBefore : 0.0f, s.seconds, s.steady, s.position, s.place == 1, in);
        net.enter (in.data(), x.data());
    }
    const float silence[2] { intent::logGap (gap), 0.0f };
    std::array<float, IntentModel::kExact> known {};
    intent::readFilter (filter.singer(), filter.kinds(), s.scale.state, filter.boldness(), known);
    net.pause (silence, a.data());
    net.exact (known.data(), b.data());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] += a[i] + b[i];
}

void IntentNet::think (std::size_t l, const SongFilter& filter) noexcept
{
    const auto& net = *model;
    auto& s = *song;
    const int d = net.d, size = d / net.heads;
    const auto slot = (std::size_t) (s.place % kPast);
    const int seen = (int) std::min<long long> (s.place + 1, kPast), before = (int) std::min<long long> (s.place, kPast - 1), padded = (std::max (seen, before + 1) + 7) / 8 * 8;
    // Weights of all the places there are: exp (w) over their sum, and nothing beyond `count`.
    const auto shares = [padded] (float* w, int count) {
        const float top = *std::max_element (w, w + count);
        std::fill (w + count, w + padded, top - 100.0f);
        for (int k = 0; k < padded; ++k)
            w[k] -= top;
        simd::exp (w, w, padded);
        const float all = 1.0f / simd::sum (w, padded);
        for (int k = 0; k < padded; ++k)
            w[k] *= all;
    };
    auto& m = memory[l];
    const auto& r = net.core[l];
    std::array<float, IntentModel::kHabits> told {};
    intent::learnHabits (m.sums, net, s.pitch, m.here.habits, told);
    r.habits (told.data(), a.data());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] += a[i];

    // Attention of this place over itself and those before it. The keys are kept number by number, not place by place: all places at once.
    intent::normalise (r.norm1, x.data(), a.data(), d);
    r.qkv (a.data(), b.data());
    std::copy_n (b.data() + 2 * d, d, m.values.data() + slot * (std::size_t) d);
    intent::turn (b.data(), net.heads, size, s.place);
    intent::turn (b.data() + d, net.heads, size, s.place);
    for (int i = 0; i < d; ++i)
        m.keys[(std::size_t) i * (std::size_t) kPast + slot] = b[(std::size_t) (d + i)];
    const float scale = 1.0f / std::sqrt ((float) size);
    for (int i = 0; i < d; ++i)
        b[(std::size_t) i] *= scale;
    float* weight = b.data() + d; // keys and values were copied: the rest of b is free
    for (int h = 0; h < net.heads; ++h)
    {
        simd::combine (weight, b.data() + h * size, m.keys.data() + h * size * kPast, kPast, size, padded);
        shares (weight, seen);
        simd::combine (a.data() + h * size, weight, m.values.data() + h * size, d, seen, size);
    }
    r.out (a.data(), b.data());
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] += b[i];
    intent::think (r, d, x.data(), a.data(), b.data(), c.data());

    intent::normalise (r.norm, x.data(), a.data(), d);
    net.head (a.data(), m.here.out.data());
    net.ask (a.data(), m.here.ask.data());
    net.point (a.data(), m.here.point.data());
    intent::setDegrees (filter.kinds(), m.here);
    intent::findKey (net, s.scale.state, m.evidence, filter.keys(), m.here);

    // The pointer: what was believed where the song went the same way. Place j of the ring; this one is not among them.
    intent::Rows copy {};
    if (before > 0)
    {
        std::array<float, IntentModel::kPoint> ask {};
        for (std::size_t i = 0; i < ask.size(); ++i)
            ask[i] = m.here.ask[i] / std::sqrt ((float) IntentModel::kPoint);
        const int places = s.place < kPast ? before : kPast;
        simd::combine (weight, ask.data(), m.points.data(), kPast, IntentModel::kPoint, padded);
        for (int k = 0; k < places; ++k)
            weight[k] += m.logReal[(std::size_t) k];
        if (places == kPast)
            weight[slot] = *std::min_element (weight, weight + places) - 100.0f;
        shares (weight, places);
        for (int k = 0; k < places; ++k)
        {
            const float* from = m.copies.data() + k * IntentModel::kWindow;
            const int low = m.base[(std::size_t) k];
            if (low >= 0 && low + IntentModel::kWindow <= IntentModel::kRows)
                for (int i = 0; i < IntentModel::kWindow; ++i)
                    copy[(std::size_t) (low + i)] += weight[k] * from[i];
            else
                for (int i = 0; i < IntentModel::kWindow; ++i)
                    if (const int n = low + i; n >= 0 && n < IntentModel::kRows)
                        copy[(std::size_t) n] += weight[k] * from[i];
        }
    }
    float mass = 0.0f;
    for (float p : m.last)
        mass += p;
    intent::expectNotes (m.here, s.scale, m.last, nullptr, copy, filter.expected(), (int) (std::max_element (m.last.begin(), m.last.end()) - m.last.begin()), mass > 1.0e-3f);
    if (l + 1 < memory.size())
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += m.back[i];
}

void IntentNet::look (float pitch, float seconds, float steady, const Window& exact, Window& logp) const noexcept
{
    (void) intent::weigh (*model, memory.back().here, pitch, seconds, steady, false, exact, logp);
}

void IntentNet::depart (float pitch, float seconds, float steady, const Window& exact, const Window& first) noexcept
{
    if (model == nullptr)
        return;
    const auto& net = *model;
    auto& s = *song;
    const int lowest = (int) std::nearbyint (pitch) - IntentModel::kReach;
    const auto slot = (std::size_t) (s.place % kPast);
    const std::array<float, 6> times { intent::logSeconds (seconds), intent::logSteady (steady), intent::logGap (s.gap), 0.0f, std::min (std::abs (pitch - s.pitch), 6.0f) / 3.0f, steady / std::max (seconds, 0.01f) };
    std::array<float, IntentModel::kBelief> belief {};
    Window q {};
    intent::firstBelief (s.scale, lowest, first, q);
    for (std::size_t l = 0; l < memory.size(); ++l)
    {
        auto& m = memory[l];
        const float real = intent::realNote (net, times, belief);
        std::array<float, 6> one {};
        std::array<float, IntentModel::kKeys> says {};
        intent::addHabits (q, lowest, pitch, seconds, real, one);
        intent::addKeys (net, s.scale.state, m.here, q, lowest, seconds, real, says);
        for (std::size_t k = 0; k < 2; ++k)
            for (std::size_t i = 0; i < 6; ++i)
                m.sums[k][i] = intent::kMemories[k] * (m.sums[k][i] + one[i]);
        for (std::size_t k = 0; k < says.size(); ++k)
            m.evidence[k] = intent::kKeyMemory * (m.evidence[k] + says[k]);
        for (auto& p : m.last)
            p *= 1.0f - real;
        for (int k = 0; k < IntentModel::kWindow; ++k)
            if (const int n = lowest + k; n >= 0 && n < IntentModel::kRows)
                m.last[(std::size_t) n] += real * q[(std::size_t) k];
        for (std::size_t i = 0; i < m.here.point.size(); ++i)
            m.points[i * (std::size_t) kPast + slot] = m.here.point[i];
        std::copy (q.begin(), q.end(), m.copies.begin() + (std::ptrdiff_t) (slot * IntentModel::kWindow));
        m.base[slot] = lowest;
        m.logReal[slot] = std::log (std::max (real, 1.0e-4f));

        Window logq {};
        const float surprise = intent::weigh (net, m.here, pitch, seconds, steady, true, exact, logq);
        if (l + 1 < memory.size())
        {
            std::array<float, IntentModel::kWindow + 12 + IntentModel::kBelief> told {};
            intent::handOn (logq, lowest, pitch, surprise, m.here.root, q, belief, told);
            net.core[l].told (told.data(), m.back.data());
        }
    }
    s.position = s.runWeight > 1.0e-5f ? std::clamp (pitch - s.runPitch / std::max (s.runWeight, 1.0e-5f), -18.0f, 18.0f) / 6.0f : 0.0f;
    const float w = std::clamp (steady, 0.005f, 0.6f);
    s.runWeight = intent::kRunMemory * (s.runWeight + w);
    s.runPitch = intent::kRunMemory * (s.runPitch + w * pitch);
    s.pitchBefore = s.pitch;
    s.pitch = pitch;
    s.seconds = seconds;
    s.steady = steady;
    ++s.place;
}
} // namespace zygote::tune
