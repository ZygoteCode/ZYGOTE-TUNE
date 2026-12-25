#include "DSP/PitchDetection/PitchAnalyzer.h"

#include "DSP/Core/SimdKernels.h"

#include "DSP/Core/SimdKernels.h"

#include "DSP/Core/Dot.h"

#include <algorithm>

namespace zygote::tune
{
namespace
{
    constexpr double kDipThreshold = 0.15;   // YIN absolute threshold for the "first dip" rule
    constexpr double kMergeRelative = 0.025; // candidates closer than 2.5 % in lag are merged
    constexpr double kAgreementCents = 50.0;

    int chooseDecimation (double fs) noexcept
    {
        int k = 1;
        while (fs / (k * 2) >= 16000.0)
            k *= 2;
        return k;
    }

    /** Parabolic refinement of an extremum at integer index i of v. */
    double refine (const std::vector<double>& v, int i) noexcept
    {
        const double a = v[(std::size_t) (i - 1)], b = v[(std::size_t) i], c = v[(std::size_t) (i + 1)];
        const double den = a - 2.0 * b + c;
        if (std::abs (den) < 1.0e-12)
            return (double) i;
        return (double) i + std::clamp (0.5 * (a - c) / den, -0.5, 0.5);
    }
} // namespace

void PitchAnalyzer::prepare (double sampleRate, const PitchAnalyzerSettings& s)
{
    settings = s;
    settings.minHz = std::clamp (s.minHz, 40.0, 1000.0);
    settings.maxHz = std::clamp (s.maxHz, settings.minHz * 2.0, 2500.0);
    settings.lookaheadFrames = std::clamp (s.lookaheadFrames, 0, kMaxLookahead);
    settings.hopSeconds = std::clamp (s.hopSeconds, 0.001, 0.02);

    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    decimation = chooseDecimation (fs);
    analysisRate = fs / decimation;
    decimator.prepare (fs, decimation);

    tauMin = std::max (2, (int) std::floor (analysisRate / settings.maxHz));
    tauMax = (int) std::ceil (analysisRate / settings.minHz) + 1;
    window = tauMax;
    corrLen = window + tauMax;
    specLen = std::max (256, (int) std::lround (2.5 * analysisRate / settings.minHz));
    hop = std::max (8, (int) std::lround (settings.hopSeconds * analysisRate));
    lag = settings.lookaheadFrames;

    poly.prepare (analysisRate, settings.minHz, settings.maxHz);
    poly.setFast (! settings.legacyTransforms);
    const int ringSize = Fft::nextPowerOfTwo (std::max (corrLen, specLen) + 16);
    ring.assign ((std::size_t) ringSize, 0.0);
    ringMask = ringSize - 1;
    nowBuffer.assign ((std::size_t) ringSize, 0.0);

    corrFft.prepare (Fft::nextPowerOfTwo (corrLen));
    specFft.prepare (2 * Fft::nextPowerOfTwo (specLen));
    realA.assign ((std::size_t) corrFft.size(), 0.0);
    realB.assign ((std::size_t) corrFft.size(), 0.0);
    corr.assign ((std::size_t) corrFft.size(), 0.0);
    specA.assign ((std::size_t) corrFft.size() / 2 + 1, {});
    specB.assign ((std::size_t) corrFft.size() / 2 + 1, {});
    realS.assign ((std::size_t) specFft.size(), 0.0);
    specS.assign ((std::size_t) specFft.size() / 2 + 1, {});
    if (settings.legacyTransforms)
    {
        corrFftLegacy.prepare (corrFft.size());
        specFftLegacy.prepare (specFft.size());
        bufA.assign ((std::size_t) corrFft.size(), {});
        bufB.assign ((std::size_t) corrFft.size(), {});
        bufS.assign ((std::size_t) specFft.size(), {});
    }
    frameBuf.assign ((std::size_t) corrLen, 0.0);
    prefix.assign ((std::size_t) corrLen + 1, 0.0);
    cmndf.assign ((std::size_t) tauMax + 2, 1.0);
    nccf.assign ((std::size_t) tauMax + 2, 0.0);
    magnitude.assign ((std::size_t) specFft.size() / 2 + 1, 0.0);
    hann.resize ((std::size_t) specLen);
    for (int i = 0; i < specLen; ++i)
        hann[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / specLen);

    reset();
}

void PitchAnalyzer::reset() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0);
    ringWrite = 0;
    decimatedCount = inputCount = 0;
    hopCounter = 0;
    decimator.reset();
    for (auto& f : trellis)
        f = Frame {};
    trellisHead = -1;
    framesSeen = 0;
    fifoRead = fifoWrite = 0;
    floorDb = -80.0;
    voicedLevelDb = 0.0;
    voicedPeakDb = -200.0;
    registerLog2 = 0.0;
    registerFrames = 0;
    runStart = RunStart::Other;
    runHz = 0.0;
    runAge = unvoicedFrames = 0;
    runHeld = false;
    steadyCount = steadyPos = noteFrames = 0;
    noteShare = 0.0;
    lastHalved = false;
    lastRawHz = 0.0;
    recent.fill (Neighbour {});
    ahead.fill (Neighbour {});
    recentPos = 0;
    aheadCount = 0;
    nowCount = 0;
    voicedLevelValid = false;
    lastVoiced = false;
    lastVoicedHz = 0.0;
    poly.reset();
    polyCounter = 0;
    intervalRun = 0;
    intervalState = false;
}

int PitchAnalyzer::getAnalysisDelaySamples() const noexcept
{
    // Worst case (shortest lag): the estimate refers to (W + tauMin) / 2 after the oldest sample.
    return decimation * (corrLen - (window + tauMin) / 2 + lag * hop);
}

void PitchAnalyzer::pushSample (double x) noexcept
{
    ++inputCount;
    double y = 0.0;
    if (! decimator.process (sanitise (x), y))
        return;
    ring[(std::size_t) ringWrite] = y;
    ringWrite = (ringWrite + 1) & ringMask;
    poly.push (y);
    ++decimatedCount;
    if (++hopCounter >= hop)
    {
        hopCounter = 0;
        analyse();
    }
}

bool PitchAnalyzer::popFrame (PitchFrame& frame) noexcept
{
    if (fifoRead == fifoWrite)
        return false;
    frame = fifo[(std::size_t) fifoRead];
    fifoRead = (fifoRead + 1) % kFifoSize;
    return true;
}

double PitchAnalyzer::interpolate (const std::vector<double>& v, double tau) const noexcept
{
    const double t = std::clamp (tau, 0.0, (double) v.size() - 1.000001);
    const int i = (int) t;
    const double fr = t - i;
    return v[(std::size_t) i] + fr * (v[(std::size_t) i + 1] - v[(std::size_t) i]);
}

double PitchAnalyzer::magnitudeAt (double hz) const noexcept
{
    const double bin = hz * specFft.size() / analysisRate;
    const double t = std::clamp (bin, 0.0, (double) magnitude.size() - 1.000001);
    const int i = (int) t;
    const double fr = t - i;
    return magnitude[(std::size_t) i] + fr * (magnitude[(std::size_t) i + 1] - magnitude[(std::size_t) i]);
}

double PitchAnalyzer::spectralEvidence (double hz, double* interHarmonic) const noexcept
{
    const double fTop = std::min (5000.0, 0.45 * analysisRate);
    const int harmonics = std::min (25, (int) std::floor (fTop / hz));
    if (interHarmonic != nullptr)
        *interHarmonic = 1.0;
    if (harmonics < 1 || magnitudeMean <= 1.0e-12)
        return 0.0;
    double s = 0.0, w = 0.0, onH = 0.0, offH = 0.0;
    for (int h = 1; h <= harmonics; ++h)
    {
        const double wh = 1.0 / std::sqrt ((double) h);
        const double a = magnitudeAt (h * hz), b = magnitudeAt ((h - 0.5) * hz);
        s += wh * (a - b);
        w += wh;
        onH += wh * a;
        offH += wh * b;
    }
    if (interHarmonic != nullptr)
        *interHarmonic = onH > 1.0e-12 ? offH / onH : 1.0;
    return s / (w * magnitudeMean);
}

bool PitchAnalyzer::chordPattern (double hz) const noexcept
{
    // Two notes a third or a sixth apart (4:5, 5:6, 3:5) form a periodic signal at their common
    // subharmonic, an F0 whose fundamental is missing and whose upper harmonics are sparse
    // (only the multiples of 4 and 5, ...). A voice, even high-passed, fills h3..h8; a sine has
    // its fundamental. Judged on the first 8 harmonics (peak within +-1 analysis bin).
    const double fTop = std::min (5000.0, 0.45 * analysisRate);
    const int harmonics = std::min (8, (int) std::floor (fTop / hz));
    if (harmonics < 6)
        return false;
    const double binHz = analysisRate / specFft.size();
    std::array<double, 8> a {};
    double aMax = 0.0;
    for (int h = 1; h <= harmonics; ++h)
    {
        double m = 0.0;
        for (double d : { -1.0, 0.0, 1.0 })
            m = std::max (m, magnitudeAt (h * hz + d * binHz));
        a[(std::size_t) h - 1] = m;
        aMax = std::max (aMax, m);
    }
    if (aMax <= 1.0e-12 || a[0] >= 0.25 * aMax)
        return false;
    const auto on = [&] (int h) { return h <= harmonics && a[(std::size_t) h - 1] >= 0.25 * aMax ? 1 : 0; };
    // Only even harmonics present: one voice an octave above the candidate (an octave error), not
    // an interval; every interval puts energy on an odd harmonic of the common subharmonic.
    if (on (3) + on (5) + on (7) == 0)
        return false;
    // Fifths (2:3) and fourths (3:4): the holes fall on the 5th and 7th harmonics of the common
    // subharmonic, which a voice fills; h3 and two more of h2, h4, h6, h8 carry the two notes.
    if (harmonics >= 8 && on (5) == 0 && on (7) == 0 && on (3) == 1 && on (2) + on (4) + on (6) + on (8) >= 2)
        return true;
    int present = 0;
    for (int h = 3; h <= harmonics; ++h)
        present += on (h);
    return (double) present / (harmonics - 2) < 0.6;
}

bool PitchAnalyzer::secondVoice (double hz) const noexcept
{
    // Another harmonic series next to the chosen one (a chord whose upper or lower note was
    // chosen): strong spectral peaks away from every harmonic of hz. Only where the analysis
    // spectrum leaves room between the harmonics' main lobes (hz >= 2.2 x the range minimum);
    // two peaks at >= 0.5, or one at >= 0.8, of the strongest harmonic (compressed magnitudes,
    // so -6 dB / -2 dB in amplitude) - breath noise and quiet bleed stay below that.
    if (hz < 2.2 * settings.minHz)
        return false;
    const int ns = specFft.size();
    const double binHz = analysisRate / ns;
    const double exclusion = 0.88 * settings.minHz; // Hann main-lobe half-width of specLen, +10 %
    const int loBin = std::max (2, (int) std::lround (80.0 / binHz));
    const int hiBin = std::min (ns / 2 - 2, (int) std::lround (std::min (5000.0, 0.45 * analysisRate) / binHz));
    double harmonicMax = 0.0;
    for (int k = loBin; k <= hiBin; ++k)
    {
        const double f = k * binHz, h = std::round (f / hz);
        if (h >= 1.0 && std::abs (f - h * hz) <= exclusion)
            harmonicMax = std::max (harmonicMax, magnitude[(std::size_t) k]);
    }
    if (harmonicMax <= 1.0e-12)
        return false;
    int strong = 0;
    double strongest = 0.0;
    for (int k = loBin; k <= hiBin; ++k)
    {
        const double f = k * binHz, h = std::round (f / hz);
        if (h >= 1.0 && std::abs (f - h * hz) <= exclusion)
            continue;
        const double m = magnitude[(std::size_t) k];
        if (m > magnitude[(std::size_t) k - 1] && m >= magnitude[(std::size_t) k + 1] && m >= 0.5 * harmonicMax)
        {
            ++strong;
            strongest = std::max (strongest, m);
        }
    }
    return strong >= 2 || strongest >= 0.8 * harmonicMax;
}

double PitchAnalyzer::transitionCost (double fromHz, double toHz) noexcept
{
    const double d = std::abs (1200.0 * std::log2 (toHz / fromHz));
    return 0.2 * std::min (d, 2400.0) / 1200.0 + (std::abs (d - 1200.0) < 80.0 ? 0.15 : 0.0);
}

void PitchAnalyzer::addCandidate (Frame& f, double tau, bool fromDip) noexcept
{
    if (tau < tauMin - 0.5 || tau > tauMax + 0.5 || tau <= 1.0)
        return;
    for (int i = 0; i < f.count; ++i)
    {
        if (std::abs (f.c[(std::size_t) i].tau - tau) < kMergeRelative * tau)
        {
            f.c[(std::size_t) i].fromDip = f.c[(std::size_t) i].fromDip || fromDip;
            return;
        }
    }
    if (f.count >= kMaxCandidates)
        return;
    auto& c = f.c[(std::size_t) f.count++];
    c.tau = tau;
    c.hz = analysisRate / tau;
    c.cmndf = interpolate (cmndf, tau);
    c.nccf = interpolate (nccf, tau);
    c.spectral = spectralEvidence (c.hz, &c.ihr);
    {
        // Inter-harmonic ratio of the first three harmonics (the voice bar of voiced consonants keeps it
        // low while friction fills the upper bands), and the octave-up clue: real peaks half-way between
        // the harmonics (the odd harmonics of a voice an octave lower) above the quarter-point valleys.
        double onH = 0.0, offH = 0.0;
        for (int h = 1; h <= 3; ++h)
        {
            const double wh = 1.0 / std::sqrt ((double) h);
            onH += wh * magnitudeAt (h * c.hz);
            offH += wh * magnitudeAt ((h - 0.5) * c.hz);
        }
        c.ihrLow = onH > 1.0e-12 ? offH / onH : 1.0;
        const double binHz = analysisRate / specFft.size();
        const double fTop = std::min (5000.0, 0.45 * analysisRate);
        double half = 0.0, quarter = 0.0;
        for (int h = 1; h <= 4 && (h - 0.25) * c.hz <= fTop; ++h)
        {
            double peak = 0.0;
            for (double d : { -1.0, 0.0, 1.0 })
                peak = std::max (peak, magnitudeAt ((h - 0.5) * c.hz + d * binHz));
            half += peak;
            quarter += 0.5 * (magnitudeAt ((h - 0.25) * c.hz) + magnitudeAt ((h - 0.75) * c.hz));
        }
        c.halfPeak = quarter > 1.0e-12 ? half / quarter : 0.0;
        // Strength of a period doubling: the waveform still repeats after half the period, and the odd
        // harmonics are weak, when the voice is one octave above this candidate.
        for (int k = std::max (1, (int) std::floor (0.48 * tau)); k <= (int) std::ceil (0.52 * tau); ++k)
            c.octaveCorr = std::max (c.octaveCorr, nccf[(std::size_t) k]);
        double odd = 0.0, even = 0.0;
        for (int h = 1; h <= 6 && h * c.hz <= fTop; ++h)
        {
            double peak = 0.0;
            for (double d : { -1.0, 0.0, 1.0 })
                peak = std::max (peak, magnitudeAt (h * c.hz + d * binHz));
            (h % 2 == 1 ? odd : even) += peak * peak * peak * peak; // compressed magnitudes: power
        }
        c.oddEven = std::clamp (10.0 * std::log10 ((odd + 1.0e-20) / (even + 1.0e-20)), -60.0, 60.0);
    }
    c.chordLike = (settings.checks & 4) != 0 && chordPattern (c.hz);
    c.secondSeries = (settings.checks & 16) != 0 && secondVoice (c.hz); // off by default: not computed
    {
        // compressed magnitudes A = sqrt|X|: H1 - H2 = 40 log10 (A(f) / A(2f)), peak within +-1 bin
        const double binHz = analysisRate / specFft.size();
        double a1 = 0.0, a2 = 0.0;
        for (double d : { -1.0, 0.0, 1.0 })
        {
            a1 = std::max (a1, magnitudeAt (c.hz + d * binHz));
            a2 = std::max (a2, magnitudeAt (2.0 * c.hz + d * binHz));
        }
        c.h1h2 = 40.0 * std::log10 (std::max (a1, 1.0e-9) / std::max (a2, 1.0e-9));
    }
    c.fromDip = fromDip;
}

void PitchAnalyzer::newestOf (int count, double* to) const noexcept
{
    // The newest samples, oldest first, in the two pieces they are in.
    const int from = (ringWrite - count) & ringMask, first = std::min (count, ringMask + 1 - from);
    std::copy_n (ring.begin() + from, first, to);
    std::copy_n (ring.begin(), count - first, to + first);
}

void PitchAnalyzer::analyse() noexcept
{
    // 1. newest corrLen samples (oldest first) and their prefix energies
    newestOf (corrLen, frameBuf.data());
    prefix[0] = 0.0;
    for (int j = 0; j < corrLen; ++j)
        prefix[(std::size_t) j + 1] = prefix[(std::size_t) j] + frameBuf[(std::size_t) j] * frameBuf[(std::size_t) j];

    // 2. r(tau) = sum_{j<W} x_j x_{j+tau} by FFT (size >= W + tauMax: no circular wrap for valid lags)
    const int n = corrFft.size();
    if (settings.legacyTransforms)
    {
        for (int j = 0; j < n; ++j)
        {
            bufA[(std::size_t) j] = j < window ? frameBuf[(std::size_t) j] : 0.0;
            bufB[(std::size_t) j] = j < corrLen ? frameBuf[(std::size_t) j] : 0.0;
        }
        corrFftLegacy.forward (bufA.data());
        corrFftLegacy.forward (bufB.data());
        for (int j = 0; j < n; ++j)
            bufA[(std::size_t) j] = std::conj (bufA[(std::size_t) j]) * bufB[(std::size_t) j];
        corrFftLegacy.inverse (bufA.data());
        for (int j = 0; j < n; ++j)
            corr[(std::size_t) j] = bufA[(std::size_t) j].real();
    }
    else
    {
        std::fill (std::copy_n (frameBuf.begin(), window, realA.begin()), realA.begin() + n, 0.0);
        std::fill (std::copy_n (frameBuf.begin(), corrLen, realB.begin()), realB.begin() + n, 0.0);
        corrFft.forward (realA.data(), specA.data());
        corrFft.forward (realB.data(), specB.data());
        for (int k = 0; k <= n / 2; ++k)
            specA[(std::size_t) k] = std::conj (specA[(std::size_t) k]) * specB[(std::size_t) k];
        corrFft.inverse (specA.data(), corr.data());
    }

    // 3. difference function, CMNDF (E1) and NCCF (E2)
    double running = 0.0;
    simd::differences (corr.data(), prefix.data(), window, tauMax, cmndf.data(), nccf.data());
    cmndf[0] = 1.0;
    nccf[0] = 1.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        const double d = cmndf[(std::size_t) tau];
        running += d;
        cmndf[(std::size_t) tau] = running > 1.0e-20 ? d * tau / running : 1.0;
    }
    cmndf[(std::size_t) tauMax + 1] = cmndf[(std::size_t) tauMax];
    nccf[(std::size_t) tauMax + 1] = nccf[(std::size_t) tauMax];

    // 4. compressed magnitude spectrum of the newest specLen samples (E3)
    const int ns = specFft.size();
    if (settings.legacyTransforms)
    {
        for (int j = 0; j < ns; ++j)
            bufS[(std::size_t) j] = j < specLen ? ring[(std::size_t) ((ringWrite - specLen + j) & ringMask)] * hann[(std::size_t) j] : 0.0;
        specFftLegacy.forward (bufS.data());
        for (int k = 0; k <= ns / 2; ++k)
            specS[(std::size_t) k] = bufS[(std::size_t) k];
    }
    else
    {
        newestOf (specLen, realS.data());
        for (int j = 0; j < specLen; ++j)
            realS[(std::size_t) j] *= hann[(std::size_t) j];
        std::fill (realS.begin() + specLen, realS.begin() + ns, 0.0);
        specFft.forward (realS.data(), specS.data());
    }
    const int loBin = std::max (1, (int) std::lround (80.0 * ns / analysisRate));
    const int hiBin = std::min (ns / 2, (int) std::lround (std::min (5000.0, 0.45 * analysisRate) * ns / analysisRate));
    double magSum = 0.0;
    if (settings.legacyTransforms)
        for (int k = 0; k <= ns / 2; ++k)
            magnitude[(std::size_t) k] = std::sqrt (std::abs (specS[(std::size_t) k]));
    else
        simd::rootMagnitude (specS.data(), magnitude.data(), ns / 2 + 1); // |X|^(1/2), without hypot
    for (int k = loBin; k <= hiBin; ++k)
        magSum += magnitude[(std::size_t) k];
    magnitudeMean = magSum / std::max (1, hiBin - loBin + 1);
    {
        int crossings = 0;
        double prev = ring[(std::size_t) ((ringWrite - specLen) & ringMask)];
        for (int j = 1; j < specLen; ++j)
        {
            const double v = ring[(std::size_t) ((ringWrite - specLen + j) & ringMask)];
            crossings += (v >= 0.0) != (prev >= 0.0) ? 1 : 0;
            prev = v;
        }
        frameZcr = (double) crossings / std::max (1, specLen - 1);
    }

    // 5. frame record in the trellis ring (lag + 2 slots keep frames t - lag - 1 .. t)
    const int slots = lag + 2;
    const int prevSlot = trellisHead;
    trellisHead = (trellisHead + 1) % slots;
    Frame& f = trellis[(std::size_t) trellisHead];
    f = Frame {};

    const double hopSeconds = hop / analysisRate;
    f.levelDb = powerToDb (prefix[(std::size_t) corrLen] / corrLen);
    const double rise = (framesSeen * hopSeconds < 1.0 ? 20.0 : 2.0) * hopSeconds;
    floorDb = std::min (f.levelDb, floorDb + rise);

    double minCmndf = 1.0;
    int argMin = tauMin;
    for (int tau = tauMin; tau <= tauMax; ++tau)
    {
        if (cmndf[(std::size_t) tau] < minCmndf)
        {
            minCmndf = cmndf[(std::size_t) tau];
            argMin = tau;
        }
    }
    f.periodicity = clamp01 (1.0 - minCmndf);
    f.zcr = frameZcr;

    // Notes above the range: a periodic signal whose period is shorter than tauMin has its first
    // deep dip below tauMin and only subharmonic dips inside the range, where it would be tracked
    // an octave low. Such a frame is flagged and left uncorrected (it cannot be shifted right).
    {
        const int lo = std::max (2, tauMin / 2);
        double best = 1.0;
        int arg = -1;
        for (int tau = lo; tau < tauMin; ++tau)
        {
            const double v = cmndf[(std::size_t) tau];
            if (v < best && v < cmndf[(std::size_t) tau - 1] && v <= cmndf[(std::size_t) tau + 1])
            {
                best = v;
                arg = tau;
            }
        }
        if ((settings.checks & 1) != 0 && arg > 0 && best < kDipThreshold && best <= minCmndf + 0.03)
        {
            // ... and the in-range subharmonic carries (almost) no energy of its own: a voice inside
            // the range with a weak but present fundamental and a dominant second harmonic is not
            // above the range.
            const double t = refine (cmndf, arg);
            const double fh = analysisRate / t;
            f.aboveRange = spectralEvidence (fh) >= spectralEvidence (0.5 * fh)
                           && ((settings.checks & 64) != 0 || magnitudeAt (0.5 * fh) < 0.2 * magnitudeAt (fh));
        }
    }
    if (f.periodicity > 0.6)
    {
        const double a = onePoleCoefficient (2.0, 1.0 / hopSeconds);
        voicedLevelDb = voicedLevelValid ? f.levelDb + a * (voicedLevelDb - f.levelDb) : f.levelDb;
        voicedLevelValid = true;
    }
    // peak level of the voice: instant attack on clearly periodic frames, 4 dB/s decay
    voicedPeakDb -= 4.0 * hopSeconds;
    if (f.periodicity > 0.6)
        voicedPeakDb = std::max (voicedPeakDb, f.levelDb);
    if (voicedLevelValid)
        floorDb = std::min (floorDb, voicedLevelDb - 25.0);
    floorDb = std::clamp (floorDb, -110.0, -20.0);
    f.voicing = smoothstep (f.periodicity, 0.35, 0.75) * smoothstep (f.levelDb - floorDb, 6.0, 15.0)
                * smoothstep (f.levelDb, -75.0, -60.0) * (f.aboveRange ? 0.0 : 1.0);

    // 6. candidates. A periodic signal has equally deep dips (and equally high correlation peaks) at
    //    every multiple of its period, so ranking by depth alone can drop the true period: the
    //    first dip below the YIN threshold is always a candidate, and ties are broken towards
    //    shorter lags (sort key = depth + 0.05 tau / tauMax).
    std::array<std::pair<double, double>, 32> dips {}; // (sort key, refined tau)
    int dipCount = 0;
    double firstDipTau = -1.0;
    for (int tau = std::max (tauMin, 1); tau < tauMax && dipCount < (int) dips.size(); ++tau)
    {
        const double v = cmndf[(std::size_t) tau];
        if (v < cmndf[(std::size_t) tau - 1] && v <= cmndf[(std::size_t) tau + 1])
        {
            const double t = refine (cmndf, tau);
            dips[(std::size_t) dipCount++] = { v + 0.05 * t / tauMax, t };
            if (firstDipTau < 0.0 && v < kDipThreshold)
                firstDipTau = t;
        }
    }
    std::sort (dips.begin(), dips.begin() + dipCount);
    if (firstDipTau > 0.0)
        addCandidate (f, firstDipTau, true);
    for (int i = 0; i < std::min (dipCount, 5); ++i)
        addCandidate (f, dips[(std::size_t) i].second, true);

    std::array<std::pair<double, double>, 32> peaks {}; // (sort key, refined tau)
    int peakCount = 0;
    for (int tau = std::max (tauMin, 1); tau < tauMax && peakCount < (int) peaks.size(); ++tau)
    {
        const double v = nccf[(std::size_t) tau];
        if (v > 0.25 && v > nccf[(std::size_t) tau - 1] && v >= nccf[(std::size_t) tau + 1])
        {
            const double t = refine (nccf, tau);
            peaks[(std::size_t) peakCount++] = { -v + 0.05 * t / tauMax, t };
        }
    }
    std::sort (peaks.begin(), peaks.begin() + peakCount);
    for (int i = 0; i < std::min (peakCount, 3); ++i)
        addCandidate (f, peaks[(std::size_t) i].second, false);

    // Octave relatives of the YIN choice and of the best-ranked dip.
    for (double t : { firstDipTau, dipCount > 0 ? dips[0].second : -1.0 })
    {
        if (t <= 0.0)
            continue;
        addCandidate (f, 0.5 * t, false);
        addCandidate (f, 2.0 * t, false);
    }

    // Individual estimator preferences (diagnostics and agreement).
    const double yinTau = firstDipTau > 0.0 ? firstDipTau : (argMin > tauMin && argMin < tauMax ? refine (cmndf, argMin) : (double) argMin);
    f.yinHz = analysisRate / yinTau;
    f.nccfHz = peakCount > 0 ? analysisRate / peaks[0].second : 0.0;

    // 7. emission costs
    double specMax = -1.0e9;
    for (int i = 0; i < f.count; ++i)
        specMax = std::max (specMax, f.c[(std::size_t) i].spectral);
    for (int i = 0; i < f.count; ++i)
    {
        auto& c = f.c[(std::size_t) i];
        if (c.spectral >= specMax)
            f.spectralHz = c.hz;
        const double ey = std::min (std::max (c.cmndf, 0.0), 1.0);
        const double en = clamp01 (1.0 - c.nccf);
        const double es = specMax > 1.0e-9 ? clamp01 ((specMax - c.spectral) / (specMax + 0.05)) : 0.5;
        const double edip = (firstDipTau > 0.0 && c.tau > 1.4 * firstDipTau && c.cmndf < kDipThreshold + 0.1) ? 0.15 : 0.0;
        c.emission = 0.4 * ey + 0.2 * en + 0.4 * es + edip;
    }

    // Multi-F0 / ensemble analysis every 4 frames (~10 ms), checked against this frame's best candidate.
    if (++polyCounter >= 4)
    {
        polyCounter = 0;
        double bestHz = 0.0, bestE = 1.0e30;
        for (int i = 0; i < f.count; ++i)
            if (f.c[(std::size_t) i].emission < bestE)
            {
                bestE = f.c[(std::size_t) i].emission;
                bestHz = f.c[(std::size_t) i].hz;
            }
        poly.analyse (f.periodicity, bestHz, f.yinHz);
    }
    f.polyphonic = poly.result().polyphonic;
    f.ensemble = poly.result().ensemble;
    f.notes = poly.result().notes;
    f.polyMainHz = poly.result().mainHz;

    // Time stamp: the difference function compares x[0, W) with x[tau, tau + W), so the estimate
    // describes the span [0, W + tau) of the buffer, centred (W + tau) / 2 after its oldest sample.
    // Using the lag of the best-scoring candidate keeps fast trajectories (vibrato) aligned.
    {
        double tauRef = yinTau;
        double bestEmission = 1.0e30;
        for (int i = 0; i < f.count; ++i)
            if (f.c[(std::size_t) i].emission < bestEmission)
            {
                bestEmission = f.c[(std::size_t) i].emission;
                tauRef = f.c[(std::size_t) i].tau;
            }
        const double centreFromOldest = 0.5 * (window + std::clamp (tauRef, (double) tauMin, (double) tauMax));
        f.centre = inputCount - (long long) std::llround (decimation * (corrLen - centreFromOldest));
    }

    // 8. trellis link and cumulative costs
    const Frame* prev = (framesSeen > 0 && prevSlot >= 0) ? &trellis[(std::size_t) prevSlot] : nullptr;
    f.linked = prev != nullptr && prev->count > 0 && prev->voicing > 0.15 && f.count > 0;
    double minCum = 1.0e30;
    for (int j = 0; j < f.count; ++j)
    {
        double cum = f.c[(std::size_t) j].emission;
        int back = -1;
        if (f.linked)
        {
            double best = 1.0e30;
            for (int i = 0; i < prev->count; ++i)
            {
                const double v = prev->cum[(std::size_t) i] + transitionCost (prev->c[(std::size_t) i].hz, f.c[(std::size_t) j].hz);
                if (v < best)
                {
                    best = v;
                    back = i;
                }
            }
            cum += best;
        }
        f.cum[(std::size_t) j] = cum;
        f.back[(std::size_t) j] = back;
        minCum = std::min (minCum, cum);
    }
    for (int j = 0; j < f.count; ++j)
        f.cum[(std::size_t) j] -= minCum; // keep the numbers bounded

    // 9. fixed-lag decision for frame t - lag
    if (framesSeen >= lag)
    {
        auto bestOf = [] (const Frame& fr) {
            int b = -1;
            double v = 1.0e30;
            for (int i = 0; i < fr.count; ++i)
                if (fr.cum[(std::size_t) i] < v)
                {
                    v = fr.cum[(std::size_t) i];
                    b = i;
                }
            return b;
        };
        int slot = trellisHead;
        int idx = bestOf (f);
        aheadCount = 0;
        for (int s = 0; s < lag; ++s)
        {
            const Frame& cur = trellis[(std::size_t) slot];
            if (lag - s <= kContext) // the first kContext frames after the one being decided
            {
                auto& next = ahead[(std::size_t) aheadCount++];
                next = Neighbour {};
                if (idx >= 0)
                    next = { cur.c[(std::size_t) idx].hz, cur.voicing * (cur.polyphonic ? 0.15 : 1.0), cur.c[(std::size_t) idx].ihr };
            }
            const int ps = (slot + slots - 1) % slots;
            idx = (idx >= 0 && cur.linked) ? cur.back[(std::size_t) idx] : bestOf (trellis[(std::size_t) ps]);
            slot = ps;
        }
        emit (trellis[(std::size_t) slot], idx);
    }
    ++framesSeen;
}

void PitchAnalyzer::emit (const Frame& f, int chosen) noexcept
{
    PitchFrame out;
    out.centreSample = f.centre;
    out.levelDb = f.levelDb;
    out.voicing = f.voicing;
    out.periodicity = f.periodicity;
    out.yinHz = f.yinHz;
    out.nccfHz = f.nccfHz;
    out.spectralHz = f.spectralHz;
    out.candidates = f.count;

    const bool hasCandidate = chosen >= 0 && chosen < f.count;
    // Implausible decisions: energy between the harmonics of the chosen F0 as strong as on them
    // (a note below the range locked onto a formant harmonic, a chord, dense noise). Measured only
    // where the analysis spectrum resolves half-harmonic spacing (F0 >= 2 x the range minimum).
    double voicing = f.voicing;
    double confidence0 = 0.0;
    if (hasCandidate)
    {
        const auto& c = f.c[(std::size_t) chosen];
        out.interHarmonic = c.ihr;
        out.ihrLow = c.ihrLow;

        // interval patterns must persist for 100 ms (reverb tails and legato overlaps do not)
        // Interval patterns confirm what the multi-F0 analysis sees (2+ notes in the current long
        // window): alone they also match single voices with a weak fundamental and formant gaps.
        const bool pattern = (((settings.checks & 4) != 0 && c.chordLike) || ((settings.checks & 16) != 0 && c.secondSeries))
                             && (f.notes >= 2 || (settings.checks & 128) != 0);
        intervalRun = pattern ? std::min (intervalRun + 1, 60) : std::max (intervalRun - 1, 0);
        if (intervalRun >= 40)
            intervalState = true;
        else if (intervalRun <= 20)
            intervalState = false;
        const bool interval = intervalState;
        const bool chord = (settings.checks & 8) != 0 && f.polyphonic;
        // Energy between the harmonics of the decision as strong as on them: breath, consonants and
        // noise read as a pitch, a note below the range locked onto a formant harmonic, a chord. On
        // real singing this removes 15 % of the voicing false alarms for 0.2 % of the voiced frames
        // (vocadito); on speech the voiced frames it drops mostly carry a wrong pitch (PTDB-TUG, 73 %
        // over 50 cents; docs/VALIDATION.md 8.8). Research bit 32 restricts it to harmonic lock (a
        // decision 3.5x or more above the dominant F0 of the long window), which keeps those frames
        // but also the false alarms.
        const bool locked = f.polyMainHz > 0.0 && c.hz >= 3.5 * f.polyMainHz;
        // The decision without the inter-harmonic rule, as its neighbours are judged too.
        const double voicing0 = f.voicing * (interval || chord ? 0.15 : 1.0);
        int agree = 0;
        for (double h : { f.yinHz, f.nccfHz, f.spectralHz })
            if (h > 0.0 && std::abs (1200.0 * std::log2 (h / c.hz)) < kAgreementCents)
                ++agree;
        confidence0 = clamp01 (voicing0 * clamp01 (1.0 - c.emission) * (0.5 + 0.5 * agree / 3.0));
        const double log2Hz = std::log2 (c.hz);
        const double toVoice = voicedLevelValid ? f.levelDb - voicedPeakDb : 0.0;
        const bool registerKnown = registerFrames >= kRegisterMin;
        const double off = registerKnown ? std::abs (log2Hz - registerLog2) : 0.0;
        const bool context = (settings.checks & 256) != 0;
        const double toMain = f.polyMainHz > 0.0 ? std::abs (1200.0 * std::log2 (c.hz / f.polyMainHz)) : 9999.0;
        const bool octaveOfMain = std::abs (toMain - 1200.0) < 150.0 || std::abs (toMain - 2400.0) < 150.0;
        // Voiced consonants and note edges: friction or breath fills the upper bands, but the frame is
        // within 0.9 octaves of the voice's register and either touches a clearly voiced frame at the same
        // pitch (10 ms before or after) or keeps a clean voice bar at an audible level.
        bool keep = false;
        if (context && off < 0.9)
        {
            auto clear = [log2Hz] (const Neighbour& n) {
                return n.hz > 0.0 && n.voicing >= 0.8 && n.ihr < 0.6 && std::abs (1200.0 * (std::log2 (n.hz) - log2Hz)) < 150.0;
            };
            for (const auto& n : recent)
                keep = keep || clear (n);
            for (int i = 0; i < aheadCount; ++i)
                keep = keep || clear (ahead[(std::size_t) i]);
            // The voice bar prolongs a voice; on its own it starts one only when it is clean, close to the
            // voice's level and without hiss, so breath and noise do not gain isolated voiced blips.
            const bool prolongs = lastVoiced && c.ihrLow < 0.9 && toVoice > -32.0;
            // Without look-ahead (Live) no later clear frame can vouch for an onset: slightly wider.
            const bool starts = ! lastVoiced && c.ihrLow < (lag > 0 ? 0.65 : 0.75) && toVoice > (lag > 0 ? -18.0 : -20.0) && f.zcr < 0.12;
            keep = keep || (voicedLevelValid && ! octaveOfMain && (prolongs || starts));
        }
        if ((settings.checks & 2) != 0 && ((settings.checks & 32) == 0 || locked) && c.hz >= 2.0 * settings.minHz && ! keep)
            voicing *= 1.0 - smoothstep (c.ihr, 0.5, 0.8);
        if (interval || chord)
            voicing *= 0.15; // an interval or a chord, not one voice: left uncorrected
        // Breath and room noise read as a pitch: far below the voice, uneven low band, not a low hum ...
        if (context && voicedLevelValid && toVoice < -32.0 && c.ihrLow > 0.1 && f.zcr > 0.05)
            voicing *= 0.15;
        // ... and unsure decisions more than an octave from the voice's register, except the lowering of a
        // phrase ending (creak): below the register, at the voice's level, clearly periodic and not an
        // octave below the dominant F0 (an octave-down error looks the same otherwise).
        const bool lowEnding = registerKnown && log2Hz < registerLog2 && toVoice > -15.0 && f.periodicity > 0.8 && ! octaveOfMain;
        if (context && registerKnown && confidence0 < 0.8 && off > 1.0 && c.ihrLow > 0.45 && ! lowEnding)
            voicing *= 0.15;
        // ... and unsure decisions an octave from the dominant F0 of the long window: octave errors.
        if (context && octaveOfMain && confidence0 < 0.6 && c.ihrLow > 0.6)
            voicing *= 0.15;
        out.polyphonic = interval || chord;
        out.halfPeak = c.halfPeak;
        out.octaveCorr = c.octaveCorr;
        out.oddEven = c.oddEven;
        out.levelToVoiceDb = toVoice;
        out.offRegister = off;
        recent[(std::size_t) recentPos] = { c.hz, voicing0, c.ihr };
        recentPos = (recentPos + 1) % kContext;
    }
    else
    {
        recent[(std::size_t) recentPos] = Neighbour {};
        recentPos = (recentPos + 1) % kContext;
    }
    out.voicing = voicing;
    out.outOfRange = f.aboveRange;
    out.ensemble = f.ensemble;
    out.notes = f.notes;
    out.zcr = f.zcr;

    bool voiced = lastVoiced ? voicing > 0.3 : voicing > 0.55;
    voiced = voiced && hasCandidate;
    lastVoiced = voiced;

    // An octave-up decision: the half-way peaks are the odd harmonics of a voice one octave lower. On
    // real singing 98.6 % of the frames with this clue were an octave up (vocadito); a frame that
    // continues a corrected one needs a weaker clue, so the pitch does not flicker between octaves.
    double decisionHz = hasCandidate ? f.c[(std::size_t) chosen].hz : 0.0;
    if (voiced && (settings.checks & 512) != 0)
    {
        const auto& c = f.c[(std::size_t) chosen];
        const bool continues = lastHalved && lastRawHz > 0.0 && std::abs (1200.0 * std::log2 (c.hz / lastRawHz)) < 100.0;
        lastHalved = c.halfPeak > (continues ? 1.8 : 2.5) && c.ihrLow > (continues ? 0.2 : 0.3) && 0.5 * c.hz >= settings.minHz;
        lastRawHz = c.hz;
        if (lastHalved)
            decisionHz = 0.5 * c.hz;
        out.octaveCorrected = lastHalved;
    }
    else
    {
        lastHalved = false;
        lastRawHz = 0.0;
    }
    if (voiced)
    {
        // The run of continuous decisions this frame belongs to; a gap of up to 100 ms keeps the relation.
        const double jump = runHz > 0.0 && unvoicedFrames < 40 ? 1200.0 * std::log2 (decisionHz / runHz) : 1.0e9;
        if (std::abs (jump) < 150.0)
        {
            ++runAge;
        }
        else
        {
            runStart = std::abs (jump + 1200.0) < 150.0 ? RunStart::OctaveDrop : unvoicedFrames >= 8 || runHz <= 0.0 ? RunStart::Onset : RunStart::Other;
            runAge = 0;
            runHeld = false;
        }
        steadyCount = std::abs (jump) < 150.0 && unvoicedFrames <= 4 ? std::min (steadyCount + 1, kSteadyFrames) : 1;
        steadyCents[(std::size_t) steadyPos] = hzToCents (decisionHz);
        steadyPos = (steadyPos + 1) % kSteadyFrames;
        const auto range = std::minmax_element (steadyCents.begin(), steadyCents.end());
        const double steady = steadyCount == kSteadyFrames && *range.second - *range.first < 100.0 ? 1.0 : 0.0;
        noteFrames = std::min (noteFrames + 1, 1 << 20); // cumulative mean, then 2 s of voice
        noteShare = steady + std::min (std::exp (-1.0 / 800.0), (noteFrames - 1.0) / noteFrames) * (noteShare - steady);
        runHz = decisionHz;
        unvoicedFrames = 0;
        if ((settings.checks & 1024) != 0 && ! lastHalved && holdOctave (f.c[(std::size_t) chosen], out.offRegister))
        {
            decisionHz *= 2.0;
            out.octaveHeld = true;
        }
    }
    else
    {
        unvoicedFrames = std::min (unvoicedFrames + 1, 1 << 20);
    }
    if (voiced && confidence0 > 0.9)
    {
        // Cumulative mean until it is as slow as the 1 s mean: a few confident frames of noise before
        // the voice starts must not hold the register an octave away from it.
        registerFrames = std::min (registerFrames + 1, 1 << 20);
        const double a = std::min (onePoleCoefficient (1.0, 1.0 / settings.hopSeconds), (registerFrames - 1.0) / registerFrames);
        const double l = std::log2 (runHz); // before the hold: it never changes the voicing rules
        registerLog2 = l + a * (registerLog2 - l);
    }

    if (hasCandidate)
    {
        const auto& c = f.c[(std::size_t) chosen];
        out.cents = hzToCents (decisionHz);
        out.harmonicity = c.spectral;
        int agree = 0;
        for (double h : { f.yinHz, f.nccfHz, f.spectralHz })
            if (h > 0.0 && std::abs (1200.0 * std::log2 (h / c.hz)) < kAgreementCents)
                ++agree;
        if (voiced)
        {
            out.f0Hz = decisionHz;
            out.confidence = clamp01 (voicing * clamp01 (1.0 - c.emission) * (0.5 + 0.5 * agree / 3.0));
        }
    }
    out.voiced = voiced;
    if (settings.live.enabled)
    {
        if (voiced)
            trackNow (out, decisionHz);
        else
            nowCount = 0;
    }

    // Phonation (voiced frames only). Fry: below ~85 Hz with irregular periods (low periodicity) or
    // a frame-to-frame period jump of more than 8 %; breathy: HNR under 12 dB; head voice / falsetto:
    // H1 - H2 above 8 dB with a clean source; otherwise modal.
    if (voiced && hasCandidate)
    {
        const auto& c = f.c[(std::size_t) chosen];
        const double r = std::clamp (f.periodicity, 1.0e-3, 0.999);
        out.hnrDb = 10.0 * std::log10 (r / (1.0 - r));
        out.h1h2Db = std::clamp (c.h1h2, -40.0, 40.0);
        const double jump = lastVoicedHz > 0.0 ? std::abs (std::log2 (decisionHz / lastVoicedHz)) : 0.0;
        const bool irregular = f.periodicity < 0.8 || (jump > 0.11 && jump < 0.9); // > 8 %, not an octave
        if (decisionHz < 85.0 && irregular)
            out.voiceState = VoiceState::Fry;
        else if (out.hnrDb < 12.0)
            out.voiceState = VoiceState::Breathy;
        else if (out.h1h2Db > 8.0)
            out.voiceState = VoiceState::Head;
        else
            out.voiceState = VoiceState::Modal;
        lastVoicedHz = decisionHz;
    }
    else
    {
        lastVoicedHz = 0.0;
    }

    fifo[(std::size_t) fifoWrite] = out;
    fifoWrite = (fifoWrite + 1) % kFifoSize;
    if (fifoWrite == fifoRead)
        fifoRead = (fifoRead + 1) % kFifoSize; // drop the oldest if the consumer fell behind
}

bool PitchAnalyzer::holdOctave (const Candidate& c, double off) noexcept
{
    // A voice that doubles its period (creak, a rough onset, the end of a note) reads one octave low for a
    // few tens of ms. The long multi-F0 window still sees it where it was, the decision lies about an
    // octave below the voice's register with energy between its harmonics, and the waveform still nearly
    // repeats after half the period, with weak odd harmonics. A real drop fails one of these at once, or
    // as soon as the long window has moved to the new note (~50 ms). How strong a doubling may be before
    // the pitch really is the lower one depends on the voice: while it holds notes the note goes on, in
    // speech a strong doubling is a creak one octave down (laryngograph reference of PTDB-TUG).
    if (runStart == RunStart::Other)
        return false;
    const double main = poly.result().mainHz;
    const bool above = main > 0.0 && std::abs (1200.0 * std::log2 (main / c.hz) - 1200.0) < 150.0 && 2.0 * c.hz < 1.06 * settings.maxHz;
    const double single = c.octaveCorr - c.oddEven / 15.0; // evidence that the period is not really doubled
    const bool notes = noteShare > 0.4;
    if (runHeld)
    {
        runHeld = above && off > 0.3 && c.ihrLow > 0.15 && c.halfPeak < 2.0 && (notes || single > 0.7);
    }
    else
    {
        const bool drop = runStart == RunStart::OctaveDrop;
        runHeld = above && single > (notes ? 0.6 : 1.0)
                  && (drop ? off > 0.5 && c.ihrLow > 0.2 && c.halfPeak < 2.0 : off > 0.7 && off < 1.5 && c.ihrLow > 0.3 && c.halfPeak < 1.5);
        if (! runHeld && runAge + 1 < (drop ? kDropEntry : kOnsetEntry))
            return false; // the next frames may still show it
    }
    if (! runHeld)
        runStart = RunStart::Other; // released, or never held: the run is what it reads
    return runHeld;
}

void PitchAnalyzer::trackNow (PitchFrame& out, double decisionHz) noexcept
{
    const auto& L = settings.live;
    const double tau0 = analysisRate / decisionHz;
    const double prev = nowCount > 0 ? nowCents[(std::size_t) nowCount - 1] : 0.0;
    // Within +-2.5 semitones of the decision: the voice cannot have moved further since its window, and
    // no other multiple of the period fits in that range.
    const int lo = std::max (2, (int) std::floor (tau0 * std::exp2 (-2.5 / 12.0)) - 1);
    const int hi = std::min (tauMax, (int) std::ceil (tau0 * std::exp2 (2.5 / 12.0)) + 1);
    // A whole number of periods, the last sample weighted by the fraction: the window then holds the same
    // part of a steady waveform wherever it falls, and the estimate does not ripple.
    const double span = L.periods * tau0 * std::max (1.0, std::ceil (L.minSeconds * analysisRate / (L.periods * tau0)));
    const int W = std::min ((int) std::floor (span), (int) ring.size() - hi - 4);
    const double part = std::clamp (span - W, 0.0, 1.0);
    if (hi - lo < 3 || W < 8)
        return;
    // newest first, contiguous
    const int need = std::min (W + hi + 1, (int) nowBuffer.size());
    for (int j = 0; j < need; ++j)
        nowBuffer[(std::size_t) j] = ring[(std::size_t) ((ringWrite - 1 - j) & ringMask)];
    const double* x = nowBuffer.data();
    double eb = simd::dot (x + lo, x + lo, W);
    const double ea = simd::dot (x, x, W) + part * x[W] * x[W];
    // d(tau) = sum (x_j - x_{j+tau})^2 / sum (x_j^2 + x_{j+tau}^2): 0 for a periodic signal, 1 for noise
    std::array<double, 3> around {};
    double best = 1.0e9, bestD = 1.0;
    int bestTau = -1;
    double last = 1.0e9;
    bool wantNext = false;
    for (int tau = lo; tau <= hi; ++tau)
    {
        const double c = simd::dot (x, x + tau, W) + part * x[W] * x[W + tau];
        const double d = 1.0 - 2.0 * c / (ea + eb + part * x[tau + W] * x[tau + W] + 1.0e-20);
        eb += x[tau + W] * x[tau + W] - x[tau] * x[tau];
        if (wantNext)
        {
            around[2] = d;
            wantNext = false;
        }
        const double cents = hzToCents (analysisRate / tau);
        const double score = d + (nowCount > 0 ? 0.0004 * std::abs (cents - prev) : 0.0004 * std::abs (cents - hzToCents (decisionHz)));
        if (score < best)
        {
            best = score;
            bestD = d;
            bestTau = tau;
            around[0] = last;
            around[1] = d;
            wantNext = true;
        }
        last = d;
    }
    if (bestTau <= lo || bestTau >= hi)
    {
        nowCount = 0;
        return;
    }
    const double den = around[0] - 2.0 * around[1] + around[2];
    const double tau = bestTau + (den > 1.0e-12 ? std::clamp (0.5 * (around[0] - around[2]) / den, -0.5, 0.5) : 0.0);
    const double cents = hzToCents (analysisRate / tau), age = 0.5 * (span - 1.0 + tau) / analysisRate;

    if (nowCount > 0 && std::abs (cents - prev) > 150.0)
        nowCount = 0; // a jump: no slope across it
    if (nowCount == kNowHistory)
    {
        std::copy (nowCents.begin() + 1, nowCents.end(), nowCents.begin());
        std::copy (nowAge.begin() + 1, nowAge.end(), nowAge.begin());
        --nowCount;
    }
    nowCents[(std::size_t) nowCount] = cents;
    nowAge[(std::size_t) nowCount] = age;
    ++nowCount;

    // Least-squares slope of the last estimates against the time each one describes.
    const int n = std::min (nowCount, std::clamp (L.slopeFrames, 2, kNowHistory));
    double slope = 0.0;
    if (n >= 3)
    {
        const double hopS = hop / analysisRate;
        double st = 0.0, sc = 0.0, stt = 0.0, stc = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const std::size_t k = (std::size_t) (nowCount - 1 - i);
            const double t = -i * hopS - nowAge[k], c = nowCents[k];
            st += t;
            sc += c;
            stt += t * t;
            stc += t * c;
        }
        const double det = n * stt - st * st;
        slope = det > 1.0e-12 ? std::clamp ((n * stc - st * sc) / det, -8000.0, 8000.0) : 0.0;
    }
    out.nowHz = centsToHz (cents + std::clamp (L.damping * slope * (age - L.targetSeconds), -L.maxLeadCents, L.maxLeadCents));
    out.nowQuality = clamp01 (1.0 - bestD);
}

} // namespace zygote::tune
