#pragma once

#include <complex>

namespace zygote::tune::simd
{
/** Single-precision kernels for long FIR filters, with AVX2 + FMA where the processor and the operating system have
    them (checked once) and SSE2 otherwise. n must be a multiple of 8; the pointers need no alignment. The results of
    the two paths differ in the last bits, so nothing may depend on them being bit-exact across machines. */
[[nodiscard]] bool hasAvx2() noexcept;

/** Sum of a[i] * b[i], i < n. */
[[nodiscard]] float dot (const float* a, const float* b, int n) noexcept;

/** Sum of x[i], i < n. */
[[nodiscard]] float sum (const float* x, int n) noexcept;

/** Sum of a[i] * b[i], i < n, in double precision (any n). */
[[nodiscard]] double dot (const double* a, const double* b, int n) noexcept;

/** sum_k (t0[k] + fr (t1[k] - t0[k])) x[k], k < 12: one point of a 12-tap interpolator whose taps are themselves
    interpolated between two phases of a table. */
[[nodiscard]] double interpolate12 (const double* t0, const double* t1, double fr, const double* x) noexcept;

/** z[k] = exp (z[k]), k < n. */
void exp (std::complex<double>* z, int n) noexcept;

/** y[k] = exp (x[k]), k < n (in place allowed). */
void exp (const double* x, double* y, int n) noexcept;
void exp (const float* x, float* y, int n) noexcept;

/** out[k] = sum of c[i] * x[i * stride + k], i < count, for k < n: a row of a product of matrices. out must not overlap c or x. */
void combine (float* out, const float* c, const float* x, int stride, int count, int n) noexcept;

/** y[k] = log (x[k]), k < n (in place allowed). */
void log (const float* x, float* y, int n) noexcept;

/** The passes of a radix-2 transform of n points (a power of two, at least 8) already in bit-reversed order, in place; wr, wi: twiddles stage by
    stage for 8, 16, .. n points (Fft, RealFft). Both paths do the same operations in the same order, without fused ones: the results are the same
    to the last bit on every machine. */
void fftPasses (double* r, double* i, const double* wr, const double* wi, int n) noexcept;

/** From the transform Z of m complex points to the spectrum X[1 .. m - 1] of the 2 m real ones they were made of (RealFft::forward); wr, wi:
    e^(-2 pi i k / 2m). The same to the last bit on both paths. */
void realFromComplex (const double* zr, const double* zi, const double* wr, const double* wi, std::complex<double>* X, int m) noexcept;

/** The same as realFromComplex() with the additions grouped as in std::complex arithmetic (SpectralShifter): X[k] = E + (W O). X may be null; real, the
    real parts alone, too. */
void realFromSplit (const double* zr, const double* zi, const double* wr, const double* wi, std::complex<double>* X, double* real, int m) noexcept;

/** The way back: from X[0 .. m] to the conjugate of the m complex points whose transform it is made of. */
void splitFromReal (const std::complex<double>* X, const double* wr, const double* wi, double* zr, double* zi, int m) noexcept;

/** y[k] = max (a[k], b[k]), k < n; the numbers are not negative. */
void maximum (const double* a, const double* b, double* y, int n) noexcept;

/** y[k] = |z[k]|^(1/2) as the fourth root of the squared magnitude, k < n. The same to the last bit on both paths, like the next one. */
void rootMagnitude (const std::complex<double>* z, double* y, int n) noexcept;

/** Of a correlation r (tau) and the running energies e, for tau = 1 .. last: the difference function ea + e[tau + window] - e[tau] - 2 r, not under 0,
    and the normalised correlation. */
void differences (const double* r, const double* e, int window, int last, double* difference, double* normalised) noexcept;

/** out[i] = start[i] + t * diff[i], i < n. */
void lerp (float* out, const float* start, const float* diff, float t, int n) noexcept;
} // namespace zygote::tune::simd
