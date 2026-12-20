#include "DSP/Resynthesis/LiveShifter.h"

#include "DSP/Core/Fft.h"

#include <algorithm>

namespace zygote::tune
{
void LiveShifter::prepare (double sampleRate, int numChannels, double minHz, double maxHz)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    maxPeriod = fs / std::clamp (minHz, 20.0, 2000.0);
    fadeLength = std::max (8, (int) std::lround (0.001 * fs));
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

double LiveShifter::spliceCorrelation (double dFrom, double dTo, int half) const noexcept
{
    // Compare the segment the old head will read next with the one the new head would read.
    double sab = 0.0, saa = 0.0, sbb = 0.0;
    for (int j = 0; j < 2 * half; ++j)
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
        const double upper = dMin + period + 0.25 * fadeLength;
        if (delay < dMin || delay > upper)
        {
            const double nominal = delay < dMin ? delay + period : delay - period;
            // Refine the jump within +-10 % of the period for the best waveform match.
            const int search = std::max (1, (int) std::lround (0.1 * period));
            const int half = std::max (4, fadeLength / 2);
            double best = -2.0, bestD = nominal;
            const int step = std::max (1, search / 12);
            for (int k = -search; k <= search; k += step)
            {
                const double cand = nominal + k;
                if (cand < dMin || cand > dMin + 2.0 * maxPeriod)
                    continue;
                const double c = spliceCorrelation (delay, cand, half);
                if (c > best)
                {
                    best = c;
                    bestD = cand;
                }
            }
            startSplice (bestD);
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
