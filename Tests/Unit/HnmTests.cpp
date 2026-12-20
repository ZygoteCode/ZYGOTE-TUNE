#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Resynthesis/HnmShifter.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
struct HnmRun
{
    std::vector<float> out;
    int latency = 0;
};

struct HnmSettings
{
    double shiftCents = 0.0;
    double formantRatio = 1.0;
    double minHz = 70.0;
    double f0Scale = 1.0;                                   // multiplies the F0 handed to the engine (track bias)
    HnmShifter::PhaseModel phase = HnmShifter::PhaseModel::SourceFilter;
};

/** Runs the HNM engine on a mono signal with a ground-truth F0 track (pushed every 64 samples). */
HnmRun runHnm (const std::vector<float>& x, double fs, const std::function<double (double)>& f0At, const HnmSettings& s)
{
    HnmShifter hnm;
    hnm.setPhaseModel (s.phase);
    hnm.prepare (fs, 1, s.minHz, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset();
    shift.reset ({ s.shiftCents, s.formantRatio, 1.0 });
    HnmRun run;
    run.latency = hnm.getLatencySamples();
    run.out.resize (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        if (n % 64 == 0)
        {
            const double hz = f0At ((double) n / fs);
            f0.push ((double) n, { hz > 0.0 ? hz * s.f0Scale : 0.0, hz > 0.0 ? 1.0 : 0.0 });
        }
        const double in = x[n];
        double out = 0.0;
        hnm.process (&in, in, &out, f0, shift);
        run.out[n] = (float) out;
    }
    return run;
}

double medianPitch (const std::vector<float>& x, double fs, double t0, double t1)
{
    PitchAnalyzer a;
    a.prepare (fs, {});
    std::vector<double> f;
    PitchFrame fr;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (fr))
        {
            const double t = (double) fr.centreSample / fs;
            if (fr.voiced && t >= t0 && t <= t1)
                f.push_back (fr.f0Hz);
        }
    }
    if (f.empty())
        return 0.0;
    std::nth_element (f.begin(), f.begin() + (long) f.size() / 2, f.end());
    return f[f.size() / 2];
}

double rms (const std::vector<float>& x, std::size_t a, std::size_t b)
{
    double e = 0.0;
    for (std::size_t i = a; i < b; ++i)
        e += (double) x[i] * x[i];
    return std::sqrt (e / (double) std::max<std::size_t> (1, b - a));
}

double identitySnrDb (const std::vector<float>& x, const HnmRun& run, std::size_t from)
{
    double err = 0.0, ref = 0.0;
    const auto lat = (std::size_t) run.latency;
    for (std::size_t n = std::max (from, lat); n < x.size(); ++n)
    {
        const double d = (double) run.out[n] - x[n - lat];
        err += d * d;
        ref += (double) x[n - lat] * x[n - lat];
    }
    return 10.0 * std::log10 (ref / std::max (err, 1.0e-30));
}

/** Energy-weighted mean frequency of the magnitude spectrum (as in the PSOLA tests). */
double centroid (const std::vector<float>& x, std::size_t start, double fs)
{
    const int n = 4096;
    double num = 0.0, den = 0.0;
    for (int k = 1; k < n / 2; k += 2)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (kTwoPi * i / n);
            const double v = w * x[start + (std::size_t) i];
            re += v * std::cos (kTwoPi * k * i / n);
            im -= v * std::sin (kTwoPi * k * i / n);
        }
        const double mag = std::sqrt (re * re + im * im);
        num += mag * k * fs / n;
        den += mag;
    }
    return num / std::max (den, 1.0e-12);
}

/** Complex amplitude of the component at frequency hz over [start, start + len) (Hann window). */
std::complex<double> tone (const std::vector<float>& x, double fs, double hz, std::size_t start, std::size_t len)
{
    std::complex<double> acc = 0.0;
    const std::complex<double> step = std::polar (1.0, -kTwoPi * hz / fs);
    std::complex<double> rot = 1.0;
    for (std::size_t i = 0; i < len; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) len);
        acc += w * (double) x[start + i] * rot;
        rot *= step;
        if ((i & 255) == 255)
            rot /= std::abs (rot);
    }
    return acc;
}

/** Known envelope of the formant test: /a/ resonances (as in Research/Python/zt/signals.py) with a
    -12 dB/octave tilt referred to 196 Hz. */
double vowelEnvelope (double f)
{
    static const double fc[] = { 750.0, 1200.0, 2600.0, 3500.0 };
    static const double bw[] = { 90.0, 110.0, 160.0, 220.0 };
    double e = 0.05;
    for (int i = 0; i < 4; ++i)
    {
        const double u = (f - fc[i]) / (0.5 * bw[i]);
        e += 1.0 / std::sqrt (1.0 + u * u) * std::pow (fc[i] / 1000.0, -0.5);
    }
    return e * std::pow (std::max (f, 1.0) / 196.0, -2.0);
}

std::vector<float> envelopeVowel (double fs, double seconds, double f0)
{
    const int n = (int) std::lround (fs * seconds);
    std::vector<float> out ((std::size_t) n);
    std::vector<double> amps;
    for (int k = 1; k * f0 < 0.45 * fs; ++k)
        amps.push_back (vowelEnvelope (k * f0));
    double peak = 0.0;
    std::vector<double> y ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        double s = 0.0;
        for (std::size_t k = 0; k < amps.size(); ++k)
            s += amps[k] * std::sin ((double) (k + 1) * kTwoPi * f0 * i / fs);
        y[(std::size_t) i] = s;
        peak = std::max (peak, std::abs (s));
    }
    for (int i = 0; i < n; ++i)
        out[(std::size_t) i] = (float) (0.3 * y[(std::size_t) i] / peak);
    return out;
}

/** Source-filter voice: Rosenberg glottal-flow-derivative pulses (shape scaled with the period)
    through a cascade of two-pole formant resonators (minimum phase), as a physical reference for
    the phase model. */
std::vector<float> sourceFilterVoice (double fs, double seconds, double f0)
{
    const int n = (int) std::lround (fs * seconds);
    std::vector<double> g ((std::size_t) n), y ((std::size_t) n);
    const double tp = 0.6 * 0.72, tn = 0.6 * 0.28;
    double prev = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double ph = std::fmod (f0 * i / fs, 1.0);
        const double flow = ph < tp ? 0.5 * (1.0 - std::cos (kPi * ph / tp)) : ph < tp + tn ? std::cos (kPi * (ph - tp) / (2.0 * tn)) : 0.0;
        g[(std::size_t) i] = flow - prev;
        prev = flow;
    }
    static const double fc[] = { 750.0, 1200.0, 2600.0, 3500.0, 4300.0 };
    static const double bw[] = { 90.0, 110.0, 160.0, 220.0, 250.0 };
    y = g;
    for (int f = 0; f < 5; ++f)
    {
        const double r = std::exp (-kPi * bw[f] / fs), th = kTwoPi * fc[f] / fs;
        const double a1 = -2.0 * r * std::cos (th), a2 = r * r, b0 = 1.0 + a1 + a2;
        double y1 = 0.0, y2 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double v = b0 * y[(std::size_t) i] - a1 * y1 - a2 * y2;
            y2 = y1;
            y1 = v;
            y[(std::size_t) i] = v;
        }
    }
    double peak = 0.0;
    for (int i = n / 5; i < n; ++i)
        peak = std::max (peak, std::abs (y[(std::size_t) i]));
    std::vector<float> out ((std::size_t) n);
    for (int i = 0; i < n; ++i)
        out[(std::size_t) i] = (float) (0.3 * y[(std::size_t) i] / peak);
    return out;
}

/** RMS of the per-harmonic phase error of y against the reference in [lo, hi] Hz, after removing the
    best linear-in-harmonic-number term (a time shift is not an error). */
double relativePhaseError (const std::vector<float>& y, const std::vector<float>& ref, double fs, double f0, double lo, double hi,
                           std::size_t start, bool weighted = true)
{
    const auto len = (std::size_t) std::lround (12.0 * fs / f0);
    std::vector<double> e, wt;
    std::vector<int> k;
    double wsum = 0.0;
    for (int h = 1; h * f0 <= hi; ++h)
        if (h * f0 >= lo)
        {
            const auto r = tone (ref, fs, h * f0, start, len);
            e.push_back (std::arg (tone (y, fs, h * f0, start, len) / r));
            wt.push_back (weighted ? std::abs (r) : 1.0); // magnitude weighting: inaudible harmonics do not count
            wsum += wt.back();
            k.push_back (h);
        }
    double best = 1.0e30;
    for (int s = -4000; s <= 4000; ++s)
    {
        const double tau = kPi * s / 4000.0;
        double acc = 0.0;
        for (std::size_t i = 0; i < e.size(); ++i)
        {
            const double d = std::remainder (e[i] - tau * k[i], kTwoPi);
            acc += wt[i] * d * d;
        }
        best = std::min (best, acc);
    }
    return std::sqrt (best / std::max (wsum, 1.0e-30));
}

/** Level-normalised RMS error of the output harmonic amplitudes (k f_out up to 5 kHz) against the
    known envelope evaluated at k f_out (preserved) and at k f_in (following the pitch). */
std::pair<double, double> formantErrors (const std::vector<float>& y, double fs, double fIn, double fOut, std::size_t start)
{
    const std::size_t n = 16384;
    std::vector<double> meas, keep, follow;
    for (int k = 1; k * fOut <= 5000.0; ++k)
    {
        // peak magnitude within +-3 bins of the harmonic, like the Python benchmark
        double best = 0.0;
        for (int b = -3; b <= 3; ++b)
            best = std::max (best, std::abs (tone (y, fs, k * fOut + b * fs / n, start, n)));
        meas.push_back (20.0 * std::log10 (std::max (best, 1.0e-12)));
        keep.push_back (20.0 * std::log10 (vowelEnvelope (k * fOut)));
        follow.push_back (20.0 * std::log10 (vowelEnvelope (k * fIn)));
    }
    auto mean = [] (const std::vector<double>& v) {
        double s = 0.0;
        for (double x : v)
            s += x;
        return s / (double) v.size();
    };
    const double mm = mean (meas), mk = mean (keep), mf = mean (follow);
    double ek = 0.0, ef = 0.0;
    for (std::size_t i = 0; i < meas.size(); ++i)
    {
        ek += std::pow ((meas[i] - mm) - (keep[i] - mk), 2.0);
        ef += std::pow ((meas[i] - mm) - (follow[i] - mf), 2.0);
    }
    return { std::sqrt (ek / (double) meas.size()), std::sqrt (ef / (double) meas.size()) };
}

/** Energy at the input harmonics that do not coincide with output harmonics, relative to the energy
    at the output harmonics, up to 7 kHz (the "ghost" of the original pitch). */
double ghostDb (const std::vector<float>& y, double fs, double fIn, double fOut, std::size_t start)
{
    const std::size_t n = 16384;
    double eo = 0.0, eg = 0.0;
    for (int k = 1; k * fOut < 7000.0; ++k)
        eo += std::norm (tone (y, fs, k * fOut, start, n));
    for (int k = 1; k * fIn < 7000.0; ++k)
    {
        const double f = k * fIn;
        const double nearest = std::round (f / fOut) * fOut;
        if (std::abs (f - nearest) > 30.0)
            eg += std::norm (tone (y, fs, f, start, n));
    }
    return 10.0 * std::log10 (std::max (eg, 1.0e-30) / std::max (eo, 1.0e-30));
}
} // namespace

TEST_CASE ("HNM with no shift reproduces the delayed input", "[hnm]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 196.0; };
    const auto x = vowel (fs, 0.6, f0);

    HnmSettings s;
    const auto exact = runHnm (x, fs, f0, s);
    const double snrExact = identitySnrDb (x, exact, 6000);
    INFO ("identity SNR (no correction) " << snrExact << " dB, latency " << exact.latency << " samples");
    CHECK (snrExact > 30.0);

    // A vanishing shift forces the full analysis/resynthesis path: h^ must equal h to rounding.
    s.shiftCents = 1.0e-7;
    const auto forced = runHnm (x, fs, f0, s);
    const double snrForced = identitySnrDb (x, forced, 6000);
    INFO ("identity SNR through the resynthesis path " << snrForced << " dB");
    CHECK (snrForced > 80.0);
}

TEST_CASE ("HNM shifts the pitch by the requested interval and keeps the level", "[hnm]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 220.0; };
    const auto x = vowel (fs, 1.0, f0, 700.0, 1150.0, 2600.0);
    for (double cents : { -700.0, -300.0, 200.0, 500.0, 700.0 })
    {
        HnmSettings s;
        s.shiftCents = cents;
        const auto run = runHnm (x, fs, f0, s);
        const double measured = medianPitch (run.out, fs, 0.2, 0.9);
        const double err = centsBetween (measured, 220.0 * centsToRatio (cents));
        const double levelDb = 20.0 * std::log10 (rms (run.out, 12000, 44000) / rms (x, 12000, 44000));
        INFO ("shift " << cents << " cents: pitch error " << err << " cents, level change " << levelDb << " dB");
        REQUIRE (measured > 0.0);
        CHECK (std::abs (err) < 8.0);
        CHECK (std::abs (levelDb) < 2.0);
    }
}

TEST_CASE ("HNM keeps the spectral envelope when shifting (exact harmonic-envelope test)", "[hnm][formant]")
{
    const double fs = 48000.0, fIn = 196.0;
    const auto x = envelopeVowel (fs, 1.2, fIn);
    for (double cents : { -500.0, -200.0, 200.0, 500.0 })
    {
        HnmSettings s;
        s.shiftCents = cents;
        const auto run = runHnm (x, fs, [] (double) { return 196.0; }, s);
        const double fOut = fIn * centsToRatio (cents);
        const auto [keep, follow] = formantErrors (run.out, fs, fIn, fOut, 24000);
        INFO ("shift " << cents << " cents: error vs preserved envelope " << keep << " dB, vs following envelope " << follow << " dB");
        CHECK (keep < 2.0);
        CHECK (keep < follow);
        if (std::abs (cents) >= 500.0)
            CHECK (follow > 3.0);
    }
}

TEST_CASE ("HNM formant ratio moves the envelope and keeps the pitch", "[hnm][formant]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 180.0; };
    const auto x = vowel (fs, 1.0, f0, 650.0, 1100.0, 2500.0);
    const double c0 = centroid (x, 20000, fs);
    HnmSettings s;
    s.formantRatio = 1.25;
    const auto bright = runHnm (x, fs, f0, s);
    const double c1 = centroid (bright.out, 20000, fs);
    const double pitch = medianPitch (bright.out, fs, 0.2, 0.9);
    INFO ("centroid " << c0 << " Hz -> " << c1 << " Hz (x" << c1 / c0 << "), pitch " << pitch << " Hz");
    CHECK (c1 / c0 > 1.12);
    CHECK (std::abs (centsBetween (pitch, 180.0)) < 8.0);

    s.formantRatio = 1.0;
    s.shiftCents = 400.0;
    const auto up = runHnm (x, fs, f0, s);
    const double cUp = centroid (up.out, 20000, fs);
    INFO ("shifted +400 cents, formants preserved: centroid " << cUp << " Hz");
    CHECK (std::abs (cUp / c0 - 1.0) < 0.12);
}

TEST_CASE ("HNM leaves no ghost of the original pitch", "[hnm]")
{
    const double fs = 48000.0, fIn = 196.0;
    const auto x = vowel (fs, 1.0, [] (double) { return 196.0; });
    for (double cents : { -500.0, 300.0, 500.0 })
    {
        HnmSettings s;
        s.shiftCents = cents;
        const auto run = runHnm (x, fs, [] (double) { return 196.0; }, s);
        const double g = ghostDb (run.out, fs, fIn, fIn * centsToRatio (cents), 20000);
        INFO ("shift " << cents << " cents: residual energy at the input harmonics " << g << " dB");
        CHECK (g < -40.0);
    }
}

TEST_CASE ("HNM refines a biased F0 track", "[hnm]")
{
    const double fs = 48000.0, fIn = 196.0;
    const auto x = vowel (fs, 1.0, [] (double) { return 196.0; });
    for (double biasCents : { -25.0, 15.0, 30.0 })
    {
        HnmSettings s;
        s.shiftCents = 500.0;
        s.f0Scale = centsToRatio (biasCents);
        const auto run = runHnm (x, fs, [] (double) { return 196.0; }, s);
        const double fOut = fIn * centsToRatio (500.0);
        const double pitchErr = centsBetween (medianPitch (run.out, fs, 0.2, 0.9), fOut);
        const double g = ghostDb (run.out, fs, fIn, fOut, 20000);
        INFO ("track bias " << biasCents << " cents: output pitch error " << pitchErr << " cents, ghost " << g << " dB");
        CHECK (std::abs (pitchErr) < 3.0);
        CHECK (g < -35.0);
    }
}

TEST_CASE ("HNM follows vibrato and glides", "[hnm]")
{
    const double fs = 48000.0;
    auto vib = [] (double t) { return 220.0 * std::exp2 (80.0 * std::sin (kTwoPi * 5.5 * t) / 1200.0); };
    const auto x = vowel (fs, 1.5, vib);
    HnmSettings s;
    s.shiftCents = 300.0;
    const auto run = runHnm (x, fs, vib, s);
    // Compare the analysed output pitch with the shifted ground truth frame by frame.
    PitchAnalyzer a;
    a.prepare (fs, {});
    PitchFrame fr;
    std::vector<double> dev;
    for (std::size_t n = 0; n < run.out.size(); ++n)
    {
        a.pushSample (run.out[n]);
        while (a.popFrame (fr))
        {
            const double t = (double) (fr.centreSample - run.latency) / fs;
            if (fr.voiced && t > 0.2 && t < 1.3)
                dev.push_back (std::abs (centsBetween (fr.f0Hz, vib (t) * centsToRatio (300.0))));
        }
    }
    REQUIRE (! dev.empty());
    std::sort (dev.begin(), dev.end());
    const double median = dev[dev.size() / 2], p90 = dev[dev.size() * 9 / 10];
    INFO ("vibrato +300 cents: median deviation " << median << " cents, p90 " << p90 << " cents");
    CHECK (median < 8.0);
}

TEST_CASE ("HNM source-filter phase model keeps the vocal-tract phase with the formants", "[hnm][phase]")
{
    const double fs = 48000.0, fIn = 196.0;
    const auto x = sourceFilterVoice (fs, 1.0, fIn);
    for (double cents : { -500.0, 500.0 })
    {
        const double fOut = fIn * centsToRatio (cents);
        const auto ideal = sourceFilterVoice (fs, 1.0, fOut);
        HnmSettings s;
        s.shiftCents = cents;
        const auto sf = runHnm (x, fs, [] (double) { return 196.0; }, s);
        s.phase = HnmShifter::PhaseModel::ShapeInvariant;
        const auto si = runHnm (x, fs, [] (double) { return 196.0; }, s);
        // Output and ideal share no time origin: compare relative phases (linear term removed).
        const auto start = (std::size_t) (0.5 * fs);
        std::vector<float> idealAligned (ideal.begin(), ideal.end());
        const double eSf = relativePhaseError (sf.out, idealAligned, fs, fOut, 1000.0, 5000.0, start);
        const double eSi = relativePhaseError (si.out, idealAligned, fs, fOut, 1000.0, 5000.0, start);
        const double uSf = relativePhaseError (sf.out, idealAligned, fs, fOut, 1000.0, 5000.0, start, false);
        const double uSi = relativePhaseError (si.out, idealAligned, fs, fOut, 1000.0, 5000.0, start, false);
        INFO ("shift " << cents << " cents: 1-5 kHz relative-phase error (magnitude-weighted), source-filter " << eSf << " rad, shape-invariant "
                       << eSi << " rad; unweighted " << uSf << " / " << uSi << " rad");
        CHECK (eSf < 0.5);
        CHECK (eSf < 0.75 * eSi);
    }
}

TEST_CASE ("HNM passes unvoiced input through and has no clicks at voicing boundaries", "[hnm]")
{
    const double fs = 48000.0;
    // noise burst, vowel, noise burst; voicing only on the vowel
    std::vector<float> x ((std::size_t) (0.9 * fs));
    Noise noise;
    auto f0At = [] (double t) { return t >= 0.3 && t < 0.6 ? 200.0 : 0.0; };
    const auto v = vowel (fs, 0.3, [] (double) { return 200.0; });
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        const double t = (double) n / fs;
        if (t >= 0.3 && t < 0.6)
            x[n] = v[n - (std::size_t) (0.3 * fs)];
        else
            x[n] = (float) (0.05 * noise.next());
    }
    HnmSettings s;
    s.shiftCents = 400.0;
    const auto run = runHnm (x, fs, f0At, s);
    const auto lat = (std::size_t) run.latency;
    double maxDiff = 0.0;
    for (std::size_t n = lat; n < (std::size_t) (0.25 * fs); ++n)
        maxDiff = std::max (maxDiff, (double) std::abs (run.out[n] - x[n - lat]));
    INFO ("unvoiced pass-through max error " << maxDiff);
    CHECK (maxDiff < 1.0e-6);

    // Largest sample-to-sample step around the boundaries, relative to the input's largest step.
    double stepOut = 0.0, stepIn = 0.0;
    for (std::size_t n = 1; n < x.size(); ++n)
        stepIn = std::max (stepIn, (double) std::abs (x[n] - x[n - 1]));
    for (std::size_t n = lat + 1; n < x.size(); ++n)
        stepOut = std::max (stepOut, (double) std::abs (run.out[n] - run.out[n - 1]));
    INFO ("largest step: input " << stepIn << ", output " << stepOut);
    CHECK (stepOut < 1.5 * stepIn);
}

TEST_CASE ("HNM processes stereo with shared frames and independent envelopes", "[hnm]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 210.0; };
    const auto left = vowel (fs, 1.0, f0, 700.0, 1200.0, 2600.0);
    const auto right = vowel (fs, 1.0, f0, 400.0, 2000.0, 2800.0, 0.15);
    HnmShifter hnm;
    hnm.prepare (fs, 2, 70.0, 1100.0, 0);
    F0Track f0t;
    ShiftTrack shift;
    f0t.reset ({ 210.0, 1.0 });
    shift.reset ({ 300.0, 1.0, 1.0 });
    std::vector<float> outL (left.size()), outR (left.size());
    for (std::size_t n = 0; n < left.size(); ++n)
    {
        const double in[2] { left[n], right[n] };
        double out[2] {};
        hnm.process (in, 0.5 * (in[0] + in[1]), out, f0t, shift);
        outL[n] = (float) out[0];
        outR[n] = (float) out[1];
    }
    const double target = 210.0 * centsToRatio (300.0);
    const double pl = medianPitch (outL, fs, 0.2, 0.9), pr = medianPitch (outR, fs, 0.2, 0.9);
    const double ll = 20.0 * std::log10 (rms (outL, 12000, 44000) / rms (left, 12000, 44000));
    const double lr = 20.0 * std::log10 (rms (outR, 12000, 44000) / rms (right, 12000, 44000));
    INFO ("left " << pl << " Hz (" << ll << " dB), right " << pr << " Hz (" << lr << " dB), target " << target << " Hz");
    CHECK (std::abs (centsBetween (pl, target)) < 8.0);
    CHECK (std::abs (centsBetween (pr, target)) < 8.0);
    CHECK (std::abs (ll) < 2.0);
    CHECK (std::abs (lr) < 2.0);
    CHECK (std::abs (hnm.delayedInput (1) - right[right.size() - 1 - (std::size_t) hnm.getLatencySamples()]) < 1.0e-9);
}

TEST_CASE ("HNM works at every sample rate", "[hnm]")
{
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        auto f0 = [] (double) { return 220.0; };
        const auto x = vowel (fs, 0.8, f0, 700.0, 1150.0, 2600.0);
        HnmSettings s;
        const auto id = runHnm (x, fs, f0, s);
        const double snr = identitySnrDb (x, id, (std::size_t) (0.15 * fs));
        CHECK (id.latency == HnmShifter::minimumLatency (fs, 70.0));
        for (double cents : { -300.0, 500.0 })
        {
            s.shiftCents = cents;
            const auto run = runHnm (x, fs, f0, s);
            const double err = centsBetween (medianPitch (run.out, fs, 0.2, 0.7), 220.0 * centsToRatio (cents));
            const auto a = (std::size_t) (0.25 * fs), b = (std::size_t) (0.75 * fs);
            const double level = 20.0 * std::log10 (rms (run.out, a, b) / rms (x, a, b));
            INFO (fs << " Hz: latency " << id.latency << " samples (" << 1000.0 * id.latency / fs << " ms), identity SNR " << snr
                     << " dB, shift " << cents << ": pitch error " << err << " cents, level " << level << " dB");
            CHECK (std::abs (err) < 8.0);
            CHECK (std::abs (level) < 2.0);
        }
    }
}

TEST_CASE ("HNM never allocates while processing", "[hnm][realtime]")
{
    const double fs = 48000.0;
    HnmShifter hnm;
    hnm.prepare (fs, 2, 70.0, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset ({ 200.0, 1.0 });
    shift.reset ({ 150.0, 1.1, 1.0 });
    const auto x = vowel (fs, 0.4, [] (double) { return 200.0; });
    std::size_t allocations = 0;
    {
        ScopedAllocationCounter counter;
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double in[2] { x[n], x[n] };
            double out[2] {};
            if (n % 64 == 0)
                f0.push ((double) n, { n < x.size() / 2 ? 200.0 : 0.0, n < x.size() / 2 ? 1.0 : 0.0 });
            hnm.process (in, x[n], out, f0, shift);
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}

namespace
{
/** Fraction of one core used by the engine on 1 s of stereo vowel (best of 5 runs, so that other
    processes on the machine do not inflate the figure). mode 0: unvoiced (rate conversion only),
    1: zero shift (analysis only), 2: +350 cents (analysis and resynthesis). */
double cpuShare (double fs, double hz, int mode)
{
    const auto x = vowel (fs, 1.0, [hz] (double) { return hz; });
    double best = 1.0e30, sink = 0.0;
    for (int run = 0; run < 5; ++run)
    {
        HnmShifter hnm;
        hnm.prepare (fs, 2, 70.0, 1100.0, 0);
        F0Track f0;
        ShiftTrack shift;
        f0.reset ({ mode == 0 ? 0.0 : hz, mode == 0 ? 0.0 : 1.0 });
        shift.reset ({ mode == 2 ? 350.0 : 0.0, 1.0, 1.0 });
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double in[2] { x[n], 0.8 * x[n] };
            double out[2] {};
            hnm.process (in, 0.9 * x[n], out, f0, shift);
            sink += out[0];
        }
        best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
    }
    return sink > 1.0e300 ? 0.0 : best; // seconds per second of audio
}
} // namespace

TEST_CASE ("HNM CPU load and latency", "[hnm][cpu]")
{
    for (double hz : { 110.0, 220.0 })
    {
        const double share = cpuShare (48000.0, hz, 2);
        INFO ("F0 " << hz << " Hz, stereo 48 kHz, +350 cents: " << 100.0 * share << " % of one core (" << 1.0 / share << " x real time)");
        CHECK (share < 0.5);
        WARN ("HNM CPU, F0 " << hz << " Hz stereo 48 kHz: " << 100.0 * share << " % of one core");
    }
    INFO ("minimum latency at 48 kHz, 70 Hz: " << HnmShifter::minimumLatency (48000.0, 70.0) << " samples");
    CHECK (HnmShifter::minimumLatency (48000.0, 70.0) < (int) (0.035 * 48000.0));
}

TEST_CASE ("HNM CPU breakdown", "[.hnmprof]")
{
    for (double fs : { 48000.0, 96000.0 })
        for (double hz : { 110.0, 220.0 })
        {
            const double conv = cpuShare (fs, hz, 0), ana = cpuShare (fs, hz, 1), full = cpuShare (fs, hz, 2);
            INFO (fs << " Hz, F0 " << hz << " Hz stereo: rate conversion " << 100.0 * conv << " %, + analysis " << 100.0 * ana
                     << " %, + resynthesis " << 100.0 * full << " % of one core");
            CHECK (true);
        }
}

namespace
{
/** Harmonic-to-noise ratio in [lo, hi] Hz: energy within +-12 % of the harmonics k f0 versus the
    energy between them (long Hann FFT by direct evaluation on a fine grid). */
double bandHnrDb (const std::vector<float>& y, double fs, double f0, double lo, double hi, std::size_t start, double* noiseEnergy = nullptr)
{
    const std::size_t n = 16384;
    const double df = fs / n;
    double eh = 0.0, en = 0.0;
    for (double f = lo; f < hi; f += df)
    {
        const double e = std::norm (tone (y, fs, f, start, n));
        const double frac = f / f0 - std::round (f / f0);
        if (std::abs (frac) < 0.12)
            eh += e;
        else if (std::abs (frac) > 0.2)
            en += e;
    }
    if (noiseEnergy)
        *noiseEnergy = en;
    return 10.0 * std::log10 (std::max (eh, 1.0e-30) / std::max (en, 1.0e-30));
}
} // namespace

TEST_CASE ("HNM keeps breath noise as noise", "[hnm][noise]")
{
    const double fs = 48000.0, fIn = 200.0;
    auto x = vowel (fs, 1.0, [] (double) { return 200.0; });
    addNoise (x, 0.08, 11); // breath / room noise about 22 dB below the voice
    HnmSettings s;
    s.shiftCents = 400.0;
    const auto run = runHnm (x, fs, [] (double) { return 200.0; }, s);
    const double fOut = fIn * centsToRatio (400.0);
    const auto start = (std::size_t) (0.4 * fs);
    for (auto band : { std::pair { 300.0, 2000.0 }, std::pair { 2000.0, 5000.0 }, std::pair { 5000.0, 9000.0 } })
    {
        double nIn = 0.0, nOut = 0.0;
        const double hIn = bandHnrDb (x, fs, fIn, band.first, band.second, start, &nIn);
        const double hOut = bandHnrDb (run.out, fs, fOut, band.first, band.second, start + (std::size_t) run.latency, &nOut);
        INFO (band.first << "-" << band.second << " Hz: HNR in " << hIn << " dB, out " << hOut << " dB, inter-harmonic energy change "
                         << 10.0 * std::log10 (nOut / nIn) << " dB");
        CHECK (std::abs (hOut - hIn) < 6.0);
        CHECK (std::abs (10.0 * std::log10 (nOut / nIn)) < 4.0);
    }
}

TEST_CASE ("HNM ghost diagnostics", "[.hnmghost]")
{
    const double fs = 48000.0, fIn = 196.0;
    const auto x = vowel (fs, 1.0, [] (double) { return 196.0; });
    for (double cents : { -500.0, 500.0 })
    {
        HnmSettings s;
        s.shiftCents = cents;
        const auto run = runHnm (x, fs, [] (double) { return 196.0; }, s);
        const double fOut = fIn * centsToRatio (cents);
        double eo = 0.0;
        for (int k = 1; k * fOut < 7000.0; ++k)
            eo += std::norm (tone (run.out, fs, k * fOut, 20000, 16384));
        for (int k = 1; k * fIn < 7000.0; ++k)
        {
            const double f = k * fIn;
            const double e = std::norm (tone (run.out, fs, f, 20000, 16384));
            const double nearest = std::round (f / fOut) * fOut;
            INFO ("shift " << cents << " input harmonic " << k << " (" << f << " Hz, nearest output " << nearest << "): " << 10.0 * std::log10 (e / eo) << " dB");
            CHECK (true);
        }
    }
}
