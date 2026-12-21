// Live corrects the audio it is about to play (0.5.0): short-window pitch, prediction, exact rest state.
#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

std::vector<float> renderLive (std::vector<float> x, const CorrectionSettings& correction, bool tracking, int* latency = nullptr)
{
    auto z = std::make_unique<ZviaProcessor>();
    ZviaConfiguration cfg { QualityMode::Live, 65.0, 1200.0 };
    cfg.liveTracking = tracking;
    ZviaParameters p;
    p.correction = correction;
    z->setParameters (p);
    z->prepare (kFs, 512, 1, cfg);
    if (latency != nullptr)
        *latency = z->getLatencySamples();
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    return x;
}

/** 90th percentile of the distance (cents) between the pitch of x and a constant note, 0.6 s - end. */
double wander (const std::vector<float>& x, double noteHz)
{
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = 65.0;
    s.maxHz = 1200.0;
    s.lookaheadFrames = 4;
    a.prepare (kFs, s);
    std::vector<double> e;
    PitchFrame f;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (f))
            if (f.voiced && (double) f.centreSample > 0.6 * kFs)
                e.push_back (std::abs (centsBetween (f.f0Hz, noteHz)));
    }
    if (e.size() < 100)
        return 1.0e9;
    std::nth_element (e.begin(), e.begin() + (long) (0.9 * (double) e.size()), e.end());
    return e[(std::size_t) (0.9 * (double) e.size())];
}
} // namespace

TEST_CASE ("Live returns an uncorrected voice of any pitch sample for sample", "[live][transparency]")
{
    // 0.4.1 still jumped by a period above ~600 Hz with no correction at all, and stayed misaligned.
    CorrectionSettings off;
    off.strength = 0.0;
    for (double hz : { 110.0, 330.0, 620.0, 700.0, 880.0, 1100.0 })
    {
        const auto x = vowel (kFs, 1.0, [hz] (double t) { return hz * std::exp2 (30.0 * std::sin (kTwoPi * 5.5 * t) / 1200.0); });
        int latency = 0;
        const auto y = renderLive (x, off, true, &latency);
        double worst = 0.0;
        for (std::size_t i = (std::size_t) latency; i < x.size(); ++i)
            worst = std::max (worst, std::abs ((double) y[i] - (double) x[i - (std::size_t) latency]));
        INFO (hz << " Hz: largest difference " << worst);
        CHECK (worst < 1.0e-6);
    }
}

TEST_CASE ("Live hard tune follows the pitch it is playing", "[live][correction]")
{
    // A +-60 cent vibrato flattened to one note: a correction that arrives 20 ms late leaves up to
    // 40 cents of it; the short window and its prediction leave a few.
    CorrectionSettings hard;
    hard.retuneMs = 0.0;
    hard.vibratoAmount = 0.0;
    hard.microAmount = 0.0;
    for (double hz : { 110.0, 220.0, 440.0 })
    {
        const auto x = vowel (kFs, 2.5, [hz] (double t) { return hz * std::exp2 (60.0 * std::sin (kTwoPi * 5.5 * t) / 1200.0); });
        const double now = wander (renderLive (x, hard, true), hz), before = wander (renderLive (x, hard, false), hz);
        INFO (hz << " Hz: 90 % of the frames within " << now << " cents of the note, " << before << " without the Live tracker");
        CHECK (now < 12.0);
        CHECK (now < 0.45 * before);
    }
}

TEST_CASE ("The Live tracker never changes the analysis itself", "[live][pitch]")
{
    auto x = vowel (kFs, 1.5, [] (double t) { return 196.0 * std::exp2 (0.4 * t + 25.0 * std::sin (kTwoPi * 6.0 * t) / 1200.0); });
    addNoise (x, 0.08, 7);
    auto run = [&x] (bool enabled) {
        PitchAnalyzer a;
        PitchAnalyzerSettings s;
        s.minHz = 65.0;
        s.maxHz = 1200.0;
        s.live.enabled = enabled;
        a.prepare (kFs, s);
        std::vector<PitchFrame> out;
        PitchFrame f;
        for (float v : x)
        {
            a.pushSample (v);
            while (a.popFrame (f))
                out.push_back (f);
        }
        return out;
    };
    const auto off = run (false), on = run (true);
    REQUIRE (off.size() == on.size());
    int different = 0, tracked = 0;
    for (std::size_t i = 0; i < off.size(); ++i)
    {
        different += off[i].voiced != on[i].voiced || off[i].f0Hz != on[i].f0Hz || off[i].cents != on[i].cents
                     || off[i].confidence != on[i].confidence || off[i].voicing != on[i].voicing;
        tracked += on[i].nowHz > 0.0;
    }
    CHECK (different == 0);
    CHECK (tracked > (int) (0.9 * (double) std::count_if (on.begin(), on.end(), [] (const PitchFrame& f) { return f.voiced; })));
}
