#include "DSP/Resynthesis/PsolaShifter.h"

#include "DSP/Core/Fft.h"
#include "DSP/Core/SimdKernels.h"

#include <algorithm>

namespace zygote::tune
{
namespace
{
    constexpr double kUnvoicedSpacingS = 0.005;
    constexpr double kSearchFraction = 0.15;     // mark search range: +-15 % of the period
    constexpr double kMinCorrelation = 0.4;      // below this the mark is re-anchored on the peak
} // namespace

int PsolaShifter::minimumLatency (double sampleRate, double minHz) noexcept
{
    return (int) std::ceil (1.25 * sampleRate / std::max (minHz, 20.0)) + 4;
}

void PsolaShifter::prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    t0Max = fs / std::clamp (minHz, 20.0, 2000.0);
    t0Min = fs / std::clamp (maxHz, minHz * 1.5, 4000.0);
    t0Unvoiced = kUnvoicedSpacingS * fs;
    latency = std::max (latencySamples, minimumLatency (fs, minHz));
    ahead = 0;
    stride = std::max (1, (int) std::lround (fs / 24000.0));

    const int need = latency + (int) std::ceil (6.0 * t0Max) + 256;
    const long long size = Fft::nextPowerOfTwo (need);
    ringMask = size - 1;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        in[(std::size_t) c].assign ((std::size_t) size, 0.0);
        ola[(std::size_t) c].assign ((std::size_t) size, 0.0);
    }
    mono.assign ((std::size_t) size, 0.0);
    for (auto& v : windowSums)
        v.assign ((std::size_t) size, 0.0);
    lineA.assign ((std::size_t) kDelayFrame, 0.0);
    lineB.assign ((std::size_t) (kDelayFrame + 2 * maxDelay()), 0.0);
    reset();
}

void PsolaShifter::reset() noexcept
{
    for (auto& v : in)
        std::fill (v.begin(), v.end(), 0.0);
    for (auto& v : ola)
        std::fill (v.begin(), v.end(), 0.0);
    std::fill (mono.begin(), mono.end(), 0.0);
    for (auto& v : windowSums)
        std::fill (v.begin(), v.end(), 0.0);
    channelDelay.fill (0.0);
    interDelay = 0.0;
    delayCountdown = 0;
    now = -1;
    marks[0] = Mark { 0.0, t0Unvoiced, false };
    markCount = 1;
    availableCount = 0;
    searchIndex = 0;
    nextSynth = 0.0;
}

double PsolaShifter::delayedInput (int channel) const noexcept
{
    const long long t = now - latency;
    if (t < 0)
        return 0.0;
    return in[(std::size_t) std::clamp (channel, 0, channels - 1)][(std::size_t) (t & ringMask)];
}

double PsolaShifter::readCubic (const std::vector<double>& ring, double pos) const noexcept
{
    const double fl = std::floor (pos);
    const long long i = (long long) fl;
    const double f = pos - fl;
    const double xm1 = ring[(std::size_t) ((i - 1) & ringMask)];
    const double x0 = ring[(std::size_t) (i & ringMask)];
    const double x1 = ring[(std::size_t) ((i + 1) & ringMask)];
    const double x2 = ring[(std::size_t) ((i + 2) & ringMask)];
    // Catmull-Rom (4-point, 3rd-order Hermite)
    const double c1 = 0.5 * (x1 - xm1);
    const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
    const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}

double PsolaShifter::correlation (long long a, long long b, int half, int step) const noexcept
{
    double sab = 0.0, saa = 0.0, sbb = 0.0;
    for (int j = -half; j <= half; j += step)
    {
        const double xa = mono[(std::size_t) ((a + j) & ringMask)];
        const double xb = mono[(std::size_t) ((b + j) & ringMask)];
        sab += xa * xb;
        saa += xa * xa;
        sbb += xb * xb;
    }
    return sab / std::sqrt (saa * sbb + 1.0e-24);
}

void PsolaShifter::placeMarks (const F0Track& f0) noexcept
{
    for (int guard = 0; guard < 64; ++guard)
    {
        const Mark& last = mark (markCount - 1);
        const auto atLast = f0.at (last.pos);
        bool voiced = atLast[0] > 0.0 && atLast[1] >= 0.5;
        double period = voiced ? fs / atLast[0] : t0Unvoiced;
        double predicted = last.pos + period;
        const auto atPred = f0.at (predicted);
        if (atPred[0] > 0.0 && atPred[1] >= 0.5)
        {
            voiced = true;
            period = std::clamp (fs / atPred[0], t0Min * 0.8, t0Max * 1.2);
            predicted = last.pos + period;
        }
        else
        {
            voiced = false;
            period = t0Unvoiced;
            predicted = last.pos + period;
        }

        const int half = (int) std::lround (0.5 * period);
        const int search = voiced ? (int) std::lround (kSearchFraction * period) : 0;
        if ((long long) std::ceil (predicted) + search + half + 3 > now)
            return; // not enough input yet

        double pos = predicted;
        if (voiced)
        {
            bool anchored = false;
            if (last.voiced)
            {
                // Coarse search on a strided grid, then full-resolution refinement and a parabola.
                const long long a = std::llround (last.pos);
                const long long p = std::llround (predicted);
                const int coarse = std::max (1, std::min (stride, search / 2));
                double best = -2.0;
                long long bestD = 0;
                for (int d = -search; d <= search; d += coarse)
                {
                    const double c = correlation (a, p + d, half, coarse);
                    if (c > best)
                    {
                        best = c;
                        bestD = d;
                    }
                }
                if (coarse > 1)
                {
                    const long long lo = std::max<long long> (-search, bestD - coarse), hi = std::min<long long> (search, bestD + coarse);
                    best = -2.0;
                    for (long long d = lo; d <= hi; ++d)
                    {
                        const double c = correlation (a, p + d, half, 1);
                        if (c > best)
                        {
                            best = c;
                            bestD = d;
                        }
                    }
                }
                if (best >= kMinCorrelation)
                {
                    const double cm = correlation (a, p + bestD - 1, half, 1);
                    const double cp = correlation (a, p + bestD + 1, half, 1);
                    const double den = cm - 2.0 * best + cp;
                    const double frac = std::abs (den) > 1.0e-12 ? std::clamp (0.5 * (cm - cp) / den, -0.5, 0.5) : 0.0;
                    pos = (double) (p + bestD) + frac + (last.pos - (double) a); // keep the sub-sample phase
                    anchored = true;
                }
            }
            if (! anchored)
            {
                // Voicing onset or weak correlation: anchor on the largest positive peak.
                const long long p = std::llround (predicted);
                const int h = std::max (1, (int) std::lround (0.35 * period));
                double best = -1.0e30;
                long long bestK = p;
                for (long long k = p - h; k <= p + h; ++k)
                {
                    const double v = mono[(std::size_t) (k & ringMask)];
                    if (v > best)
                    {
                        best = v;
                        bestK = k;
                    }
                }
                pos = (double) bestK;
            }
        }

        pos = std::max (pos, last.pos + 0.5 * period); // marks always advance
        marks[(std::size_t) (markCount % kMaxMarks)] = Mark { pos, period, voiced };
        ++markCount;
    }
}

long long PsolaShifter::nearestAvailableMark (double s) noexcept
{
    // A mark is available when its successor exists and the grain up to it lies in the history.
    while (availableCount + 1 < markCount)
    {
        const Mark& next = mark (availableCount + 1);
        if (next.pos + 3.0 <= (double) now)
            ++availableCount;
        else
            break;
    }
    if (availableCount == 0)
        return -1;
    const long long oldest = std::max<long long> (0, markCount - kMaxMarks + 1);
    searchIndex = std::clamp (searchIndex, oldest, availableCount - 1);
    while (searchIndex + 1 < availableCount && mark (searchIndex + 1).pos <= s)
        ++searchIndex;
    long long best = searchIndex;
    if (searchIndex + 1 < availableCount && std::abs (mark (searchIndex + 1).pos - s) < std::abs (mark (searchIndex).pos - s))
        best = searchIndex + 1;
    return best;
}

bool PsolaShifter::grainNear (double later, Mark& around) const noexcept
{
    const double t = (double) (now - latency) + later;
    const long long oldest = std::max<long long> (0, markCount - kMaxMarks + 1);
    long long i = std::clamp (searchIndex, oldest, std::max (oldest, markCount - 1));
    while (i + 1 < markCount && std::abs (mark (i + 1).pos - t) <= std::abs (mark (i).pos - t))
        ++i;
    while (i - 1 >= oldest && std::abs (mark (i - 1).pos - t) < std::abs (mark (i).pos - t))
        --i;
    around = mark (i);
    return around.voiced && std::abs (around.pos - t) < 2.0 * around.period;
}

bool PsolaShifter::synthesise (const ShiftTrack& shift, long long outputTime) noexcept
{
    const double s = nextSynth;
    const long long idx = nearestAvailableMark (s);
    if (idx < 0)
        return false;
    const Mark& m = mark (idx);
    const long long oldest = std::max<long long> (0, markCount - kMaxMarks + 1);
    // Asymmetric raised-cosine grain spanning the neighbouring marks: with r = beta = 1 and
    // synthesis marks on the analysis marks, consecutive halves form an exact partition of unity,
    // so the engine is transparent when no correction is applied.
    // The distance between two marks is limited by the longer of their periods: the same number for the two
    // halves that share it, also where a consonant (5 ms) meets a low voice.
    const auto gap = [this, &m] (const Mark& a, const Mark& b) {
        if (legacy)
            return std::clamp (b.pos - a.pos, 0.25 * m.period, 2.0 * m.period);
        return std::clamp (b.pos - a.pos, 0.25 * std::min (a.period, b.period), 2.0 * std::max (a.period, b.period));
    };
    const double left = idx > oldest ? gap (mark (idx - 1), m) : m.period;
    const double right = gap (m, mark (idx + 1));
    // The correction belongs to the period it is applied to, the one from this mark to the next: read there, not at the
    // output time of the grain (up to half a period away: several cents inside a vibrato). (The mean over the period
    // took a little noise out of the grain chain but made hard tuning less exact: not kept.) Sessions of 0.4.1 read at
    // the output time.
    const auto tr = shift.at (legacy ? s : m.pos + 0.5 * right);
    const bool voiced = m.voiced;
    const double r = voiced ? centsToRatio (std::clamp (tr[0], -2400.0, 2400.0)) : 1.0;
    const double beta = voiced ? std::clamp (tr[1], 0.5, 2.0) : 1.0;
    // Without voice the grains go back onto the analysis marks: the next note starts in phase with the input,
    // and with the dry consonant it is crossfaded from.
    const double advance = voiced || legacy ? right / r : std::clamp (mark (idx + 1).pos - s, 0.5 * right, 2.0 * right);
    const double leftOut = left / beta, rightOut = voiced || legacy ? right / beta : advance; // grain halves at the output

    double dMin = 0.0, dMax = 0.0;
    for (int c = 0; c < channels; ++c)
    {
        dMin = std::min (dMin, channelDelay[(std::size_t) c]);
        dMax = std::max (dMax, channelDelay[(std::size_t) c]);
    }
    if (s - leftOut + dMin > (double) outputTime + 1.0)
        return false; // not needed yet: wait (more marks may become available)

    // Lowering the pitch spreads the grains apart; their energy is restored on the assumption of
    // incoherent overlap (gain 1/sqrt(r)), raising it is handled by the window-sum normalisation.
    const double gain = r < 1.0 ? 1.0 / std::sqrt (r) : 1.0;
    const long long k0 = std::max<long long> (outputTime + 1, (long long) std::ceil (s - leftOut + dMin));
    const long long k1 = (long long) std::floor (s + rightOut + dMax);
    if (! legacy && ! exact)
    {
        for (int c = 0; c < channels; ++c)
            for (const bool rising : { true, false })
            {
                // cos (a + b) from the two before it, on either side of the mark.
                const double d = channelDelay[(std::size_t) c], from = s + d, width = rising ? leftOut : rightOut;
                const long long a = std::max (k0, rising ? (long long) std::ceil (from - leftOut) : (long long) std::ceil (from));
                const long long b = std::min (k1, rising ? (long long) std::ceil (from) - 1 : (long long) std::floor (from + rightOut));
                if (b < a || width <= 0.0)
                    continue;
                const double step = kPi / width, twice = 2.0 * std::cos (step);
                double now_ = std::cos (step * ((double) a - from)), before = std::cos (step * ((double) (a - 1) - from));
                double at = m.pos + d + ((double) a - from) * beta;
                auto& sumOf = ola[(std::size_t) c];
                auto& windowOf = windowSums[(std::size_t) c];
                for (long long k = a; k <= b; ++k, at += beta)
                {
                    const auto o = (std::size_t) (k & ringMask);
                    const double w = 0.5 + 0.5 * now_;
                    sumOf[o] += gain * w * readCubic (in[(std::size_t) c], at);
                    windowOf[o] += w;
                    const double next = twice * now_ - before;
                    before = now_;
                    now_ = next;
                }
            }
        nextSynth = s + advance;
        return true;
    }
    for (long long k = k0; k <= k1; ++k)
    {
        const std::size_t o = (std::size_t) (k & ringMask);
        for (int c = 0; c < channels; ++c)
        {
            const double d = channelDelay[(std::size_t) c];
            const double j = (double) k - s - d;
            if (j < -leftOut || j > rightOut)
                continue;
            const double w = 0.5 + 0.5 * std::cos (kPi * j / (j < 0.0 ? leftOut : rightOut));
            ola[(std::size_t) c][o] += gain * w * readCubic (in[(std::size_t) c], m.pos + d + j * beta);
            windowSums[(std::size_t) c][o] += w;
        }
    }
    nextSynth = s + advance;
    return true;
}

void PsolaShifter::process (const double* input, double monoIn, double* output, const F0Track& f0, const ShiftTrack& shift) noexcept
{
    ++now;
    const std::size_t w = (std::size_t) (now & ringMask);
    for (int c = 0; c < channels; ++c)
        in[(std::size_t) c][w] = sanitise (input[c]);
    mono[w] = sanitise (monoIn);

    placeMarks (f0);
    if (channels == 2 && --delayCountdown <= 0)
    {
        delayCountdown = 2048;
        estimateChannelDelay();
    }

    const long long outputTime = now - latency + ahead;
    if (outputTime < 0)
    {
        for (int c = 0; c < channels; ++c)
            output[c] = 0.0;
        return;
    }
    if (nextSynth < (double) outputTime - 2.0 * t0Max)
        nextSynth = (double) outputTime; // recover after a stall (never in normal operation)
    for (int guard = 0; guard < 64 && synthesise (shift, outputTime); ++guard) {}

    const std::size_t o = (std::size_t) (outputTime & ringMask);
    for (int c = 0; c < channels; ++c)
    {
        const double sum = windowSums[(std::size_t) c][o];
        output[c] = ola[(std::size_t) c][o] * (sum > 1.0 ? 1.0 / sum : 1.0);
        ola[(std::size_t) c][o] = 0.0;
        windowSums[(std::size_t) c][o] = 0.0;
    }
}

void PsolaShifter::estimateChannelDelay() noexcept
{
    // Normalised cross-correlation of the two channels over the last 1024 samples, lags up to
    // +-1.5 ms, parabolic refinement; accepted when the peak is clearly periodic-coherent.
    const int maxLag = maxDelay();
    const int len = kDelayFrame;
    if (now < len + 2 * maxLag + 4)
        return;
    const auto& a = in[0];
    const auto& b = in[1];
    const long long end = now - maxLag - 1;
    auto at = [this] (const std::vector<double>& v, long long t) { return v[(std::size_t) (t & ringMask)]; };
    const bool quick = ! legacy && ! exact;
    if (quick) // both channels in one piece: the sums below are then products of two lines
    {
        for (int i = 0; i < len; ++i)
            lineA[(std::size_t) i] = at (a, end - len + i);
        for (int i = 0; i < len + 2 * maxLag; ++i)
            lineB[(std::size_t) i] = at (b, end - len - maxLag + i);
    }
    double ea = 0.0, eb = 0.0;
    for (long long t = end - len; t < end; ++t)
    {
        ea += at (a, t) * at (a, t);
        eb += at (b, t) * at (b, t);
    }
    if (ea < 1.0e-10 || eb < 1.0e-10)
        return;
    double best = -2.0, prev = 0.0, next = 0.0;
    int bestLag = 0;
    std::array<double, 3> around {};
    double previousValue = 0.0;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        double sum = 0.0;
        if (quick)
            sum = simd::dot (lineA.data(), lineB.data() + maxLag + lag, len);
        else
            for (long long t = end - len; t < end; ++t)
                sum += at (a, t) * at (b, t + lag);
        const double v = sum / std::sqrt (ea * eb);
        if (v > best)
        {
            best = v;
            bestLag = lag;
            prev = lag > -maxLag ? previousValue : v;
            next = v; // replaced below when the next lag is computed
            around = { prev, v, v };
        }
        else if (lag == bestLag + 1)
        {
            around[2] = v;
        }
        previousValue = v;
    }
    (void) next;
    if (best < 0.6)
        return;
    double frac = 0.0;
    const double den = around[0] - 2.0 * around[1] + around[2];
    if (bestLag > -maxLag && bestLag < maxLag && std::abs (den) > 1.0e-12)
        frac = std::clamp (0.5 * (around[0] - around[2]) / den, -0.5, 0.5);
    const double measured = bestLag + frac; // channel 1 lags channel 0 by this many samples
    interDelay += 0.3 * (measured - interDelay);
    channelDelay[0] = -0.5 * interDelay;
    channelDelay[1] = 0.5 * interDelay;
}

} // namespace zygote::tune
