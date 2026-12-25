#include "DSP/Neural/TakeReader.h"

#include "DSP/Core/SimdKernels.h"
#include "DSP/Neural/IntentMath.h"
#include "DSP/PitchCorrection/SongFilter.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    using namespace intent;

    /** For every stretch, what all the others add up to, those far away counting less. */
    template <std::size_t N>
    std::vector<std::array<float, N>> fromBothSides (const std::vector<std::array<float, N>>& one, float memory)
    {
        std::vector<std::array<float, N>> sum (one.size());
        std::array<double, N> run {};
        for (std::size_t j = 0; j < one.size(); ++j)
            for (std::size_t i = 0; i < N; ++i)
            {
                sum[j][i] = (float) run[i];
                run[i] = memory * (run[i] + one[j][i]);
            }
        run = {};
        for (std::size_t j = one.size(); j-- > 0;)
            for (std::size_t i = 0; i < N; ++i)
            {
                sum[j][i] += (float) run[i];
                run[i] = memory * (run[i] + one[j][i]);
            }
        return sum;
    }

    void addRows (Rows& rows, const IntentModel::Window& q, int lowest, float weight) noexcept
    {
        for (int k = 0; k < M::kWindow; ++k)
            if (const int n = lowest + k; n >= 0 && n < M::kRows)
                rows[(std::size_t) n] += weight * q[(std::size_t) k];
    }
}

std::vector<IntentModel::Window> TakeReader::read (const std::vector<Stretch>& take, std::uint16_t mask, bool minor, float bold, const IntentModel* model,
                                                   const std::array<float, 24>* track)
{
    const std::size_t J = take.size();
    std::vector<IntentModel::Window> logq (J), q (J);
    if (J == 0)
        return logq;
    const Scale scale (mask, minor);
    SongFilter filter;
    filter.prepare();
    filter.setKey (mask, minor);
    filter.setBoldness (bold);
    filter.hear (track);
    std::vector<SongFilter::Heard> heard;
    for (const auto& s : take)
        heard.push_back ({ s.pitch, s.seconds, s.steady, s.chorded, s.chord });
    const auto exact = filter.readTake (heard);
    std::vector<int> lowest (J);
    for (std::size_t j = 0; j < J; ++j)
    {
        lowest[j] = (int) std::nearbyint (take[j].pitch) - M::kReach;
        firstBelief (scale, lowest[j], exact[j].belief, q[j]);
        for (int k = 0; k < M::kWindow; ++k)
        {
            const int n = lowest[j] + k;
            const float p = q[j][(std::size_t) k];
            logq[j][(std::size_t) k] = n >= 0 && n < M::kRows && scale.allowed[(std::size_t) pitchClass (n)] && p > 1.0e-30f ? std::log (p) : kNever;
        }
    }
    if (model == nullptr || track != nullptr || ! model->studio || ! model->use[scale.state == 2 ? 1 : 0])
        return logq;

    const auto alone = logq;
    const auto& net = *model;
    const auto d = (std::size_t) net.d, heads = (std::size_t) net.heads, size = d / heads;
    std::vector<float> x (J * d), work (3 * d), more (2 * d), a (d), b (d);
    std::vector<std::array<float, 2>> run (J);
    for (std::size_t j = 0; j < J; ++j)
    {
        const float w = std::clamp (take[j].steady, 0.005f, 0.6f);
        run[j] = { w, w * take[j].pitch };
    }
    const auto usual = fromBothSides (run, kRunMemory);
    std::vector<std::array<float, 6>> times (J);
    for (std::size_t j = 0; j < J; ++j)
    {
        const auto& s = take[j];
        std::array<float, M::kRead> in {};
        const float place = usual[j][0] > 1.0e-5f ? std::clamp (s.pitch - usual[j][1] / usual[j][0], -18.0f, 18.0f) / 6.0f : 0.0f, before = j > 0 ? take[j - 1].pitch : 0.0f;
        readStretch (scale, s.pitch, j > 0 ? s.pitch - before : 0.0f, s.seconds, s.steady, place, j == 0, in);
        const float silence[2] { logGap (s.gap), j + 1 < J ? logGap (take[j + 1].gap) : 0.0f };
        std::array<float, M::kExact> known {};
        readFilter (exact[j].singer, exact[j].kinds, scale.state, filter.boldness(), known);
        float* to = x.data() + j * d;
        net.enter (in.data(), to);
        const IntentModel::Dense* layers[3] { &net.start, &net.pause, &net.exact };
        const float* from[3] { scale.mask.data(), silence, known.data() };
        for (int k = 0; k < 3; ++k)
        {
            (*layers[k]) (from[k], a.data());
            for (std::size_t i = 0; i < d; ++i)
                to[i] += a[i];
        }
        times[j] = { logSeconds (s.seconds), logSteady (s.steady), silence[0], silence[1], std::min (std::abs (s.pitch - before), 6.0f) / 3.0f, s.steady / std::max (s.seconds, 0.01f) };
    }

    std::vector<Place> place (J);
    std::vector<std::array<float, M::kBelief>> belief (J);
    std::vector<std::array<float, 6>> squares (J);
    std::vector<std::array<float, M::kKeys>> says (J);
    std::vector<float> real (J), query (J * d), key (J * d), value (J * d), weight (J);
    std::vector<Rows> last (J), next (J);
    for (std::size_t j = 0; j < J; ++j)
        setDegrees (exact[j].kinds, place[j]);
    for (std::size_t l = 0; l < net.core.size(); ++l)
    {
        const auto& r = net.core[l];
        for (std::size_t j = 0; j < J; ++j)
        {
            real[j] = realNote (net, times[j], belief[j]);
            addHabits (q[j], lowest[j], take[j].pitch, take[j].seconds, real[j], squares[j]);
            addKeys (net, scale.state, place[j], q[j], lowest[j], take[j].seconds, real[j], says[j]);
        }
        const auto song = fromBothSides (squares, kMemories[0]), lately = fromBothSides (squares, kMemories[1]);
        const auto evidence = fromBothSides (says, kKeyMemory);
        for (std::size_t j = 0; j < J; ++j) // the last real note before every place, and the next one after it
        {
            last[j].fill (0.0f);
            if (j > 0)
            {
                for (std::size_t n = 0; n < last[j].size(); ++n)
                    last[j][n] = (1.0f - real[j - 1]) * last[j - 1][n];
                addRows (last[j], q[j - 1], lowest[j - 1], real[j - 1]);
            }
        }
        for (std::size_t j = J; j-- > 0;)
        {
            next[j].fill (0.0f);
            if (j + 1 < J)
            {
                for (std::size_t n = 0; n < next[j].size(); ++n)
                    next[j][n] = (1.0f - real[j + 1]) * next[j + 1][n];
                addRows (next[j], q[j + 1], lowest[j + 1], real[j + 1]);
            }
        }
        for (std::size_t j = 0; j < J; ++j)
        {
            float* here = x.data() + j * d;
            std::array<float, M::kHabits> told {};
            learnHabits ({ song[j], lately[j] }, net, take[j].pitch, place[j].habits, told);
            r.habits (told.data(), a.data());
            for (std::size_t i = 0; i < d; ++i)
                here[i] += a[i];
            normalise (r.norm1, here, a.data(), net.d);
            r.qkv (a.data(), work.data());
            turn (work.data(), net.heads, (int) size, (long long) j);
            turn (work.data() + d, net.heads, (int) size, (long long) j);
            std::copy_n (work.data(), d, query.data() + j * d);
            std::copy_n (work.data() + d, d, key.data() + j * d);
            std::copy_n (work.data() + 2 * d, d, value.data() + j * d);
        }
        for (std::size_t j = 0; j < J; ++j)
        {
            std::fill (a.begin(), a.end(), 0.0f);
            for (std::size_t h = 0; h < heads; ++h)
            {
                float top = -1.0e30f, sum = 0.0f;
                for (std::size_t i = 0; i < J; ++i)
                    top = std::max (top, weight[i] = simd::dot (query.data() + j * d + h * size, key.data() + i * d + h * size, (int) size) / std::sqrt ((float) size));
                for (auto& w : weight)
                    sum += w = std::exp (w - top);
                for (std::size_t i = 0; i < J; ++i)
                    for (std::size_t k = 0; k < size; ++k)
                        a[h * size + k] += weight[i] / sum * value[i * d + h * size + k];
            }
            float* here = x.data() + j * d;
            r.out (a.data(), b.data());
            for (std::size_t i = 0; i < d; ++i)
                here[i] += b[i];
            think (r, net.d, here, a.data(), b.data(), more.data());
            normalise (r.norm, here, a.data(), net.d);
            net.head (a.data(), place[j].out.data());
            net.ask (a.data(), place[j].ask.data());
            net.point (a.data(), place[j].point.data());
        }
        for (std::size_t j = 0; j < J; ++j)
        {
            findKey (net, scale.state, evidence[j], exact[j].keys, place[j]);
            Rows copy {};
            if (J > 1)
            {
                float top = -1.0e30f, sum = 0.0f;
                for (std::size_t i = 0; i < J; ++i)
                    if (i != j)
                        top = std::max (top, weight[i] = simd::dot (place[j].ask.data(), place[i].point.data(), M::kPoint) / std::sqrt ((float) M::kPoint) + std::log (std::max (real[i], 1.0e-4f)));
                for (std::size_t i = 0; i < J; ++i)
                    if (i != j)
                        sum += weight[i] = std::exp (weight[i] - top);
                for (std::size_t i = 0; i < J; ++i)
                    if (i != j)
                        addRows (copy, q[i], lowest[i], weight[i] / sum);
            }
            expectNotes (place[j], scale, last[j], &next[j], copy, exact[j].expected, lowest[j] + M::kReach, true);
        }
        for (std::size_t j = 0; j < J; ++j)
        {
            const float surprise = weigh (net, place[j], take[j].pitch, take[j].seconds, take[j].steady, true, exact[j].likelihood, logq[j]);
            if (l + 1 == net.core.size())
                continue;
            std::array<float, M::kWindow + 12 + M::kBelief> told {};
            handOn (logq[j], lowest[j], take[j].pitch, surprise, place[j].root, q[j], belief[j], told);
            r.told (told.data(), a.data());
            for (std::size_t i = 0; i < d; ++i)
                x[j * d + i] += a[i];
        }
    }
    for (std::size_t j = 0; j < J; ++j)
    {
        if (take[j].seconds < kShort)
        {
            logq[j] = alone[j];
            continue;
        }
        // Some of the filter always, all of it when it is sure that the singer is in tune.
        const float c = IntentModel::kAlways + (1.0f - IntentModel::kAlways) * std::clamp (exact[j].calm, 0.0f, 1.0f);
        float top = kNever, sum = 0.0f;
        for (std::size_t k = 0; k < logq[j].size(); ++k)
            if (logq[j][k] > 0.1f * kNever && alone[j][k] > 0.1f * kNever)
                top = std::max (top, logq[j][k] = c * alone[j][k] + (1.0f - c) * logq[j][k]);
        for (float v : logq[j])
            sum += v > 0.1f * kNever ? std::exp (v - top) : 0.0f;
        for (float& v : logq[j])
            if (v > 0.1f * kNever)
                v -= top + std::log (sum);
    }
    return logq;
}
} // namespace zygote::tune
