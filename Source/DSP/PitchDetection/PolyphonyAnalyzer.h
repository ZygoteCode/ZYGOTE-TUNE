#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** Multi-F0 and ensemble analysis on a long window (docs/MATHEMATICAL_MODEL.md section 10.1).

    Every call to analyse() (the pitch analyser calls it every 4 frames, ~10 ms) takes the newest
    kWindow samples of the decimated analysis signal (~85 ms), Hann window, magnitude spectrum.
    Whitening: Y = max(0, sqrt|X| - local mean of sqrt|X| over +-100 Hz).
    Notes (Klapuri 2006): salience s(f) = sum_m (f + 27) / (m f + 320) max_{|k - m f / df| <= d_m} Y(k)
    over a 1/8-semitone grid; iterative estimation and cancellation (the bins around every harmonic
    of the chosen F0 are cleared) gives up to 3 F0s; a further F0 counts as a note when its
    salience is >= 0.45 of the first, it is not an octave equivalent of an accepted note, and at
    least 3 of its first 6 harmonics stand out in the residual. Polyphonic = 2+ notes for >= 3
    consecutive analyses (150 ms) with a stable second note, released after 10 analyses below. A
    further F0 equal (within half a semitone) to a main F0 of the last 1.5 s whose salience (on the
    whole spectrum) has fallen below 0.6 of its salience as the main note is the decaying reverb tail
    or legato overlap of a previous note, not a chord tone (a chord tone keeps its salience).
    Ensemble (unison choir, doubled takes): on harmonics 4..10 of the main F0 above 800 Hz, the
    excess spread of each partial over a steady sinusoid's main lobe (bins above -10 dB of the
    partial's peak only) in cents, averaged; over the last 20 analyses its mean must exceed 12 cents
    while the partials' centroid moves less than half of that (vibrato moves the centroid, a choir
    widens the partials). */
class PolyphonyAnalyzer
{
public:
    static constexpr int kWindow = 2048;

    struct Result
    {
        int notes = 1;
        bool polyphonic = false;
        bool ensemble = false;
        double mainHz = 0.0, secondHz = 0.0;
        double spreadCents = 0.0, motionCents = 0.0;
        double explained = 0.0; // share of the whitened spectrum on the notes' harmonics (2+ notes)
        int rawNotes = 1;       // notes before the explained-harmonicity gate
    };

    void prepare (double analysisRate, double minHz, double maxHz);
    void setFast (bool on) noexcept { fft.setFast (on); } // off: the transforms of 0.4.1 (sessions saved before 0.5.0)
    void reset() noexcept;
    void push (double x) noexcept;
    /** periodicity: of the analysis frame (1 - CMNDF); aperiodic frames (breath, noise) give no
        chord evidence, whatever random "notes" their spectrum suggests. */
    void analyse (double periodicity = 1.0, double trackedHz = 0.0, double trackedHz2 = 0.0) noexcept;
    [[nodiscard]] const Result& result() const noexcept { return res; }

private:
    [[nodiscard]] double salience (const std::vector<double>& y, double f) const noexcept;
    [[nodiscard]] double bestF0 (const std::vector<double>& y, double& sal) noexcept;
    void cancel (std::vector<double>& y, double f) const noexcept;
    [[nodiscard]] int supportedHarmonics (const std::vector<double>& y, double f) const noexcept;

    double rate = 24000.0, binHz = 24000.0 / kWindow, fLo = 55.0, fHi = 1200.0;
    std::vector<double> ring;
    long long count = 0;
    Fft fft;
    std::vector<std::complex<double>> work;
    std::vector<double> hann, power, comp, white, residual, prefix;
    std::vector<double> grid;
    // Per grid F0, the bin range and weight of every harmonic in salience(), fixed by prepare():
    // harmonics of grid[g] are entries [harmStart[g], harmStart[g + 1]). Same arithmetic as
    // salience(), so bestF0() returns exactly what the direct evaluation would, about 5x faster.
    struct HarmonicBand
    {
        int k0, k1;
        double weight;
        int level, k1b; // range-max query: max (table[level][k0], table[level][k1b]), k1b = k1 - 2^level + 1
        double rest = 0.0; // the weights from this harmonic up, together
    };
    std::vector<HarmonicBand> harmBands;
    std::vector<int> harmStart;
    int maxLevel = 0;
    std::vector<double> most;                  // largest value of the spectrum being searched from every bin up
    std::size_t hint = 0;                      // the note found last, on the grid
    std::vector<std::vector<double>> rangeMax; // sparse table of the spectrum being searched, levels 1..maxLevel

    int polyRun = 0;
    bool polyState = false;
    static constexpr int kMainHistory = 150; // ~1.5 s of main F0s: a second note equal to one is an echo
    std::array<double, kMainHistory> mainHist {}, mainSal {}; // main F0 and its salience then
    int mainPos = 0;
    std::array<double, 3> lastNotes {}; // notes (main and extra) of the previous analysis (stability)
    static constexpr int kHistory = 20;
    std::array<double, kHistory> spreadHist {}, centroidHist {};
    int histCount = 0, histPos = 0;
    Result res;
};

} // namespace zygote::tune
