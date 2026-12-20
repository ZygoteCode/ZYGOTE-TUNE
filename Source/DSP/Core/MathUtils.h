#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

/*  Numeric conventions (docs/MATHEMATICAL_MODEL.md, section 0)
    - Pitch is handled in cents relative to MIDI note 0 (8.1758 Hz): p = 1200 log2(f / f_ref),
      f_ref = 440 * 2^(-69/12). MIDI note n sits at 100 n cents, so A4 = 6900 cents.
    - All analysis and trajectory state is double precision; audio buffers stay float.
    - Power levels: L = 10 log10(max(e, 1e-12)) -> floor -120 dB.                                  */

namespace zygote::tune
{
inline constexpr double kPi        = std::numbers::pi;
inline constexpr double kTwoPi     = 2.0 * std::numbers::pi;
inline constexpr double kMinPower  = 1.0e-12;
inline constexpr double kFloorDb   = -120.0;
inline constexpr double kRefHz     = 8.17579891564370697665; // 440 * 2^(-69/12), MIDI note 0

[[nodiscard]] inline double hzToCents (double hz) noexcept
{
    return 1200.0 * std::log2 (std::max (hz, 1.0e-3) / kRefHz);
}

[[nodiscard]] inline double centsToHz (double cents) noexcept
{
    return kRefHz * std::exp2 (cents / 1200.0);
}

/** Frequency ratio for a shift of the given number of cents. */
[[nodiscard]] inline double centsToRatio (double cents) noexcept
{
    return std::exp2 (cents / 1200.0);
}

[[nodiscard]] inline double powerToDb (double power) noexcept
{
    return 10.0 * std::log10 (std::max (power, kMinPower));
}

[[nodiscard]] inline double dbToAmplitude (double db) noexcept
{
    return std::pow (10.0, db / 20.0);
}

template <typename T>
[[nodiscard]] constexpr T clamp01 (T x) noexcept
{
    return std::clamp (x, T (0), T (1));
}

/** Smoothstep confidence map: 0 for x <= lo, 1 for x >= hi, C1-continuous in between. */
[[nodiscard]] inline double smoothstep (double x, double lo, double hi) noexcept
{
    if (! (hi > lo))
        return x >= hi ? 1.0 : 0.0;
    const double t = clamp01 ((x - lo) / (hi - lo));
    return t * t * (3.0 - 2.0 * t);
}

/** One-pole coefficient for time constant tau (seconds): a = exp(-1 / (tau fs)); tau <= 0 -> 0. */
[[nodiscard]] inline double onePoleCoefficient (double tauSeconds, double rate) noexcept
{
    if (! (tauSeconds > 0.0) || ! (rate > 0.0))
        return 0.0;
    return std::exp (-1.0 / (tauSeconds * rate));
}

/** Replaces NaN / infinity by zero so that one corrupt host sample cannot poison recursive state. */
[[nodiscard]] inline double sanitise (double x) noexcept
{
    return std::isfinite (x) ? x : 0.0;
}

} // namespace zygote::tune
