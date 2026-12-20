#pragma once

#include "DSP/Core/MathUtils.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace zygote::test
{
using zygote::tune::kPi;
using zygote::tune::kTwoPi;

/** Deterministic white noise in [-1, 1] (64-bit LCG, high bits). */
struct Noise
{
    std::uint64_t state = 0x9E3779B97F4A7C15ull;
    double next() noexcept
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return ((double) (state >> 11) / 9007199254740992.0) * 2.0 - 1.0;
    }
};

/** Harmonic tone with an arbitrary F0 trajectory (phase-accumulated, so glides and vibrato are
    exact). amps[h-1] is the amplitude of harmonic h. */
inline std::vector<float> harmonicTone (double fs, double seconds, const std::function<double (double)>& f0At,
                                        const std::vector<double>& amps, double gain = 0.3)
{
    const int n = (int) std::lround (fs * seconds);
    std::vector<float> out ((std::size_t) n);
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double f0 = f0At (i / fs);
        double s = 0.0;
        for (std::size_t h = 0; h < amps.size(); ++h)
            if ((h + 1) * f0 < 0.48 * fs)
                s += amps[h] * std::sin ((double) (h + 1) * phase);
        out[(std::size_t) i] = (float) (gain * s);
        phase += kTwoPi * f0 / fs;
        if (phase > kTwoPi * 1000.0)
            phase -= kTwoPi * 1000.0;
    }
    return out;
}

/** Vowel-like voice: band-limited sawtooth-like source (harmonic amplitudes 1/h, which is close to
    a glottal-flow derivative tilt) shaped by three formant resonances (simple spectral weighting),
    so that the harmonic around F1 can dominate the fundamental as in real voices. */
inline std::vector<float> vowel (double fs, double seconds, const std::function<double (double)>& f0At,
                                 double f1 = 700.0, double f2 = 1200.0, double f3 = 2600.0, double gain = 0.25)
{
    const int n = (int) std::lround (fs * seconds);
    std::vector<float> out ((std::size_t) n);
    double phase = 0.0;
    auto resonance = [] (double f, double fc, double bw) {
        const double x = (f - fc) / (0.5 * bw);
        return 1.0 / std::sqrt (1.0 + x * x);
    };
    for (int i = 0; i < n; ++i)
    {
        const double f0 = f0At (i / fs);
        double s = 0.0;
        for (int h = 1; h * f0 < std::min (0.48 * fs, 6000.0); ++h)
        {
            const double f = h * f0;
            const double env = 0.15 + resonance (f, f1, 110.0) + 0.6 * resonance (f, f2, 140.0) + 0.35 * resonance (f, f3, 200.0);
            s += env / h * std::sin (h * phase);
        }
        out[(std::size_t) i] = (float) (gain * s);
        phase += kTwoPi * f0 / fs;
        if (phase > kTwoPi * 1000.0)
            phase -= kTwoPi * 1000.0;
    }
    return out;
}

inline void addNoise (std::vector<float>& x, double rmsRelative, std::uint64_t seed = 1)
{
    double e = 0.0;
    for (float v : x)
        e += (double) v * v;
    const double rms = std::sqrt (e / std::max<std::size_t> (1, x.size()));
    Noise noise;
    noise.state ^= seed * 0x632BE59BD9B4E019ull;
    const double k = rms * rmsRelative * std::sqrt (3.0); // uniform noise rms = 1/sqrt(3)
    for (float& v : x)
        v = (float) (v + k * noise.next());
}

inline double centsBetween (double a, double b)
{
    return 1200.0 * std::log2 (a / b);
}

} // namespace zygote::test
