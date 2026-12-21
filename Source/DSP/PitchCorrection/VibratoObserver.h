#pragma once

#include <array>
#include <complex>

namespace zygote::tune
{
/** Splits a pitch track into centre and vibrato without knowing the notes and without looking ahead
    (docs/MATHEMATICAL_MODEL.md section 5.11).

    For each of nine rates (4 - 8 Hz) an observer models the pitch as a constant plus a rotating phasor and
    corrects both with the prediction error. Its poles are placed by design: the constant follows a step in
    ~12 ms, the phasor builds up over ~80 ms. At the rate of the vibrato the centre has a zero, so once
    the vibrato is known it disappears from the centre completely, whatever its extent. The rate with the
    smallest error wins. The share says how much of the movement is a vibrato: it must explain the pitch
    better than a plain glide does, and it must last (the phasor also rings after a jump, but dies away).
    No allocation. */
class VibratoObserver
{
public:
    struct State
    {
        double centre = 0.0;  // cents
        double vibrato = 0.0; // cents, at the newest frame
        double share = 0.0;   // 0..1
        double hint = 0.0;    // 0..1, the same without waiting for it to last: enough not to take it for a note change
        double rate = 0.0, extent = 0.0;
        std::complex<double> phasor; // the vibrato is 2 Re (phasor), turning by 2 pi rate per second
    };

    void prepare (double hopSeconds) noexcept;
    void reset() noexcept { frames = 0; }

    /** Next voiced frame (reset() after a pause). */
    const State& push (double cents) noexcept;
    [[nodiscard]] const State& get() const noexcept { return state; }

    /** Phasor that the observer tuned to observerHz settles on for a vibrato of phasor 1 at hz: 1 at its own
        rate, turned and scaled a little next to it. Dividing by it gives the vibrato back exactly. */
    [[nodiscard]] std::complex<double> response (double observerHz, double hz) const noexcept;

private:
    static constexpr int kRates = 9;
    struct Rate
    {
        double hz = 0.0, centreGain = 0.0;
        std::complex<double> turn, gain;                 // rotation per frame, gain of the phasor
        double centre = 0.0, error = 0.0;                // prediction of the constant, smoothed squared error
        std::complex<double> phasor;
    };
    std::array<Rate, kRates> rates {};
    double centrePole = 0.0, errorPole = 0.0;
    double plain = 0.0, plainSlope = 0.0, plainError = 0.0; // the same for a glide without vibrato
    double still = 0.0, stillError = 0.0;                // ... and for a held note
    double lasting = 0.0;                                // slow lower envelope of the extent
    double lastingPole = 0.0, glidePole = 0.0, phasorPole = 0.0, hop = 0.0025;
    std::array<double, 12> recent {};                    // the last 30 ms: a vibrato is never still that long
    int frames = 0, best = 3;
    State state;
};
} // namespace zygote::tune
