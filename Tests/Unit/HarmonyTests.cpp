// Harmony voices (0.7.0): scale intervals from the corrected note, through their own formant-preserving engines.
#include "DSP/HarmonicContext/Scales.h"
#include "DSP/Resynthesis/HarmonyVoices.h"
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

std::vector<float> note (double cents, double seconds = 2.0)
{
    std::vector<double> amps;
    for (int h = 1; h <= 20; ++h)
        amps.push_back (1.0 / h);
    const double f0 = 440.0 * std::pow (2.0, (cents - 6900.0) / 1200.0);
    return harmonicTone (kFs, seconds, [f0] (double) { return f0; }, amps, 0.1);
}

std::vector<float> render (std::vector<float> x, const ZviaParameters& p, QualityMode q)
{
    auto z = std::make_unique<ZviaProcessor>();
    z->setParameters (p);
    z->prepare (kFs, 512, 1, { q, 65.0, 1100.0 });
    const int latency = z->getLatencySamples();
    x.resize (x.size() + (std::size_t) latency, 0.0f);
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    return std::vector<float> (x.begin() + latency, x.end());
}

/** Level (power) and pitch of the strongest component within +-40 cents of `near` over 0.5 s from t0. */
std::pair<double, double> peakNear (const std::vector<float>& y, double near, double t0)
{
    const int n = (int) (0.5 * kFs), start = (int) (t0 * kFs);
    double best = -1.0, bestC = near;
    for (double c = near - 40.0; c <= near + 40.0; c += 0.25)
    {
        const double g = 440.0 * std::pow (2.0, (c - 6900.0) / 1200.0);
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / n), a = kTwoPi * g * i / kFs;
            re += w * y[(std::size_t) (start + i)] * std::cos (a);
            im += w * y[(std::size_t) (start + i)] * std::sin (a);
        }
        if (re * re + im * im > best)
        {
            best = re * re + im * im;
            bestC = c;
        }
    }
    return { best, bestC };
}

int intervalNamed (const char* name)
{
    for (int i = 0; i < (int) kHarmonyIntervals.size(); ++i)
        if (std::string (kHarmonyIntervals[(std::size_t) i].name) == name)
            return i;
    return -1;
}
} // namespace

TEST_CASE ("Harmony intervals count degrees of the key", "[harmony]")
{
    const auto major = (std::uint16_t) kScales[1].mask;
    const int third = intervalNamed ("3rd above"), fifth = intervalNamed ("5th above"), sixthBelow = intervalNamed ("6th below");
    const int octave = intervalNamed ("Octave above");
    CHECK (HarmonyVoices::intervalSemitones (third, 64, 0, major) == 3);  // E -> G in C major: a minor third
    CHECK (HarmonyVoices::intervalSemitones (third, 60, 0, major) == 4);  // C -> E: a major third
    CHECK (HarmonyVoices::intervalSemitones (fifth, 71, 0, major) == 6);  // B -> F: the diminished fifth of the key
    CHECK (HarmonyVoices::intervalSemitones (sixthBelow, 67, 0, major) == -8); // G -> B below: a minor sixth down
    CHECK (HarmonyVoices::intervalSemitones (octave, 64, 0, major) == 12);
    CHECK (HarmonyVoices::intervalSemitones (third, 64, 0, 0xFFF) == 4);  // no key: a major third
    CHECK (HarmonyVoices::intervalSemitones (third, 66, 0, major) == 3);  // F# (outside C major): G is one degree up, A two
}

TEST_CASE ("A harmony voice sings the scale interval over the corrected note", "[harmony]")
{
    for (auto q : { QualityMode::Live, QualityMode::Standard })
    {
        CAPTURE ((int) q);
        ZviaParameters p;
        p.correction.retuneMs = 0.0;
        p.correction.keyRoot = 0;
        p.correction.scaleMask = kScales[1].mask;
        const auto x = note (6390.0); // E4, 10 cents flat
        const auto lead = render (x, p, q);
        p.harmony.humanize = 0.0;
        p.harmony.voices[0] = { intervalNamed ("3rd above"), 1.0, 0.0 };
        const auto both = render (x, p, q);
        const auto [leadAlone, harmonyAlone] = std::pair { peakNear (lead, 6700.0, 1.2), peakNear (both, 6700.0, 1.2) };
        const auto e = peakNear (both, 6400.0, 1.2);
        INFO ("E at " << e.second << ", G at " << harmonyAlone.second << ", G power with / without the voice " << harmonyAlone.first << " / " << leadAlone.first);
        CHECK (std::abs (e.second - 6400.0) < 1.5);
        CHECK (std::abs (harmonyAlone.second - 6700.0) < 2.0);
        CHECK (harmonyAlone.first > 100.0 * leadAlone.first); // the G is the harmony, not a leak of the lead
    }
}

TEST_CASE ("With every harmony voice off the output does not change", "[harmony]")
{
    ZviaParameters p;
    const auto x = note (6390.0, 1.0);
    const auto a = render (x, p, QualityMode::Standard);
    p.harmony.voices[1] = { 0, 1.0, 0.5 }; // "Off" with a level and a pan
    const auto b = render (x, p, QualityMode::Standard);
    double diff = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        diff = std::max (diff, std::abs ((double) a[i] - (double) b[i]));
    CHECK (diff == 0.0);
}

TEST_CASE ("Harmony voices give the same output with any block size", "[harmony][blocks]")
{
    for (auto q : { QualityMode::Live, QualityMode::Standard })
    {
        CAPTURE ((int) q);
        ZviaParameters p;
        p.correction.keyRoot = 0;
        p.correction.scaleMask = kScales[1].mask;
        p.harmony.voices[0] = { intervalNamed ("5th above"), 0.7, -0.5 };
        const auto x = note (6390.0, 1.0);
        auto run = [&] (int block) {
            auto z = std::make_unique<ZviaProcessor>();
            z->setParameters (p);
            z->prepare (kFs, block, 2, { q, 65.0, 1100.0 });
            // As a host does: a few blocks first, then reset() before the material (a transport jump).
            for (int warm = 0; warm < 4; ++warm)
            {
                std::vector<float> silence ((std::size_t) block, 0.0f), other ((std::size_t) block, 0.0f);
                float* ch[2] { silence.data(), other.data() };
                z->process (ch, 2, block);
            }
            z->reset();
            auto l = x, r = x;
            for (auto& v : r)
                v *= 0.8f;
            for (std::size_t pos = 0; pos < l.size(); pos += (std::size_t) block)
            {
                z->setParameters (p); // as the plug-in does, every block
                float* ch[2] { l.data() + pos, r.data() + pos };
                z->process (ch, 2, (int) std::min<std::size_t> ((std::size_t) block, l.size() - pos));
            }
            l.insert (l.end(), r.begin(), r.end());
            return l;
        };
        const auto a = run (512), b = run (333);
        double diff = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i)
            diff = std::max (diff, std::abs ((double) a[i] - (double) b[i]));
        INFO ("largest difference " << diff);
        CHECK (diff == 0.0);
    }
}
