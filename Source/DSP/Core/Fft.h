#pragma once

#include <complex>
#include <vector>

namespace zygote::tune
{
/** Iterative radix-2 complex FFT with precomputed twiddles and bit-reversal table.
    prepare() allocates; perform() never does. Unnormalised forward transform
    X[k] = sum_n x[n] e^{-2 pi i k n / N}; the inverse includes the 1/N factor. */
class Fft
{
public:
    void prepare (int sizePowerOfTwo);
    [[nodiscard]] int size() const noexcept { return n; }

    void forward (std::complex<double>* data) const noexcept { transform (data, false); }
    void inverse (std::complex<double>* data) const noexcept { transform (data, true); }

    /** Smallest power of two >= x (x >= 1). */
    static int nextPowerOfTwo (int x) noexcept;

private:
    void transform (std::complex<double>* data, bool inverse) const noexcept;

    int n = 0, logN = 0;
    std::vector<std::complex<double>> twiddles;
    std::vector<int> bitReverse;
};

} // namespace zygote::tune
