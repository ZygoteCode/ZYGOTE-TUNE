// Tunings (0.7.0): just intonation, temperaments, quarter tones and Scala files through a warp of the pitch axis.
#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_approx.hpp>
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

/** Pitch (cents, MIDI x 100) of the strongest component within +-80 cents of `near` over 0.5 s from t0. */
double pitchNear (const std::vector<float>& y, double near, double t0)
{
    const int n = (int) (0.5 * kFs), start = (int) (t0 * kFs);
    double best = -1.0, bestC = near;
    for (double c = near - 80.0; c <= near + 80.0; c += 0.25)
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
    return bestC;
}

ZviaParameters hardIn (int presetIndex, int keyRoot)
{
    ZviaParameters p;
    p.correction.retuneMs = 0.0;
    p.correction.keyRoot = keyRoot;
    p.tuning.cents = kTunings[(std::size_t) presetIndex].cents;
    return p;
}

int presetNamed (const char* name)
{
    for (int i = 0; i < (int) kTunings.size(); ++i)
        if (std::string (kTunings[(std::size_t) i].name) == name)
            return i;
    return -1;
}
} // namespace

TEST_CASE ("The pitch warp sends every degree of a tuning to its semitone and back", "[tuning]")
{
    PitchWarp w;
    w.set ({ kTunings[(std::size_t) presetNamed ("Just")].cents }, 0, 0.0);
    REQUIRE (w.isActive());
    CHECK (w.toGrid (6400.0 - 13.686) == Catch::Approx (6400.0).margin (1.0e-9));
    CHECK (w.toGrid (6700.0 + 1.955) == Catch::Approx (6700.0).margin (1.0e-9));
    for (double c = 3000.0; c < 9000.0; c += 7.3)
        CHECK (w.fromGrid (w.toGrid (c)) == Catch::Approx (c).margin (1.0e-9));
    PitchWarp equal;
    equal.set ({}, 3, 12.0);
    CHECK_FALSE (equal.isActive());
}

TEST_CASE ("A tuning puts the corrected note where the tuning says, in every quality", "[tuning]")
{
    const int just = presetNamed ("Just"), rast = presetNamed ("Rast (quarter tones)");
    REQUIRE (just > 0);
    REQUIRE (rast > 0);
    for (auto q : { QualityMode::Live, QualityMode::Standard })
    {
        CAPTURE ((int) q);
        // E4 sung in equal temperament, key of C: just intonation puts it 13.7 cents lower (5/4), Rast a quarter tone lower.
        const auto x = note (6400.0);
        const double plain = pitchNear (render (x, hardIn (0, 0), q), 6400.0, 1.2);
        const double justE = pitchNear (render (x, hardIn (just, 0), q), 6400.0, 1.2);
        const double rastE = pitchNear (render (x, hardIn (rast, 0), q), 6370.0, 1.2);
        INFO ("equal " << plain << ", just " << justE << ", Rast " << rastE);
        CHECK (std::abs (plain - 6400.0) < 1.0);
        CHECK (std::abs (justE - (6400.0 - 13.686)) < 1.0);
        CHECK (std::abs (rastE - 6350.0) < 1.5);
        // The root stays where it is; in the key of E the same note is the root.
        CHECK (std::abs (pitchNear (render (note (6000.0), hardIn (just, 0), q), 6000.0, 1.2) - 6000.0) < 1.0);
        CHECK (std::abs (pitchNear (render (x, hardIn (just, 4), q), 6400.0, 1.2) - 6400.0) < 1.0);
    }
}

TEST_CASE ("A Scala file gives its twelve degrees, or says why it cannot", "[tuning][scala]")
{
    TuningTable t;
    std::string name, error;
    const std::string werckmeister = "! werck3.scl\n!\nWerckmeister III\n 12\n!\n 90.225\n 192.180\n 294.135\n 390.225\n 498.045\n"
                                     " 588.270\n 696.090\n 792.180\n 888.270\n 996.090\n 1092.180\n 2/1\n";
    REQUIRE (parseScala (werckmeister, t, name, error));
    CHECK (name == "Werckmeister III");
    const auto& ref = kTunings[(std::size_t) presetNamed ("Werckmeister III")].cents;
    for (int k = 0; k < 12; ++k)
        CHECK (t.cents[(std::size_t) k] == Catch::Approx (ref[(std::size_t) k]).margin (0.01));

    const std::string just = "Just with ratios\n12\n16/15\n9/8\n6/5\n5/4\n4/3\n45/32\n3/2\n8/5\n5/3\n9/5\n15/8\n2\n";
    REQUIRE (parseScala (just, t, name, error));
    CHECK (t.cents[4] == Catch::Approx (-13.686).margin (0.001));

    CHECK_FALSE (parseScala ("19-TET\n19\n63.158\n", t, name, error));
    CHECK (error.find ("19 notes") != std::string::npos);
    CHECK_FALSE (parseScala ("bad\n12\n100.0\n200.0\n300.0\n400.0\n500.0\n600.0\n700.0\n800.0\n900.0\n1000.0\n1100.0\n1100.0\n", t, name, error));
    CHECK_FALSE (parseScala ("wide\n12\n100.0\n200.0\n370.0\n400.0\n500.0\n600.0\n700.0\n800.0\n900.0\n1000.0\n1100.0\n1200.0\n", t, name, error));
}
