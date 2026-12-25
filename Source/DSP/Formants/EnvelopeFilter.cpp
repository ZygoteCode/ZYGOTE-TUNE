#include "DSP/Formants/EnvelopeFilter.h"

#include "DSP/Core/SimdKernels.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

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

void EnvelopeFilter::prepareLive (double sampleRate, int numChannels, const LiveFormants& constants)
{
    prepare (sampleRate, numChannels, 0);
    liveMode = true;
    tuning = constants;
    hop = std::clamp (constants.hop, 32, kHop) * std::max (1, (int) std::lround (fs / 48000.0));
    settleUpdates = std::max (1, (int) std::lround (0.032 * fs / hop));
    interpStep = hop;
}

void EnvelopeFilter::prepare (double sampleRate, int numChannels, int latencySamples)
{
    hop = kHop;
    settleUpdates = 6;
    liveMode = false;
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    silentNeeded = std::max (8, (int) std::lround (fs / 1500.0)); // 32 samples at 48 kHz
    fadeStep = 1.0 / std::max (1.0, 0.001 * fs);                  // 1 ms
    taps = fs > 100000.0 ? kMaxTaps : kMaxTaps / 2; // the formants need the same resolution in Hz
    grid = 2 * taps;
    centre = 0;
    length = taps;
    for (auto& d : delayed)
        d.assign ((std::size_t) taps, 0.0);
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
    envBins = 0;
    while (envBins <= grid / 2 && (envBins == 0 || envBins * fs / grid < 0.45 * lpcRate))
        ++envBins;
    cosTable.resize ((std::size_t) (envBins * (kOrder + 1)));
    sinTable.resize (cosTable.size());
    for (int k = 0; k < envBins; ++k)
        for (int i = 0; i <= kOrder; ++i)
        {
            const double w = kTwoPi * (k * (fs / grid)) / lpcRate;
            cosTable[(std::size_t) (k * (kOrder + 1) + i)] = std::cos (w * i);
            sinTable[(std::size_t) (k * (kOrder + 1) + i)] = std::sin (w * i);
        }
    for (int k = 0; k <= grid / 2; ++k)
    {
        const double f = k * (fs / grid);
        gridOctave[(std::size_t) k] = std::log2 (std::max (f, 1.0));
        contrastBand[(std::size_t) k] = band (std::max (f, 1.0), 80.0, 150.0, 6000.0, 8000.0);
        gainBand[(std::size_t) k] = band (f, 60.0, 100.0, 6000.0, 7500.0);
    }
    // Windowed-sinc interpolator (12 taps, Kaiser beta 5) for the resampled two periods.
    interpTable.assign ((std::size_t) ((kInterpPhases + 1) * kInterpTaps), 0.0);
    auto bessel = [] (double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
            term *= (0.5 * x / k) * (0.5 * x / k);
            sum += term;
        }
        return sum;
    };
    for (int p = 0; p <= kInterpPhases; ++p)
    {
        double sum = 0.0;
        double* t = interpTable.data() + p * kInterpTaps;
        for (int k = 0; k < kInterpTaps; ++k)
        {
            const double x = (double) p / kInterpPhases - (k - (kInterpTaps / 2 - 1)), u = x / (kInterpTaps / 2);
            t[k] = std::abs (u) >= 1.0 ? 0.0 : (std::abs (x) < 1.0e-12 ? 1.0 : std::sin (kPi * x) / (kPi * x)) * bessel (5.0 * std::sqrt (1.0 - u * u)) / bessel (5.0);
            sum += t[k];
        }
        for (int k = 0; k < kInterpTaps; ++k)
            t[k] /= sum;
    }
    for (int i = 0; i < kHarmonicFft; ++i)
        harmonicCos[(std::size_t) i] = std::cos (kTwoPi * i / kHarmonicFft);
    harmonicFft.prepare (kHarmonicFft);
    for (int i = 0; i < 32; ++i)
        tailTaper[(std::size_t) i] = 0.5 + 0.5 * std::cos (kPi * i / 32.0);
    for (auto& f : subsonic)
        f.setParameters (20.0, 0.7071, fs);
    fft.prepare (grid);
    equaliser.prepare();
    reset();
}

int EnvelopeFilter::prepareVoice (const GrainConstants& constants) noexcept
{
    grainTuning = constants;
    centre = std::clamp ((int) std::lround (constants.centre * fs / 48000.0), 0, taps / 2 - 4);
    length = centre > 0 ? (2 * centre + 1 + 7) & ~7 : taps;
    reset();
    return centre;
}

void EnvelopeFilter::reset() noexcept
{
    decimator.reset();
    std::fill (ring.begin(), ring.end(), 0.0);
    inputCount = decimatedCount = 0;
    logEnv.fill (0.0);
    logFrozen.fill (0.0);
    logGain.fill (0.0);
    envHarmonic = false;
    envWeight = 1.0;
    harmonicPhase.fill (0.0);
    harmonicCount = 0;
    silentRun = 0;
    lowFade = 1.0;
    trimRatio = 1.0;
    grainRunning = false;
    grainGain.fill (0.0);
    grainLevel = 0.0;
    frozenValid = false;
    voicedUpdates = 0;
    hTarget.fill (0.0);
    hTarget[(std::size_t) centre] = 1.0;
    hNow.fill (0.0f);
    hNow[(std::size_t) centre] = 1.0f;
    for (auto& d : delayed)
        std::fill (d.begin(), d.end(), 0.0);
    for (auto& d : lowDelayed)
        d.fill (0.0);
    hStart = hNow;
    hDiff.fill (0.0f);
    interpStep = hop;
    identity = true;
    hopCounter = 0;
    for (auto& h : history)
        h.fill (0.0);
    for (auto& f : subsonic)
        f.reset();
    low.fill (0.0);
    historyPos = 0;
}

void EnvelopeFilter::pushInput (double monoIn) noexcept
{
    ++inputCount;
    double y = 0.0;
    if (decimator.process (sanitise (monoIn), y))
    {
        ring[(std::size_t) (decimatedCount & ringMask)] = y;
        ++decimatedCount;
    }
}

double EnvelopeFilter::warped (const std::array<double, kMaxGrid / 2 + 1>& env, int k, double inverseBeta) const noexcept
{
    const double x = std::clamp (k * inverseBeta, 0.0, (double) (grid / 2));
    const int i = std::min ((int) x, grid / 2 - 1);
    const double fr = x - i;
    return env[(std::size_t) i] + fr * (env[(std::size_t) i + 1] - env[(std::size_t) i]);
}

bool EnvelopeFilter::harmonicEnvelope (double f0Hz, bool draw) noexcept
{
    // The newest two periods, resampled to kHarmonicFft points: harmonic h falls exactly on bin 2h and the
    // Hann window reaches only the two bins next to it, so a steady voice gives the same levels wherever the
    // window falls in the period (a filter that ripples with the pitch would add noise between the harmonics).
    const double period = lpcRate / f0Hz, span = 2.0 * period;
    if (span + kInterpTaps + 2 > (double) std::min (decimatedCount, (long long) ring.size()))
        return false;
    const double origin = (double) (decimatedCount - 1 - kInterpTaps / 2) - span;
    double energy = 0.0;
    for (int i = 0; i < kHarmonicFft; ++i)
    {
        const double pos = origin + span * i / kHarmonicFft, whole = std::floor (pos);
        const double phase = (pos - whole) * kInterpPhases;
        const int p = std::min ((int) phase, kInterpPhases - 1);
        const double fr = phase - p;
        const double* t0 = interpTable.data() + p * kInterpTaps;
        const double* t1 = t0 + kInterpTaps;
        const long long first = (long long) whole - (kInterpTaps / 2 - 1);
        double v = 0.0;
        if (const auto at = (std::size_t) (first & ringMask); at + kInterpTaps <= ring.size())
        {
            v = simd::interpolate12 (t0, t1, fr, ring.data() + at);
        }
        else
        {
            for (int k = 0; k < kInterpTaps; ++k)
                v += (t0[k] + fr * (t1[k] - t0[k])) * ring[(std::size_t) ((first + k) & ringMask)];
        }
        v *= 0.5 - 0.5 * harmonicCos[(std::size_t) i];
        energy += v * v;
        harmonicIn[(std::size_t) i] = v;
    }
    if (energy < 1.0e-12)
        return false;
    harmonicFft.forward (harmonicIn.data(), harmonicSpec.data());

    const int count = std::clamp ((int) std::floor (0.42 * period), 1, kMaxHarmonics);
    std::array<double, kMaxHarmonics + 1> level {};
    double first = 0.0, others = 0.0;
    for (int h = 1; h <= count; ++h)
    {
        const double m = std::norm (harmonicSpec[(std::size_t) (2 * h)]) * 16.0 / ((double) kHarmonicFft * kHarmonicFft); // amplitude squared
        level[(std::size_t) h] = 0.5 * std::log (m + 1.0e-14);
        harmonicPower[(std::size_t) h] = m + 1.0e-14;
        (h == 1 ? first : others) += m;
    }
    harmonicLevel = level;
    harmonicCount = count;
    envWeight = smoothstep (10.0 * std::log10 ((others + 1.0e-30) / (first + 1.0e-30)), -40.0, -28.0);
    // An isolated weak harmonic is a missing partial (or a pitch read an octave low), not a formant valley.
    const double dip = tuning.dipDb * 0.1151292546;
    double before = level[1];
    for (int h = 2; h < count; ++h)
    {
        const double here = level[(std::size_t) h];
        level[(std::size_t) h] = std::max (here, 0.5 * (before + level[(std::size_t) h + 1]) - dip);
        before = here;
    }

    // Drawn through the harmonics on the grid; smoothed over the designs while the voice goes on.
    const double same = std::exp (-hop / (std::max (tuning.smoothSeconds, 1.0e-4) * fs)), keep = envHarmonic && envDrawn ? same : 0.0;
    for (int h = 1; h <= count; ++h)
        lineLevel[(std::size_t) h] = level[(std::size_t) h] + (envHarmonic && h <= lineCount ? same : 0.0) * (lineLevel[(std::size_t) h] - level[(std::size_t) h]);
    lineCount = count;
    envHarmonic = true;
    envDrawn = draw;
    if (! draw)
        return true;
    const double binHz = fs / grid;
    for (int k = 0; k <= grid / 2; ++k)
    {
        const double p = std::clamp (k * binHz / f0Hz, 1.0, (double) count);
        const int h = std::min ((int) p, std::max (1, count - 1));
        const double v = count > 1 ? level[(std::size_t) h] + (p - h) * (level[(std::size_t) h + 1] - level[(std::size_t) h]) : level[1];
        logEnv[(std::size_t) k] = v + keep * (logEnv[(std::size_t) k] - v);
    }
    return true;
}

void EnvelopeFilter::design (double beta, double engineBeta, bool voiced, bool wanted, double f0Hz) noexcept
{
    if (! wanted)
    {
        hTarget.fill (0.0);
        hTarget[0] = 1.0;
        updateTrim (f0Hz * engineBeta, false);
        envHarmonic = false;
        return;
    }
    if (! shape (beta, engineBeta, voiced, f0Hz))
    {
        for (int i = 0; i < taps; ++i) // not enough input yet, or silence: keep the current filter
            hTarget[(std::size_t) i] = hNow[(std::size_t) i];
        trimRatio = 1.0;
        return;
    }
    build (f0Hz, engineBeta);
}

void EnvelopeFilter::designVoice (double beta, bool voiced, bool wanted) noexcept
{
    if (! wanted)
    {
        hTarget.fill (0.0);
        hTarget[(std::size_t) centre] = 1.0;
        grainRunning = false;
        return;
    }
    const bool shaped = (envContrast != 0.0 || envFreeze) && shape (beta, beta, voiced, 0.0);
    if (! shaped)
        logGain.fill (0.0);
    const double keep = grainRunning ? std::exp (-hop / (std::max (grainTuning.smoothSeconds, 1.0e-4) * fs)) : 0.0;
    PsolaShifter::Mark m;
    int lines = 0;
    if (grainWeight > 0.0 && grains->grainNear ((double) hop, m) && equaliser.measure (grains->analysisRing(), grains->newestInput(), m.pos, m.period))
        lines = equaliser.gains (grainRatio, beta, 8000.0 * m.period / fs, grainLines);
    if (lines > 0)
    {
        const double binHz = fs / grid, perHarmonic = m.period / (fs * grainRatio);
        grainLevel = grainWeight * equaliser.power() + keep * (grainLevel - grainWeight * equaliser.power());
        for (int k = 0; k <= grid / 2; ++k)
        {
            const double p = std::clamp (k * binHz * perHarmonic, 1.0, (double) lines);
            const int h = std::min ((int) p, lines - 1);
            const double v = grainWeight * gainBand[(std::size_t) k]
                             * (lines > 1 ? grainLines[(std::size_t) h] + (p - h) * (grainLines[(std::size_t) h + 1] - grainLines[(std::size_t) h]) : grainLines[1]);
            grainGain[(std::size_t) k] = v + keep * (grainGain[(std::size_t) k] - v);
        }
        grainRunning = true;
    }
    else if (! shaped && ! grainRunning)
    {
        for (int i = 0; i < taps; ++i)
            hTarget[(std::size_t) i] = hNow[(std::size_t) i];
        return;
    }
    if (grainRunning)
        for (int k = 0; k <= grid / 2; ++k)
            logGain[(std::size_t) k] += grainGain[(std::size_t) k] + grainLevel;
    build (0.0, beta);
}

bool EnvelopeFilter::shape (double beta, double engineBeta, bool voiced, double f0Hz) noexcept
{
    // Live, small corrections: what has to be undone matters only at the harmonics that come out, and is known only there. Drawn straight between them it
    // is a curve that so short a filter can follow, also where a harmonic towers over the next one: there the difference of the two envelopes jumps.
    const double move = engineBeta / std::max (beta, 1.0e-3);
    const double lines = f0Hz > 0.0 && tuning.wholeCents > 0.0 ? 1.0 - smoothstep (std::abs (std::log2 (move)) * 1200.0, tuning.exactCents, tuning.wholeCents) : 0.0;
    const bool shaping = envContrast != 0.0 || envFreeze, whole = lines < 1.0;
    if (! (f0Hz > 0.0 ? harmonicEnvelope (f0Hz, shaping || whole) : lpcEnvelope()))
        return false;
    const double binHz = fs / grid;
    if (envFreeze)
    {
        voicedUpdates = voiced ? voicedUpdates + 1 : 0;
        if (! frozenValid && voicedUpdates >= settleUpdates)
        {
            logFrozen = logEnv;
            frozenValid = true;
        }
    }

    std::array<double, kMaxHarmonics + 2> undo {};
    const int last = std::max (1, harmonicCount - 1);
    if (lines > 0.0 && harmonicCount > 1)
    {
        // The envelope read a little beside every harmonic: a curve through their levels that rises and falls only where they do (Fritsch, Carlson 1980).
        // Round on top, as a resonance is: straight lines would drop by 4 dB within 30 Hz of a harmonic that stands 45 dB above the next one.
        const auto rise = [this] (int h) { return lineLevel[(std::size_t) h + 1] - lineLevel[(std::size_t) h]; };
        const auto slope = [&] (int h) {
            if (h <= 1 || h >= harmonicCount)
                return rise (h <= 1 ? 1 : harmonicCount - 1);
            const double a = rise (h - 1), b = rise (h);
            return a * b > 0.0 ? 2.0 * a * b / (a + b) : 0.0;
        };
        for (int h = 1; h <= harmonicCount; ++h)
        {
            const double p = std::clamp (h * move, 1.0, (double) harmonicCount);
            const int i = std::min ((int) p, last);
            const double t = p - i, u = 1.0 - t, up = t * t * (3.0 - 2.0 * t);
            undo[(std::size_t) h] = lineLevel[(std::size_t) i] + up * rise (i) + t * u * (u * slope (i) - t * slope (i + 1)) - lineLevel[(std::size_t) h];
        }
    }
    const double perHarmonic = lines > 0.0 ? binHz / (f0Hz * engineBeta) : 0.0;
    const auto undone = [&] (int k) {
        const double p = std::clamp (k * perHarmonic, 1.0, (double) harmonicCount);
        const int h = std::min ((int) p, last);
        return undo[(std::size_t) h] + (p - h) * (undo[(std::size_t) h + 1] - undo[(std::size_t) h]);
    };

    // 3. Target and gain.
    std::array<double, kMaxGrid / 2 + 1> target {}, out {}, base {}; // base: E(f / beta), out: what the engine made
    const double inverseBeta = 1.0 / std::max (beta, 1.0e-3), inverseEngine = 1.0 / std::max (engineBeta, 1.0e-3);
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    int n = 0;
    for (int k = 0; k <= grid / 2 && (shaping || whole); ++k)
    {
        base[(std::size_t) k] = warped (logEnv, k, inverseBeta);
        out[(std::size_t) k] = beta == engineBeta || ! whole ? base[(std::size_t) k] : warped (logEnv, k, inverseEngine);
        target[(std::size_t) k] = (envFreeze && frozenValid) ? warped (logFrozen, k, inverseBeta) : base[(std::size_t) k];
        const double f = k * binHz;
        if (envContrast != 0.0 && f >= 150.0 && f <= 6000.0)
        {
            const double lx = gridOctave[(std::size_t) k], ly = target[(std::size_t) k];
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
    if (! shaping && ! whole)
        logGain.fill (0.0);
    for (int k = 0; k <= grid / 2 && (shaping || whole); ++k)
    {
        const double f = std::max (k * binHz, 1.0);
        double t = target[(std::size_t) k];
        if (envContrast != 0.0)
        {
            const double trend = icept + slope * gridOctave[(std::size_t) k];
            t = trend + (1.0 + envContrast * contrastBand[(std::size_t) k]) * (t - trend);
        }
        logGain[(std::size_t) k] = t - base[(std::size_t) k];
        if (f >= 300.0 && f <= 4000.0)
        {
            mean += logGain[(std::size_t) k];
            ++m;
        }
    }
    mean = m > 0 ? mean / m : 0.0; // energy-neutral over the speech band
    for (int k = 0; k <= grid / 2; ++k)
    {
        double back = base[(std::size_t) k] - out[(std::size_t) k]; // undoes the engine's displacement
        if (lines > 0.0)
            back = whole ? back + lines * (undone (k) - back) : undone (k);
        back *= envWeight;
        logGain[(std::size_t) k] = std::clamp ((logGain[(std::size_t) k] - mean + back) * gainBand[(std::size_t) k], kMinGainLn, kMaxGainLn);
    }

    // Live: every design keeps the level of the voice by itself, so nothing has to be made up for later,
    // when the filter has already faded out for a consonant.
    if (envHarmonic)
    {
        std::array<double, kMaxHarmonics + 1> twice {};
        double before = 0.0, after = 0.0;
        for (int h = 1; h <= harmonicCount; ++h)
        {
            const double x = std::min (h * f0Hz * engineBeta / binHz, (double) (grid / 2) - 1.0e-6);
            const int i = (int) x;
            twice[(std::size_t) h - 1] = 2.0 * (logGain[(std::size_t) i] + (x - i) * (logGain[(std::size_t) i + 1] - logGain[(std::size_t) i]));
            before += harmonicPower[(std::size_t) h];
        }
        simd::exp (twice.data(), twice.data(), harmonicCount);
        for (int h = 1; h <= harmonicCount; ++h)
            after += harmonicPower[(std::size_t) h] * twice[(std::size_t) h - 1];
        const double match = after > 0.0 ? std::clamp (0.5 * std::log (before / after), -1.0, 1.0) : 0.0;
        for (int k = 0; k <= grid / 2; ++k) // the same at every frequency: a level, which turns no phase
            logGain[(std::size_t) k] += match;
    }
    return true;
}

void EnvelopeFilter::build (double f0Hz, double engineBeta) noexcept
{
    if (centre > 0) // zero phase: the gains themselves, transformed, cut to `length` with soft ends
    {
        std::array<double, kMaxGrid / 2 + 1> gain {};
        simd::exp (logGain.data(), gain.data(), grid / 2 + 1);
        for (int k = 0; k <= grid / 2; ++k)
            spectrum[(std::size_t) k] = { gain[(std::size_t) k], 0.0 };
        fft.inverse (spectrum.data(), cepstrum.data());
        hTarget.fill (0.0);
        const int soft = std::clamp ((int) std::lround (grainTuning.soft * centre), 0, centre);
        for (int i = -centre; i <= centre; ++i)
        {
            const int edge = std::abs (i) - (centre - soft);
            hTarget[(std::size_t) (centre + i)] = cepstrum[(std::size_t) ((i + grid) & (grid - 1))] * (edge <= 0 ? 1.0 : 0.5 + 0.5 * std::cos (kPi * edge / (soft + 1.0)));
        }
        identity = false;
        return;
    }
    // 4. Minimum-phase FIR: folded real cepstrum of ln G, exp, inverse transform, 256 taps. Every sequence is real, so
    // each transform is a real one (half the work of a complex transform of the same length).
    for (int k = 0; k <= grid / 2; ++k)
        spectrum[(std::size_t) k] = { logGain[(std::size_t) k], 0.0 };
    fft.inverse (spectrum.data(), cepstrum.data()); // real, even cepstrum (the inverse is 1/N-normalised)
    for (int i = 1; i < grid / 2; ++i)
        cepstrum[(std::size_t) i] *= 2.0;
    for (int i = grid / 2 + 1; i < grid; ++i)
        cepstrum[(std::size_t) i] = 0.0;
    fft.forward (cepstrum.data(), spectrum.data());
    if (envHarmonic && tuning.trim != 0.0)
        updateTrim (f0Hz * engineBeta, true); // the phase is the imaginary part of the log spectrum
    simd::exp (spectrum.data(), grid / 2 + 1);
    fft.inverse (spectrum.data(), cepstrum.data());
    for (int i = 0; i < taps; ++i)
    {
        hTarget[(std::size_t) i] = cepstrum[(std::size_t) i] * (i < taps - 32 ? 1.0 : tailTaper[(std::size_t) (i - (taps - 32))]);
    }
    identity = false;
}

void EnvelopeFilter::processVoice (double* io, int numChannels, const PsolaShifter& engine, double beta, double pitchRatio, bool voiced) noexcept
{
    grains = &engine;
    grainRatio = pitchRatio;
    grainWeight = voiced ? smoothstep (std::abs (std::log2 (pitchRatio)) * 1200.0, grainTuning.fromCents, grainTuning.fullCents) : 0.0;
    run (io, numChannels, beta, beta, voiced, 0.0, envContrast != 0.0 || envFreeze || grainWeight > 0.0);
    grains = nullptr;
}

void EnvelopeFilter::updateTrim (double outputHz, bool wanted) noexcept
{
    // The period of a waveform follows its harmonics with weight a^2 h^2; the new filter turns the
    // phase of harmonic h by d over the next hop, a relative frequency change of d / (2 pi h f T).
    trimRatio = 1.0;
    if (! (outputHz > 0.0))
    {
        harmonicPhase.fill (0.0);
        return;
    }
    double num = 0.0, den = 0.0;
    for (int h = 1; h <= kMaxHarmonics; ++h)
    {
        const double x = h * outputHz * grid / fs;
        const int i = (int) x;
        double phase = 0.0, gain = 0.0;
        if (wanted && h <= harmonicCount && i < grid / 2)
        {
            const double fr = x - i;
            phase = spectrum[(std::size_t) i].imag() + fr * (spectrum[(std::size_t) i + 1].imag() - spectrum[(std::size_t) i].imag());
            gain = logGain[(std::size_t) i] + fr * (logGain[(std::size_t) i + 1] - logGain[(std::size_t) i]);
        }
        if (h <= harmonicCount)
        {
            const double weight = std::exp (2.0 * (harmonicLevel[(std::size_t) h] + gain)) * h;
            num += weight * (phase - harmonicPhase[(std::size_t) h]);
            den += weight * h;
        }
        harmonicPhase[(std::size_t) h] = phase;
    }
    if (den > 0.0)
        trimRatio = 1.0 - tuning.trim * std::clamp (num / den / (kTwoPi * outputHz * hop / fs), -0.02, 0.02);
}

bool EnvelopeFilter::lpcEnvelope() noexcept
{
    envHarmonic = false;
    envWeight = 1.0;
    // 1. LPC of the input around the sample leaving the latency (never beyond the newest input).
    const long long newest = decimatedCount - 1;
    long long middle = (inputCount - latency) / decimation;
    middle = std::min (middle, newest - kWindow / 2);
    const long long start = middle - kWindow / 2;
    if (start < 0 || newest - start >= (long long) ring.size())
        return false;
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
        return false;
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
    const double gainLn = 0.5 * std::log (std::max (err, 1.0e-30));
    for (int k = 0; k <= grid / 2; ++k)
    {
        if (k >= envBins)
        {
            logEnv[(std::size_t) k] = logEnv[(std::size_t) k - 1];
            continue;
        }
        const double* co = cosTable.data() + k * (kOrder + 1);
        const double* si = sinTable.data() + k * (kOrder + 1);
        double re = 0.0, im = 0.0;
        for (int i = 0; i <= kOrder; ++i)
        {
            re += a[(std::size_t) i] * co[i];
            im -= a[(std::size_t) i] * si[i];
        }
        logEnv[(std::size_t) k] = gainLn - 0.5 * std::log (std::max (re * re + im * im, 1.0e-30));
    }
    return true;
}

void EnvelopeFilter::run (double* io, int numChannels, double beta, double engineBeta, bool voiced, double f0Hz, bool wanted) noexcept
{
    const int C = std::min (numChannels, channels);
    historyPos = (historyPos + taps - 1) & (taps - 1);
    // DC and anything below 20 Hz pass as they are: the designs have no exact gain there. Live: when the voice stops
    // dead (a digital silence, 32 samples at 48 kHz) that part fades out in 1 ms and its filter starts again from rest,
    // so the output ends with the filter's taps instead of ringing on for ~35 ms (the SVF lets the fundamental of a
    // voice through at -40 dB). Anything that is not exactly silent is left as it was.
    if (liveMode)
    {
        bool silent = true;
        for (int c = 0; c < C; ++c)
            silent = silent && io[c] == 0.0;
        silentRun = silent ? std::min (silentRun + 1, silentNeeded) : 0;
        if (silentRun >= silentNeeded)
            lowFade = std::max (0.0, lowFade - fadeStep);
        else
            lowFade = lowFade == 0.0 ? 1.0 : std::min (1.0, lowFade + fadeStep); // from rest: as at the start
        if (lowFade == 0.0)
            for (int c = 0; c < C; ++c)
                subsonic[(std::size_t) c].reset();
    }
    for (int c = 0; c < C; ++c)
    {
        low[(std::size_t) c] = subsonic[(std::size_t) c].process (io[c]).lp;
        if (liveMode && lowFade < 1.0)
            low[(std::size_t) c] *= lowFade;
        history[(std::size_t) c][(std::size_t) historyPos] = history[(std::size_t) c][(std::size_t) (historyPos + taps)] = (float) (io[c] - low[(std::size_t) c]);
    }
    if (++hopCounter >= hop)
    {
        hopCounter = 0;
        if (wanted || ! identity)
        {
            toIdentity = ! wanted;
            if (grains != nullptr)
                designVoice (beta, voiced, wanted);
            else
                design (beta, engineBeta, voiced, wanted, f0Hz);
            interpStep = 0;
            hStart = hNow;
            for (int i = 0; i < taps; ++i)
                hDiff[(std::size_t) i] = (float) hTarget[(std::size_t) i] - hNow[(std::size_t) i];
        }
    }
    if (interpStep < hop)
    {
        // The taps move a little at every sample (no steps in the output), each straight from where the move began.
        if (++interpStep < hop)
        {
            simd::lerp (hNow.data(), hStart.data(), hDiff.data(), (float) interpStep / (float) hop, length);
        }
        else
        {
            for (int i = 0; i < taps; ++i)
                hNow[(std::size_t) i] = (float) hTarget[(std::size_t) i];
            if (toIdentity) // what the design was made for, whatever is wanted by now
            {
                identity = true;
                trimRatio = 1.0;
            }
        }
    }
    if (centre > 0)
    {
        // Everything leaves `centre` samples late, also what passes by the filter.
        const auto w = (std::size_t) historyPos, r = (std::size_t) ((historyPos + centre) & (taps - 1));
        for (int c = 0; c < C; ++c)
        {
            auto& d = delayed[(std::size_t) c];
            d[w] = io[c];
            const double lowThen = lowDelayed[(std::size_t) c][r];
            lowDelayed[(std::size_t) c][w] = low[(std::size_t) c];
            io[c] = identity ? d[r] : lowThen + (double) simd::dot (hNow.data(), history[(std::size_t) c].data() + historyPos, length);
        }
        return;
    }
    if (! identity)
    {
        for (int c = 0; c < C; ++c)
            io[c] = low[(std::size_t) c] + (double) simd::dot (hNow.data(), history[(std::size_t) c].data() + historyPos, taps);
    }
}

} // namespace zygote::tune
