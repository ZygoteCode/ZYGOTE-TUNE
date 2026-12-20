// zygote_tune_perf - CPU cost of the ZVIA engine per quality mode (process() only, no I/O).
//
//   zygote_tune_perf [seconds]      prints the real-time factor and the % of one core per mode

#include "DSP/ZviaProcessor.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace zygote::tune;

int main (int argc, char** argv)
{
    const double seconds = argc > 1 ? std::atof (argv[1]) : 20.0;
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        const int n = (int) (seconds * fs);
        std::vector<float> l ((std::size_t) n), r ((std::size_t) n);
        double phase = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            const double cents = 5700.0 + 100.0 * std::floor (std::fmod (t, 4.0)) + 60.0 * std::sin (2.0 * kPi * 5.5 * t) + 25.0;
            phase += kTwoPi * centsToHz (cents) / fs;
            double v = 0.0;
            for (int k = 1; k < 24; ++k)
                v += std::sin (k * phase) / k;
            l[(std::size_t) i] = r[(std::size_t) i] = (float) (0.15 * v);
        }
        for (auto q : { QualityMode::Live, QualityMode::Standard, QualityMode::High, QualityMode::Ultra })
        {
            ZviaProcessor z;
            ZviaParameters p;
            p.correction.humanize = 0.3;
            p.correction.vibratoDepthCents = 10.0;
            z.setParameters (p);
            z.prepare (fs, 512, 2, { q, 65.0, 1200.0 });
            auto a = l, b = r;
            const auto t0 = std::chrono::steady_clock::now();
            for (int pos = 0; pos < n; pos += 512)
            {
                float* ch[2] { a.data() + pos, b.data() + pos };
                z.process (ch, 2, std::min (512, n - pos));
            }
            const double el = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            std::printf ("%6.1f kHz  %-8s  real-time factor %6.1f  ->  %5.2f %% of one core (stereo)\n", fs / 1000.0, qualityName (q),
                         seconds / el, 100.0 * el / seconds);
        }
    }
    return 0;
}
