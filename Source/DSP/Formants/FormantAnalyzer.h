#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Core/Svf.h"

#include <array>
#include <vector>

namespace zygote::tune
{
/** Spectral-envelope snapshot for the formant monitor (docs/MATHEMATICAL_MODEL.md section 7.3). */
struct FormantSnapshot
{
    static constexpr int kBins = 96;                   // log-spaced 100 Hz .. 5 kHz
    std::array<float, kBins> inputDb {}, outputDb {};  // level-normalised envelopes (dB)
    std::array<float, 3> inputHz {}, outputHz {};      // F1..F3 candidates (0 = not found)
    float confidence = 0.0f;                           // 0..1 (low for high voices, noise, silence)
    float displacementPct = 0.0f;                      // mean |F_out / F_in - 1| over F1, F2
    float differenceDb = 0.0f;                         // RMS envelope difference 200 Hz .. 4 kHz
    bool valid = false;

    [[nodiscard]] static double binHz (int i) noexcept { return 100.0 * std::pow (50.0, i / (double) (kBins - 1)); }
};

/** Formant Intelligence monitor: LPC spectral envelopes (autocorrelation method, Levinson-Durbin,
    order 14 on the 10-12 kHz decimated signal, 1 - 0.9 z^-1 pre-emphasis, 30 ms Hann frame every
    20 ms) of the input and of the processed output, F1-F3 picked as the first envelope peaks above
    200 Hz, an envelope-difference and a formant-displacement measure. Confidence follows the
    voicing and falls for F0 above ~300 Hz, where LPC formant estimates are known to be pulled
    towards harmonics (docs/RESEARCH.md). For display and verification only: it never changes the
    audio. prepare() allocates; push() never does. */
class FormantAnalyzer
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;

    /** Feeds one input and one output mono sample; returns true when a new snapshot is ready. */
    bool push (double input, double output, double f0Hz, double voicing) noexcept;
    [[nodiscard]] const FormantSnapshot& snapshot() const noexcept { return snap; }

    static constexpr int kOrder = 14;

private:
    bool envelope (const std::vector<double>& ring, std::array<float, FormantSnapshot::kBins>& db, std::array<float, 3>& peaks) noexcept;

    double analysisRate = 24000.0;
    Decimator decIn, decOut;
    std::vector<double> ringIn, ringOut, frame, window;
    int ringMask = 0, write = 0, frameLength = 720, hop = 480, counter = 0;
    double lastF0 = 0.0, lastVoicing = 0.0;
    FormantSnapshot snap;
};

} // namespace zygote::tune
