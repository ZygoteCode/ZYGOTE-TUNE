// zygote_tune_perf - CPU cost of the ZVIA engine per quality mode (process() only, no I/O).
//
//   zygote_tune_perf [seconds] [repeats]            prints the real-time factor and the % of one core per mode
//   zygote_tune_perf [seconds] [repeats] transpose  the same with a transposition of +300 cents (formants at work)
//
// The cost is the thread CPU time (Windows) of the fastest of `repeats` runs, so other programs on a
// loaded machine inflate it far less than wall-clock time (which is printed as well).

#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/PitchDetection/PolyphonyAnalyzer.h"
#include "DSP/ZviaProcessor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

using namespace zygote::tune;

namespace
{
double threadSeconds()
{
#if defined(_WIN32)
    FILETIME created, exited, kernel, user;
    if (GetThreadTimes (GetCurrentThread(), &created, &exited, &kernel, &user) != 0)
    {
        auto toSeconds = [] (const FILETIME& t) {
            return (double) ((static_cast<unsigned long long> (t.dwHighDateTime) << 32) | t.dwLowDateTime) * 1.0e-7;
        };
        return toSeconds (kernel) + toSeconds (user);
    }
#endif
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

int main (int argc, char** argv)
{
    const double seconds = argc > 1 ? std::atof (argv[1]) : 20.0;
    const int repeats = argc > 2 ? std::max (1, std::atoi (argv[2])) : 3;
    const bool transposed = argc > 3 && std::string (argv[3]) == "transpose";
    const bool limiter = ! (argc > 3 && std::string (argv[3]) == "nolimiter"); // research: cost of the output stage
    if (argc > 3 && std::string (argv[3]) == "profile")
    {
        // research: cost of the pitch analyser and of its multi-F0 stage alone (48 kHz input)
        const double fs = 48000.0;
        const int n = (int) (seconds * fs);
        std::vector<double> x ((std::size_t) n);
        double phase = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / fs;
            phase += kTwoPi * centsToHz (5725.0 + 100.0 * std::floor (std::fmod (t, 4.0)) + 60.0 * std::sin (2.0 * kPi * 5.5 * t)) / fs;
            double v = 0.0;
            for (int k = 1; k < 24; ++k)
                v += std::sin (k * phase) / k;
            x[(std::size_t) i] = 0.15 * v;
        }
        double best = 1.0e30;
        for (int rep = 0; rep < repeats; ++rep)
        {
            PitchAnalyzer a;
            PitchAnalyzerSettings st;
            st.minHz = 65.0;
            st.maxHz = 1200.0;
            st.lookaheadFrames = 4;
            a.prepare (fs, st);
            PitchFrame f;
            const double c0 = threadSeconds();
            for (int i = 0; i < n; ++i)
            {
                a.pushSample (x[(std::size_t) i]);
                while (a.popFrame (f)) {}
            }
            best = std::min (best, threadSeconds() - c0);
        }
        std::printf ("pitch analyser (lag 4, with multi-F0): %5.2f %% of one core\n", 100.0 * best / seconds);
        best = 1.0e30;
        for (int rep = 0; rep < repeats; ++rep)
        {
            PolyphonyAnalyzer pa;
            pa.prepare (24000.0, 65.0, 1200.0);
            const double c0 = threadSeconds();
            for (int i = 0; i + 1 < n; i += 2)
            {
                pa.push (x[(std::size_t) i]);
                if ((i / 2) % 240 == 239)
                    pa.analyse (0.9, 0.0, 0.0);
            }
            best = std::min (best, threadSeconds() - c0);
        }
        std::printf ("multi-F0 stage alone (24 kHz, every 10 ms): %5.2f %% of one core\n", 100.0 * best / seconds);
        return 0;
    }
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
            double cpu = 1.0e30, wall = 1.0e30;
            for (int rep = 0; rep < repeats; ++rep)
            {
                const auto owner = std::make_unique<ZviaProcessor>(); // large: never on the stack
                auto& z = *owner;
                ZviaParameters p;
                p.correction.humanize = 0.3;
                p.correction.vibratoDepthCents = 10.0;
                p.limiter = limiter;
                p.correction.transposeCents = transposed ? 300.0 : 0.0;
                z.setParameters (p);
                z.prepare (fs, 512, 2, { q, 65.0, 1200.0 });
                auto a = l, b = r;
                const double c0 = threadSeconds();
                const auto t0 = std::chrono::steady_clock::now();
                for (int pos = 0; pos < n; pos += 512)
                {
                    float* ch[2] { a.data() + pos, b.data() + pos };
                    z.process (ch, 2, std::min (512, n - pos));
                }
                wall = std::min (wall, std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count());
                cpu = std::min (cpu, threadSeconds() - c0);
            }
            std::printf ("%6.1f kHz  %-8s  real-time factor %6.1f  ->  %5.2f %% of one core (stereo, CPU time; wall %5.2f %%)\n", fs / 1000.0,
                         qualityName (q), seconds / cpu, 100.0 * cpu / seconds, 100.0 * wall / seconds);
        }
    }
    return 0;
}
