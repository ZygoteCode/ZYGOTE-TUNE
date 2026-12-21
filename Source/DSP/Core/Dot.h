#pragma once

#if defined(_M_X64) || defined(__SSE2__)
 #include <emmintrin.h>
 #define ZYGOTE_TUNE_SSE2 1
#endif

namespace zygote::tune
{
/** Sum of a[i] * b[i]. SSE2 where every x64 processor has it (the compiler may not reorder a floating-point
    sum by itself). Deterministic: the order of the additions is fixed. */
inline double dotProduct (const double* a, const double* b, int n) noexcept
{
    int i = 0;
    double sum = 0.0;
#if ZYGOTE_TUNE_SSE2
    __m128d s0 = _mm_setzero_pd(), s1 = s0, s2 = s0, s3 = s0;
    for (; i + 8 <= n; i += 8)
    {
        s0 = _mm_add_pd (s0, _mm_mul_pd (_mm_loadu_pd (a + i), _mm_loadu_pd (b + i)));
        s1 = _mm_add_pd (s1, _mm_mul_pd (_mm_loadu_pd (a + i + 2), _mm_loadu_pd (b + i + 2)));
        s2 = _mm_add_pd (s2, _mm_mul_pd (_mm_loadu_pd (a + i + 4), _mm_loadu_pd (b + i + 4)));
        s3 = _mm_add_pd (s3, _mm_mul_pd (_mm_loadu_pd (a + i + 6), _mm_loadu_pd (b + i + 6)));
    }
    alignas (16) double t[2];
    _mm_store_pd (t, _mm_add_pd (_mm_add_pd (s0, s1), _mm_add_pd (s2, s3)));
    sum = t[0] + t[1];
#endif
    for (; i < n; ++i)
        sum += a[i] * b[i];
    return sum;
}
} // namespace zygote::tune
