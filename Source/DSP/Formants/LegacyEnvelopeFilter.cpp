#include "DSP/Formants/LegacyEnvelopeFilter.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kMinGainLn = -2.7631; // ln (10^(-24/20))
    constexpr double kMaxGainLn = 2.0723;  // ln (10^(+18/20))

    double band (double f, double lo0, double lo1, double hi0, double hi1) noexcept
    {
        // 0 below lo0, raised-cosine rise to 1 at lo1, 1 up to hi0, raised-cosine fall to 0 at hi1
        if (f <= lo0 || f >= hi1)
            return 0.0;
        if (f < lo1)
            return 0.5 - 0.5 * std::cos (kPi * (f - lo0) / (lo1 - lo0));
        if (f > hi0)
            return 0.5 + 0.5 * std::cos (kPi * (f - hi0) / (hi1 - hi0));
        return 1.0;
    }
} // namespace

void LegacyEnvelopeFilter::prepare (double sampleRate, int numChannels, int latencySamples)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    latency = std::max (0, latencySamples);
    decimation = std::max (1, (int) std::floor (fs / 16000.0));
    lpcRate = fs / decimation;
    decimator.prepare (fs, decimation);
    const int need = latency / decimation + 2 * kWindow + 64;
    const int size = Fft::nextPowerOfTwo (need);
    ring.assign ((std::size_t) size, 0.0);
    ringMask = size - 1;
    for (int i = 0; i < kWindow; ++i)
        hann[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / kWindow);
    fft.prepare (kGrid);
    work.assign ((std::size_t) kGrid, {});
    reset();
}

void LegacyEnvelopeFilter::reset() noexcept
{
    decimator.reset();
    std::fill (ring.begin(), ring.end(), 0.0);
    inputCount = decimatedCount = 0;
    logEnv.fill (0.0);
    logFrozen.fill (0.0);
    logGain.fill (0.0);
    frozenValid = false;
    voicedUpdates = 0;
    hCurrent.fill (0.0);
    hCurrent[0] = 1.0;
    hTarget = hStart = hCurrent;
    interpStep = kHop / 32;
    identity = true;
    hopCounter = 0;
    for (auto& h : history)
        h.fill (0.0);
    historyPos = 0;
}

void LegacyEnvelopeFilter::pushInput (double monoIn) noexcept
{
    ++inputCount;
    double y = 0.0;
    if (decimator.process (sanitise (monoIn), y))
    {
        ring[(std::size_t) (decimatedCount & ringMask)] = y;
        ++decimatedCount;
    }
}

double LegacyEnvelopeFilter::warped (const std::array<double, kGrid / 2 + 1>& env, int k, double beta) const noexcept
{
    const double x = std::clamp (k / std::max (beta, 1.0e-3), 0.0, (double) (kGrid / 2));
    const int i = std::min ((int) x, kGrid / 2 - 1);
    const double fr = x - i;
    return env[(std::size_t) i] + fr * (env[(std::size_t) i + 1] - env[(std::size_t) i]);
}

void LegacyEnvelopeFilter::design (double beta, bool voiced) noexcept
{
    const bool wanted = envContrast != 0.0 || envFreeze;
    hStart = hCurrent;
    interpStep = 0;
    if (! wanted)
    {
        hTarget.fill (0.0);
        hTarget[0] = 1.0;
        return;
    }

    // 1. LPC of the input around the sample leaving the latency (never beyond the newest input).
    const long long newest = decimatedCount - 1;
    long long centre = (inputCount - latency) / decimation;
    centre = std::min (centre, newest - kWindow / 2);
    const long long start = centre - kWindow / 2;
    if (start < 0 || newest - start >= (long long) ring.size())
    {
        hTarget = hCurrent; // not enough input yet: keep the current filter
        return;
    }
    std::array<double, kWindow> x {};
    for (int i = 0; i < kWindow; ++i)
        x[(std::size_t) i] = ring[(std::size_t) ((start + i) & ringMask)] * hann[(std::size_t) i];
    std::array<double, kOrder + 1> r {};
    for (int lag = 0; lag <= kOrder; ++lag)
    {
        double s = 0.0;
        for (int i = lag; i < kWindow; ++i)
            s += x[(std::size_t) i] * x[(std::size_t) (i - lag)];
        r[(std::size_t) lag] = s;
    }
    if (r[0] < 1.0e-10)
    {
        hTarget = hCurrent; // silence: keep the current filter
        return;
    }
    r[0] *= 1.0001; // white-noise correction
    for (int i = 1; i <= kOrder; ++i) // 40 Hz Gaussian lag window (bandwidth expansion)
    {
        const double v = kTwoPi * 40.0 * i / lpcRate;
        r[(std::size_t) i] *= std::exp (-0.5 * v * v);
    }
    std::array<double, kOrder + 1> a {}, prev {};
    a[0] = 1.0;
    double err = r[0];
    for (int i = 1; i <= kOrder; ++i)
    {
        double acc = r[(std::size_t) i];
        for (int j = 1; j < i; ++j)
            acc += a[(std::size_t) j] * r[(std::size_t) (i - j)];
        const double k = -acc / err;
        prev = a;
        for (int j = 1; j < i; ++j)
            a[(std::size_t) j] = prev[(std::size_t) j] + k * prev[(std::size_t) (i - j)];
        a[(std::size_t) i] = k;
        err *= (1.0 - k * k);
        if (err <= 1.0e-15)
            break;
    }

    // 2. Envelope ln|E(f)| on the full-rate grid (held flat above 0.45 of the LPC rate).
    const double binHz = fs / kGrid;
    const double gainLn = 0.5 * std::log (std::max (err, 1.0e-30));
    for (int k = 0; k <= kGrid / 2; ++k)
    {
        const double f = k * binHz;
        if (f >= 0.45 * lpcRate && k > 0)
        {
            logEnv[(std::size_t) k] = logEnv[(std::size_t) k - 1];
            continue;
        }
        const double w = kTwoPi * f / lpcRate;
        double re = 0.0, im = 0.0;
        for (int i = 0; i <= kOrder; ++i)
        {
            re += a[(std::size_t) i] * std::cos (w * i);
            im -= a[(std::size_t) i] * std::sin (w * i);
        }
        logEnv[(std::size_t) k] = gainLn - 0.5 * std::log (std::max (re * re + im * im, 1.0e-30));
    }
    if (envFreeze)
    {
        voicedUpdates = voiced ? voicedUpdates + 1 : 0;
        if (! frozenValid && voicedUpdates >= 6)
        {
            logFrozen = logEnv;
            frozenValid = true;
        }
    }

    // 3. Target and gain.
    std::array<double, kGrid / 2 + 1> target {}, out {};
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int n = 0;
    for (int k = 0; k <= kGrid / 2; ++k)
    {
        out[(std::size_t) k] = warped (logEnv, k, beta);
        target[(std::size_t) k] = (envFreeze && frozenValid) ? warped (logFrozen, k, beta) : out[(std::size_t) k];
        const double f = k * binHz;
        if (f >= 150.0 && f <= 6000.0)
        {
            const double lx = std::log2 (f), ly = target[(std::size_t) k];
            sx += lx;
            sy += ly;
            sxx += lx * lx;
            sxy += lx * ly;
            ++n;
        }
    }
    const double den = n * sxx - sx * sx;
    const double slope = (n > 2 && std::abs (den) > 1.0e-12) ? (n * sxy - sx * sy) / den : 0.0;
    const double icept = n > 0 ? (sy - slope * sx) / n : 0.0;
    double mean = 0.0;
    int m = 0;
    for (int k = 0; k <= kGrid / 2; ++k)
    {
        const double f = std::max (k * binHz, 1.0);
        double t = target[(std::size_t) k];
        if (envContrast != 0.0)
        {
            const double trend = icept + slope * std::log2 (f);
            t = trend + (1.0 + envContrast * band (f, 80.0, 150.0, 6000.0, 8000.0)) * (t - trend);
        }
        logGain[(std::size_t) k] = t - out[(std::size_t) k];
        if (f >= 300.0 && f <= 4000.0)
        {
            mean += logGain[(std::size_t) k];
            ++m;
        }
    }
    mean = m > 0 ? mean / m : 0.0; // energy-neutral over the speech band
    for (int k = 0; k <= kGrid / 2; ++k)
    {
        const double f = k * binHz;
        logGain[(std::size_t) k] = std::clamp ((logGain[(std::size_t) k] - mean) * band (f, 60.0, 100.0, 6000.0, 7500.0), kMinGainLn, kMaxGainLn);
    }

    // 4. Minimum-phase FIR: folded real cepstrum of ln G, exp, inverse transform, 256 taps.
    for (int k = 0; k < kGrid; ++k)
        work[(std::size_t) k] = { logGain[(std::size_t) (k <= kGrid / 2 ? k : kGrid - k)], 0.0 };
    fft.inverse (work.data()); // real, even cepstrum (the inverse is 1/N-normalised)
    for (int i = 0; i < kGrid; ++i)
    {
        const double c = work[(std::size_t) i].real();
        double folded = 0.0;
        if (i == 0 || i == kGrid / 2)
            folded = c;
        else if (i < kGrid / 2)
            folded = 2.0 * c;
        work[(std::size_t) i] = { folded, 0.0 };
    }
    fft.forward (work.data());
    for (auto& v : work)
        v = std::exp (v);
    fft.inverse (work.data());
    for (int i = 0; i < kTaps; ++i)
    {
        const double taper = i < kTaps - 32 ? 1.0 : 0.5 + 0.5 * std::cos (kPi * (i - (kTaps - 32)) / 32.0);
        hTarget[(std::size_t) i] = work[(std::size_t) i].real() * taper;
    }
    identity = false;
}

void LegacyEnvelopeFilter::process (double* io, int numChannels, double beta, bool voiced) noexcept
{
    const int C = std::min (numChannels, channels);
    for (int c = 0; c < C; ++c)
        history[(std::size_t) c][(std::size_t) historyPos] = io[c];
    const bool wanted = envContrast != 0.0 || envFreeze;
    if (++hopCounter >= kHop)
    {
        hopCounter = 0;
        if (wanted || ! identity)
            design (beta, voiced);
    }
    if (interpStep < kHop / 32 && hopCounter % 32 == 0)
    {
        ++interpStep;
        const double u = (double) interpStep / (kHop / 32);
        for (int i = 0; i < kTaps; ++i)
            hCurrent[(std::size_t) i] = hStart[(std::size_t) i] + u * (hTarget[(std::size_t) i] - hStart[(std::size_t) i]);
        if (interpStep == kHop / 32 && ! wanted)
        {
            hCurrent.fill (0.0);
            hCurrent[0] = 1.0;
            identity = true;
        }
    }
    if (! identity)
    {
        for (int c = 0; c < C; ++c)
        {
            const auto& h = history[(std::size_t) c];
            double y = 0.0;
            for (int k = 0; k < kTaps; ++k)
                y += hCurrent[(std::size_t) k] * h[(std::size_t) ((historyPos - k) & (kTaps - 1))];
            io[c] = y;
        }
    }
    historyPos = (historyPos + 1) & (kTaps - 1);
}

} // namespace zygote::tune
