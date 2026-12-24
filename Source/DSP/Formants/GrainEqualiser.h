#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Core/RealFft.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** What a pitch-synchronous grain loses, in closed form (docs/MATHEMATICAL_MODEL.md 7.3).

    PSOLA reads the spectrum of a two-period Hann grain at the harmonics of the new pitch. Between two harmonics c_h and c_(h+1) of the
    voice that spectrum is W(u) c_h + W(1-u) c_(h+1): it only reaches the envelope drawn through them when both have the same phase at
    the mark; otherwise the new harmonic comes out weaker, up to nothing at all. The complex amplitudes of the harmonics, from the two
    periods around the mark, say exactly how much, without looking at the output:

        ln G_k = ln E(p) - ln | sum_m c_m W(p - m) |,   p = k r / beta,   W(v) = sinc (2 v) / (1 - 4 v^2)

    E: log-linear through |c_h|; r: pitch ratio; beta: formant ratio. On top, one gain for all harmonics keeps the power of the voice.

    Noise loses nothing this way (its phases are new in every grain), so breath and consonants must be left alone. A periodic sound is
    (c_h + c_(h+1)) / 2 half-way between two harmonics; the square of the distance from there, against the level around, is 0 for a voice and
    1/4 for noise, and ln G_k counts as far as it is near 0. No allocation after prepare(). */
class GrainEqualiser
{
public:
    static constexpr int kMaxHarmonics = 120;

    void prepare();

    /** The harmonics of the two periods around `centre` (index into ring, a power of two long; newest: the last valid index).
        False: not enough signal, or silence. */
    bool measure (const std::vector<double>& ring, long long newest, double centre, double period) noexcept;

    /** ln G at the harmonics of the new pitch, k = 1..count (index 0 repeats the first), for the grains just measured.
        maxPosition: harmonics of the input beyond it are not believed (they would be noise). Returns count. */
    int gains (double pitchRatio, double formantRatio, double maxPosition, std::array<double, 2 * kMaxHarmonics + 1>& lnGain) noexcept;

    /** ln of the gain for all frequencies that goes with them: the power of the voice spread over other harmonics. */
    [[nodiscard]] double power() const noexcept { return lnPower; }

private:
    static constexpr int kPoints = 512; // in two periods
    static constexpr int kTaps = 12, kPhases = 64;
    static constexpr double kDip = 12.0 * 0.1151292546;  // an isolated harmonic this far under its neighbours is a missing partial
    static constexpr double kMost = 12.0 * 0.1151292546; // never more than this for one harmonic

    RealFft fft;
    std::vector<double> table; // windowed sinc, kPhases + 1 rows of kTaps
    std::array<double, kPoints> hann {}, x {};
    std::array<std::complex<double>, kPoints / 2 + 1> spectrum {};
    std::array<std::complex<double>, kMaxHarmonics + 4> c {}; // c[0]: nothing at 0 Hz
    std::array<double, kMaxHarmonics + 2> lnLevel {}, lnEnvelope {}, periodic {}; // periodic: 1 voice .. 0 noise, between h and h + 1
    int count = 0;
    double lnPower = 0.0;
};
} // namespace zygote::tune
