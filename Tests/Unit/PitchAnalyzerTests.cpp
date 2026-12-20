#include "DSP/PitchDetection/PitchAnalyzer.h"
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
struct TrackStats
{
    int frames = 0, voiced = 0, gross = 0, octave = 0;
    double medianAbsCents = 0.0, maxAbsCents = 0.0;
};

std::vector<PitchFrame> runAnalyzer (const std::vector<float>& x, double fs, PitchAnalyzerSettings settings = {})
{
    PitchAnalyzer a;
    a.prepare (fs, settings);
    std::vector<PitchFrame> frames;
    PitchFrame f;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (f))
            frames.push_back (f);
    }
    return frames;
}

/** Statistics over voiced frames whose centre lies in [t0, t1] seconds. */
TrackStats evaluate (const std::vector<PitchFrame>& frames, double fs, const std::function<double (double)>& truth,
                     double t0, double t1)
{
    TrackStats s;
    std::vector<double> errors;
    for (const auto& f : frames)
    {
        const double t = (double) f.centreSample / fs;
        if (t < t0 || t > t1)
            continue;
        ++s.frames;
        if (! f.voiced)
            continue;
        ++s.voiced;
        const double e = std::abs (centsBetween (f.f0Hz, truth (t)));
        errors.push_back (e);
        if (e > 50.0)
            ++s.gross;
        if (e > 600.0)
            ++s.octave;
        s.maxAbsCents = std::max (s.maxAbsCents, e);
    }
    if (! errors.empty())
    {
        std::nth_element (errors.begin(), errors.begin() + (long) errors.size() / 2, errors.end());
        s.medianAbsCents = errors[errors.size() / 2];
    }
    return s;
}

auto constantF0 (double hz)
{
    return [hz] (double) { return hz; };
}
} // namespace

TEST_CASE ("Pure tones are tracked within a few cents", "[pitch]")
{
    const double fs = 48000.0;
    for (double hz : { 82.4, 110.0, 220.0, 440.0, 880.0 })
    {
        INFO ("f0 = " << hz);
        const auto x = harmonicTone (fs, 0.6, constantF0 (hz), { 1.0 });
        const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (hz), 0.1, 0.55);
        REQUIRE (s.frames > 100);
        CHECK (s.voiced >= (int) (0.95 * s.frames));
        CHECK (s.medianAbsCents < 3.0);
        CHECK (s.maxAbsCents < 15.0);
    }
}

TEST_CASE ("Vowel-like voices with dominant formant harmonics have no octave errors", "[pitch]")
{
    const double fs = 48000.0;
    struct Case { double f0, f1, f2, f3; };
    for (const auto& c : { Case { 98.0, 700.0, 1100.0, 2500.0 }, Case { 130.0, 400.0, 2000.0, 2800.0 },
                           Case { 220.0, 850.0, 1250.0, 2900.0 }, Case { 330.0, 600.0, 2300.0, 3200.0 },
                           Case { 523.0, 1000.0, 1500.0, 3300.0 } })
    {
        INFO ("f0 = " << c.f0 << ", F1 = " << c.f1);
        const auto x = vowel (fs, 0.8, constantF0 (c.f0), c.f1, c.f2, c.f3);
        const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (c.f0), 0.1, 0.75);
        REQUIRE (s.voiced > 100);
        CHECK (s.octave == 0);
        CHECK (s.gross == 0);
        CHECK (s.medianAbsCents < 5.0);
    }
}

TEST_CASE ("A weak fundamental with a strong second harmonic is not read an octave up", "[pitch][octave]")
{
    const double fs = 48000.0;
    const auto x = harmonicTone (fs, 0.6, constantF0 (196.0), { 0.12, 1.0, 0.55, 0.45, 0.3, 0.2, 0.12 });
    const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (196.0), 0.1, 0.55);
    REQUIRE (s.voiced > 100);
    CHECK (s.octave == 0);
    CHECK (s.medianAbsCents < 5.0);
}

TEST_CASE ("A missing fundamental is tracked at the period of the waveform", "[pitch][octave]")
{
    const double fs = 48000.0;
    const auto x = harmonicTone (fs, 0.6, constantF0 (150.0), { 0.0, 1.0, 0.8, 0.6, 0.45, 0.3 });
    const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (150.0), 0.1, 0.55);
    REQUIRE (s.voiced > 100);
    CHECK (s.octave == 0);
    CHECK (s.medianAbsCents < 5.0);
}

TEST_CASE ("Vibrato and glides are followed", "[pitch][trajectory]")
{
    const double fs = 48000.0;
    SECTION ("vibrato 5.5 Hz, +-100 cents")
    {
        auto f0 = [] (double t) { return 220.0 * std::exp2 (100.0 / 1200.0 * std::sin (kTwoPi * 5.5 * t)); };
        const auto s = evaluate (runAnalyzer (vowel (fs, 1.2, f0), fs), fs, f0, 0.15, 1.15);
        CHECK (s.octave == 0);
        CHECK (s.medianAbsCents < 12.0);
        CHECK (s.voiced >= (int) (0.95 * s.frames));
    }
    SECTION ("glide 200 -> 400 Hz in one second")
    {
        auto f0 = [] (double t) { return 200.0 * std::exp2 (std::clamp (t - 0.1, 0.0, 1.0)); };
        const auto s = evaluate (runAnalyzer (vowel (fs, 1.3, f0), fs), fs, f0, 0.15, 1.25);
        CHECK (s.octave == 0);
        CHECK (s.medianAbsCents < 12.0);
    }
}

TEST_CASE ("Noise and silence are unvoiced", "[pitch][voicing]")
{
    const double fs = 48000.0;
    std::vector<float> silence ((std::size_t) fs, 0.0f);
    const auto a = runAnalyzer (silence, fs);
    CHECK (std::none_of (a.begin(), a.end(), [] (const PitchFrame& f) { return f.voiced; }));

    std::vector<float> noise ((std::size_t) fs);
    Noise n;
    for (auto& v : noise)
        v = (float) (0.2 * n.next());
    const auto b = runAnalyzer (noise, fs);
    const auto voiced = std::count_if (b.begin(), b.end(), [] (const PitchFrame& f) { return f.voiced; });
    CHECK (voiced < (long) (0.05 * (double) b.size()));
}

TEST_CASE ("A vowel at 10 dB SNR keeps gross errors rare", "[pitch][noise]")
{
    const double fs = 48000.0;
    auto x = vowel (fs, 1.0, constantF0 (180.0), 650.0, 1100.0, 2600.0);
    addNoise (x, std::pow (10.0, -10.0 / 20.0));
    const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (180.0), 0.15, 0.95);
    REQUIRE (s.frames > 100);
    CHECK (s.voiced >= (int) (0.9 * s.frames));
    CHECK (s.gross <= (int) (0.03 * s.voiced));
}

TEST_CASE ("Every supported sample rate tracks the same voice", "[pitch][rates]")
{
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        INFO ("fs = " << fs);
        const auto x = vowel (fs, 0.5, constantF0 (247.0));
        const auto s = evaluate (runAnalyzer (x, fs), fs, constantF0 (247.0), 0.1, 0.45);
        REQUIRE (s.voiced > 50);
        CHECK (s.octave == 0);
        CHECK (s.medianAbsCents < 5.0);
    }
}

TEST_CASE ("Fixed-lag decoding reports its extra delay and agrees on clean input", "[pitch][lookahead]")
{
    const double fs = 48000.0;
    PitchAnalyzerSettings causal, delayed;
    delayed.lookaheadFrames = 12;
    PitchAnalyzer a, b;
    a.prepare (fs, causal);
    b.prepare (fs, delayed);
    CHECK (b.getAnalysisDelaySamples() - a.getAnalysisDelaySamples() == 12 * b.getHopInputSamples());

    const auto x = vowel (fs, 0.8, constantF0 (196.0));
    const auto s = evaluate (runAnalyzer (x, fs, delayed), fs, constantF0 (196.0), 0.15, 0.6);
    REQUIRE (s.voiced > 100);
    CHECK (s.octave == 0);
    CHECK (s.medianAbsCents < 5.0);
}

TEST_CASE ("The analyser never allocates while processing", "[pitch][realtime]")
{
    const double fs = 48000.0;
    PitchAnalyzerSettings settings;
    settings.lookaheadFrames = 8;
    PitchAnalyzer a;
    a.prepare (fs, settings);
    const auto x = vowel (fs, 0.5, constantF0 (220.0));
    PitchFrame f;
    std::size_t allocations = 0;
    {
        ScopedAllocationCounter counter;
        for (float v : x)
        {
            a.pushSample (v);
            while (a.popFrame (f)) {}
        }
        allocations = counter.allocations();
    }
    CHECK (allocations == 0);
}
