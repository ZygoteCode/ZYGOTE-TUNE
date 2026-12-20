#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Resynthesis/PsolaShifter.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
struct ShiftRun
{
    std::vector<float> out;
    int latency = 0;
};

/** Runs the PSOLA engine on a mono signal with a ground-truth F0 track and a constant shift. */
ShiftRun runPsola (const std::vector<float>& x, double fs, const std::function<double (double)>& f0At, double shiftCents,
                   double formantRatio = 1.0, double minHz = 70.0)
{
    PsolaShifter psola;
    psola.prepare (fs, 1, minHz, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset();
    shift.reset ({ shiftCents, formantRatio, 1.0 });
    ShiftRun run;
    run.latency = psola.getLatencySamples();
    run.out.resize (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        if (n % 64 == 0)
            f0.push ((double) n, { f0At ((double) n / fs), 1.0 });
        const double in = x[n];
        double out = 0.0;
        psola.process (&in, in, &out, f0, shift);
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

/** Energy-weighted mean frequency of the magnitude spectrum (crude spectral centroid by DFT bins). */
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
} // namespace

TEST_CASE ("PSOLA with no shift reproduces the delayed input", "[psola]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 196.0; };
    const auto x = vowel (fs, 0.6, f0);
    const auto run = runPsola (x, fs, f0, 0.0);
    double err = 0.0, ref = 0.0;
    for (std::size_t n = 6000; n < x.size(); ++n)
    {
        const double d = run.out[n] - x[n - (std::size_t) run.latency];
        err += d * d;
        ref += (double) x[n - (std::size_t) run.latency] * x[n - (std::size_t) run.latency];
    }
    const double snrDb = 10.0 * std::log10 (ref / std::max (err, 1.0e-20));
    INFO ("identity SNR " << snrDb << " dB, latency " << run.latency);
    CHECK (snrDb > 25.0);
}

TEST_CASE ("PSOLA shifts the pitch by the requested interval and keeps the level", "[psola]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 220.0; };
    const auto x = vowel (fs, 1.0, f0, 700.0, 1150.0, 2600.0);
    for (double cents : { -700.0, -300.0, -100.0, 100.0, 200.0, 500.0, 700.0 })
    {
        INFO ("shift " << cents << " cents");
        const auto run = runPsola (x, fs, f0, cents);
        const double measured = medianPitch (run.out, fs, 0.2, 0.9);
        REQUIRE (measured > 0.0);
        CHECK (std::abs (centsBetween (measured, 220.0 * centsToRatio (cents))) < 8.0);
        const double levelDb = 20.0 * std::log10 (rms (run.out, 12000, 44000) / rms (x, 12000, 44000));
        INFO ("level change " << levelDb << " dB");
        CHECK (std::abs (levelDb) < 2.0);
    }
}

TEST_CASE ("PSOLA keeps formants when shifting and moves them with the formant ratio", "[psola][formant]")
{
    const double fs = 48000.0;
    auto f0 = [] (double) { return 180.0; };
    const auto x = vowel (fs, 1.0, f0, 650.0, 1100.0, 2500.0);
    const double c0 = centroid (x, 20000, fs);
    const auto up = runPsola (x, fs, f0, 400.0, 1.0);
    const double cUp = centroid (up.out, 20000, fs);
    INFO ("centroid in " << c0 << " Hz, shifted +400 cents " << cUp << " Hz");
    CHECK (std::abs (cUp / c0 - 1.0) < 0.12); // formant-preserving: centroid follows the envelope, not the pitch

    const auto bright = runPsola (x, fs, f0, 0.0, 1.25);
    const double cBright = centroid (bright.out, 20000, fs);
    INFO ("formant ratio 1.25 centroid " << cBright << " Hz");
    CHECK (cBright / c0 > 1.12);
    CHECK (std::abs (centsBetween (medianPitch (bright.out, fs, 0.2, 0.9), 180.0)) < 8.0);
}

TEST_CASE ("PSOLA never allocates while processing", "[psola][realtime]")
{
    const double fs = 48000.0;
    PsolaShifter psola;
    psola.prepare (fs, 2, 70.0, 1100.0, 0);
    F0Track f0;
    ShiftTrack shift;
    f0.reset ({ 200.0, 1.0 });
    shift.reset ({ 150.0, 1.1, 1.0 });
    const auto x = vowel (fs, 0.3, [] (double) { return 200.0; });
    std::size_t allocations = 0;
    {
        ScopedAllocationCounter counter;
        for (std::size_t n = 0; n < x.size(); ++n)
        {
            const double in[2] { x[n], x[n] };
            double out[2] {};
            if (n % 64 == 0)
                f0.push ((double) n, { 200.0, 1.0 });
            psola.process (in, x[n], out, f0, shift);
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}
