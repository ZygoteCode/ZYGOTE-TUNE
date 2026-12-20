#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <memory>

using namespace zygote::tune;
using namespace zygote::test;

TEST_CASE ("Voice calibration measures range, typical pitch, intonation and vibrato", "[calibration]")
{
    VoiceCalibration cal;
    cal.start (4.0);
    const double hop = 0.0025;
    // Notes A3..E4 (5700..6400 cents) sung 12 cents sharp, vibrato flagged on half of the frames.
    const int notes[] = { 57, 59, 60, 62, 64 };
    for (int k = 0; k < 2000; ++k)
    {
        CorrectionFrame f;
        f.voiced = true;
        f.confidence = 0.9;
        f.inputCents = 100.0 * notes[(k / 100) % 5] + 12.0;
        f.centreCents = f.inputCents;
        f.vibrato = (k % 2) == 0;
        f.vibratoRateHz = 5.5;
        f.vibratoDepthCents = 60.0;
        cal.addFrame (f, hop);
    }
    const auto& r = cal.get();
    REQUIRE (r.complete);
    CHECK (std::abs (centsBetween (r.lowHz, centsToHz (5712.0))) < 15.0);
    CHECK (std::abs (centsBetween (r.highHz, centsToHz (6412.0))) < 15.0);
    CHECK (std::abs (r.intonationCents - 12.5) < 1.0);
    CHECK (std::abs (r.vibratoRateHz - 5.5) < 0.01);
    CHECK (std::abs (r.vibratoShare - 0.5) < 0.01);
    CHECK (r.suggestedMinHz < r.lowHz);
    CHECK (r.suggestedMaxHz > r.highHz);
}

TEST_CASE ("The engine calibrates from real processing", "[calibration][zvia]")
{
    const double fs = 48000.0;
    auto zvia = std::make_unique<ZviaProcessor>();
    zvia->prepare (fs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
    zvia->setParameters ({});
    zvia->requestCalibration (2.0);
    auto x = vowel (fs, 3.5, [] (double t) { return 196.0 * std::exp2 (std::floor (std::fmod (t, 2.0) * 2.0) * 200.0 / 1200.0); });
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        zvia->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    CalibrationResult r;
    zvia->readCalibration (r);
    REQUIRE (r.complete);
    CHECK (std::abs (centsBetween (r.lowHz, 196.0)) < 30.0);
    CHECK (std::abs (centsBetween (r.highHz, 196.0 * std::exp2 (600.0 / 1200.0))) < 30.0);
    CHECK (r.f1Hz > 0.0);
}
