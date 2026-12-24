#include "DSP/Formants/GrainEqualiser.h"

#include "DSP/Core/SimdKernels.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    /** Transform of a Hann window of two periods, v harmonics away from its centre; 1 at 0. */
    double hannAt (double v) noexcept
    {
        const double d = 1.0 - 4.0 * v * v, a = kTwoPi * v;
        if (std::abs (v) < 1.0e-6)
            return 1.0;
        if (std::abs (d) < 1.0e-6)
            return 0.5;
        return std::sin (a) / (a * d);
    }
} // namespace

void GrainEqualiser::prepare()
{
    fft.prepare (kPoints);
    for (int i = 0; i < kPoints; ++i)
        hann[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * i / kPoints);
    // The interpolator of EnvelopeFilter: 12 taps, Kaiser beta 5.
    table.assign ((std::size_t) ((kPhases + 1) * kTaps), 0.0);
    const auto bessel = [] (double v) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
            term *= (0.5 * v / k) * (0.5 * v / k);
            sum += term;
        }
        return sum;
    };
    for (int p = 0; p <= kPhases; ++p)
    {
        double sum = 0.0;
        double* t = table.data() + p * kTaps;
        for (int k = 0; k < kTaps; ++k)
        {
            const double d = (double) p / kPhases - (k - (kTaps / 2 - 1)), u = d / (kTaps / 2);
            t[k] = std::abs (u) >= 1.0 ? 0.0 : (std::abs (d) < 1.0e-12 ? 1.0 : std::sin (kPi * d) / (kPi * d)) * bessel (5.0 * std::sqrt (1.0 - u * u)) / bessel (5.0);
            sum += t[k];
        }
        for (int k = 0; k < kTaps; ++k)
            t[k] /= sum;
    }
    count = 0;
}

bool GrainEqualiser::measure (const std::vector<double>& ring, long long newest, double centre, double period) noexcept
{
    const double span = 2.0 * period, origin = centre - period;
    const auto size = (long long) ring.size();
    if (! (period > 4.0) || origin < kTaps || centre + period + kTaps > (double) newest || (double) newest - origin + kTaps > (double) size)
        return false;
    double energy = 0.0;
    for (int i = 0; i < kPoints; ++i)
    {
        const double pos = origin + span * i / kPoints, whole = std::floor (pos), phase = (pos - whole) * kPhases;
        const int p = std::min ((int) phase, kPhases - 1);
        const double* t0 = table.data() + p * kTaps;
        const long long first = (long long) whole - (kTaps / 2 - 1);
        double v = 0.0;
        if (const auto at = (std::size_t) (first & (size - 1)); at + kTaps <= ring.size())
            v = simd::interpolate12 (t0, t0 + kTaps, phase - p, ring.data() + at);
        else
            for (int k = 0; k < kTaps; ++k)
                v += (t0[k] + (phase - p) * (t0[kTaps + k] - t0[k])) * ring[(std::size_t) ((first + k) & (size - 1))];
        v *= hann[(std::size_t) i];
        energy += v * v;
        x[(std::size_t) i] = v;
    }
    if (energy < 1.0e-12)
        return false;
    // Harmonic h falls on bin 2h; its phase there is the one at the centre (the window begins a whole period before it).
    fft.forward (x.data(), spectrum.data());
    count = std::clamp ((int) std::floor (0.45 * period), 1, kMaxHarmonics);
    c[0] = 0.0;
    for (int h = 1; h <= count; ++h)
    {
        c[(std::size_t) h] = spectrum[(std::size_t) (2 * h)] * (4.0 / kPoints);
        lnLevel[(std::size_t) h] = 0.5 * std::log (std::norm (c[(std::size_t) h]) + 1.0e-14);
    }
    c[(std::size_t) count + 1] = c[(std::size_t) count + 2] = c[(std::size_t) count + 3] = 0.0;
    // The half-way points, seen from the centre of the window (a period after its start: every odd bin changes sign).
    std::array<double, kMaxHarmonics + 2> off {}, around {};
    for (int h = 0; h < count; ++h)
    {
        off[(std::size_t) h] = std::norm (-spectrum[(std::size_t) (2 * h + 1)] * (4.0 / kPoints) - 0.5 * (c[(std::size_t) h] + c[(std::size_t) h + 1]));
        around[(std::size_t) h] = 0.5 * (std::norm (c[(std::size_t) h]) + std::norm (c[(std::size_t) h + 1]));
    }
    for (int h = 0; h < count; ++h)
    {
        double a = 0.0, b = 1.0e-14;
        for (int j = std::max (0, h - 4); j <= std::min (count - 1, h + 4); ++j)
        {
            a += off[(std::size_t) j];
            b += around[(std::size_t) j];
        }
        periodic[(std::size_t) h] = 1.0 - smoothstep (a / b, 0.07, 0.17);
    }
    periodic[(std::size_t) count] = periodic[(std::size_t) std::max (0, count - 1)];
    lnEnvelope = lnLevel;
    for (int h = 2; h < count; ++h)
        lnEnvelope[(std::size_t) h] = std::max (lnLevel[(std::size_t) h], 0.5 * (lnLevel[(std::size_t) h - 1] + lnLevel[(std::size_t) h + 1]) - kDip);
    return true;
}

int GrainEqualiser::gains (double pitchRatio, double formantRatio, double maxPosition, std::array<double, 2 * kMaxHarmonics + 1>& lnGain) noexcept
{
    const double step = pitchRatio / std::max (formantRatio, 1.0e-3); // from one harmonic of the output to the next, in harmonics of the input
    const double last = std::min ((double) count, maxPosition);
    double before = 0.0, after = 0.0;
    int n = 0;
    for (int h = 1; h <= (int) last; ++h)
        before += std::norm (c[(std::size_t) h]);
    for (int k = 1; k <= 2 * kMaxHarmonics && k * step <= last; ++k)
    {
        const double p = k * step;
        const int h = std::min ((int) p, count - 1);
        const double u = p - h;
        const double wanted = p <= 1.0 || count < 2 ? lnEnvelope[1] : lnEnvelope[(std::size_t) h] + u * (lnEnvelope[(std::size_t) h + 1] - lnEnvelope[(std::size_t) h]);
        std::complex<double> made = 0.0;
        for (int m = h - 2; m <= h + 3; ++m)
            made += (m < 0 ? std::conj (c[(std::size_t) -m]) : c[(std::size_t) m]) * hannAt (p - m);
        lnGain[(std::size_t) k] = periodic[(std::size_t) h] * std::clamp (wanted - 0.5 * std::log (std::norm (made) + 1.0e-14), -kMost, kMost);
        after += std::exp (2.0 * wanted);
        n = k;
    }
    // Below the original pitch the grains come out sqrt (r) weaker.
    lnPower = after > 0.0 && before > 0.0 ? std::clamp (0.5 * std::log (before / after) - (pitchRatio < 1.0 ? 0.5 * std::log (pitchRatio) : 0.0), -1.0, 1.0) : 0.0;
    lnGain[0] = n > 0 ? lnGain[1] : 0.0;
    return n;
}
} // namespace zygote::tune
