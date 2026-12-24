// What a pitch-synchronous grain loses at the new pitch, and giving it back (docs/MATHEMATICAL_MODEL.md 7.3); the fade of the voice engine.
#include "DSP/Formants/GrainEqualiser.h"
#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

/** dB: a tilt and three broad formants. */
double envelope (double f)
{
    double e = -7.0 * std::log2 (std::max (f, 60.0) / 200.0);
    for (const auto [c, g, b] : { std::array { 600.0, 9.0, 300.0 }, std::array { 1500.0, 8.0, 400.0 }, std::array { 3000.0, 9.0, 600.0 } })
        e += g / (1.0 + ((f - c) / b) * ((f - c) / b));
    return e;
}

/** Phase of a partial at f Hz of a real tract: its resonances delay some bands by a millisecond more than others, so there is no moment of
    the period at which all harmonics are in phase. */
double tract (double f) { return 5.0 * std::cos (kTwoPi * f / 1900.0) + 0.0011 * f; }

/** A still voice. */
std::vector<float> voice (double f0, double seconds)
{
    std::vector<float> x ((std::size_t) (kFs * seconds));
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        double s = 0.0;
        for (int h = 1; h * f0 < 12000.0; ++h)
            s += std::pow (10.0, envelope (h * f0) / 20.0) * std::cos (kTwoPi * h * f0 * (double) i / kFs + tract (h * f0));
        x[i] = (float) (0.04 * s);
    }
    return x;
}

std::vector<float> transposed (std::vector<float> x, double cents, bool sound070, QualityMode quality = QualityMode::Standard)
{
    ZviaConfiguration cfg;
    cfg.quality = quality;
    cfg.engine = ResynthesisEngine::Voice;
    cfg.sound070 = sound070;
    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (kFs, 512, 1, cfg);
    ZviaParameters p;
    p.correction.strength = 0.0;
    p.correction.transposeCents = cents;
    z->setParameters (p);
    const int latency = z->getLatencySamples();
    x.resize (x.size() + (std::size_t) latency, 0.0f);
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    x.erase (x.begin(), x.begin() + latency);
    return x;
}

/** Root mean square distance (dB) of the harmonics of f0 from the envelope, 250 - 5500 Hz, the level taken away. */
double colour (const std::vector<float>& x, double f0)
{
    std::vector<double> off;
    const auto from = (std::size_t) kFs, n = (std::size_t) kFs;
    for (int h = 1; h * f0 < 5500.0; ++h)
    {
        if (h * f0 < 250.0)
            continue;
        std::complex<double> s = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            s += (double) x[from + i] * (0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) n)) * std::polar (1.0, -kTwoPi * h * f0 * (double) i / kFs);
        off.push_back (20.0 * std::log10 (std::abs (s)) - envelope (h * f0));
    }
    double mean = 0.0, sum = 0.0;
    for (double v : off)
        mean += v / (double) off.size();
    for (double v : off)
        sum += (v - mean) * (v - mean) / (double) off.size();
    return std::sqrt (sum);
}
} // namespace

TEST_CASE ("The voice engine keeps the colour of a transposed voice", "[grain][psola]")
{
    for (double f0 : { 130.0, 220.0 })
    {
        const auto x = voice (f0, 2.2);
        for (double cents : { -700.0, -100.0, 50.0, 300.0 })
        {
            const double to = f0 * std::pow (2.0, cents / 1200.0);
            const double before = colour (transposed (x, cents, true), to), now = colour (transposed (x, cents, false), to);
            INFO (f0 << " Hz, " << cents << " cents: 0.7.0 " << before << " dB, now " << now << " dB");
            CHECK (now < 2.0);
            CHECK (now < 0.8 * before);
            if (std::abs (cents) < 60.0) // the corrections of every day
                CHECK (now < 0.8);
        }
    }
}

TEST_CASE ("Noise loses nothing in a grain and is left alone", "[grain]")
{
    GrainEqualiser g;
    g.prepare();
    std::vector<double> noise (8192), tone (8192);
    Noise n;
    for (std::size_t i = 0; i < noise.size(); ++i)
    {
        noise[i] = 0.1 * n.next();
        for (int h = 1; h < 60; ++h)
            tone[i] += 0.02 / std::sqrt (h) * std::cos (kTwoPi * h * (double) i / 240.0 + tract (200.0 * h));
    }
    std::array<double, 2 * GrainEqualiser::kMaxHarmonics + 1> ln {};
    double loud = 0.0, sung = 0.0;
    int count = 0, lines = 0;
    for (int k = 0; k < 20; ++k)
    {
        REQUIRE (g.measure (noise, 8191, 1000.0 + 300.0 * k, 240.0));
        const int m = g.gains (1.03, 1.0, 60.0, ln);
        for (int h = 1; h <= m; ++h, ++count)
            loud += ln[(std::size_t) h] * ln[(std::size_t) h];
        REQUIRE (g.measure (tone, 8191, 1000.0 + 300.0 * k, 240.0));
        const int t = g.gains (1.03, 1.0, 58.0, ln);
        for (int h = 1; h <= t; ++h, ++lines)
            sung += ln[(std::size_t) h] * ln[(std::size_t) h];
    }
    INFO ("noise " << 8.686 * std::sqrt (loud / count) << " dB, voice " << 8.686 * std::sqrt (sung / lines) << " dB");
    CHECK (loud / count < 0.1 * sung / lines);
}

TEST_CASE ("A consonant after a corrected note is the one that was sung", "[grain][transparency]")
{
    // Half a second of voice moved by 80 cents, then half a second of noise: 40 ms after the voice the output is the input again.
    auto x = voice (200.0, 0.5);
    Noise n;
    for (int i = 0; i < 24000; ++i)
        x.push_back ((float) (0.08 * n.next()));
    const auto y = transposed (x, 80.0, false);
    double most = 0.0;
    for (std::size_t i = 24000 + 1920; i < 24000 + 20000; ++i)
        most = std::max (most, (double) std::abs (y[i] - x[i]));
    CHECK (most < 1.0e-5); // -100 dB: what is left of the fade
}
