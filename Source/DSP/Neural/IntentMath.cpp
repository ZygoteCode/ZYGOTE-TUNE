#include "DSP/Neural/IntentMath.h"

#include "DSP/Core/SimdKernels.h"
#include "DSP/PitchCorrection/MelodyTables.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune::intent
{
namespace
{
    static_assert (M::kKinds == kMelodyKinds);
    constexpr float kTwoPiF = 6.28318530718f;
    constexpr int kFar = 27, kLikely = 4; // steps from -13 (anything beyond an octave) to 13; readings of a note that are followed
    constexpr std::array<float, M::kMixture> kUsual { 0.45f, 0.25f, 0.20f, 0.10f }, kWider { 1.0f, 1.0f, 1.0f, 4.0f };
    constexpr std::array<float, 5> kSources { 0.45f, 0.05f, 0.05f, 0.10f, 0.45f }; // degrees, steps, copies, the next note, the filter
    constexpr float kFirst = 3.0f; // the filter's share before any training (a logit)

    float logSigmoid (float v) noexcept { return v > 0.0f ? -std::log1p (std::exp (-v)) : v - std::log1p (std::exp (v)); }
    float longer (float seconds) noexcept { return std::pow (std::clamp (seconds, 0.06f, 4.0f) / 0.45f, -0.45f); }

    /** P (step | key, note of the octave before), as in intent.py. */
    struct Steps
    {
        std::array<std::array<float, 12 * kFar>, M::kKeys> p {};
        Steps()
        {
            for (int k = 0; k < M::kKeys; ++k)
                for (int n = 0; n < 12; ++n)
                    for (int f = 0; f < kFar; ++f)
                        p[(std::size_t) k][(std::size_t) (n * kFar + f)] = f == 0 || f == kFar - 1 ? 2.0e-5f : kMelodySteps[k / 12][pitchClass (n - k % 12)][f - 1];
        }
    };
    const Steps steps;

    /** One step on from the likely readings of a note (or one step before them). */
    void walk (const Rows& note, float mass, bool back, const std::array<float, 12 * kFar>& table, const std::array<float, 12>& times, Rows& out) noexcept
    {
        out.fill (0.0f);
        Rows left = note;
        for (int again = 0; again < kLikely; ++again)
        {
            const int m = (int) (std::max_element (left.begin(), left.end()) - left.begin());
            const float p = left[(std::size_t) m];
            left[(std::size_t) m] = -1.0f;
            for (int f = 0; f < kFar; ++f)
                if (const int n = back ? m + 13 - f : m + f - 13; n >= 0 && n < M::kRows)
                    out[(std::size_t) n] += p * table[(std::size_t) (pitchClass (back ? n : m) * kFar + f)];
        }
        float sum = 0.0f;
        for (int n = 0; n < M::kRows; ++n)
            sum += out[(std::size_t) n] *= times[(std::size_t) (n % 12)];
        for (auto& p : out)
            p *= mass / std::max (sum, 1.0e-9f);
    }
}

int pitchClass (int n) noexcept { return ((n % 12) + 12) % 12; }
float sigmoid (float v) noexcept { return 1.0f / (1.0f + std::exp (-v)); }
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

Scale::Scale (std::uint16_t pitchClasses, bool minor) noexcept : state ((pitchClasses & 0x0FFF) == 0x0FFF ? 2 : (minor ? 1 : 0))
{
    for (int n = 0; n < 12; ++n)
    {
        allowed[(std::size_t) n] = ((pitchClasses >> n) & 1) != 0;
        mask[(std::size_t) n] = allowed[(std::size_t) n] ? 1.0f : 0.0f;
    }
}

void readStretch (const Scale& s, float pitch, float step, float seconds, float steady, float place, bool first, std::array<float, M::kRead>& in) noexcept
{
    in.fill (0.0f);
    const float low = std::floor (pitch), part = pitch - low, near = std::clamp (step, -12.0f, 12.0f);
    in[(std::size_t) pitchClass ((int) low)] += 1.0f - part;
    in[(std::size_t) pitchClass ((int) low + 1)] += part;
    in[12] = std::sin (kTwoPiF * pitch);
    in[13] = std::cos (kTwoPiF * pitch);
    in[14] = place;
    in[15] = first ? 1.0f : 0.0f;
    in[16] = near / 4.0f;
    in[17] = logSeconds (seconds);
    in[18] = logSteady (steady);
    for (int k = 0; k < 25; ++k)
    {
        const float z = (near - (float) (k - 12)) / 0.6f;
        in[(std::size_t) (19 + k)] = std::exp (-0.5f * z * z);
    }
    std::copy (s.mask.begin(), s.mask.end(), in.begin() + 44);
}

void readFilter (const std::array<float, 6>& f, const std::array<float, M::kKinds>& kinds, int state, float bold, std::array<float, M::kExact>& in) noexcept
{
    in = { f[0], 3.0f * f[1], f[2] + 1.5f, 2.0f * f[3], 2.0f * f[4], 2.0f * f[5], state == 2 ? 1.0f : 0.0f };
    std::copy (kinds.begin() + 1, kinds.end(), in.begin() + 7);
    in.back() = bold;
}

void turn (float* v, int heads, int size, long long position) noexcept
{
    for (int i = 0; i < size / 2; ++i)
    {
        const double angle = (double) position * std::pow (1000.0, -2.0 * i / (double) size);
        const float s = (float) std::sin (angle), c = (float) std::cos (angle);
        for (int h = 0; h < heads; ++h)
        {
            float* p = v + h * size + i;
            const float a = p[0], b = p[size / 2];
            p[0] = a * c - b * s;
            p[size / 2] = a * s + b * c;
        }
    }
}

void think (const IntentModel::Round& r, int d, float* x, float* a, float* b, float* c) noexcept
{
    normalise (r.norm2, x, a, d);
    r.up (a, c);
    for (int i = 0; i < 2 * d; ++i)
        c[i] = 0.5f * c[i] * (1.0f + std::tanh (0.7978845608f * (c[i] + 0.044715f * c[i] * c[i] * c[i])));
    r.down (c, b);
    for (int i = 0; i < d; ++i)
        x[i] += b[i];
}

void learnHabits (const Sums& sums, const IntentModel& net, float pitch, Habits& h, std::array<float, M::kHabits>& told) noexcept
{
    const float shrink = std::exp (net.prior[0]), stiff = std::exp (net.prior[1]), usual = std::exp (net.prior[2]), worth = std::exp (net.prior[3]);
    for (std::size_t k = 0; k < 2; ++k)
    {
        const auto [W, wn, wy, wnn, wny, wyy] = sums[k];
        const float W1 = std::max (W, 1.0e-6f), mn = wn / W1, my = wy / W1;
        const float cnn = std::max (wnn / W1 - mn * mn, 0.0f), cny = wny / W1 - mn * my, cyy = std::max (wyy / W1 - my * my, 0.0f);
        const float factor = (W * cny + stiff) / (W * cnn + stiff), offset = W * (my - mn) / (W + shrink);
        const float left = std::max (cyy - 2.0f * factor * cny + factor * factor * cnn, 0.0f) + (my - mn - offset) * (my - mn - offset);
        const float error = std::sqrt ((W * left + worth * usual * usual) / (W + worth) + 1.0e-4f), known = W > 1.0e-5f ? 1.0f : 0.0f;
        h.centre[k] = mn;
        h.offset[k] = offset;
        h.factor[k] = factor;
        h.error[k] = error;
        h.weight[k] = W;
        told[k] = offset;
        told[2 + k] = 3.0f * (factor - 1.0f);
        told[4 + k] = std::log (error) + 1.5f;
        told[6 + k] = std::log1p (W) - 1.5f;
        told[8 + k] = std::clamp (pitch - mn, -12.0f, 12.0f) / 6.0f * known;
        told[10 + k] = known;
    }
}

void addHabits (const IntentModel::Window& q, int lowest, float pitch, float seconds, float real, std::array<float, 6>& one) noexcept
{
    float note = 0.0f, doubt = 0.0f;
    for (int k = 0; k < M::kWindow; ++k)
        note += q[(std::size_t) k] * (float) (lowest + k);
    for (int k = 0; k < M::kWindow; ++k)
        doubt += q[(std::size_t) k] * ((float) (lowest + k) - note) * ((float) (lowest + k) - note);
    const float length = longer (std::max (seconds, 0.05f)), w = real / (length * length + 4.0f * doubt);
    one = { w, w * note, w * pitch, w * note * note, w * note * pitch, w * pitch * pitch };
}

float realNote (const IntentModel& net, const std::array<float, 6>& times, const std::array<float, M::kBelief>& belief) noexcept
{
    std::array<float, 6 + M::kBelief> in {};
    std::copy (times.begin(), times.end(), in.begin());
    std::copy (belief.begin(), belief.end(), in.begin() + 6);
    std::array<float, M::kSmall> small {};
    float extra = 0.0f;
    net.note1 (in.data(), small.data());
    for (auto& v : small)
        v = std::tanh (v);
    net.note2 (small.data(), &extra);
    return sigmoid (1.5f + 2.0f * times[1] + 3.0f * extra);
}

void setDegrees (const std::array<float, M::kKinds>& kinds, Place& p) noexcept
{
    for (int k = 0; k < M::kKeys; ++k)
        for (int n = 0; n < 12; ++n)
        {
            float sum = 0.0f;
            for (int z = 0; z < M::kKinds; ++z)
                sum += kinds[(std::size_t) z] * kKindDegrees[z][k / 12][pitchClass (n - k % 12)];
            p.degrees[(std::size_t) k][(std::size_t) n] = sum;
        }
}

void addKeys (const IntentModel& net, int state, const Place& p, const IntentModel::Window& q, int lowest, float seconds, float real, std::array<float, M::kKeys>& one) noexcept
{
    std::array<float, 12> chroma {};
    for (int k = 0; k < M::kWindow; ++k)
        if (const int n = lowest + k; n >= 0 && n < M::kRows)
            chroma[(std::size_t) (n % 12)] += q[(std::size_t) k];
    const float counts = real * std::sqrt (std::clamp (seconds / 0.3f, 0.1f, 2.0f)) * std::exp (net.tonal[(std::size_t) state]);
    for (std::size_t k = 0; k < one.size(); ++k)
    {
        float says = 0.0f;
        for (std::size_t n = 0; n < 12; ++n)
            says += chroma[n] * std::log (12.0f * p.degrees[k][n]);
        one[k] = counts * says;
    }
}

void findKey (const IntentModel& net, int state, const std::array<float, M::kKeys>& evidence, const std::array<float, M::kKeys>& found, Place& p) noexcept
{
    float top = -1.0e30f, sum = 0.0f;
    for (std::size_t k = 0; k < p.key.size(); ++k)
        top = std::max (top, p.key[k] = net.set[(std::size_t) state][k] + (state == 2 ? std::log (found[k] + 1.0e-5f) : 0.0f) + evidence[k]);
    for (auto& k : p.key)
        sum += k = std::exp (k - top);
    for (auto& k : p.key)
        k /= sum;
    for (std::size_t n = 0; n < 12; ++n)
        p.root[n] = p.key[n] + p.key[12 + n];
}

void expectNotes (Place& p, const Scale& s, const Rows& last, const Rows* next, const Rows& copy, const Rows& ahead, int base, bool intervals) noexcept
{
    std::array<float, 12> tune {}, degree {};
    std::array<float, 12 * kFar> table {};
    float total = 0.0f;
    for (std::size_t k = 0; k < p.key.size(); ++k)
        if (const float w = p.key[k]; w > 1.0e-8f)
        {
            for (std::size_t n = 0; n < 12; ++n)
                tune[n] += w * p.degrees[k][n];
            for (std::size_t i = 0; i < table.size(); ++i)
                table[i] += w * steps.p[k][i];
        }
    for (std::size_t n = 0; n < 12; ++n)
        total += tune[n] *= s.mask[n];
    for (auto& v : tune)
        v /= total * (float) (M::kRows / 12);
    float mass[3] {};
    for (std::size_t n = 0; n < last.size(); ++n)
    {
        mass[0] += last[n];
        mass[1] += copy[n];
        mass[2] += next != nullptr ? (*next)[n] : 0.0f;
    }
    Rows on {}, back {};
    if (mass[0] > 0.0f)
        walk (last, mass[0], false, table, s.mask, on);
    if (mass[2] > 0.0f)
        walk (*next, mass[2], true, table, tune, back);
    // The mixture: degrees, a step from the last real note, a copy, a step before the next one, the filter. What is not there does not count.
    const bool have[kSources.size()] { true, mass[0] >= 1.0e-3f, mass[1] >= 1.0e-3f, mass[2] >= 1.0e-3f, true };
    float weight[kSources.size()] {}, sum = 0.0f;
    for (std::size_t k = 0; k < kSources.size(); ++k)
        sum += weight[k] = have[k] ? kSources[k] * std::exp (p.out[(std::size_t) M::kSource + k] - p.out[(std::size_t) M::kSource]) : 0.0f;
    for (int n = 0; n < 12; ++n)
        for (int r = 0; r < 12; ++r)
            degree[(std::size_t) n] += p.root[(std::size_t) r] * p.out[(std::size_t) (M::kDegree + pitchClass (n - r))];
    p.known.fill (kNever);
    for (int n = 0; n < M::kRows; ++n)
    {
        const auto i = (std::size_t) n, chroma = (std::size_t) (n % 12);
        if (! s.allowed[chroma])
            continue;
        const float v = 1.0e-4f * tune[chroma] + 1.0e-9f + (weight[0] * tune[chroma] + weight[1] * on[i] + weight[2] * copy[i] + weight[3] * back[i] + weight[4] * ahead[i]) / sum;
        p.known[i + kEdge] = std::log (v) + degree[chroma] + (intervals ? p.out[(std::size_t) (std::clamp (n - base, -M::kLeap, M::kLeap) + M::kLeap)] : 0.0f);
    }
}

float weigh (const IntentModel& net, const Place& p, float pitch, float seconds, float steady, bool over, const IntentModel::Window& exact, IntentModel::Window& logp) noexcept
{
    const auto& h = p.habits;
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
        total += g[k] = kUsual[k] * std::exp (p.out[(std::size_t) M::kWeight + k] + more[(std::size_t) M::kMixture + k]);
    for (std::size_t k = 0; k < g.size(); ++k)
    {
        const std::size_t from = k < 2 ? k : 0;
        const float at = (k < 2 ? h.offset[k] : 0.0f) + p.out[(std::size_t) M::kShift + k], slope = (k < 2 ? h.factor[k] : 1.0f) + 0.5f * std::tanh (p.out[(std::size_t) M::kBend + k]);
        const float spread = kWider[k] * std::exp (std::clamp (p.out[(std::size_t) M::kWide + k], -3.0f, 3.0f)) * h.error[from], blur = loose * std::exp (std::clamp (more[k], -3.0f, 3.0f));
        const float centre = h.weight[from] > 1.0e-5f ? h.centre[from] : pitch, sharp = 1.0f / std::sqrt (spread * length * spread * length + blur * blur);
        u[k] = (pitch - centre - at - slope * (middle - centre)) * sharp;
        v[k] = slope * sharp;
        g[k] = g[k] / total * sharp;
    }
    const float part = kFirst + p.out[(std::size_t) M::kPart] + more[2 * M::kMixture], mine = logSigmoid (part), other = logSigmoid (-part);
    const float trust = 2.0f * sigmoid (p.out[(std::size_t) M::kTrust] + more[2 * M::kMixture + 1]), belief = 2.0f * sigmoid (p.out[(std::size_t) M::kTrust + 1] + more[2 * M::kMixture + 2]);
    float top = kNever, sum = 0.0f;
    for (int a = -M::kReach; a <= M::kReach; ++a)
    {
        const auto i = (std::size_t) (a + M::kReach);
        const float known = p.known[(std::size_t) std::clamp ((int) middle + a + kEdge, 0, kLine - 1)];
        logp[i] = kNever;
        if (known <= 0.5f * kNever)
            continue;
        float fits = 1.0e-30f;
        for (std::size_t k = 0; k < g.size(); ++k)
        {
            const float z = u[k] - v[k] * (float) a, r = 1.0f / (1.0f + 0.2f * z * z);
            fits += g[k] * r * r * r;
        }
        const float one = mine + exact[i], two = other + std::log (fits), larger = std::max (one, two);
        logp[i] = trust * known + belief * (larger + std::log1p (std::exp (std::min (one, two) - larger)));
        top = std::max (top, logp[i]);
    }
    if (top <= kNever)
        return kNever;
    for (float q : logp)
        sum += std::exp (std::max (q - top, -80.0f));
    const float all = top + std::log (sum);
    for (float& q : logp)
        q = q > 0.5f * kNever ? q - all : kNever;
    return all;
}

void firstBelief (const Scale& s, int lowest, const IntentModel::Window& filter, IntentModel::Window& q) noexcept
{
    float top = -1.0e30f, sum = 0.0f;
    for (int k = 0; k < M::kWindow; ++k)
    {
        const int n = lowest + k;
        q[(std::size_t) k] = n >= 0 && n < M::kRows && s.allowed[(std::size_t) pitchClass (n)] ? filter[(std::size_t) k] : kNever;
        top = std::max (top, q[(std::size_t) k]);
    }
    if (top <= 0.5f * kNever) // no note there at all (no voice is that high): what the filter says, as in training
    {
        q = filter;
        top = *std::max_element (q.begin(), q.end());
    }
    for (auto& p : q)
        sum += p = std::exp (std::max (p - top, -80.0f));
    for (auto& p : q)
        p /= sum;
}

void handOn (const IntentModel::Window& logq, int lowest, float pitch, float surprise, const std::array<float, 12>& root, IntentModel::Window& q, std::array<float, M::kBelief>& belief,
             std::array<float, M::kWindow + 12 + M::kBelief>& told) noexcept
{
    float mean = 0.0f, spread = 0.0f, entropy = 0.0f;
    const bool none = *std::max_element (logq.begin(), logq.end()) <= 0.5f * kNever; // no note there at all: any of them, as in training
    for (int k = 0; k < M::kWindow; ++k)
    {
        const auto i = (std::size_t) k;
        const float l = none ? -std::log ((float) M::kWindow) : logq[i];
        q[i] = l > 0.5f * kNever ? std::exp (l) : 0.0f;
        mean += q[i] * (float) (lowest + k);
        entropy -= q[i] * std::max (l, -20.0f);
    }
    for (int k = 0; k < M::kWindow; ++k)
        spread += q[(std::size_t) k] * ((float) (lowest + k) - mean) * ((float) (lowest + k) - mean);
    belief = { pitch - mean, std::sqrt (std::max (spread, 1.0e-6f)), entropy, std::clamp (surprise, -12.0f, 4.0f) / 4.0f };
    told.fill (0.0f);
    std::copy (q.begin(), q.end(), told.begin());
    for (int k = 0; k < M::kWindow; ++k)
        for (int r = 0; r < 12; ++r)
            told[(std::size_t) (M::kWindow + pitchClass (lowest + k - r))] += root[(std::size_t) r] * q[(std::size_t) k];
    std::copy (belief.begin(), belief.end(), told.begin() + M::kWindow + 12);
}
} // namespace zygote::tune::intent
