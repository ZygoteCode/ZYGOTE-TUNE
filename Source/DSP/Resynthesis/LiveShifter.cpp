#include "DSP/Resynthesis/LiveShifter.h"

#include "DSP/Core/Fft.h"

#include <algorithm>

namespace zygote::tune
{
void LiveShifter::prepare (double sampleRate, int numChannels, double minHz, double maxHz, bool shortSplices)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    maxPeriod = fs / std::clamp (minHz, 20.0, 2000.0);
    fadeLength = std::max (8, (int) std::lround ((shortSplices ? 0.0005 : 0.001) * fs));
    dMin = fadeLength + 4.0;
    const double typicalHz = std::sqrt (std::clamp (minHz, 20.0, 2000.0) * std::clamp (maxHz, minHz, 4000.0));
    periodDefault = fs / typicalHz;
    latency = (int) std::lround (dMin + 0.5 * periodDefault);

    const long long size = Fft::nextPowerOfTwo ((int) std::ceil (dMin + 3.0 * maxPeriod) + 64);
    mask = size - 1;
    for (auto& r : ring)
        r.assign ((std::size_t) size, 0.0);
    reset();
}

void LiveShifter::reset() noexcept
{
    for (auto& r : ring)
        std::fill (r.begin(), r.end(), 0.0);
    now = -1;
    delay = oldDelay = (double) latency;
    fadePos = -1;
}

double LiveShifter::read (int c, double d) const noexcept
{
    const double pos = (double) now - d;
    const double fl = std::floor (pos);
    const long long i = (long long) fl;
    const double f = pos - fl;
    const auto& r = ring[(std::size_t) c];
    const double xm1 = r[(std::size_t) ((i - 1) & mask)], x0 = r[(std::size_t) (i & mask)];
    const double x1 = r[(std::size_t) ((i + 1) & mask)], x2 = r[(std::size_t) ((i + 2) & mask)];
    const double c1 = 0.5 * (x1 - xm1);
    const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
    const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

double LiveShifter::delayedInput (int channel) const noexcept
{
    if (now - latency < 0)
        return 0.0;
    return ring[(std::size_t) std::clamp (channel, 0, channels - 1)][(std::size_t) ((now - latency) & mask)];
}

double LiveShifter::spliceCorrelation (double dFrom, double dTo, int back, int fwd) const noexcept
{
    // Compare the waveform around the two heads: the `fwd` samples they will read next (only as
    // far as samples exist: a delay below 1 would be the future) and the `back` samples they read
    // before, so the comparison can span a whole period even at the minimum delay.
    fwd = std::clamp (fwd, 0, (int) std::floor (std::min (dFrom, dTo)) - 1);
    double sab = 0.0, saa = 0.0, sbb = 0.0;
    for (int j = -back; j < fwd; ++j)
    {
        const double a = read (0, dFrom - j), b = read (0, dTo - j);
        sab += a * b;
        saa += a * a;
        sbb += b * b;
    }
    return sab / std::sqrt (saa * sbb + 1.0e-24);
}

void LiveShifter::startSplice (double newDelay) noexcept
{
    oldDelay = delay;
    delay = newDelay;
    fadePos = 0;
}

void LiveShifter::process (const double* input, double* output, double ratio, double periodSamples, bool voiced) noexcept
{
    ++now;
    for (int c = 0; c < channels; ++c)
        ring[(std::size_t) c][(std::size_t) (now & mask)] = sanitise (input[c]);

    const double r = std::clamp (ratio, 0.25, 2.0);
    const double period = voiced ? std::clamp (periodSamples, 8.0, maxPeriod) : periodDefault;

    delay += 1.0 - r;
    if (fadePos >= 0)
        oldDelay += 1.0 - r;

    if (! voiced && fadePos < 0)
    {
        // Keep the real average delay equal to the declared latency.
        delay += std::clamp ((double) latency - delay, -0.02, 0.02);
    }

    if (fadePos < 0)
    {
        // The upper bound matters only while the delay grows (r < 1): with r = 1 the head stays where it
        // is, so an uncorrected voice of any pitch passes bit for bit.
        const double upper = dMin + period + 0.25 * fadeLength;
        if (delay < dMin || (delay > upper && (r < 1.0 || legacy)))
        {
            const double nominal = delay < dMin ? delay + period : delay - period;
            // Refine the jump within +-10 % of the period for the best waveform match: a coarse
            // grid through k = 0 in both directions (the exact one-period jump is always tried),
            // a step-1 search around the best point, then a parabolic sub-sample offset. The two
            // waveforms are compared over at least one period.
            const int search = std::max (1, (int) std::lround (0.1 * period));
            const int back = std::max (fadeLength, (int) std::lround (period));
            const int step = std::max (1, search / 12);
            auto valid = [&] (double cand) { return cand >= dMin && cand <= dMin + 2.0 * maxPeriod; };
            auto score = [&] (int k) { return valid (nominal + k) ? spliceCorrelation (delay, nominal + k, back, fadeLength) : -3.0; };
            double best = -2.0;
            int bestK = 0;
            auto consider = [&] (int k) {
                if (std::abs (k) > search)
                    return;
                const double c = score (k);
                if (c > best)
                {
                    best = c;
                    bestK = k;
                }
            };
            for (int k = 0; k <= search; k += step)
            {
                consider (k);
                if (k > 0)
                    consider (-k);
            }
            const int coarse = bestK;
            for (int k = coarse - step + 1; k <= coarse + step - 1; ++k)
                if (k != coarse)
                    consider (k);
            double frac = 0.0;
            if (best > -2.0)
            {
                const double cm = score (bestK - 1), cp = score (bestK + 1);
                const double den = cm - 2.0 * best + cp;
                if (cm > -2.5 && cp > -2.5 && den < -1.0e-12)
                    frac = std::clamp (0.5 * (cm - cp) / den, -0.5, 0.5);
            }
            const double target = nominal + bestK + frac;
            startSplice (valid (target) ? target : nominal + bestK);
        }
    }

    if (fadePos >= 0)
    {
        const double w = 0.5 - 0.5 * std::cos (kPi * (fadePos + 0.5) / fadeLength);
        for (int c = 0; c < channels; ++c)
            output[c] = read (c, oldDelay) + w * (read (c, delay) - read (c, oldDelay));
        if (++fadePos >= fadeLength)
            fadePos = -1;
    }
    else
    {
        for (int c = 0; c < channels; ++c)
            output[c] = read (c, delay);
    }
}

} // namespace zygote::tune
