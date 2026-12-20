#include "DSP/Core/Fft.h"
#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Resynthesis/SpectralShifter.h"
#include "DSP/ZviaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
struct SpectralRun
{
    std::vector<float> out;
    int latency = 0;
    long long onsets = 0;
};

/** Runs the spectral engine on a mono signal; f0At <= 0 feeds an unvoiced analysis track. */
SpectralRun runSpectral (const std::vector<float>& x, double fs, const std::function<double (double)>& f0At, double shiftCents,
                         double formantRatio = 1.0, bool transients = true, double contrast = 0.0, bool freeze = false)
{
    SpectralShifter s;
    s.prepare (fs, 1, 70.0, 1100.0, 0);
    s.setTransientProcessing (transients);
    s.setEnvelopeProcessing (contrast, freeze);
    F0Track f0;
    ShiftTrack shift;
    f0.reset();
    shift.reset ({ shiftCents, formantRatio, 1.0 });
    SpectralRun run;
    run.latency = s.getLatencySamples();
    run.out.resize (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        if (n % 64 == 0)
        {
            const double f = f0At ((double) n / fs);
            f0.push ((double) n, { std::max (f, 0.0), f > 0.0 ? 1.0 : 0.0 });
        }
        const double in = x[n];
        double out = 0.0;
        s.process (&in, in, &out, f0, shift);
        run.out[n] = (float) out;
    }
    run.onsets = s.getOnsetCount();
    return run;
}

double nullSnrDb (const std::vector<float>& x, const std::vector<float>& y, int latency, std::size_t from)
{
    double err = 0.0, ref = 0.0;
    for (std::size_t n = std::max (from, (std::size_t) latency); n < y.size(); ++n)
    {
        const double r = x[n - (std::size_t) latency];
        const double d = y[n] - r;
        err += d * d;
        ref += r * r;
    }
    return 10.0 * std::log10 (ref / std::max (err, 1.0e-30));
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

/** Hann-windowed magnitude spectrum (bins 0..size/2) of x[start, start + size). */
std::vector<double> magnitudeSpectrum (const std::vector<float>& x, std::size_t start, int size)
{
    Fft fft;
    fft.prepare (size);
    std::vector<std::complex<double>> buf ((std::size_t) size);
    for (int i = 0; i < size; ++i)
        buf[(std::size_t) i] = (0.5 - 0.5 * std::cos (kTwoPi * i / size)) * x[start + (std::size_t) i];
    fft.forward (buf.data());
    std::vector<double> mag ((std::size_t) size / 2 + 1);
    for (std::size_t k = 0; k < mag.size(); ++k)
        mag[k] = std::abs (buf[k]);
    return mag;
}

/** Strongest component within +-tolHz of hz: refined frequency (parabola on ln |X|) and magnitude. */
std::pair<double, double> peakNear (const std::vector<double>& mag, double fs, int size, double hz, double tolHz)
{
    const double binHz = fs / size;
    const int lo = std::max (1, (int) std::floor ((hz - tolHz) / binHz)), hi = (int) std::ceil ((hz + tolHz) / binHz);
    int best = lo;
    for (int k = lo; k <= hi; ++k)
        if (mag[(std::size_t) k] > mag[(std::size_t) best])
            best = k;
    const double a = std::log (mag[(std::size_t) best - 1] + 1e-30), b = std::log (mag[(std::size_t) best] + 1e-30),
                 c = std::log (mag[(std::size_t) best + 1] + 1e-30);
    const double den = a - 2.0 * b + c;
    const double d = den < 0.0 ? 0.5 * (a - c) / den : 0.0;
    return { (best + d) * binHz, mag[(std::size_t) best] };
}

/** Spectral centroid (Hz) of a 4096-sample Hann frame. */
double centroid (const std::vector<float>& x, std::size_t start, double fs)
{
    const auto mag = magnitudeSpectrum (x, start, 4096);
    double num = 0.0, den = 0.0;
    for (std::size_t k = 1; k < mag.size(); ++k)
    {
        num += mag[k] * (double) k * fs / 4096.0;
        den += mag[k];
    }
    return num / std::max (den, 1.0e-12);
}
} // namespace

TEST_CASE ("Spectral engine with no shift reproduces the delayed input", "[spectral]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 196.0; };
    const auto x = vowel (fs, 0.8, f0);
    const auto run = runSpectral (x, fs, f0, 0.0);
    const double snrDb = nullSnrDb (x, run.out, run.latency, 0);
    INFO ("identity SNR " << snrDb << " dB, latency " << run.latency << " samples = " << 1000.0 * run.latency / fs << " ms");
    CHECK (run.latency == SpectralShifter::minimumLatency (fs, 70.0));
    CHECK (run.latency == 2048);
    CHECK (snrDb > 30.0);

    // Also with an unvoiced analysis track (the safety-net case) and on noise.
    auto noisy = x;
    addNoise (noisy, 0.5);
    const auto runNoise = runSpectral (noisy, fs, [] (double) { return 0.0; }, 0.0);
    const double snrNoise = nullSnrDb (noisy, runNoise.out, runNoise.latency, 0);
    INFO ("identity SNR with noise and F0 = 0: " << snrNoise << " dB");
    CHECK (snrNoise > 30.0);
}

TEST_CASE ("Spectral engine shifts the pitch by the requested interval and keeps the level", "[spectral]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 220.0; };
    const auto x = vowel (fs, 1.0, f0, 700.0, 1150.0, 2600.0);
    for (double cents : { -700.0, -300.0, 200.0, 500.0, 700.0 })
    {
        for (bool voicedTrack : { true, false })
        {
            INFO ("shift " << cents << " cents, " << (voicedTrack ? "voiced" : "unvoiced (F0 = 0)") << " analysis track");
            const auto run = voicedTrack ? runSpectral (x, fs, f0, cents) : runSpectral (x, fs, [] (double) { return 0.0; }, cents);
            const double measured = medianPitch (run.out, fs, 0.2, 0.9);
            REQUIRE (measured > 0.0);
            const double error = centsBetween (measured, 220.0 * centsToRatio (cents));
            const double levelDb = 20.0 * std::log10 (rms (run.out, 12000, 44000) / rms (x, 12000, 44000));
            INFO ("pitch error " << error << " cents, level change " << levelDb << " dB");
            CHECK (std::abs (error) < 10.0);
            CHECK (std::abs (levelDb) < 2.0);
        }
    }
}

TEST_CASE ("Spectral engine returns to an exact identity after a shifted passage", "[spectral]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 3.0, [] (double) { return 200.0; });
    SpectralShifter s;
    s.prepare (fs, 1, 70.0, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset ({ 200.0, 1.0 });
    shift.reset();
    shift.push (0.0, { 300.0, 1.0, 1.0 });
    shift.push (24000.0, { 300.0, 1.0, 1.0 });
    shift.push (24480.0, { 0.0, 1.0, 1.0 }); // 10 ms ramp back to no shift at 0.5 s
    std::vector<float> y (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        const double in = x[n];
        double out = 0.0;
        s.process (&in, in, &out, f0, shift);
        y[n] = (float) out;
    }
    const double snrDb = nullSnrDb (x, y, s.getLatencySamples(), (std::size_t) (2.4 * fs));
    INFO ("null SNR on the last 0.6 s after shifting stopped at 0.5 s: " << snrDb << " dB");
    CHECK (snrDb > 30.0);
}

namespace
{
/** Known vowel-like envelope (four formants, mild tilt) used by the exact harmonic-envelope test. */
double knownEnvelope (double f)
{
    auto res = [] (double x, double fc, double bw) {
        const double u = (x - fc) / (0.5 * bw);
        return 1.0 / std::sqrt (1.0 + u * u);
    };
    // Bandwidths of 1.1-2.3 F0 at 196 Hz: the harmonics sample the envelope adequately.
    return (0.03 + res (f, 650.0, 220.0) + 0.8 * res (f, 1150.0, 260.0) + 0.5 * res (f, 2500.0, 350.0) + 0.3 * res (f, 3500.0, 450.0))
           * std::pow (std::max (f, 50.0) / 196.0, -0.5);
}

/** RMS dB error, after level normalisation, between measured harmonic levels and a prediction. */
double harmonicError (const std::vector<double>& measDb, const std::vector<double>& predDb)
{
    double mm = 0.0, mp = 0.0;
    for (std::size_t i = 0; i < measDb.size(); ++i)
    {
        mm += measDb[i] / (double) measDb.size();
        mp += predDb[i] / (double) measDb.size();
    }
    double e = 0.0;
    for (std::size_t i = 0; i < measDb.size(); ++i)
        e += std::pow ((measDb[i] - mm) - (predDb[i] - mp), 2.0);
    return std::sqrt (e / (double) measDb.size());
}

/** Level (dB) of harmonic k f of y: maximum of a 16384-point Hann spectrum within +-3 bins. */
std::vector<double> harmonicLevels (const std::vector<float>& y, double fs, double f, double maxHz)
{
    const int size = 16384;
    const auto mag = magnitudeSpectrum (y, (std::size_t) (0.5 * fs), size);
    std::vector<double> out;
    for (int k = 1; k * f < maxHz; ++k)
    {
        const int b = (int) std::lround (k * f * size / fs);
        double m = 0.0;
        for (int i = std::max (1, b - 3); i <= b + 3; ++i)
            m = std::max (m, mag[(std::size_t) i]);
        out.push_back (20.0 * std::log10 (std::max (m, 1.0e-12)));
    }
    return out;
}

std::vector<float> envelopeTone (double fs, double seconds, double f0)
{
    std::vector<double> amps;
    for (int h = 1; h * f0 < 8000.0; ++h)
        amps.push_back (knownEnvelope (h * f0));
    return harmonicTone (fs, seconds, [f0] (double) { return f0; }, amps, 0.08);
}
} // namespace

TEST_CASE ("Spectral engine preserves the spectral envelope (exact harmonic-envelope test)", "[spectral][formant]")
{
    // Section 6 of Research/Python/run_correction_benchmark.py: output harmonic k at k f_out is compared
    // with the envelope at k f_out (formants preserved) and at k f_in (formants following the pitch).
    const double fs = 48000.0, fIn = 196.0;
    const auto x = envelopeTone (fs, 1.5, fIn);
    for (double cents : { -500.0, -200.0, 200.0, 500.0 })
    {
        const double fOut = fIn * centsToRatio (cents);
        const auto run = runSpectral (x, fs, [fIn] (double) { return fIn; }, cents);
        const auto meas = harmonicLevels (run.out, fs, fOut, 5000.0);
        std::vector<double> keep, follow;
        for (int k = 1; k <= (int) meas.size(); ++k)
        {
            keep.push_back (20.0 * std::log10 (knownEnvelope (k * fOut)));
            follow.push_back (20.0 * std::log10 (knownEnvelope (k * fIn)));
        }
        const double eKeep = harmonicError (meas, keep), eFollow = harmonicError (meas, follow);
        INFO ("shift " << cents << " cents: error vs preserved envelope " << eKeep << " dB, vs following envelope " << eFollow << " dB");
        CHECK (eKeep < 2.5);
        CHECK (eKeep < eFollow);
        if (std::abs (cents) >= 500.0)
            CHECK (eFollow > 3.0);
    }
}

TEST_CASE ("Spectral engine moves every component of a two-tone mixture", "[spectral][polyphonic]")
{
    // Safety-net role: two simultaneous harmonic complexes (no single F0, unvoiced analysis track).
    const double fs = 48000.0;
    const std::vector<double> amps { 1.0, 0.5, 0.33, 0.25, 0.2, 0.16 };
    auto a = harmonicTone (fs, 1.5, [] (double) { return 220.0; }, amps, 0.15);
    const auto b = harmonicTone (fs, 1.5, [] (double) { return 330.0; }, amps, 0.15);
    for (std::size_t i = 0; i < a.size(); ++i)
        a[i] += b[i];
    const double cents = 200.0, r = centsToRatio (cents);
    const auto run = runSpectral (a, fs, [] (double) { return 0.0; }, cents);
    const int size = 32768;
    const auto mag = magnitudeSpectrum (run.out, (std::size_t) (0.4 * fs), size);
    for (double f : { 220.0, 330.0, 440.0, 660.0 })
    {
        const auto moved = peakNear (mag, fs, size, f * r, 6.0);
        const auto stale = peakNear (mag, fs, size, f, 3.0);
        const double errorCents = centsBetween (moved.first, f * r);
        const double residualDb = 20.0 * std::log10 (stale.second / moved.second);
        INFO ("component " << f << " Hz -> " << moved.first << " Hz (target " << f * r << ", error " << errorCents
                           << " cents); residual at the old frequency " << residualDb << " dB");
        CHECK (std::abs (errorCents) < 3.0);
        CHECK (residualDb < -30.0);
    }
}

TEST_CASE ("Spectral engine moves the formants with the formant ratio and keeps the pitch", "[spectral][formant]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 180.0; };
    const auto x = vowel (fs, 1.0, f0, 650.0, 1100.0, 2500.0);
    const double c0 = centroid (x, 20000, fs);
    const auto bright = runSpectral (x, fs, f0, 0.0, 1.25);
    const double cBright = centroid (bright.out, 20000, fs);
    const double pitchError = centsBetween (medianPitch (bright.out, fs, 0.2, 0.9), 180.0);
    INFO ("centroid " << c0 << " Hz -> " << cBright << " Hz with formant ratio 1.25; pitch error " << pitchError << " cents");
    // The envelope ratio cannot create harmonics above the input band (6 kHz here), unlike grain
    // resampling, so the centroid moves a little less than with PSOLA.
    CHECK (cBright / c0 > 1.10);
    CHECK (std::abs (pitchError) < 10.0);

    // Exact harmonic test: output harmonic k at k f0 against S(k f0 / beta) (envelope scaled) and
    // S(k f0) (formants unchanged).
    const double fIn = 196.0;
    const auto tone = envelopeTone (fs, 1.5, fIn);
    for (double beta : { 1.25, 0.8 })
    {
        const auto run = runSpectral (tone, fs, [fIn] (double) { return fIn; }, 0.0, beta);
        const auto meas = harmonicLevels (run.out, fs, fIn, 5000.0);
        std::vector<double> scaled, fixed;
        for (int k = 1; k <= (int) meas.size(); ++k)
        {
            scaled.push_back (20.0 * std::log10 (knownEnvelope (k * fIn / beta)));
            fixed.push_back (20.0 * std::log10 (knownEnvelope (k * fIn)));
        }
        const double eScaled = harmonicError (meas, scaled), eFixed = harmonicError (meas, fixed);
        INFO ("formant ratio " << beta << ": error vs scaled envelope " << eScaled << " dB, vs unchanged envelope " << eFixed << " dB");
        CHECK (eScaled < 2.5);
        CHECK (eFixed > eScaled + 1.5); // clearly closer to the scaled envelope
    }
}

TEST_CASE ("Spectral engine never allocates while processing", "[spectral][realtime]")
{
    const double fs = 48000.0;
    SpectralShifter s;
    s.prepare (fs, 2, 70.0, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset ({ 200.0, 1.0 });
    shift.reset ({ 150.0, 1.1, 1.0 });
    auto x = vowel (fs, 0.4, [] (double) { return 200.0; });
    for (std::size_t i = 4000; i < 4100; ++i)
        x[i] += 0.5f; // a click: exercises the onset path too
    std::size_t allocations = 0;
    {
        ScopedAllocationCounter counter;
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double in[2] { x[n], -0.5 * x[n] };
            double out[2] {};
            if (n % 64 == 0)
                f0.push ((double) n, { 200.0, 1.0 });
            s.process (in, 0.25 * x[n], out, f0, shift);
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}

TEST_CASE ("Spectral engine works at 44.1, 48 and 96 kHz", "[spectral]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        auto f0 = [] (double) { return 210.0; };
        const auto x = vowel (fs, 1.0, f0);
        const auto identity = runSpectral (x, fs, f0, 0.0);
        const double snrDb = nullSnrDb (x, identity.out, identity.latency, 0);
        const auto up = runSpectral (x, fs, f0, 300.0);
        const double error = centsBetween (medianPitch (up.out, fs, 0.2, 0.9), 210.0 * centsToRatio (300.0));
        INFO (fs << " Hz: window " << SpectralShifter::windowLength (fs) << ", latency " << identity.latency << " samples ("
                 << 1000.0 * identity.latency / fs << " ms), identity SNR " << snrDb << " dB, +300 cents error " << error << " cents");
        CHECK (identity.latency == SpectralShifter::windowLength (fs));
        CHECK (identity.latency == (fs > 60000.0 ? 4096 : 2048));
        CHECK (snrDb > 30.0);
        CHECK (std::abs (error) < 10.0);
    }
}

TEST_CASE ("Spectral engine keeps attacks: onset-anchored phase reset limits pre-echo", "[spectral][transient]")
{
    const double fs = 48000.0;
    const std::vector<double> onsetsS { 0.1, 0.35, 0.6, 0.85, 1.1, 1.35 };
    std::vector<float> x ((std::size_t) (1.7 * fs));
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / fs;
        double env = 0.0, t0 = 0.0;
        for (double o : onsetsS)
            if (t >= o)
            {
                t0 = o;
                env = std::exp (-(t - o) / 0.04);
            }
        double v = 0.0;
        for (int h = 1; h <= 12; ++h)
            v += std::sin (kTwoPi * 196.0 * h * (t - t0)) / h;
        x[i] = (float) (0.25 * env * v);
    }
    auto preEcho = [&] (const std::vector<float>& y, int latency) {
        double pre = 0.0, post = 0.0;
        for (double o : onsetsS)
        {
            const auto at = (std::size_t) std::lround (o * fs) + (std::size_t) latency;
            pre += rms (y, at - (std::size_t) (0.010 * fs), at - (std::size_t) (0.001 * fs));
            post += rms (y, at, at + (std::size_t) (0.010 * fs));
        }
        return 20.0 * std::log10 (pre / post);
    };
    const auto on = runSpectral (x, fs, [] (double) { return 196.0; }, 500.0, 1.0, true);
    const auto off = runSpectral (x, fs, [] (double) { return 196.0; }, 500.0, 1.0, false);
    const double dbIn = preEcho (x, 0), dbOn = preEcho (on.out, on.latency), dbOff = preEcho (off.out, off.latency);
    INFO ("onsets detected " << on.onsets << "; pre-echo (10..1 ms before vs 0..10 ms after each attack): input " << dbIn
                             << " dB, shifted +500 cents " << dbOn << " dB (without the phase reset " << dbOff << " dB)");
    CHECK (on.onsets >= (long long) onsetsS.size());
    CHECK (dbOn < -20.0);
    CHECK (dbOn <= dbOff + 1.0);
}

TEST_CASE ("Spectral engine CPU cost", "[.perf]")
{
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const double seconds = 10.0;
        const auto x = vowel (fs, seconds, [] (double t) { return 200.0 * std::exp2 (0.05 * std::sin (kTwoPi * 5.5 * t)); });
        SpectralShifter s;
        s.prepare (fs, 2, 70.0, 1100.0, 0);
        F0Track f0;
        ShiftTrack shift;
        f0.reset ({ 200.0, 1.0 });
        shift.reset ({ 300.0, 1.0, 1.0 });
        double sink = 0.0;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double in[2] { x[n], 0.8 * x[n] };
            double out[2] {};
            if (n % 120 == 0)
                f0.push ((double) n, { 200.0, 1.0 });
            s.process (in, 0.9 * x[n], out, f0, shift);
            sink += out[0];
        }
        const double el = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        WARN (fs << " Hz stereo, +300 cents: real-time factor " << seconds / el << " -> " << 100.0 * el / seconds
                 << " % of one core (checksum " << sink << ")");
        CHECK (el < seconds);
    }
}

namespace
{
/** Spread (dB) of harmonic levels around their linear trend in log frequency (harmonic k at k f). */
double residualSpreadDb (const std::vector<double>& v, double f)
{
    double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
    const double n = (double) v.size();
    for (std::size_t k = 0; k < v.size(); ++k)
    {
        const double x = std::log2 ((k + 1) * f);
        sx += x;
        sy += v[k];
        sxx += x * x;
        sxy += x * v[k];
    }
    const double slope = (n * sxy - sx * sy) / std::max (1.0e-12, n * sxx - sx * sx);
    const double icept = (sy - slope * sx) / std::max (1.0, n);
    double e = 0.0;
    for (std::size_t k = 0; k < v.size(); ++k)
    {
        const double r = v[k] - (icept + slope * std::log2 ((k + 1) * f));
        e += r * r;
    }
    return std::sqrt (e / std::max (1.0, n));
}

double spreadDb (const std::vector<double>& v)
{
    double m = 0.0;
    for (double x : v)
        m += x;
    m /= std::max<std::size_t> (1, v.size());
    double e = 0.0;
    for (double x : v)
        e += (x - m) * (x - m);
    return std::sqrt (e / std::max<std::size_t> (1, v.size()));
}
} // namespace

TEST_CASE ("Formant contrast scales the spectral envelope around its mean", "[spectral][formant][contrast]")
{
    const double fs = 48000.0, f = 196.0;
    const auto x = envelopeTone (fs, 1.5, f);
    std::vector<double> input;
    for (int k = 1; k * f <= 5000.0; ++k)
        input.push_back (20.0 * std::log10 (knownEnvelope (k * f)));
    const double s0 = residualSpreadDb (input, f);
    const auto sharp = harmonicLevels (runSpectral (x, fs, [f] (double) { return f; }, 0.0, 1.0, true, 1.0).out, fs, f, 5000.0);
    const auto flat = harmonicLevels (runSpectral (x, fs, [f] (double) { return f; }, 0.0, 1.0, true, -1.0).out, fs, f, 5000.0);
    INFO ("formant spread around the tilt: input " << s0 << " dB, contrast +100 % " << residualSpreadDb (sharp, f) << " dB, -100 % "
                                                   << residualSpreadDb (flat, f) << " dB");
    CHECK (residualSpreadDb (sharp, f) > 1.6 * s0);
    CHECK (residualSpreadDb (sharp, f) < 2.5 * s0);
    CHECK (residualSpreadDb (flat, f) < 0.4 * s0);
}

TEST_CASE ("Formant freeze holds the envelope of the first voiced moment", "[spectral][formant][freeze]")
{
    const double fs = 48000.0, f = 196.0;
    // 0.6 s with the known envelope, then 0.9 s with the envelope moved up by 30 % (another vowel).
    std::vector<float> x ((std::size_t) (1.5 * fs));
    double phase = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / fs, warp = t < 0.6 ? 1.0 : 1.3;
        phase += kTwoPi * f / fs;
        double v = 0.0;
        for (int h = 1; h * f < 6000.0; ++h)
            v += knownEnvelope (h * f / warp) * std::sin (h * phase);
        x[i] = (float) (0.05 * v);
    }
    const auto run = runSpectral (x, fs, [f] (double) { return f; }, 0.0, 1.0, true, 0.0, true);
    // harmonicLevels() analyses 16384 samples from 0.5 s: shift the output so that it sees 1.05-1.39 s,
    // well inside the second vowel.
    std::vector<float> tail (run.out.begin() + (std::ptrdiff_t) (0.55 * fs), run.out.end());
    const auto meas = harmonicLevels (tail, fs, f, 5000.0);
    std::vector<double> first, second;
    for (int k = 1; k <= (int) meas.size(); ++k)
    {
        first.push_back (20.0 * std::log10 (knownEnvelope (k * f)));
        second.push_back (20.0 * std::log10 (knownEnvelope (k * f / 1.3)));
    }
    const double eFirst = harmonicError (meas, first), eSecond = harmonicError (meas, second);
    INFO ("frozen output vs first envelope " << eFirst << " dB, vs the envelope actually sung " << eSecond << " dB");
    CHECK (eFirst < 3.0);
    CHECK (eFirst < eSecond);
}

namespace
{
/** Renders a signal through the ZVIA engine at strength 0 (pure envelope processing). */
std::pair<std::vector<float>, int> renderEngine (const std::vector<float>& x, ResynthesisEngine e, double contrast, bool freeze)
{
    const double fs = 48000.0;
    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (fs, 512, 1, { QualityMode::Standard, 70.0, 1100.0, e });
    ZviaParameters p;
    p.correction.strength = 0.0;
    p.formantContrast = contrast;
    p.formantFreeze = freeze;
    z->setParameters (p);
    auto y = x;
    for (std::size_t pos = 0; pos < y.size(); pos += 512)
    {
        float* ch[1] { y.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, y.size() - pos));
    }
    return { y, z->getLatencySamples() };
}
} // namespace

TEST_CASE ("Formant contrast works with every engine, with one definition", "[formant][contrast][zvia]")
{
    const double fs = 48000.0, f = 196.0;
    const auto x = envelopeTone (fs, 1.5, f);
    std::vector<double> input;
    for (int k = 1; k * f <= 5000.0; ++k)
        input.push_back (20.0 * std::log10 (knownEnvelope (k * f)));
    const double s0 = residualSpreadDb (input, f);
    for (auto e : { ResynthesisEngine::Voice, ResynthesisEngine::Hnm, ResynthesisEngine::Spectral, ResynthesisEngine::Auto })
    {
        const auto sharp = harmonicLevels (renderEngine (x, e, 1.0, false).first, fs, f, 5000.0);
        const auto flat = harmonicLevels (renderEngine (x, e, -1.0, false).first, fs, f, 5000.0);
        INFO (engineName (e) << ": formant spread around the tilt " << s0 << " dB -> +100 % " << residualSpreadDb (sharp, f) << " dB, -100 % "
                             << residualSpreadDb (flat, f) << " dB");
        CHECK (residualSpreadDb (sharp, f) > 1.5 * s0);
        CHECK (residualSpreadDb (sharp, f) < 2.6 * s0);
        CHECK (residualSpreadDb (flat, f) < 0.5 * s0);
    }
}

TEST_CASE ("Formant freeze works with the Voice and HNM engines", "[formant][freeze][zvia]")
{
    const double fs = 48000.0, f = 196.0;
    std::vector<float> x ((std::size_t) (1.6 * fs));
    double phase = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const double t = (double) i / fs, warp = t < 0.6 ? 1.0 : 1.3;
        phase += kTwoPi * f / fs;
        double v = 0.0;
        for (int h = 1; h * f < 6000.0; ++h)
            v += knownEnvelope (h * f / warp) * std::sin (h * phase);
        x[i] = (float) (0.05 * v);
    }
    for (auto e : { ResynthesisEngine::Voice, ResynthesisEngine::Hnm })
    {
        const auto [y, latency] = renderEngine (x, e, 0.0, true);
        // harmonicLevels() reads 16384 samples from 0.5 s: shift so it sees about 1.1-1.45 s of output
        std::vector<float> tail (y.begin() + (std::ptrdiff_t) (0.6 * fs), y.end());
        const auto meas = harmonicLevels (tail, fs, f, 5000.0);
        std::vector<double> first, second;
        for (int k = 1; k <= (int) meas.size(); ++k)
        {
            first.push_back (20.0 * std::log10 (knownEnvelope (k * f)));
            second.push_back (20.0 * std::log10 (knownEnvelope (k * f / 1.3)));
        }
        const double eFirst = harmonicError (meas, first), eSecond = harmonicError (meas, second);
        INFO (engineName (e) << ": frozen output vs first envelope " << eFirst << " dB, vs the envelope sung " << eSecond << " dB");
        CHECK (eFirst < 3.0);
        CHECK (eFirst < 0.6 * eSecond);
    }
}

TEST_CASE ("Envelope processing off is bit-exact in every engine", "[formant][zvia]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 1.2, [] (double) { return 196.0; });
    for (auto e : { ResynthesisEngine::Voice, ResynthesisEngine::Hnm, ResynthesisEngine::Auto })
    {
        const auto [y, latency] = renderEngine (x, e, 0.0, false);
        const double snr = nullSnrDb (x, y, latency, (std::size_t) (0.5 * fs));
        INFO (engineName (e) << ": null SNR " << snr << " dB");
        CHECK (snr > 120.0);
    }
}

