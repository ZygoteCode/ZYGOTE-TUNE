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

/** Sum of a[i] * b[i], i < n, in double precision (any n). */
[[nodiscard]] double dot (const double* a, const double* b, int n) noexcept;

/** sum_k (t0[k] + fr (t1[k] - t0[k])) x[k], k < 12: one point of a 12-tap interpolator whose taps are themselves
    interpolated between two phases of a table. */
[[nodiscard]] double interpolate12 (const double* t0, const double* t1, double fr, const double* x) noexcept;

/** z[k] = exp (z[k]), k < n. */
void exp (std::complex<double>* z, int n) noexcept;

/** y[k] = exp (x[k]), k < n (in place allowed). */
void exp (const double* x, double* y, int n) noexcept;

/** out[k] = sum of c[i] * x[i * stride + k], i < count, for k < n: a row of a product of matrices. out must not overlap c or x. */
void combine (float* out, const float* c, const float* x, int stride, int count, int n) noexcept;

/** y[k] = log (x[k]), k < n (in place allowed). */
void log (const float* x, float* y, int n) noexcept;

/** out[i] = start[i] + t * diff[i], i < n. */
void lerp (float* out, const float* start, const float* diff, float t, int n) noexcept;
} // namespace zygote::tune::simd
