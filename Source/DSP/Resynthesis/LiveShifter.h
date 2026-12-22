#pragma once

#include "DSP/Core/MathUtils.h"

#include <array>
#include <vector>

namespace zygote::tune
{
/** ZVIA low-latency engine for tracking (docs/MATHEMATICAL_MODEL.md section 8.3): a variable-rate
    delay-line reader with pitch-synchronous splices.

    The read head advances r samples per input sample (r = 2^(shift/1200)), so the delay d changes
    by (1 - r) per sample. When d leaves [dMin, dMin + P] (P = current period) the head jumps by
    about one period - the waveform repeats there, so the splice is nearly seamless - with the
    exact jump chosen by maximising the correlation between the two read positions (+-10 % of P)
    and a raised-cosine crossfade of ~1 ms. In unvoiced segments (r = 1) the delay is nudged
    towards the reported latency at an inaudible rate (<= 0.02 samples per sample), so the declared
    latency is the true average delay. Resampling moves the formants with the pitch: EnvelopeFilter puts
    them back after this engine. Latency ~ dMin + P_typ / 2 (about 3 ms at 48 kHz). */
class LiveShifter
{
public:
    static constexpr int kMaxChannels = 2;

    /** shortSplices: 0.5 ms crossfades instead of 1 ms, and a minimum delay 0.5 ms shorter (Low Latency). */
    void prepare (double sampleRate, int numChannels, double minHz, double maxHz, bool shortSplices = false);
    void reset() noexcept;

    /** Pushes one input frame and writes one output frame. periodSamples is the current analysis
        period (ignored when unvoiced). */
    void process (const double* input, double* output, double ratio, double periodSamples, bool voiced) noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }

    /** The splice rule of 0.4.1 (a held note of a low voice also spliced at rest): sessions saved before 0.5.0. */
    void setLegacy (bool on) noexcept { legacy = on; }
    [[nodiscard]] double delayedInput (int channel) const noexcept;
    [[nodiscard]] double currentDelay() const noexcept { return delay; }

private:
    [[nodiscard]] double read (int channel, double d) const noexcept;
    [[nodiscard]] double spliceCorrelation (double dFrom, double dTo, int back, int fwd) const noexcept;
    void startSplice (double newDelay) noexcept;

    double fs = 48000.0, periodDefault = 480.0, maxPeriod = 960.0;
    int channels = 1, latency = 0, fadeLength = 48;
    double dMin = 52.0;
    std::array<std::vector<double>, kMaxChannels> ring;
    long long mask = 0, now = -1;

    double delay = 0.0, oldDelay = 0.0;
    int fadePos = -1;
    bool legacy = false;
};

} // namespace zygote::tune
