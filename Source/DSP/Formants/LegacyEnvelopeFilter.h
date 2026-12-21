#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Core/Svf.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** The Formant Contrast / Freeze filter of 0.4.1, kept unchanged (class renamed) so that a session saved before 0.5.0
    sounds as it did. Everything else uses EnvelopeFilter.

    Engine-independent spectral-envelope processing for the period-based engines (PSOLA, HNM):
    Formant Contrast and Formant Freeze as a time-varying minimum-phase FIR on the engine output
    (docs/MATHEMATICAL_MODEL.md section 8.3).

    Every kHop output samples the input envelope is estimated around the input sample that is
    leaving the engine latency (LPC of order 18 at ~16 kHz on a 32 ms Hann window, so the filter is
    aligned with the audio it shapes and adds no latency), warped by the formant ratio beta the
    engine applies (E_out(f) = E_in(f / beta)). Target: T = E_out, or the frozen envelope (captured
    after 6 consecutive voiced updates, also warped); contrast scales T around its linear trend in
    log frequency over 150 Hz - 6 kHz (formant peaks sharpened or flattened, overall tilt kept).
    Gain ln G = T' - E_out, tapered to 0 below 80 Hz and above 7.5 kHz, energy-neutral over
    300 Hz - 4 kHz, limited to -24 / +18 dB; minimum-phase FIR (folded real cepstrum, 512-point
    grid, 256 taps); coefficients interpolated towards each new design every 32 samples. Off:
    bit-exact pass-through. Real time: no allocation after prepare(). */
class LegacyEnvelopeFilter
{
public:
    static constexpr int kTaps = 256;
    static constexpr int kGrid = 512;
    static constexpr int kHop = 256;
    static constexpr int kMaxChannels = 2;

    void prepare (double sampleRate, int numChannels, int latencySamples);
    void reset() noexcept;
    void setProcessing (double contrast, bool freeze) noexcept
    {
        envContrast = std::clamp (contrast, -1.0, 1.0);
        envFreeze = freeze;
        if (! freeze)
        {
            frozenValid = false;
            voicedUpdates = 0;
        }
    }

    /** True while filtering (including the fade back to identity after switching off). */
    [[nodiscard]] bool isActive() const noexcept { return envContrast != 0.0 || envFreeze || ! identity; }
    [[nodiscard]] bool isFrozen() const noexcept { return frozenValid; }

    /** Engine input (mono, AC) of the current sample. */
    void pushInput (double monoIn) noexcept;

    /** Filters the engine output of the current sample in place. beta: formant ratio the engine
        applies to that sample; voiced: analysis voicing at that sample. */
    void process (double* io, int numChannels, double beta, bool voiced) noexcept;

private:
    void design (double beta, bool voiced) noexcept;
    [[nodiscard]] double warped (const std::array<double, kGrid / 2 + 1>& env, int k, double beta) const noexcept;

    double fs = 48000.0;
    int channels = 1, latency = 0;
    int decimation = 3;
    double lpcRate = 16000.0;
    Decimator decimator;
    std::vector<double> ring;
    int ringMask = 0;
    long long inputCount = 0, decimatedCount = 0;

    static constexpr int kOrder = 18;
    static constexpr int kWindow = 512;
    std::array<double, kWindow> hann {};
    std::array<double, kGrid / 2 + 1> logEnv {}, logFrozen {}, logGain {};
    bool frozenValid = false;
    int voicedUpdates = 0;

    Fft fft;
    std::vector<std::complex<double>> work;
    std::array<double, kTaps> hCurrent {}, hTarget {}, hStart {};
    int interpStep = 0;         // 0..kHop/32 steps of the coefficient interpolation
    bool identity = true;       // current filter is the unit impulse
    int hopCounter = 0;
    std::array<std::array<double, kTaps>, kMaxChannels> history {};
    int historyPos = 0;

    double envContrast = 0.0;
    bool envFreeze = false;
};

} // namespace zygote::tune
