#pragma once

#include "DSP/Core/MathUtils.h"

namespace zygote::tune
{
/** Trapezoidal (TPT) state-variable filter after A. Simper / V. Zavalishin. Stable for any
    cutoff below Nyquist, safe under coefficient modulation, and lp + k bp + hp = x exactly. */
class Svf
{
public:
    struct Out
    {
        double lp, bp, hp;
    };

    void setParameters (double cutoffHz, double q, double sampleRate) noexcept
    {
        const double f = std::clamp (cutoffHz, 1.0, 0.49 * sampleRate);
        g = std::tan (kPi * f / sampleRate);
        k = 1.0 / std::max (q, 1.0e-3);
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    Out process (double v0) noexcept
    {
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return { v2, v1, v0 - k * v1 - v2 };
    }

private:
    double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;
    double ic1 = 0.0, ic2 = 0.0;
};

/** Integer-factor decimator for the analysis path: 4th-order Butterworth low-pass (two TPT
    sections, Q = 0.5412 and 1.3066) at 0.42 of the output rate, then every factor-th sample.
    Phase is irrelevant here (pitch analysis only); the group delay at voice frequencies is a
    small fraction of a millisecond and is included in the analyser's latency budget. */
class Decimator
{
public:
    void prepare (double inputRate, int decimationFactor) noexcept
    {
        factor = std::max (1, decimationFactor);
        const double outRate = inputRate / factor;
        s1.setParameters (0.42 * outRate, 0.54119610014619698440, inputRate);
        s2.setParameters (0.42 * outRate, 1.30656296487637652786, inputRate);
        reset();
    }

    void reset() noexcept
    {
        s1.reset();
        s2.reset();
        phase = 0;
    }

    /** Returns true when an output sample is produced (written to out). */
    bool process (double x, double& out) noexcept
    {
        const double y = factor > 1 ? s2.process (s1.process (x).lp).lp : x;
        if (++phase >= factor)
        {
            phase = 0;
            out = y;
            return true;
        }
        return false;
    }

    [[nodiscard]] int getFactor() const noexcept { return factor; }

private:
    Svf s1, s2;
    int factor = 1, phase = 0;
};

} // namespace zygote::tune
