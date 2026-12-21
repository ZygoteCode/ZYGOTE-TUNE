#include "DSP/PitchCorrection/VibratoObserver.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kCentreSeconds = 0.012, kPhasorSeconds = 0.080, kErrorSeconds = 0.080;
    constexpr double kGlideSeconds = 0.016, kLastingSeconds = 0.100;
}

void VibratoObserver::prepare (double hopSeconds) noexcept
{
    hop = std::clamp (hopSeconds, 0.0005, 0.02);
    centrePole = std::exp (-hop / kCentreSeconds);
    errorPole = std::exp (-hop / kErrorSeconds);
    glidePole = std::exp (-hop / kGlideSeconds);
    lastingPole = std::exp (-hop / kLastingSeconds);
    const double rho = phasorPole = std::exp (-hop / kPhasorSeconds);
    for (int j = 0; j < kRates; ++j)
    {
        auto& r = rates[(std::size_t) j];
        r.hz = 4.0 + 0.5 * j;
        const double w = kTwoPi * r.hz * hop;
        const std::complex<double> z (std::cos (w), std::sin (w));
        // Prediction error of p: N/D, N = (z - 1)(z^2 - 2 cos w z + 1), D = (z - centrePole)(z^2 - 2 rho cos w z + rho^2).
        // The gains are the residues of D/N at the poles of the model.
        r.turn = z;
        r.centreGain = (1.0 - centrePole) * (1.0 - 2.0 * rho * std::cos (w) + rho * rho) / (2.0 - 2.0 * std::cos (w));
        const auto D = (z - centrePole) * (z * z - 2.0 * rho * std::cos (w) * z + rho * rho);
        r.gain = D / ((z - 1.0) * (z - std::conj (z)));
    }
    reset();
}

std::complex<double> VibratoObserver::response (double observerHz, double hz) const noexcept
{
    // The update gives phasor = gain N/D z conj (turn) / (z - turn) at z = e^{jw}; the factor (z - turn) of N cancels.
    const auto unit = [this] (double f) { return std::complex<double> (std::cos (kTwoPi * f * hop), std::sin (kTwoPi * f * hop)); };
    const auto shape = [this] (std::complex<double> z, std::complex<double> turn) {
        return (z - 1.0) * (z - std::conj (turn)) / ((z - centrePole) * (z * z - 2.0 * phasorPole * turn.real() * z + phasorPole * phasorPole));
    };
    const auto turn = unit (observerHz), z = unit (hz);
    const auto r = shape (z, turn) / shape (turn, turn) * z * std::conj (turn);
    return std::abs (r) > 0.5 && std::abs (r) < 2.0 ? r : std::complex<double> (1.0, 0.0);
}

const VibratoObserver::State& VibratoObserver::push (double cents) noexcept
{
    if (frames == 0)
    {
        for (auto& r : rates)
        {
            r.centre = cents;
            r.phasor = 0.0;
            r.error = 0.0;
        }
        plain = cents;
        plainSlope = plainError = lasting = 0.0;
        still = cents;
        stillError = 0.0;
        best = 3;
    }
    ++frames;
    const double a = std::min (errorPole, (frames - 1.0) / frames);

    // Level and slope with a double pole: a steady glide leaves no error.
    const double miss = cents - (plain + plainSlope);
    plain += plainSlope + (1.0 - glidePole * glidePole) * miss;
    plainSlope += (1.0 - glidePole) * (1.0 - glidePole) * miss;
    plainError = miss * miss + a * (plainError - miss * miss);

    const double off = cents - still;
    still += (1.0 - centrePole) * off;
    stillError = off * off + a * (stillError - off * off);

    int now = best;
    for (int j = 0; j < kRates; ++j)
    {
        auto& r = rates[(std::size_t) j];
        const double e = cents - r.centre - 2.0 * r.phasor.real();
        r.centre += r.centreGain * e;
        r.phasor = r.turn * r.phasor + r.gain * e;
        r.error = e * e + a * (r.error - e * e);
        if (r.error < 0.9 * rates[(std::size_t) now].error)
            now = j;
    }
    best = now;
    const auto& r = rates[(std::size_t) best];
    state.rate = r.hz;
    state.extent = 2.0 * std::abs (r.phasor);
    state.phasor = r.phasor * std::conj (r.turn); // the prediction, turned back to this frame
    state.vibrato = 2.0 * state.phasor.real();
    state.centre = r.centre;
    // Quick runs of notes ring in the observers like a vibrato, but between two notes the pitch stands still;
    // the flattest 30 ms of a vibrato still move by a tenth of its extent.
    recent[(std::size_t) (frames % (int) recent.size())] = cents;
    double moving = 1.0;
    if (frames > (int) recent.size())
    {
        const auto [lo, hi] = std::minmax_element (recent.begin(), recent.end());
        moving = smoothstep ((*hi - *lo) / std::max (state.extent, 1.0), 0.04, 0.09);
    }
    const double explained = 1.0 - r.error / std::max (plainError, 1.0e-6);
    state.hint = smoothstep (1.0 - r.error / std::max (stillError, 1.0e-6), 0.35, 0.7) * smoothstep (state.extent, 8.0, 18.0)
                 * smoothstep ((double) frames, 30.0, 60.0) * moving
                 * smoothstep (explained, -0.4, 0.2); // after a quick slide the observers ring: a plain glide explains it better
    lasting = state.extent < lasting ? state.extent : state.extent + lastingPole * (lasting - state.extent);
    state.share = smoothstep (explained, 0.3, 0.7) * smoothstep (state.extent, 8.0, 18.0) * smoothstep (lasting / std::max (state.extent, 1.0), 0.4, 0.75) * moving;
    return state;
}
} // namespace zygote::tune
