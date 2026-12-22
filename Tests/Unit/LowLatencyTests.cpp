// Low Latency (0.7.0): Live with 0.5 ms splices and an output stage without lookahead.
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

std::vector<float> vowel (double seconds, double f0, double gain = 0.08)
{
    std::vector<double> amps;
    for (int h = 1; h * f0 < 8000.0; ++h)
        amps.push_back (1.0 / h);
    return harmonicTone (kFs, seconds, [f0] (double) { return f0; }, amps, gain);
}

struct Out
{
    std::vector<float> y;
    int latency = 0;
};

Out render (std::vector<float> x, const ZviaParameters& p, QualityMode q, bool lowest)
{
    auto z = std::make_unique<ZviaProcessor>();
    ZviaConfiguration cfg { q, 65.0, 1100.0 };
    cfg.lowestLatency = lowest;
    z->setParameters (p);
    z->prepare (kFs, 512, 1, cfg);
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    return { std::move (x), z->getLatencySamples() };
}

/** Frequency of the strongest component within +-60 cents of f over 0.5 s from t0 (Hann-windowed DFT, 0.25 cent grid). */
double frequencyNear (const std::vector<float>& y, double f, double t0)
{
    const int n = (int) (0.5 * kFs), start = (int) (t0 * kFs);
    double best = -1.0, bestF = f;
    for (double c = -60.0; c <= 60.0; c += 0.25)
    {
        const double g = f * std::pow (2.0, c / 1200.0);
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
            bestF = g;
        }
    }
    return bestF;
}
} // namespace

TEST_CASE ("Low Latency takes the output lookahead and half the splice time off Live only", "[live][latency]")
{
    ZviaParameters p;
    const auto x = vowel (0.2, 220.0);
    const auto normal = render (x, p, QualityMode::Live, false), lowest = render (x, p, QualityMode::Live, true);
    INFO ("Live latency " << normal.latency << " samples, Low Latency " << lowest.latency);
    // 24 samples of splice (1 ms -> 0.5 ms at 48 kHz) and the 31 samples of the output stage.
    CHECK (normal.latency - lowest.latency == 55);
    CHECK (render (x, p, QualityMode::Standard, true).latency == render (x, p, QualityMode::Standard, false).latency);
}

TEST_CASE ("Low Latency passes an uncorrected voice as a pure delay", "[live][latency]")
{
    ZviaParameters p;
    p.correction.strength = 0.0;
    const auto x = vowel (1.0, 196.0);
    const auto r = render (x, p, QualityMode::Live, true);
    double err = 0.0, ref = 0.0;
    for (std::size_t i = 4800; i + (std::size_t) r.latency < x.size(); ++i)
    {
        err += std::pow ((double) r.y[i + (std::size_t) r.latency] - (double) x[i], 2.0);
        ref += (double) x[i] * x[i];
    }
    const double db = 10.0 * std::log10 (err / ref + 1.0e-300);
    INFO ("residual " << db << " dB");
    CHECK (db < -200.0);
}

TEST_CASE ("Low Latency corrects a sharp note as precisely as Live", "[live][latency]")
{
    ZviaParameters p;
    p.correction.retuneMs = 0.0;
    const auto x = vowel (2.0, 220.0 * std::pow (2.0, 35.0 / 1200.0));
    for (bool lowest : { false, true })
    {
        CAPTURE (lowest);
        const auto r = render (x, p, QualityMode::Live, lowest);
        const double f = frequencyNear (r.y, 220.0, 1.2);
        const double cents = 1200.0 * std::log2 (f / 220.0);
        INFO ("output " << f << " Hz, " << cents << " cents from 220 Hz");
        CHECK (std::abs (cents) < 2.0);
    }
}

TEST_CASE ("Low Latency keeps the output under the ceiling without lookahead", "[live][latency][limiter]")
{
    ZviaParameters p;
    p.correction.strength = 0.0;
    p.limiter = true;
    p.limiterCeilingDb = -1.0;
    const double ceiling = std::pow (10.0, -1.0 / 20.0), knee = ceiling * std::pow (10.0, -1.0 / 20.0);
    const auto x = vowel (1.0, 196.0, 0.9); // peaks well above 0 dBFS
    const auto r = render (x, p, QualityMode::Live, true);
    double top = 0.0;
    int untouched = 0, below = 0;
    for (std::size_t i = 4800; i + (std::size_t) r.latency < x.size(); ++i)
    {
        const double y = r.y[i + (std::size_t) r.latency];
        top = std::max (top, std::abs (y));
        if (std::abs ((double) x[i]) < 0.99 * knee)
        {
            ++below;
            untouched += std::abs (y - (double) x[i]) < 1.0e-6 ? 1 : 0;
        }
    }
    INFO ("largest sample " << top << " (ceiling " << ceiling << "), untouched " << untouched << " of " << below << " below the knee");
    CHECK (top <= ceiling + 1.0e-6);
    CHECK (untouched == below);
}

TEST_CASE ("MIDI Out gives the melody as notes, where they are heard", "[midi][melody]")
{
    // C4, E4, G4 for 0.5 s each, sung 20 cents flat, with a 60 ms breath before G4.
    const double fs = kFs;
    std::vector<double> amps;
    for (int h = 1; h <= 20; ++h)
        amps.push_back (1.0 / h);
    auto x = harmonicTone (fs, 1.6, [] (double t) {
        const double note = t < 0.5 ? 60.0 : t < 1.0 ? 64.0 : 67.0;
        return 440.0 * std::pow (2.0, (note - 0.2 - 69.0) / 12.0);
    }, amps, 0.1);
    for (std::size_t i = (std::size_t) (0.94 * fs); i < (std::size_t) (1.0 * fs); ++i)
        x[i] = 0.0f;
    for (auto q : { QualityMode::Live, QualityMode::Standard })
    {
        CAPTURE ((int) q);
        auto z = std::make_unique<ZviaProcessor>();
        ZviaParameters p;
        p.melodyOut = true;
        z->setParameters (p);
        z->prepare (fs, 512, 1, { q, 65.0, 1100.0 });
        std::vector<MelodyEvent> events;
        auto y = x;
        y.resize (y.size() + (std::size_t) fs / 2, 0.0f);
        for (std::size_t pos = 0; pos < y.size(); pos += 512)
        {
            const long long start = z->getSampleIndex();
            float* ch[1] { y.data() + pos };
            const int len = (int) std::min<std::size_t> (512, y.size() - pos);
            z->process (ch, 1, len);
            MelodyEvent e[16];
            for (int n; (n = z->popMelodyEvents (start + len, e, 16)) > 0;)
                events.insert (events.end(), e, e + n);
        }
        std::vector<int> ons;
        std::vector<double> onTimes;
        for (const auto& e : events)
            if (e.on)
            {
                ons.push_back (e.note);
                onTimes.push_back ((double) (e.sample - z->getLatencySamples()) / fs);
            }
        REQUIRE (ons == std::vector<int> { 60, 64, 67 });
        CHECK (std::abs (onTimes[1] - 0.5) < 0.06);
        CHECK (std::abs (onTimes[2] - 1.0) < 0.08);
        int open = 0;
        for (const auto& e : events)
            open += e.on ? 1 : -1;
        CHECK (open == 0); // every note ends
    }
}
