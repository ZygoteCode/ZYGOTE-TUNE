#pragma once

#include <complex>
#include <vector>

namespace zygote::tune
{
/** Iterative radix-2 complex FFT with precomputed twiddles and bit-reversal table.
    prepare() allocates; perform() never does. Unnormalised forward transform
    X[k] = sum_n x[n] e^{-2 pi i k n / N}; the inverse includes the 1/N factor.

    setFast (true): the same transform on split real / imaginary arrays with twiddles stored stage by stage and the first
    two stages without multiplications (about twice as fast; equal up to floating-point rounding). Off by default: the
    engine of 0.4.1, which plays sessions saved before 0.5.0, keeps the arithmetic it had. */
class Fft
{
public:
    void prepare (int sizePowerOfTwo);
    [[nodiscard]] int size() const noexcept { return n; }

    void forward (std::complex<double>* data) const noexcept { transform (data, false); }
    void inverse (std::complex<double>* data) const noexcept { transform (data, true); }
    void setFast (bool on) noexcept { fast = on && n >= 8; }

    /** Smallest power of two >= x (x >= 1). */
    static int nextPowerOfTwo (int x) noexcept;

private:
    void transform (std::complex<double>* data, bool inverse) const noexcept;
    void fastTransform (std::complex<double>* data, bool inverse) const noexcept;

    int n = 0, logN = 0;
    bool fast = false;
    std::vector<std::complex<double>> twiddles;
    std::vector<int> bitReverse;
    std::vector<double> stageRe, stageIm;  // e^{-2 pi i k / len}, k < len / 2, for len = 8, 16, .., n
    mutable std::vector<double> re, im;    // work of the fast path
};

} // namespace zygote::tune
