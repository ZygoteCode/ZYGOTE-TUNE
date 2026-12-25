#include "DSP/Resynthesis/SpectralShifter.h"

#include "DSP/Core/SimdKernels.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace zygote::tune
{
namespace
{
    constexpr double kReferenceWindowS = 2048.0 / 48000.0; // 42.7 ms
    constexpr double kPeakFloor = 3.1622776601683795e-5;   // -90 dB: weaker peaks anchor no region
    constexpr double kDominanceRange = 1.0e-5;             // hull peaks within 100 dB of the maximum
    constexpr double kEnvelopeRange = 1.0e-3;              // convergence checked within 60 dB
    constexpr double kEnvelopeTolerance = 0.11512925464970229; // 1 dB in nepers
    constexpr int kEnvelopeIterations = 3;
    constexpr double kMaxBoost = 3.4538776394910684;       // +30 dB in nepers
    constexpr double kMaxCut = 5.756462732485114;          // -50 dB in nepers
    constexpr double kSilence = 1.0e-12;                   // mean square of the windowed frame
    constexpr double kOnsetRatio = 10.0;                   // +10 dB HFC energy jump
    constexpr double kOnsetFloor = 1.0e-10;                // per-sample derivative power floor
    constexpr int kOnsetReferenceBlocks = 8;
    constexpr double kTransientRegionRatio = 4.0;          // +6 dB region energy rise
    constexpr double kUnwindStep = 0.02;                   // rad per frame at zero shift
    constexpr double kLevelTauS = 0.01;
    constexpr double kMaxLevelGain = 2.0;                  // +-6 dB

    double wrapPhase (double p) noexcept
    {
        return std::remainder (p, kTwoPi);
    }
} // namespace

int SpectralShifter::windowLength (double sampleRate) noexcept
{
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int e = (int) std::lround (std::log2 (kReferenceWindowS * rate));
    return 1 << std::clamp (e, 8, 15);
}

int SpectralShifter::minimumLatency (double sampleRate, double /*minHz*/) noexcept
{
    return windowLength (sampleRate);
}

void SpectralShifter::prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    minF0 = std::clamp (minHz, 20.0, 2000.0);
    maxF0 = std::clamp (maxHz, minF0 * 1.5, 4000.0);
    defaultF0 = std::clamp (std::sqrt (minF0 * maxF0), 100.0, 400.0);
    n = windowLength (fs);
    half = n / 2;
    hop = n / 4;
    latency = std::max (latencySamples, minimumLatency (fs, minHz));
    extra = latency - n;
    block = std::max (16, (int) std::lround (fs * 64.0 / 48000.0));
    refractory = (int) std::lround (0.05 * fs);
    minCutoff = 6;
    maxCutoff = half - 2;
    levelCoefficient = 1.0 - std::exp (-(double) hop / (kLevelTauS * fs));
    gateCoefficient = 1.0 - std::exp (-1.0 / (0.001 * fs));
    preEchoSpan = hop + hop / 4;

    const long long ringSize = Fft::nextPowerOfTwo (latency + n + 64);
    mask = ringSize - 1;
    for (int c = 0; c < kMaxChannels; ++c)
    {
        in[(std::size_t) c].assign ((std::size_t) ringSize, 0.0);
        ola[(std::size_t) c].assign ((std::size_t) ringSize, 0.0);
        spectrum[(std::size_t) c].assign ((std::size_t) half + 1, Complex {});
        output[(std::size_t) c].assign ((std::size_t) half + 1, Complex {});
    }
    monoRing.assign ((std::size_t) ringSize, 0.0);

    fftHalf.prepare (half);
    fftHalf.setFast (! legacy);
    twiddle.resize ((std::size_t) half + 1);
    for (int k = 0; k <= half; ++k)
        twiddle[(std::size_t) k] = std::polar (1.0, -kTwoPi * k / n);
    twiddleRe.resize (twiddle.size());
    twiddleIm.resize (twiddle.size());
    for (std::size_t k = 0; k < twiddle.size(); ++k)
    {
        twiddleRe[k] = twiddle[k].real();
        twiddleIm[k] = twiddle[k].imag();
    }
    splitRe.assign ((std::size_t) half, 0.0);
    splitIm = splitRe;
    work.assign ((std::size_t) half, Complex {});

    window.resize ((std::size_t) n);
    synthesisWindow.resize ((std::size_t) n);
    windowPower = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * i / n);
        window[(std::size_t) i] = w;
        synthesisWindow[(std::size_t) i] = w / 1.5; // sum of w^2 over the 4 overlapping frames = 3/2
        windowPower += w * w;
    }
    frame.assign ((std::size_t) n, 0.0);
    evenScratch.assign ((std::size_t) n, 0.0);

    const auto bins = (std::size_t) half + 1;
    monoSpectrum.assign (bins, Complex {});
    previousMono.assign (bins, Complex {});
    for (auto* v : { &magnitude, &referenceMagnitude, &logMagnitude, &envelopeA, &envelopeV, &frozenV, &logTarget, &hull, &dilated,
                     &cepstrum, &lifter, &peakDelta, &peakPhase, &peakGain, &previousPhase, &previousDelta, &currentPhase,
                     &currentDelta })
        v->assign (bins, 0.0);
    for (auto* v : { &peakBin, &regionLo, &regionHi, &peakMove, &dequeIndex })
        v->assign (bins, 0);

    // Overlap-add loss of a fractional shift e rendered by an integer bin move plus the exact phase
    // advance: g(e) = mean over a hop of |sum_u w^2(tau_u) e^{-2 pi j e tau_u / N}| / sum_u w^2(tau_u).
    for (int i = 0; i < kFracTable; ++i)
    {
        const double e = 0.5 * i / (kFracTable - 1);
        double acc = 0.0;
        constexpr int steps = 128;
        for (int s = 0; s < steps; ++s)
        {
            const double pos = (double) s / steps; // position inside a hop, in hops
            Complex sum {};
            double wsum = 0.0;
            for (int u = -2; u <= 3; ++u)
            {
                const double tau = 0.25 * (pos - u); // offset from frame u's centre, in units of N
                if (tau < -0.5 || tau >= 0.5)
                    continue;
                const double w = 0.5 + 0.5 * std::cos (kTwoPi * tau);
                sum += w * w * std::polar (1.0, -kTwoPi * e * tau);
                wsum += w * w;
            }
            acc += std::abs (sum) / wsum;
        }
        fracGain[(std::size_t) i] = acc / steps;
    }
    reset();
}

void SpectralShifter::reset() noexcept
{
    for (auto& v : in)
        std::fill (v.begin(), v.end(), 0.0);
    for (auto& v : ola)
        std::fill (v.begin(), v.end(), 0.0);
    std::fill (monoRing.begin(), monoRing.end(), 0.0);
    std::fill (previousPhase.begin(), previousPhase.end(), 0.0);
    std::fill (previousDelta.begin(), previousDelta.end(), 0.0);
    std::fill (previousMono.begin(), previousMono.end(), Complex {});
    std::fill (referenceMagnitude.begin(), referenceMagnitude.end(), 0.0);
    now = -1;
    phasesZero = true;
    previousValid = referenceValid = false;
    levelGain = 1.0;
    lifterCutoff = -1;

    blockEnergy.fill (0.0);
    onsets.fill (0);
    blockSum = loudThreshold = previousMonoSample = 0.0;
    gatePowerIn = gatePowerOut = 0.0;
    blockFirstLoud = -1;
    refractoryUntil = 0;
    onsetsDetected = 0;
    blockPos = blockHead = blockFill = onsetHead = onsetCount = 0;
}

double SpectralShifter::delayedInput (int channel) const noexcept
{
    const long long t = now - latency;
    if (t < 0)
        return 0.0;
    return in[(std::size_t) std::clamp (channel, 0, channels - 1)][(std::size_t) (t & mask)];
}

double SpectralShifter::fractionalGain (double e) const noexcept
{
    const double x = std::clamp (std::abs (e), 0.0, 0.5) * 2.0 * (kFracTable - 1);
    const int i = std::min ((int) x, kFracTable - 2);
    const double f = x - i;
    return fracGain[(std::size_t) i] + f * (fracGain[(std::size_t) i + 1] - fracGain[(std::size_t) i]);
}

// ---------------------------------------------------------------------------------------------
//  Real transforms through one N/2-point complex FFT (z[m] = x[2m] + j x[2m+1]).
// ---------------------------------------------------------------------------------------------
void SpectralShifter::realForward (const double* x, Complex* out) noexcept
{
    if (! legacy)
    {
        const double *r = nullptr, *i = nullptr;
        fftHalf.forwardSplit (x, r, i);
        out[0] = { r[0] + i[0], 0.0 };
        out[half] = { r[0] - i[0], twiddleIm[(std::size_t) half] * i[0] }; // nearly 0, as with std::complex
        simd::realFromSplit (r, i, twiddleRe.data(), twiddleIm.data(), out, nullptr, half);
        return;
    }
    Complex* z = work.data();
    for (int m = 0; m < half; ++m)
        z[m] = Complex (x[2 * m], x[2 * m + 1]);
    fftHalf.forward (z);
    for (int k = 0; k <= half; ++k)
    {
        const Complex zk = z[k == half ? 0 : k];
        const Complex zc = std::conj (z[k == 0 ? 0 : half - k]);
        const Complex even = 0.5 * (zk + zc);
        const Complex odd = Complex (0.0, -0.5) * (zk - zc);
        out[k] = even + twiddle[(std::size_t) k] * odd;
    }
}

void SpectralShifter::realInverse (const Complex* spec, double* x) noexcept
{
    if (! legacy)
    {
        simd::splitFromReal (spec, twiddleRe.data(), twiddleIm.data(), splitRe.data(), splitIm.data(), half);
        fftHalf.inverseSplit (splitRe.data(), splitIm.data(), x);
        return;
    }
    Complex* z = work.data();
    for (int k = 0; k < half; ++k)
    {
        const Complex xk = spec[k];
        const Complex xc = std::conj (spec[half - k]);
        const Complex even = 0.5 * (xk + xc);
        const Complex odd = 0.5 * (xk - xc) * std::conj (twiddle[(std::size_t) k]);
        z[k] = even + Complex (0.0, 1.0) * odd;
    }
    fftHalf.inverse (z);
    for (int m = 0; m < half; ++m)
    {
        x[2 * m] = z[m].real();
        x[2 * m + 1] = z[m].imag();
    }
}

void SpectralShifter::realEvenTransform (const double* a, double* out) noexcept
{
    // a(q), q = 0..N/2, is the unique half of an even sequence; the DFT of an even real sequence is real.
    double* full = evenScratch.data();
    for (int q = 0; q <= half; ++q)
        full[q] = a[q];
    for (int q = half + 1; q < n; ++q)
        full[q] = a[n - q];
    if (! legacy)
    {
        const double *r = nullptr, *i = nullptr;
        fftHalf.forwardSplit (full, r, i);
        out[0] = r[0] + i[0];
        out[half] = r[0] - i[0];
        simd::realFromSplit (r, i, twiddleRe.data(), twiddleIm.data(), nullptr, out, half);
        return;
    }
    Complex* z = work.data();
    for (int m = 0; m < half; ++m)
        z[m] = Complex (full[2 * m], full[2 * m + 1]);
    fftHalf.forward (z);
    for (int k = 0; k <= half; ++k)
    {
        const Complex zk = z[k == half ? 0 : k];
        const Complex zc = std::conj (z[k == 0 ? 0 : half - k]);
        const Complex even = 0.5 * (zk + zc);
        const Complex odd = Complex (0.0, -0.5) * (zk - zc);
        out[k] = (even + twiddle[(std::size_t) k] * odd).real();
    }
}

// ---------------------------------------------------------------------------------------------
//  Spectral envelope: true envelope with an F0-tied cepstral order.
// ---------------------------------------------------------------------------------------------
void SpectralShifter::setLifter (int cutoff) noexcept
{
    if (cutoff == lifterCutoff)
        return;
    lifterCutoff = cutoff;
    const int flat = (int) (0.6 * cutoff);
    for (int q = 0; q <= half; ++q)
    {
        double h = 0.0;
        if (q <= flat)
            h = 1.0;
        else if (q < cutoff)
            h = 0.5 + 0.5 * std::cos (kPi * (q - flat) / (double) (cutoff - flat));
        lifter[(std::size_t) q] = h / n; // includes the 1/N of the inverse transform
    }
}

void SpectralShifter::smooth (const double* a, double* v) noexcept
{
    double* c = cepstrum.data();
    realEvenTransform (a, c); // N times the real cepstrum (even sequences: DFT = N IDFT)
    const double* h = lifter.data();
    for (int q = 0; q <= half; ++q)
        c[q] *= h[q];
    realEvenTransform (c, v);
}

namespace
{
    /** y[i] = max of x over [i - w, i + w] (monotonic deque, O(len)). */
    void slidingMax (const double* x, double* y, int len, int w, int* q) noexcept
    {
        int head = 0, tail = 0;
        for (int i = 0; i < len + w; ++i)
        {
            if (i < len)
            {
                while (tail > head && x[q[tail - 1]] <= x[i])
                    --tail;
                q[tail++] = i;
            }
            const int j = i - w;
            if (j >= 0)
            {
                while (q[head] < j - w)
                    ++head;
                y[j] = x[q[head]];
            }
        }
    }
} // namespace

void SpectralShifter::estimateEnvelope (double f0Hz, double maxMag) noexcept
{
    const int bins = half + 1;
    const double lnMax = std::log (std::max (maxMag, 1.0e-300));
    const double lnFloor = lnMax + std::log (1.0e-7);
    double* a0 = logMagnitude.data();
    for (int k = 0; k < bins; ++k)
        a0[k] = std::max (std::log (std::max (magnitude[(std::size_t) k], 1.0e-300)), lnFloor);

    // Initial upper envelope: linear (in ln) interpolation of the peaks that dominate +-F0/2.
    const int w = std::max (1, (int) std::lround (0.5 * f0Hz * n / fs));
    slidingMax (a0, dilated.data(), bins, w, dequeIndex.data());
    const double lnDominance = lnMax + std::log (kDominanceRange);
    double* hl = hull.data();
    int last = -1;
    double lastValue = 0.0;
    for (int k = 1; k < half; ++k)
    {
        const double v = a0[k];
        if (v < dilated[(std::size_t) k] || v < lnDominance || ! (v >= a0[k - 1] && v > a0[k + 1]))
            continue;
        if (last < 0)
            std::fill (hl, hl + k, v); // flat below the first dominant peak
        else
            for (int i = last + 1; i < k; ++i)
                hl[i] = lastValue + (v - lastValue) * (double) (i - last) / (double) (k - last);
        hl[k] = v;
        last = k;
        lastValue = v;
    }
    if (last < 0)
        std::copy (a0, a0 + bins, hl);
    else
        std::fill (hl + last + 1, hl + bins, lastValue);

    double* ea = envelopeA.data();
    double* ev = envelopeV.data();
    for (int k = 0; k < bins; ++k)
        ea[k] = std::max (a0[k], hl[k]);
    setLifter (std::clamp ((int) std::lround (fs / (2.0 * f0Hz)), minCutoff, maxCutoff));
    smooth (ea, ev);

    // True-envelope iterations: A <- max(A, V), V <- smooth(A) until V covers the significant peaks.
    const double lnSignificant = lnMax + std::log (kEnvelopeRange);
    for (int it = 0; it < kEnvelopeIterations; ++it)
    {
        double excess = 0.0;
        for (int k = 0; k < bins; ++k)
            if (a0[k] > lnSignificant)
                excess = std::max (excess, a0[k] - ev[k]);
        if (excess <= kEnvelopeTolerance)
            break;
        for (int k = 0; k < bins; ++k)
            ea[k] = std::max (ea[k], ev[k]);
        smooth (ea, ev);
    }
}

// ---------------------------------------------------------------------------------------------
//  Peaks, regions of influence, peak frequencies.
// ---------------------------------------------------------------------------------------------
int SpectralShifter::findPeaks (double maxMag) noexcept
{
    const double* m = magnitude.data();
    const double floorMag = maxMag * kPeakFloor;
    int count = 0;
    for (int k = 1; k < half; ++k)
    {
        const double v = m[k];
        if (v <= floorMag || ! (v > m[k - 1] && v >= m[k + 1]))
            continue;
        if ((k >= 2 && ! (v > m[k - 2])) || (k + 2 <= half && ! (v >= m[k + 2])))
            continue;
        peakBin[(std::size_t) count++] = k;
    }
    // Regions end at the spectral minimum between neighbouring peaks (peaks are >= 3 bins apart).
    for (int p = 0; p < count; ++p)
    {
        regionLo[(std::size_t) p] = p == 0 ? 0 : regionHi[(std::size_t) p - 1] + 1;
        if (p == count - 1)
        {
            regionHi[(std::size_t) p] = half;
            continue;
        }
        const int a = peakBin[(std::size_t) p], b = peakBin[(std::size_t) p + 1];
        int best = a + 1;
        for (int k = a + 2; k < b; ++k)
            if (m[k] < m[best])
                best = k;
        regionHi[(std::size_t) p] = best;
    }
    return count;
}

double SpectralShifter::peakFrequency (int k, bool usePhase) const noexcept
{
    if (usePhase)
    {
        // Phase-vocoder estimate: exact for stationary partials, so the shifted partials of a
        // harmonic sound stay harmonic (no slow drift of the waveform shape).
        const Complex cur = monoSpectrum[(std::size_t) k], prev = previousMono[(std::size_t) k];
        const double pc = std::norm (cur), pp = std::norm (prev);
        if (pp > 0.01 * pc && pc > 0.0)
        {
            const double dphi = std::arg (cur * std::conj (prev));
            const double dev = wrapPhase (dphi - kTwoPi * (double) k * hop / n);
            const double f = k + dev * n / (kTwoPi * hop);
            if (std::abs (f - k) <= 0.75)
                return f;
        }
    }
    const double* m = magnitude.data();
    const double a = std::log (std::max (m[k - 1], 1.0e-300));
    const double b = std::log (std::max (m[k], 1.0e-300));
    const double c = std::log (std::max (m[k + 1], 1.0e-300));
    const double den = a - 2.0 * b + c;
    const double d = den < 0.0 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
    return k + d;
}

// ---------------------------------------------------------------------------------------------
//  Onsets: high-frequency-content flux on the mid input (first difference, blocks of ~1.33 ms).
// ---------------------------------------------------------------------------------------------
void SpectralShifter::detectOnset (double monoIn) noexcept
{
    const double d = monoIn - previousMonoSample;
    previousMonoSample = monoIn;
    const double e = d * d;
    if (blockFirstLoud < 0 && e > loudThreshold)
        blockFirstLoud = now;
    blockSum += e;
    if (++blockPos < block)
        return;

    const double floorEnergy = kOnsetFloor * block;
    const int m = std::min (blockFill, kOnsetReferenceBlocks);
    double ref = 0.0;
    for (int i = 1; i <= m; ++i)
        ref += blockEnergy[(std::size_t) ((blockHead - i + kBlockRing) % kBlockRing)];
    ref = m > 0 ? ref / m : 0.0;
    if (blockSum > kOnsetRatio * std::max (ref, floorEnergy) && now >= refractoryUntil)
    {
        onsets[(std::size_t) onsetHead] = blockFirstLoud >= 0 ? blockFirstLoud : now - block + 1;
        onsetHead = (onsetHead + 1) % kOnsetRing;
        onsetCount = std::min (onsetCount + 1, kOnsetRing);
        ++onsetsDetected;
        refractoryUntil = now + refractory;
    }
    blockEnergy[(std::size_t) blockHead] = blockSum;
    blockHead = (blockHead + 1) % kBlockRing;
    blockFill = std::min (blockFill + 1, kBlockRing);

    // Per-sample level a loud sample of the next block must exceed (dates the onset inside it).
    const int m2 = std::min (blockFill, kOnsetReferenceBlocks);
    double next = 0.0;
    for (int i = 1; i <= m2; ++i)
        next += blockEnergy[(std::size_t) ((blockHead - i + kBlockRing) % kBlockRing)];
    next /= std::max (1, m2);
    loudThreshold = kOnsetRatio * std::max (next, floorEnergy) / block;
    blockSum = 0.0;
    blockPos = 0;
    blockFirstLoud = -1;
}

long long SpectralShifter::onsetNear (double centre) const noexcept
{
    for (int i = 0; i < onsetCount; ++i)
    {
        const long long t = onsets[(std::size_t) i];
        const double tau = (double) t - centre;
        if (tau >= -0.5 * hop && tau < 1.5 * hop)
            return t;
    }
    return -1;
}

bool SpectralShifter::onsetAhead (long long t) const noexcept
{
    for (int i = 0; i < onsetCount; ++i)
    {
        const long long d = onsets[(std::size_t) i] - t;
        if (d > 0 && d <= preEchoSpan)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
//  Frame transform: peak shifting with identity phase locking and envelope preservation.
// ---------------------------------------------------------------------------------------------
void SpectralShifter::passThrough() noexcept
{
    for (int c = 0; c < channels; ++c)
        std::copy (spectrum[(std::size_t) c].begin(), spectrum[(std::size_t) c].end(), output[(std::size_t) c].begin());
}

bool SpectralShifter::transientRegion (int p) const noexcept
{
    if (! referenceValid)
        return true;
    double now2 = 0.0, ref2 = 0.0;
    for (int k = regionLo[(std::size_t) p]; k <= regionHi[(std::size_t) p]; ++k)
    {
        now2 += magnitude[(std::size_t) k] * magnitude[(std::size_t) k];
        ref2 += referenceMagnitude[(std::size_t) k] * referenceMagnitude[(std::size_t) k];
    }
    return now2 > kTransientRegionRatio * ref2;
}

void SpectralShifter::transform (double ratio, double beta, double f0Hz, double centre, double maxMag, bool voiced) noexcept
{
    const int count = findPeaks (maxMag);
    if (count == 0)
    {
        passThrough();
        return;
    }
    const long long anchor = transients ? onsetNear (centre) : -1;
    const bool usePhase = previousValid && anchor < 0;
    const bool processing = envContrast != 0.0 || envFreeze;
    const bool envelope = ratio != 1.0 || beta != 1.0 || processing;
    if (envelope)
    {
        estimateEnvelope (f0Hz, maxMag);
        const double* source = envelopeV.data();
        if (envFreeze)
        {
            // Capture once the note has settled (6 consecutive voiced frames), not on an onset frame
            // that still holds silence.
            freezeVoicedFrames = voiced ? freezeVoicedFrames + 1 : 0;
            if (! frozenValid && freezeVoicedFrames >= 6)
            {
                std::copy (envelopeV.begin(), envelopeV.end(), frozenV.begin());
                frozenValid = true;
            }
            if (frozenValid)
                source = frozenV.data();
        }
        for (int j = 0; j <= half; ++j)
        {
            const double x = j / beta;
            const int i = (int) x;
            logTarget[(std::size_t) j] = i >= half ? source[half] : source[i] + (x - i) * (source[i + 1] - source[i]);
        }
        if (envContrast != 0.0)
        {
            // Formant contrast around the linear trend of the log envelope in log frequency over
            // 150 Hz - 6 kHz: formant peaks sharpened or flattened, the overall tilt kept (the same
            // definition as EnvelopeFilter for the period-based engines).
            double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
            int used = 0;
            for (int j = 1; j <= half; ++j)
            {
                const double f = j * fs / n;
                if (f < 150.0 || f > 6000.0)
                    continue;
                const double lx = std::log2 (f), ly = logTarget[(std::size_t) j];
                sx += lx;
                sy += ly;
                sxx += lx * lx;
                sxy += lx * ly;
                ++used;
            }
            const double den = used * sxx - sx * sx;
            const double slope = (used > 2 && std::abs (den) > 1.0e-12) ? (used * sxy - sx * sy) / den : 0.0;
            const double icept = used > 0 ? (sy - slope * sx) / used : 0.0;
            for (int j = 1; j <= half; ++j)
            {
                const double f = j * fs / n;
                double w = 0.0;
                if (f > 80.0 && f < 8000.0)
                    w = f < 150.0 ? 0.5 - 0.5 * std::cos (kPi * (f - 80.0) / 70.0)
                      : f > 6000.0 ? 0.5 + 0.5 * std::cos (kPi * (f - 6000.0) / 2000.0) : 1.0;
                const double trend = icept + slope * std::log2 (f);
                logTarget[(std::size_t) j] = trend + (1.0 + envContrast * w) * (logTarget[(std::size_t) j] - trend);
            }
        }
    }

    // Per region: shift, integer move, tracked (or onset-anchored) phase, fractional-shift compensation.
    bool allZero = true;
    for (int p = 0; p < count; ++p)
    {
        const int k = peakBin[(std::size_t) p];
        const double delta = (ratio - 1.0) * peakFrequency (k, usePhase);
        const int d = (int) std::lround (delta);
        double phi = 0.0;
        if (anchor >= 0 && (ratio == 1.0 || transientRegion (p)))
            phi = -kTwoPi * d * ((double) anchor - centre) / n;
        else
        {
            phi = previousPhase[(std::size_t) k] + kPi * (previousDelta[(std::size_t) k] + delta) * hop / n;
            if (ratio == 1.0) // unwind towards the identity at an inaudible rate
            {
                phi = wrapPhase (phi);
                phi = std::abs (phi) <= kUnwindStep ? 0.0 : phi - std::copysign (kUnwindStep, phi);
            }
        }
        phi = wrapPhase (phi);
        peakMove[(std::size_t) p] = d;
        peakDelta[(std::size_t) p] = delta;
        peakPhase[(std::size_t) p] = phi;
        peakGain[(std::size_t) p] = 1.0 / fractionalGain (delta - d);
        allZero = allZero && phi == 0.0;
    }

    for (int c = 0; c < channels; ++c)
        std::fill (output[(std::size_t) c].begin(), output[(std::size_t) c].end(), Complex {});
    double powerIn = 0.0, powerOut = 0.0;
    for (int p = 0; p < count; ++p)
    {
        const int d = peakMove[(std::size_t) p];
        const Complex rot = std::polar (peakGain[(std::size_t) p], peakPhase[(std::size_t) p]);
        for (int k = regionLo[(std::size_t) p]; k <= regionHi[(std::size_t) p]; ++k)
        {
            const int j = k + d;
            if (j > half)
                break;
            if (j < -half)
                continue;
            const int ja = j < 0 ? -j : j;
            const double g = envelope ? std::exp (std::clamp (logTarget[(std::size_t) ja] - envelopeV[(std::size_t) k], -kMaxCut, kMaxBoost)) : 1.0;
            const Complex f = rot * g;
            for (int c = 0; c < channels; ++c)
            {
                const Complex x = spectrum[(std::size_t) c][(std::size_t) k];
                const double e = std::norm (x);
                powerIn += e;
                powerOut += e * g * g;
                const Complex v = x * f;
                if (j >= 0)
                    output[(std::size_t) c][(std::size_t) j] += v;
                else
                    output[(std::size_t) c][(std::size_t) ja] += std::conj (v);
            }
        }
    }

    // The envelope ratio redistributes energy; keep the total (formant correction is not a gain).
    double target = 1.0;
    if (envelope && powerOut > 0.0 && powerIn > 0.0)
        target = std::clamp (std::sqrt (powerIn / powerOut), 1.0 / kMaxLevelGain, kMaxLevelGain);
    levelGain = (anchor >= 0 || ! previousValid) ? target : levelGain + levelCoefficient * (target - levelGain);
    for (int c = 0; c < channels; ++c)
    {
        auto* y = output[(std::size_t) c].data();
        for (int k = 0; k <= half; ++k)
            y[k] *= levelGain;
        y[0] = Complex (y[0].real(), 0.0);
        y[half] = Complex (y[half].real(), 0.0);
    }

    for (int p = 0; p < count; ++p)
        for (int k = regionLo[(std::size_t) p]; k <= regionHi[(std::size_t) p]; ++k)
        {
            currentPhase[(std::size_t) k] = peakPhase[(std::size_t) p];
            currentDelta[(std::size_t) k] = peakDelta[(std::size_t) p];
        }
    std::swap (previousPhase, currentPhase);
    std::swap (previousDelta, currentDelta);
    phasesZero = allZero;
}

// ---------------------------------------------------------------------------------------------
//  Streaming STFT.
// ---------------------------------------------------------------------------------------------
void SpectralShifter::processFrame (long long frameEnd, const F0Track& f0Track, const ShiftTrack& shiftTrack) noexcept
{
    const long long start = frameEnd - n + 1;
    const double centre = (double) (frameEnd - half + 1);
    const int wrap = n - 1;
    double* fr = frame.data();
    const double* w = window.data();

    // Windowed, zero-phase (centred) frames and their spectra.
    double monoPower = 0.0, channelPower = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double v = w[i] * monoRing[(std::size_t) ((start + i) & mask)];
        fr[(i + half) & wrap] = v;
        monoPower += v * v;
    }
    realForward (fr, monoSpectrum.data());
    for (int c = 0; c < channels; ++c)
    {
        const double* x = in[(std::size_t) c].data();
        for (int i = 0; i < n; ++i)
        {
            const double v = w[i] * x[(start + i) & mask];
            fr[(i + half) & wrap] = v;
            channelPower += v * v;
        }
        realForward (fr, spectrum[(std::size_t) c].data());
    }

    // Analysis magnitude on the mid signal (channel RMS if the mid cancels out).
    const bool midUsable = monoPower >= 1.0e-3 * channelPower / channels;
    double maxMag = 0.0;
    for (int k = 0; k <= half; ++k)
    {
        double m = 0.0;
        if (midUsable)
            m = std::abs (monoSpectrum[(std::size_t) k]);
        else
        {
            for (int c = 0; c < channels; ++c)
                m += std::norm (spectrum[(std::size_t) c][(std::size_t) k]);
            m = std::sqrt (m / channels);
        }
        magnitude[(std::size_t) k] = m;
        maxMag = std::max (maxMag, m);
    }

    // Planned transformation at the frame centre.
    const auto sh = shiftTrack.at (centre);
    double cents = std::isfinite (sh[0]) ? std::clamp (sh[0], -2400.0, 2400.0) : 0.0;
    double beta = std::isfinite (sh[1]) ? std::clamp (sh[1], 0.5, 2.0) : 1.0;
    if (std::abs (cents) < 1.0e-6)
        cents = 0.0;
    if (std::abs (beta - 1.0) < 1.0e-9)
        beta = 1.0;
    const double ratio = cents == 0.0 ? 1.0 : centsToRatio (cents);

    if (! envFreeze)
    {
        frozenValid = false; // the next freeze captures a fresh envelope
        freezeVoicedFrames = 0;
    }
    const bool silent = channelPower < kSilence * windowPower * channels && monoPower < kSilence * windowPower;
    if (silent)
    {
        passThrough();
        std::fill (previousPhase.begin(), previousPhase.end(), 0.0);
        std::fill (previousDelta.begin(), previousDelta.end(), 0.0);
        phasesZero = true;
        levelGain = 1.0;
        previousValid = false;
    }
    else if (ratio == 1.0 && beta == 1.0 && phasesZero && envContrast == 0.0 && ! envFreeze)
    {
        passThrough(); // perfect reconstruction
        std::fill (previousDelta.begin(), previousDelta.end(), 0.0);
        levelGain = 1.0;
        previousValid = true;
    }
    else
    {
        const auto fv = f0Track.at (centre);
        const bool voiced = std::isfinite (fv[0]) && fv[0] > 0.0 && fv[1] >= 0.5;
        transform (ratio, beta, voiced ? std::clamp (fv[0], minF0, maxF0) : defaultF0, centre, maxMag, voiced);
        previousValid = true;
    }

    std::copy (monoSpectrum.begin(), monoSpectrum.end(), previousMono.begin());
    if (! transients || onsetNear (centre) < 0)
    {
        std::copy (magnitude.begin(), magnitude.end(), referenceMagnitude.begin());
        referenceValid = true;
    }

    // Inverse transforms and weighted overlap-add.
    const double* ws = synthesisWindow.data();
    for (int c = 0; c < channels; ++c)
    {
        realInverse (output[(std::size_t) c].data(), fr);
        double* acc = ola[(std::size_t) c].data();
        for (int i = 0; i < n; ++i)
            acc[(start + i) & mask] += ws[i] * fr[(i + half) & wrap];
    }
}

void SpectralShifter::process (const double* input, double monoIn, double* out, const F0Track& f0, const ShiftTrack& shift) noexcept
{
    ++now;
    const auto wpos = (std::size_t) (now & mask);
    for (int c = 0; c < channels; ++c)
        in[(std::size_t) c][wpos] = sanitise (input[c]);
    const double m = sanitise (monoIn);
    monoRing[wpos] = m;
    detectOnset (m);

    const long long e = now - extra; // frames end on e = u H - 1
    if (e >= 0 && (e + 1) % hop == 0)
        processFrame (e, f0, shift);

    const long long t = now - latency;
    if (t < 0)
    {
        for (int c = 0; c < channels; ++c)
            out[c] = 0.0;
        return;
    }
    const auto o = (std::size_t) (t & mask);
    double powerIn = 0.0, powerOut = 0.0;
    for (int c = 0; c < channels; ++c)
    {
        const double x = in[(std::size_t) c][o], y = ola[(std::size_t) c][o];
        powerIn += x * x;
        powerOut += y * y;
    }
    gatePowerIn += gateCoefficient * (powerIn - gatePowerIn);
    gatePowerOut += gateCoefficient * (powerOut - gatePowerOut);
    double gain = 1.0;
    if (transients && gatePowerOut > 4.0 * gatePowerIn && onsetAhead (t))
        gain = std::sqrt (4.0 * gatePowerIn / gatePowerOut); // pre-echo limiter: <= +6 dB over the input
    for (int c = 0; c < channels; ++c)
    {
        out[c] = gain * ola[(std::size_t) c][o];
        ola[(std::size_t) c][o] = 0.0;
    }
}

} // namespace zygote::tune
