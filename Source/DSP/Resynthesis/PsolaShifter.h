#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Resynthesis/Tracks.h"

#include <array>
#include <vector>

namespace zygote::tune
{
/** ZVIA pitch-synchronous resynthesis (TD-PSOLA family, Moulines & Charpentier 1990), the
    low-latency engine (docs/MATHEMATICAL_MODEL.md section 8).

    Analysis marks: one per period on the mono analysis signal, placed by maximising the normalised
    cross-correlation with the previous period (phase-consistent marks; peak picking at voicing
    onsets or when the correlation is weak), at 5 ms spacing in unvoiced segments.
    Synthesis: marks spaced T0 / r (r = 2^(shift/1200)); each takes the nearest available analysis
    mark, extracts a two-period Hann grain (sub-sample positions, cubic interpolation), resampled by
    the formant ratio beta (grain time-scaled by 1/beta: beta = 1 keeps the spectral envelope,
    the defining property of PSOLA), and overlap-adds it. The sum of windows is tracked and the
    output divided by max(1, sum) so that dense grains (pitch up) do not raise the level, while
    pitch-down gaps are never amplified. Unvoiced grains are neither shifted nor formant-scaled.
    Latency is fixed at prepare() (>= 1.25 periods of the lowest F0); all channels share the marks,
    so the stereo image is preserved. No allocation after prepare(). */
class PsolaShifter
{
public:
    static constexpr int kMaxChannels = 2;
    static constexpr int kMaxMarks = 2048;

    void prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples);
    void reset() noexcept;

    /** Pushes input sample n (all channels plus the mono analysis value) and writes output sample
        n - latency. f0 gives the analysis F0 at input times; shift the planned transformation. */
    void process (const double* input, double mono, double* output, const F0Track& f0, const ShiftTrack& shift) noexcept;

    /** The grain chain of 0.4.1 (correction read at the output time of each grain, grains on the output grid also without
        voice): sessions saved before 0.5.0 sound as they did. */
    void setLegacy (bool on) noexcept { legacy = on; }
    /** The arithmetic of 0.7.0, bit for bit; off: a little less work, equal to rounding (1e-12). */
    void setExact (bool on) noexcept { exact = on; }

    /** Writes output sample n - latency + samples instead: for a filter that comes after it and has that delay. The latency must exceed
        the minimum by as much. */
    void setAhead (int samples) noexcept { ahead = std::clamp (samples, 0, std::max (0, latency - minimumLatency (fs, fs / t0Max))); }
    [[nodiscard]] int getAhead() const noexcept { return ahead; }

    /** Input delayed by the latency (the dry path of the consonant-preservation crossfade). */
    [[nodiscard]] double delayedInput (int channel) const noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }
    [[nodiscard]] static int minimumLatency (double sampleRate, double minHz) noexcept;

    struct Mark
    {
        double pos = 0.0, period = 0.0; // in input samples
        bool voiced = false;
    };

    /** The mark a grain heard `later` samples after input sample n - latency is cut around, and the analysis signal it was cut
        from (GrainEqualiser). False without voice there or before the first marks. */
    bool grainNear (double later, Mark& around) const noexcept;
    [[nodiscard]] const std::vector<double>& analysisRing() const noexcept { return mono; } // a power of two long, indexed by input time
    [[nodiscard]] long long newestInput() const noexcept { return now; }

private:

    void placeMarks (const F0Track& f0) noexcept;
    bool synthesise (const ShiftTrack& shift, long long outputTime) noexcept;
    [[nodiscard]] double correlation (long long a, long long b, int half, int stride) const noexcept;
    [[nodiscard]] double readCubic (const std::vector<double>& ring, double pos) const noexcept;
    [[nodiscard]] const Mark& mark (long long index) const noexcept { return marks[(std::size_t) (index % kMaxMarks)]; }
    [[nodiscard]] long long nearestAvailableMark (double s) noexcept;

    double fs = 48000.0, t0Max = 600.0, t0Min = 40.0, t0Unvoiced = 240.0;
    int channels = 1, latency = 0, stride = 1, ahead = 0;
    std::array<std::vector<double>, kMaxChannels> in, ola, windowSums;
    std::vector<double> mono;

    // Stereo image: the marks come from the mono mix, so a channel that lags the other by d samples
    // reads and places its grains d/2 later (the other d/2 earlier); each channel keeps its own
    // window sum, so every channel stays an exact partition of unity.
    void estimateChannelDelay() noexcept;
    std::array<double, kMaxChannels> channelDelay {};
    double interDelay = 0.0;
    int delayCountdown = 0;
    long long ringMask = 0, now = -1;

    std::array<Mark, kMaxMarks> marks {};
    long long markCount = 0, availableCount = 0, searchIndex = 0;
    double nextSynth = 0.0;
    bool legacy = false, exact = false;
    static constexpr int kDelayFrame = 1024;
    [[nodiscard]] int maxDelay() const noexcept { return std::max (1, (int) std::lround (0.0015 * fs)); } // samples between the channels: 1.5 ms
    std::vector<double> lineA, lineB; // the last samples of both channels in one piece
};

} // namespace zygote::tune
