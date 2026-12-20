#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Resynthesis/LiveShifter.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
std::vector<float> runLive (const std::vector<float>& x, double fs, double f0, double cents, int* latency = nullptr)
{
    LiveShifter s;
    s.prepare (fs, 1, 70.0, 1100.0);
    if (latency)
        *latency = s.getLatencySamples();
    std::vector<float> y (x.size());
    for (std::size_t n = 0; n < x.size(); ++n)
    {
        const double in = x[n];
        double out = 0.0;
        s.process (&in, &out, centsToRatio (cents), fs / f0, true);
        y[n] = (float) out;
    }
    return y;
}

double medianF0 (const std::vector<float>& x, double fs, double t0)
{
    PitchAnalyzer a;
    a.prepare (fs, {});
    std::vector<double> f;
    PitchFrame fr;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (fr))
            if (fr.voiced && (double) fr.centreSample / fs > t0)
                f.push_back (fr.f0Hz);
    }
    if (f.empty())
        return 0.0;
    std::nth_element (f.begin(), f.begin() + (long) f.size() / 2, f.end());
    return f[f.size() / 2];
}
} // namespace

TEST_CASE ("The Live engine has a few milliseconds of latency and is transparent at zero shift", "[live]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 0.5, [] (double) { return 210.0; });
    int latency = 0;
    const auto y = runLive (x, fs, 210.0, 0.0, &latency);
    INFO ("latency " << latency << " samples = " << latency / fs * 1000.0 << " ms");
    CHECK (latency / fs < 0.005);
    double err = 0.0;
    for (std::size_t n = 4000; n < x.size(); ++n)
        err = std::max (err, (double) std::abs (y[n] - x[n - (std::size_t) latency]));
    CHECK (err < 1.0e-6);
}

TEST_CASE ("The Live engine shifts pitch accurately", "[live]")
{
    const double fs = 48000.0;
    const auto x = vowel (fs, 1.0, [] (double) { return 196.0; });
    for (double cents : { -300.0, -50.0, 35.0, 100.0, 400.0 })
    {
        INFO ("shift " << cents);
        const auto y = runLive (x, fs, 196.0, cents);
        const double f = medianF0 (y, fs, 0.2);
        REQUIRE (f > 0.0);
        CHECK (std::abs (centsBetween (f, 196.0 * centsToRatio (cents))) < 6.0);
    }
}

TEST_CASE ("The Live engine never allocates", "[live][realtime]")
{
    const double fs = 48000.0;
    LiveShifter s;
    s.prepare (fs, 2, 70.0, 1100.0);
    const auto x = vowel (fs, 0.3, [] (double) { return 300.0; });
    std::size_t allocations = 0;
    {
        ScopedAllocationCounter counter;
        for (float v : x)
        {
            const double in[2] { v, v };
            double out[2] {};
            s.process (in, out, 1.06, 160.0, true);
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}
