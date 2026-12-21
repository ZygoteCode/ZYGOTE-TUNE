#pragma once

#include <complex>
#include <vector>

namespace zygote::tune
{
/** FFT of a real sequence of N points (a power of two, at least 8) through one complex FFT of N/2 points, with
    split real / imaginary arrays and twiddles stored stage by stage. About four times cheaper than the complex
    Fft of N points on the same data. prepare() allocates; forward() and inverse() never do.

    forward: X[k] = sum_n x[n] e^{-2 pi i k n / N}, k = 0..N/2 (the rest is the conjugate mirror).
    inverse: x[n] = 1/N sum_k X[k] e^{2 pi i k n / N} for a conjugate-symmetric spectrum given by X[0..N/2]
    (the imaginary parts of X[0] and X[N/2] are ignored). */
class RealFft
{
public:
    void prepare (int sizePowerOfTwo);
    [[nodiscard]] int size() const noexcept { return n; }

    void forward (const double* x, std::complex<double>* X) noexcept;
    void inverse (const std::complex<double>* X, double* x) noexcept;

private:
    void complexForward() noexcept; // m points, in place on re / im

    int n = 0, m = 0;
    std::vector<double> re, im;            // m points of work
    std::vector<double> stageRe, stageIm;  // e^{-2 pi i k / len}, k < len / 2, for len = 8, 16, .., m
    std::vector<double> postRe, postIm;    // e^{-2 pi i k / N}, k = 0..m
    std::vector<int> bitReverse;
};

} // namespace zygote::tune
