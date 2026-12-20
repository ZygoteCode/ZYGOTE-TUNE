#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

double lastMeanHnr = 0.0, lastMeanPeriodicity = 0.0;

std::array<int, 5> states (const std::vector<float>& x, double minHz = 65.0, double maxHz = 1200.0)
{
    double hnr = 0.0, per = 0.0;
    int nv = 0;
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = minHz;
    s.maxHz = maxHz;
    a.prepare (kFs, s);
    std::array<int, 5> count {};
    PitchFrame f;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (f))
            if ((double) f.centreSample / kFs > 0.3)
            {
                ++count[(std::size_t) f.voiceState];
                if (f.voiced)
                {
                    hnr += f.hnrDb;
                    per += f.periodicity;
                    ++nv;
                }
            }
    }
    lastMeanHnr = nv > 0 ? hnr / nv : 0.0;
    lastMeanPeriodicity = nv > 0 ? per / nv : 0.0;
    return count;
}

/** Creaky phonation: damped glottal pulses at 55-80 Hz with strong period irregularity. */
std::vector<float> fry (double seconds)
{
    std::vector<float> x ((std::size_t) (seconds * kFs), 0.0f);
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> period (1.0 / 80.0, 1.0 / 55.0);
    for (double t = 0.01; t < seconds - 0.05; t += period (rng))
    {
        const auto start = (std::size_t) (t * kFs);
        for (std::size_t i = 0; i < 1200 && start + i < x.size(); ++i)
        {
            const double u = i / kFs;
            x[start + i] += (float) (0.4 * std::exp (-u * 180.0) * std::sin (2.0 * 3.14159265 * 600.0 * u)
                                     + 0.25 * std::exp (-u * 250.0) * std::sin (2.0 * 3.14159265 * 1400.0 * u));
        }
    }
    return x;
}
} // namespace

TEST_CASE ("Phonation: modal, breathy and head voice are told apart", "[analysis][phonation]")
{
    const auto modal = states (vowel (kFs, 1.2, [] (double) { return 196.0; }));
    INFO ("modal vowel: modal " << modal[1] << ", breathy " << modal[2] << ", head " << modal[3] << ", fry " << modal[4]);
    CHECK (modal[1] > 4 * (modal[2] + modal[3] + modal[4]));

    auto noisy = vowel (kFs, 1.2, [] (double) { return 196.0; });
    addNoise (noisy, 0.5, 11);
    const auto breathy = states (noisy);
    INFO ("breathy vowel: modal " << breathy[1] << ", breathy " << breathy[2] << ", head " << breathy[3] << ", mean HNR " << lastMeanHnr << " dB, periodicity " << lastMeanPeriodicity);
    CHECK (breathy[2] > breathy[1]);

    const auto falsetto = states (harmonicTone (kFs, 1.2, [] (double) { return 440.0; }, { 1.0, 0.22, 0.08, 0.03 }));
    INFO ("falsetto-like tone: modal " << falsetto[1] << ", head " << falsetto[3]);
    CHECK (falsetto[3] > 4 * falsetto[1]);
}

TEST_CASE ("Vocal fry is recognised and never corrected", "[analysis][phonation]")
{
    const auto x = fry (1.5);
    const auto st = states (x, 40.0, 400.0);
    const int voiced = st[1] + st[2] + st[3] + st[4];
    INFO ("fry: voiced frames " << voiced << ", classified fry " << st[4] << ", modal " << st[1]);
    CHECK ((voiced == 0 || st[4] * 2 >= voiced));

    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (kFs, 512, 1, { QualityMode::Standard, 40.0, 400.0 });
    ZviaParameters p;
    p.correction.retuneMs = 0.0;
    z->setParameters (p);
    auto y = x;
    double worst = 0.0;
    int fryFrames = 0;
    for (std::size_t pos = 0; pos < y.size(); pos += 512)
    {
        float* ch[1] { y.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, y.size() - pos));
        CorrectionFrame f;
        while (z->popFrame (f))
            if (f.voiceState == VoiceState::Fry && (double) f.time / kFs > 0.4)
            {
                ++fryFrames;
                worst = std::max (worst, std::abs (f.shiftCents));
            }
    }
    INFO ("fry frames in the engine " << fryFrames << ", largest shift there " << worst << " cents");
    CHECK (worst < 20.0); // the correction glides out (5 ms) and stays out
}
