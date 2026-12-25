// Formants in Live (0.5.0): the resampling engine is followed by a zero-latency envelope filter.
#include "DSP/ZviaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

/** A known vowel envelope (four resonances and a tilt). */
double envelopeAt (double f)
{
    auto res = [] (double x, double fc, double bw) { return 1.0 / std::sqrt (1.0 + std::pow ((x - fc) / (0.5 * bw), 2.0)); };
    return (0.03 + res (f, 650.0, 220.0) + 0.8 * res (f, 1150.0, 260.0) + 0.5 * res (f, 2500.0, 350.0) + 0.3 * res (f, 3500.0, 450.0))
           * std::pow (std::max (f, 50.0) / 196.0, -0.5);
}

std::vector<float> voice (double seconds, double f0, double envelopeRatio = 1.0, double fs = kFs)
{
    std::vector<double> amps;
    for (int h = 1; h * f0 < 8000.0; ++h)
        amps.push_back (envelopeAt (h * f0 / envelopeRatio));
    return harmonicTone (fs, seconds, [f0] (double) { return f0; }, amps, 0.08);
}

struct Rendered
{
    std::vector<float> out;
    int latency = 0;
    std::size_t allocations = 0;
};

Rendered renderLive (std::vector<float> x, const ZviaParameters& p, bool formants = true, double fs = kFs, bool sound070 = false,
                     double wholeCents = LiveFormants {}.wholeCents)
{
    auto z = std::make_unique<ZviaProcessor>();
    ZviaConfiguration cfg { QualityMode::Live, 65.0, 1100.0 };
    cfg.liveFormants.enabled = formants;
    cfg.sound070 = sound070;
    cfg.liveFormants.wholeCents = wholeCents;
    z->setParameters (p);
    z->prepare (fs, 512, 1, cfg);
    Rendered r;
    {
        ScopedAllocationCounter counter;
        for (std::size_t pos = 0; pos < x.size(); pos += 512)
        {
            float* ch[1] { x.data() + pos };
            z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
        }
        r.allocations = counter.allocations();
    }
    r.latency = z->getLatencySamples();
    r.out = std::move (x);
    return r;
}

ZviaParameters neutral()
{
    ZviaParameters p;
    p.correction.strength = 0.0;
    return p;
}

/** Amplitude (dB) of the component at f over 0.5 s of steady signal from t0 (Hann-windowed DFT bin). */
double levelAt (const std::vector<float>& y, double f, double t0, double fs = kFs)
{
    const int n = (int) (0.5 * fs);
    double re = 0.0, im = 0.0, sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / n), a = kTwoPi * f * i / fs;
        const double v = w * y[(std::size_t) (t0 * fs) + (std::size_t) i];
        re += v * std::cos (a);
        im -= v * std::sin (a);
        sum += w;
    }
    return 20.0 * std::log10 (2.0 * std::sqrt (re * re + im * im) / sum + 1.0e-12);
}

/** RMS distance (dB, level removed) between the harmonics of y at f and an envelope moved by ratio. */
double envelopeError (const std::vector<float>& y, double f, double ratio, double t0 = 0.5, double fs = kFs)
{
    std::vector<double> d;
    for (int k = 1; k * f < 5000.0; ++k)
    {
        double best = -300.0; // the pitch may be a cent off: the strongest of a few neighbouring frequencies
        for (double c : { -3.0, -1.5, 0.0, 1.5, 3.0 })
            best = std::max (best, levelAt (y, k * f * std::exp2 (c / 1200.0), t0, fs));
        d.push_back (best - 20.0 * std::log10 (envelopeAt (k * f / ratio)));
    }
    double mean = 0.0, e = 0.0;
    for (double v : d)
        mean += v / (double) d.size();
    for (double v : d)
        e += (v - mean) * (v - mean) / (double) d.size();
    return std::sqrt (e);
}

double largestDifference (const std::vector<float>& a, const std::vector<float>& b)
{
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        worst = std::max (worst, std::abs ((double) a[i] - (double) b[i]));
    return worst;
}

double medianPitch (const std::vector<float>& x)
{
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = 65.0;
    s.maxHz = 1200.0;
    s.lookaheadFrames = 4;
    a.prepare (kFs, s);
    std::vector<double> f;
    PitchFrame fr;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (fr))
            if (fr.voiced && (double) fr.centreSample > 0.4 * kFs)
                f.push_back (fr.f0Hz);
    }
    if (f.empty())
        return 0.0;
    std::nth_element (f.begin(), f.begin() + (long) f.size() / 2, f.end());
    return f[f.size() / 2];
}
} // namespace

TEST_CASE ("Live keeps the formants when the pitch moves, without latency", "[live][formant]")
{
    for (double f0 : { 110.0, 196.0, 330.0 })
    {
        const auto x = voice (1.2, f0);
        for (double cents : { -500.0, -200.0, 200.0, 500.0 })
        {
            auto p = neutral();
            p.correction.transposeCents = cents;
            const auto on = renderLive (x, p), off = renderLive (x, p, false);
            const double fOut = f0 * centsToRatio (cents);
            const double kept = envelopeError (on.out, fOut, 1.0), before = envelopeError (off.out, fOut, 1.0);
            const double pitch = medianPitch (on.out);
            INFO (f0 << " Hz, " << cents << " cents: " << kept << " dB from the envelope of the voice (" << before
                     << " dB when it follows the pitch), pitch error " << centsBetween (pitch, fOut) << " cents");
            CHECK (kept < 2.0);
            CHECK (kept < 0.55 * before);
            CHECK (std::abs (centsBetween (pitch, fOut)) < 3.0);
            CHECK (on.latency == off.latency);
            CHECK (on.allocations == 0);
        }
    }
}

TEST_CASE ("Live keeps the formants at every sample rate", "[live][formant][rates]")
{
    for (double fs : { 44100.0, 88200.0, 96000.0, 192000.0 })
        for (double cents : { -300.0, 300.0 })
        {
            const double f0 = 147.0;
            const auto x = voice (1.05, f0, 1.0, fs);
            auto p = neutral();
            p.correction.transposeCents = cents;
            const double kept = envelopeError (renderLive (x, p, true, fs).out, f0 * centsToRatio (cents), 1.0, 0.5, fs);
            const double before = envelopeError (renderLive (x, p, false, fs).out, f0 * centsToRatio (cents), 1.0, 0.5, fs);
            INFO (fs << " Hz, " << cents << " cents: " << kept << " dB from the envelope of the voice, " << before << " dB when it follows the pitch");
            CHECK (kept < 1.6);
            CHECK (kept < 0.6 * before);
        }
}

TEST_CASE ("Live follows the formant controls: Preserve, Formant, Contrast and Freeze", "[live][formant]")
{
    const double f0 = 196.0;
    const auto x = voice (1.4, f0);

    // Preserve 0 %: the formants follow the pitch, as the engine makes them.
    auto p = neutral();
    p.correction.transposeCents = 300.0;
    p.correction.formantPreserve = 0.0;
    CHECK (largestDifference (renderLive (x, p).out, renderLive (x, p, false).out) < 1.0e-5);

    // Formant shift alone: the envelope moves, the pitch does not.
    for (double cents : { -300.0, 300.0 })
    {
        p = neutral();
        p.correction.formantShiftCents = cents;
        const auto y = renderLive (x, p).out;
        const double moved = envelopeError (y, f0, centsToRatio (cents)), still = envelopeError (y, f0, 1.0);
        INFO ("formant " << cents << " cents: " << moved << " dB from the moved envelope, " << still << " dB from the original one, pitch "
                         << centsBetween (medianPitch (y), f0) << " cents");
        CHECK (moved < 2.0);
        CHECK (moved < 0.55 * still);
        CHECK (std::abs (centsBetween (medianPitch (y), f0)) < 1.0);
    }

    // Contrast: more or less spread around the spectral tilt.
    auto spread = [&] (double contrast) {
        p = neutral();
        p.formantContrast = contrast;
        const auto y = renderLive (x, p).out;
        std::vector<double> d;
        double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0, e = 0.0;
        for (int k = 1; k * f0 < 5000.0; ++k)
        {
            const double lx = std::log2 (k * f0), ly = levelAt (y, k * f0, 0.6);
            d.push_back (ly);
            sx += lx;
            sy += ly;
            sxx += lx * lx;
            sxy += lx * ly;
        }
        const double n = (double) d.size(), slope = (n * sxy - sx * sy) / (n * sxx - sx * sx), icept = (sy - slope * sx) / n;
        for (int k = 1; k <= (int) d.size(); ++k)
            e += std::pow (d[(std::size_t) k - 1] - icept - slope * std::log2 (k * f0), 2.0) / n;
        return std::sqrt (e);
    };
    const double flat = spread (-1.0), asSung = spread (0.0), sharp = spread (1.0);
    INFO ("spread around the tilt: contrast -100 % " << flat << " dB, 0 % " << asSung << " dB, +100 % " << sharp << " dB");
    CHECK (flat < 0.5 * asSung);
    CHECK (sharp > 1.5 * asSung);

    // Freeze: a second vowel comes out with the formants of the first one.
    auto two = voice (0.6, f0);
    const auto second = voice (1.0, f0, 1.3);
    two.insert (two.end(), second.begin(), second.end());
    p = neutral();
    p.formantFreeze = true;
    const auto y = renderLive (two, p).out;
    const double first = envelopeError (y, f0, 1.0, 0.95), sung = envelopeError (y, f0, 1.3, 0.95);
    INFO ("frozen: " << first << " dB from the first vowel, " << sung << " dB from the one being sung");
    CHECK (first < 2.0);
    CHECK (first < 0.55 * sung);
}

TEST_CASE ("The Live formant filter leaves tones without harmonics and small corrections alone", "[live][formant][transparency]")
{
    // A whistle has no formants: only the pitch moves, at the same level as without the filter.
    std::vector<float> tone ((std::size_t) (1.2 * kFs));
    for (double hz : { 400.0, 880.0 })
        for (double cents : { -300.0, 300.0 })
        {
            for (std::size_t i = 0; i < tone.size(); ++i)
                tone[i] = (float) (0.25 * std::sin (kTwoPi * hz * (double) i / kFs));
            auto p = neutral();
            p.correction.transposeCents = cents;
            const double worst = largestDifference (renderLive (tone, p).out, renderLive (tone, p, false).out);
            INFO (hz << " Hz, " << cents << " cents: largest difference " << worst);
            CHECK (worst < 1.0e-5);
        }

    // A correction of 15 cents stays a pure delay line; one of 30 does not since 0.8.0, but still does in a session of 0.7.0.
    ZviaParameters p;
    p.correction.retuneMs = 0.0;
    auto x = voice (1.0, 220.0 * centsToRatio (15.0));
    CHECK (largestDifference (renderLive (x, p).out, renderLive (x, p, false).out) < 1.0e-5);
    x = voice (1.0, 220.0 * centsToRatio (30.0));
    CHECK (largestDifference (renderLive (x, p).out, renderLive (x, p, false).out) > 1.0e-3);
    CHECK (largestDifference (renderLive (x, p, true, kFs, true).out, renderLive (x, p, false, kFs, true).out) < 1.0e-5);
}

TEST_CASE ("A small correction in Live keeps the balance of a voice whose loudest harmonic towers over the next one", "[live][formant]")
{
    // A sung vowel of a bass with a resonance on the third harmonic and 45 dB less on the fourth (VocalSet, m9). Up to 0.7.0 the filter lifted the
    // third by 2 dB against the first two; a tracker then heard it as the note.
    std::vector<double> amps;
    for (double db : { -16.5, -9.1, -0.7, -46.6, -42.2, -39.7, -42.2, -24.2, -51.8, -52.7, -55.7, -65.1 })
        amps.push_back (std::pow (10.0, db / 20.0));
    const double f0 = 345.0;
    const auto x = harmonicTone (kFs, 1.2, [f0] (double) { return f0; }, amps, 0.2);
    for (double cents : { -50.0, 50.0 })
    {
        auto p = neutral();
        p.correction.transposeCents = cents;
        const double g = f0 * centsToRatio (cents);
        const auto balance = [&] (const std::vector<float>& y, double f, int h) { return levelAt (y, 3.0 * f, 0.6) - levelAt (y, h * f, 0.6); };
        const auto moved = [&] (const std::vector<float>& y) {
            double worst = 0.0;
            for (int h : { 1, 2 })
                worst = std::max (worst, std::abs (balance (y, g, h) - balance (x, f0, h)));
            return worst;
        };
        const double now = moved (renderLive (x, p).out), before = moved (renderLive (x, p, true, kFs, false, 0.0).out);
        INFO (cents << " cents: the third harmonic against the first two moved by " << now << " dB, with a gain at every frequency by " << before);
        CHECK (now < 1.3); // the envelope itself moves it by up to 1.1
        if (cents < 0.0)
            CHECK (before > 1.5);
    }
}

TEST_CASE ("Live passes DC, and a sudden silence leaves no tail", "[live][formant][dc]")
{
    // The formant filter must not leave a slow residue of the DC estimate behind (0.5.0 pre-release defect).
    auto x = voice (1.2, 220.0);
    const std::size_t cut = (std::size_t) (0.8 * kFs);
    std::fill (x.begin() + (std::ptrdiff_t) cut, x.end(), 0.0f);
    for (double cents : { -500.0, 500.0 })
    {
        auto p = neutral();
        p.correction.transposeCents = cents;
        const auto y = renderLive (x, p).out;
        // Nothing but the engine's delay (which grows while it lowers the pitch) and the filter's own taps: silence
        // within 20 ms, like any EQ.
        double tail = 0.0;
        for (std::size_t i = cut + (std::size_t) (0.020 * kFs); i < y.size(); ++i)
            tail = std::max (tail, std::abs ((double) y[i]));
        INFO (cents << " cents: largest sample from 20 ms after the cut " << tail);
        CHECK (tail < 1.0e-9);

        auto offset = voice (1.2, 220.0);
        for (auto& v : offset)
            v += 0.05f;
        const auto z = renderLive (offset, p).out;
        double mean = 0.0;
        const std::size_t from = (std::size_t) (0.4 * kFs), n = (std::size_t) (0.6 * kFs);
        for (std::size_t i = from; i < from + n; ++i)
            mean += z[i] / (double) n;
        INFO (cents << " cents: DC out " << mean);
        CHECK (std::abs (mean - 0.05) < 5.0e-4);
    }
}

TEST_CASE ("A few samples that are not numbers leave the output finite and the voice as it was", "[live][robust]")
{
    // A broken host or plug-in before this one: NaN and infinity in the input. They continue the last good sample, so
    // the output stays finite and, once the engine has passed them, it is the output of the clean input - the same
    // waveform, at most a splice or two away (a resampling engine may splice at another period: 0.5.0 turned the bad
    // samples into zeros, which did that more often and left a larger difference).
    const auto clean = voice (1.2, 220.0);
    auto bad = clean;
    bad[12000] = std::numeric_limits<float>::quiet_NaN();
    bad[24000] = std::numeric_limits<float>::infinity();
    bad[36001] = -std::numeric_limits<float>::infinity();
    for (double cents : { 0.0, 500.0, -300.0 })
    {
        auto p = neutral();
        p.correction.transposeCents = cents;
        const auto a = renderLive (clean, p).out, b = renderLive (bad, p).out;
        for (const float v : b)
            REQUIRE (std::isfinite (v));
        // 40000 - 56000: well after the last bad sample. The best alignment within two periods of 220 Hz.
        double best = 1.0e30, energy = 0.0;
        int lag = 0;
        for (int L = -436; L <= 436; ++L)
        {
            double e = 0.0;
            for (std::size_t i = 40000; i < 56000; ++i)
                e += std::pow ((double) a[i] - (double) b[(std::size_t) ((long long) i + L)], 2.0);
            if (e < best)
            {
                best = e;
                lag = L;
            }
        }
        for (std::size_t i = 40000; i < 56000; ++i)
            energy += (double) a[i] * a[i];
        const double residualDb = 10.0 * std::log10 (best / energy + 1.0e-30);
        INFO (cents << " cents: shift " << lag << " samples, residual " << residualDb << " dB");
        CHECK (residualDb < -25.0);
        if (cents == 0.0)
            CHECK (lag == 0);
    }
}

TEST_CASE ("The Formant knob works in every quality and with every engine, in tune or not", "[formant][knob]")
{
    struct Case
    {
        QualityMode quality;
        ResynthesisEngine engine;
    };
    for (const auto& c : { Case { QualityMode::Live, ResynthesisEngine::Auto }, Case { QualityMode::Standard, ResynthesisEngine::Auto },
                           Case { QualityMode::Standard, ResynthesisEngine::Voice }, Case { QualityMode::Standard, ResynthesisEngine::Spectral },
                           Case { QualityMode::Standard, ResynthesisEngine::Hnm }, Case { QualityMode::High, ResynthesisEngine::Auto },
                           Case { QualityMode::Ultra, ResynthesisEngine::Auto } })
        for (double f0 : { 196.0, 199.5 }) // G3, and 31 cents above it: with and without a correction to make
            for (double knob : { -300.0, 300.0 })
            {
                CAPTURE ((int) c.quality, (int) c.engine, f0, knob);
                auto x = voice (2.0, f0);
                auto z = std::make_unique<ZviaProcessor>();
                ZviaParameters p;
                p.correction.formantShiftCents = knob;
                z->setParameters (p);
                z->prepare (kFs, 512, 1, { c.quality, 65.0, 1100.0, c.engine });
                for (std::size_t pos = 0; pos < x.size(); pos += 512)
                {
                    float* ch[1] { x.data() + pos };
                    z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
                }
                const double moved = envelopeError (x, 196.0, centsToRatio (knob), 1.2), still = envelopeError (x, 196.0, 1.0, 1.2);
                CHECK (moved < 2.5);
                CHECK (still > 2.0 * moved);
            }
}
