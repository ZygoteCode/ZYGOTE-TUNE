#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

struct Render
{
    double medianHz = 0.0;
    double meanWeight = 0.0;
    int latency = 0;
};

Render render (ResynthesisEngine engine, double noiseRms)
{
    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (kFs, 512, 1, { QualityMode::Standard, 70.0, 1100.0, engine });
    z->setParameters ({});
    auto x = vowel (kFs, 1.6, [] (double) { return 220.0 * std::exp2 (35.0 / 1200.0); });
    if (noiseRms > 0.0)
        addNoise (x, noiseRms, 7);
    Render r;
    r.latency = z->getLatencySamples();
    double wSum = 0.0;
    int wCount = 0;
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
        CorrectionFrame f;
        while (z->popFrame (f))
            if (f.voiced && (double) f.time / kFs > 0.4)
            {
                wSum += f.engineWeight;
                ++wCount;
            }
    }
    r.meanWeight = wCount > 0 ? wSum / wCount : 0.0;
    PitchAnalyzer a;
    a.prepare (kFs, {});
    std::vector<double> f0;
    PitchFrame fr;
    for (float s : x)
    {
        a.pushSample (s);
        while (a.popFrame (fr))
            if (fr.voiced && (double) fr.centreSample / kFs > 0.6)
                f0.push_back (fr.f0Hz);
    }
    if (! f0.empty())
    {
        std::nth_element (f0.begin(), f0.begin() + (long) f0.size() / 2, f0.end());
        r.medianHz = f0[f0.size() / 2];
    }
    return r;
}
} // namespace

TEST_CASE ("Every resynthesis engine tunes a detuned vowel end to end", "[zvia][hybrid]")
{
    for (auto e : { ResynthesisEngine::Auto, ResynthesisEngine::Voice, ResynthesisEngine::Spectral, ResynthesisEngine::Hnm })
    {
        const auto r = render (e, 0.0);
        INFO (engineName (e) << ": median " << r.medianHz << " Hz, latency " << r.latency);
        CHECK (std::abs (centsBetween (r.medianHz, 220.0)) < 6.0);
    }
}

TEST_CASE ("The hybrid engine prefers the voice engine on clean singing and the spectral engine on noisy input", "[zvia][hybrid]")
{
    const auto clean = render (ResynthesisEngine::Auto, 0.0);
    const auto noisy = render (ResynthesisEngine::Auto, 1.5);
    INFO ("mean spectral weight: clean " << clean.meanWeight << ", noisy " << noisy.meanWeight << "; noisy output median " << noisy.medianHz << " Hz");
    CHECK (clean.meanWeight < 0.15);
    CHECK (noisy.meanWeight > clean.meanWeight + 0.1);
    // At -3.5 dB SNR the confidence gate deliberately softens the correction of an uncertain
    // pitch: the output moves towards the note (input +35 cents) without reaching it.
    CHECK (std::abs (centsBetween (noisy.medianHz, 220.0)) < 30.0);
}

TEST_CASE ("Engines that use the spectral path share one latency of at least one STFT window", "[zvia][hybrid][latency]")
{
    for (double minHz : { 70.0, 200.0 })
    {
        auto voice = std::make_unique<ZviaProcessor>(), autoMode = std::make_unique<ZviaProcessor>(), spectral = std::make_unique<ZviaProcessor>();
        voice->prepare (kFs, 256, 2, { QualityMode::Standard, minHz, 1100.0, ResynthesisEngine::Voice });
        autoMode->prepare (kFs, 256, 2, { QualityMode::Standard, minHz, 1100.0, ResynthesisEngine::Auto });
        spectral->prepare (kFs, 256, 2, { QualityMode::Standard, minHz, 1100.0, ResynthesisEngine::Spectral });
        INFO ("min " << minHz << " Hz: voice " << voice->getLatencySamples() << ", auto " << autoMode->getLatencySamples());
        CHECK (autoMode->getLatencySamples() >= SpectralShifter::minimumLatency (kFs, minHz));
        CHECK (autoMode->getLatencySamples() == spectral->getLatencySamples());
        CHECK (voice->getLatencySamples() <= autoMode->getLatencySamples());
        auto harmonic = std::make_unique<ZviaProcessor>();
        harmonic->prepare (kFs, 256, 2, { QualityMode::Standard, minHz, 1100.0, ResynthesisEngine::Hnm });
        CHECK (harmonic->getLatencySamples() >= HnmShifter::minimumLatency (kFs, minHz));
    }
    auto live = std::make_unique<ZviaProcessor>();
    live->prepare (kFs, 256, 2, { QualityMode::Live, 70.0, 1100.0, ResynthesisEngine::Auto });
    CHECK (live->getLatencySamples() < 400); // Live keeps the low-latency engine whatever the choice
}
