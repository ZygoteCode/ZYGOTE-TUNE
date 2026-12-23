#include "DSP/PitchCorrection/MelodyDecoder.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    // Probe-tone ratings, C major and C minor (Krumhansl & Kessler 1982). Their square recovers melodies as well
    // as the share of the notes on each degree counted in 6000 folk melodies (Temperley 2006).
    constexpr std::array<double, 12> kMajor { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    constexpr std::array<double, 12> kMinor { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    constexpr std::array<double, 4> kStretch { 1.0, 1.15, 1.3, 1.45 };
    constexpr std::array<double, 4> kError { 18.0, 32.0, 58.0, 100.0 };       // cents
    constexpr std::array<double, 4> kErrorPrior { 0.25, 0.30, 0.25, 0.20 };
    constexpr std::array<double, 4> kStretchPrior { 0.0, 0.45, 0.33, 0.22 };  // share of the squeezed ones
    constexpr double kStep = 20.0;    // cents between two offsets
    constexpr double kReach = 900.0;  // notes further than this from the sung one are not considered
    constexpr double kPivotNotes = 24.0;
    constexpr double kNegligible = 1.0e-4;
    constexpr double kDrift = 10.0;        // cents: movement of the inner reference from one note to the next
    constexpr double kLongNote = 0.2;      // seconds: a note this long teaches all it can
    constexpr double kUnexplained = 0.02;  // likelihood of a note that fits nothing
}

double MelodyDecoder::keyPull() const noexcept
{
    return settings.tonal ? std::min (1.0, 0.4 + clamp01 (settings.amount)) : 0.0;
}

void MelodyDecoder::reset() noexcept
{
    pivot = pivotWeight = 0.0;
    priorPull = -1.0;
    resetBelief();
}

void MelodyDecoder::resetBelief() noexcept
{
    // What to expect before a note is sung: the further off key, the larger offset, squeeze and errors.
    const double a = clamp01 (settings.amount), offsets = 30.0 + 50.0 * a * a, faithful = 0.9 - 0.35 * a, erratic = 0.5 + 0.8 * a * a;
    double sum = 0.0;
    for (int s = 0; s < kStretches; ++s)
        for (int e = 0; e < kErrors; ++e)
            for (int b = 0; b < kOffsets; ++b)
            {
                const double x = (b - kOffsets / 2) * kStep / offsets;
                const double ps = s == 0 ? faithful : (1.0 - faithful) * kStretchPrior[(std::size_t) s];
                sum += belief[(std::size_t) s][(std::size_t) e][(std::size_t) b] = std::exp (-0.5 * x * x) * ps * kErrorPrior[(std::size_t) e] * std::pow (erratic, e);
            }
    for (auto& plane : belief)
        for (auto& row : plane)
            for (auto& v : row)
                v /= sum;
    summarise();
}

void MelodyDecoder::summarise() noexcept
{
    double offset = 0.0, stretch = 0.0, error = 0.0;
    for (int s = 0; s < kStretches; ++s)
        for (int e = 0; e < kErrors; ++e)
            for (int b = 0; b < kOffsets; ++b)
            {
                const double w = belief[(std::size_t) s][(std::size_t) e][(std::size_t) b];
                offset += w * (b - kOffsets / 2) * kStep;
                stretch += w * kStretch[(std::size_t) s];
                error += w * kError[(std::size_t) e];
            }
    offsetMean = offset;
    stretchMean = std::max (stretch, 1.0);
    errorMean = error;
}

void MelodyDecoder::setContext (const NoteTracker::NoteSet& allowed, int keyRoot, bool minorKey, std::uint16_t chord) noexcept
{
    if (allowed == notes && keyRoot == root && minorKey == minor && chord == chordNotes && priorPull == keyPull())
        return;
    notes = allowed;
    root = keyRoot;
    minor = minorKey;
    chordNotes = chord;
    const double pull = priorPull = keyPull();
    double sum = 0.0;
    for (int n = 0; n < NoteTracker::kNotes; ++n)
    {
        const int degree = ((n - root) % 12 + 12) % 12;
        double p = notes.test ((std::size_t) n) ? std::pow ((minor ? kMinor : kMajor)[(std::size_t) degree], 2.0 * pull) : 0.0;
        if (chord != 0 && ((chord >> (n % 12)) & 1u) != 0)
            p *= 1.0 + 4.0 * clamp01 (settings.amount);
        prior[(std::size_t) n] = p;
        sum += p;
    }
    if (sum > 0.0) // relative to the mean allowed note
    {
        const double scale = (double) notes.count() / sum;
        for (auto& p : prior)
            p *= scale;
    }
}

template <typename Add>
void MelodyDecoder::visit (double cents, Add&& add) const noexcept
{
    const int lo = std::max (0, (int) std::floor ((cents - kReach) / 100.0)), hi = std::min (NoteTracker::kNotes - 1, (int) std::ceil ((cents + kReach) / 100.0));
    std::array<int, 24> candidate {};
    int count = 0;
    for (int n = lo; n <= hi && count < (int) candidate.size(); ++n)
        if (notes.test ((std::size_t) n))
            candidate[(std::size_t) count++] = n;
    for (int s = 0; s < kStretches; ++s)
    {
        const double stretch = kStretch[(std::size_t) s];
        const double y = pivotWeight > 0.0 ? pivot + (cents - pivot) * stretch : cents;
        for (int e = 0; e < kErrors; ++e)
        {
            const double inverse = 1.0 / (kError[(std::size_t) e] * stretch);
            for (int b = 0; b < kOffsets; ++b)
            {
                if (! settings.thorough && belief[(std::size_t) s][(std::size_t) e][(std::size_t) b] < kNegligible)
                    continue;
                const double meant = y - (b - kOffsets / 2) * kStep;
                for (int k = 0; k < count; ++k)
                {
                    const int n = candidate[(std::size_t) k];
                    const double z = (meant - 100.0 * n) * inverse;
                    // Student's t with 3 degrees of freedom: even a precise singer misses a note now and then.
                    const double t = 1.0 / (1.0 + z * z / 3.0);
                    add (s, e, b, n, 40.0 * inverse * t * t);
                }
            }
        }
    }
}

int MelodyDecoder::decode (double cents, int current, double& ratio) const noexcept
{
    // What has been learned counts as far as the user lets it; the rest is "the singer makes no such error".
    const double trust = clamp01 (settings.learn);
    std::array<double, NoteTracker::kNotes> p {};
    visit (cents, [&] (int s, int e, int b, int n, double density) {
        p[(std::size_t) n] += trust * belief[(std::size_t) s][(std::size_t) e][(std::size_t) b] * density;
    });
    double best = -1.0;
    int note = current;
    for (int n = 0; n < NoteTracker::kNotes; ++n)
    {
        if (! notes.test ((std::size_t) n))
            continue;
        const double z = (cents - 100.0 * n) / errorMean;
        const double x = prior[(std::size_t) n] * (p[(std::size_t) n] + (1.0 - trust) * std::exp (-0.5 * z * z)) + 1.0e-9;
        p[(std::size_t) n] = x;
        if (x > best)
        {
            best = x;
            note = n;
        }
    }
    if (best <= 1.0e-9) // nothing within reach (a guide far from the voice): the nearest note there is
        for (int n = 0, nearest = 1 << 20; n < NoteTracker::kNotes; ++n)
            if (const int apart = std::abs ((int) std::lround (cents) - 100 * n); notes.test ((std::size_t) n) && apart < nearest)
            {
                nearest = apart;
                note = n;
            }
    ratio = note == current ? 1.0 : best / std::max (current >= 0 ? p[(std::size_t) current] : 0.0, 1.0e-9);
    return note;
}

void MelodyDecoder::likelihood (double cents, int lowest, std::array<float, 72>& out, double& missed) const noexcept
{
    // The densities depend on offset and note only through their difference, and five offsets make a semitone.
    constexpr int notesAround = 20;
    const int low = (int) std::floor ((cents - 900.0) / 100.0);
    std::array<double, notesAround> p {};
    for (int s = 0; s < kStretches; ++s)
    {
        const double stretch = kStretch[(std::size_t) s];
        const double y = pivotWeight > 0.0 ? pivot + (cents - pivot) * stretch : cents;
        for (int e = 0; e < kErrors; ++e)
        {
            const double inverse = 1.0 / (kError[(std::size_t) e] * stretch);
            std::array<double, kOffsets + 5 * (notesAround - 1)> density {};
            for (int k = 0; k < (int) density.size(); ++k)
            {
                const double z = (y - 100.0 * low + 200.0 - kStep * k) * inverse, t = 1.0 / (1.0 + z * z / 3.0);
                density[(std::size_t) k] = 40.0 * inverse * t * t;
            }
            const auto& row = belief[(std::size_t) s][(std::size_t) e];
            for (int n = 0; n < notesAround; ++n)
                for (int b = 0; b < kOffsets; ++b)
                    p[(std::size_t) n] += row[(std::size_t) b] * density[(std::size_t) (b + 5 * n)];
        }
    }
    out.fill (-12.0f);
    double sum = 0.0, mean = 0.0;
    for (int n = 0; n < notesAround; ++n)
    {
        const int note = low + n, r = note - lowest;
        if (r >= 0 && r < (int) out.size())
            out[(std::size_t) r] = (float) std::log (p[(std::size_t) n] + 1.0e-5);
        const double q = p[(std::size_t) n] * priorOf (note);
        sum += q;
        mean += q * 100.0 * note;
    }
    missed = sum > 1.0e-12 ? cents - mean / sum : 0.0;
}

double MelodyDecoder::straighten (double cents) const noexcept
{
    const double y = pivotWeight > 0.0 ? pivot + (cents - pivot) * stretchMean - offsetMean : cents;
    return cents + clamp01 (settings.learn) * (y - cents);
}

void MelodyDecoder::learn (double cents, double seconds) noexcept
{
    const double w = clamp01 (seconds / kLongNote);
    if (w <= 0.0 || notes.none())
        return;
    // The offset moves a little from note to note (the latent reference of the singer).
    const double drift = std::max (4.0, kDrift * std::sqrt (w));
    std::array<double, kOffsets> move {};
    for (int k = 0; k < kOffsets; ++k)
        move[(std::size_t) k] = std::exp (-0.5 * (k * kStep / drift) * (k * kStep / drift)) + 1.0e-4 * w;
    for (auto& plane : belief)
        for (auto& row : plane)
        {
            const auto old = row;
            for (int b = 0; b < kOffsets; ++b)
            {
                double sum = 0.0, all = 0.0;
                for (int c = 0; c < kOffsets; ++c)
                {
                    const double m = move[(std::size_t) std::abs (b - c)];
                    sum += old[(std::size_t) c] * m;
                    all += m;
                }
                row[(std::size_t) b] = sum / all;
            }
        }
    Belief seen {};
    const double mean = 1.0 / std::max<double> (1.0, 18.0 * (double) notes.count() / NoteTracker::kNotes);
    visit (cents, [&] (int s, int e, int b, int n, double density) {
        seen[(std::size_t) s][(std::size_t) e][(std::size_t) b] += mean * prior[(std::size_t) n] * density;
    });
    double total = 0.0;
    for (int s = 0; s < kStretches; ++s)
        for (int e = 0; e < kErrors; ++e)
            for (int b = 0; b < kOffsets; ++b)
            {
                auto& v = belief[(std::size_t) s][(std::size_t) e][(std::size_t) b];
                v *= std::pow (seen[(std::size_t) s][(std::size_t) e][(std::size_t) b] + kUnexplained, w);
                total += v;
            }
    if (! (total > 1.0e-30))
    {
        resetBelief();
        return;
    }
    for (auto& plane : belief)
        for (auto& row : plane)
            for (auto& v : row)
                v /= total;
    pivotWeight = std::min (pivotWeight + w, kPivotNotes);
    pivot += (cents - pivot) * w / std::max (pivotWeight, w);
    summarise();
}
} // namespace zygote::tune
