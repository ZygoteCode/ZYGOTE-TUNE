#include "DSP/Core/SimdKernels.h"

#include "DSP/Core/Dot.h"

#include <cmath>

#if defined(_M_X64) || defined(__x86_64__)
 #include <immintrin.h>
 #if defined(_MSC_VER)
  #include <intrin.h>
  #define ZT_AVX2_TARGET
 #else
  #define ZT_AVX2_TARGET __attribute__ ((target ("avx2,fma")))
 #endif
 #define ZT_X64 1
#else
 #define ZT_X64 0
#endif

namespace zygote::tune::simd
{
namespace
{
#if ZT_X64
    bool detect() noexcept
    {
 #if defined(_MSC_VER)
        int r[4] {};
        __cpuid (r, 0);
        if (r[0] < 7)
            return false;
        __cpuid (r, 1);
        const bool fma = ((r[2] >> 12) & 1) != 0, osxsave = ((r[2] >> 27) & 1) != 0, avx = ((r[2] >> 28) & 1) != 0;
        if (! (fma && osxsave && avx) || (_xgetbv (0) & 6) != 6) // the OS saves the YMM registers
            return false;
        __cpuidex (r, 7, 0);
        return ((r[1] >> 5) & 1) != 0;
 #else
        __builtin_cpu_init();
        return __builtin_cpu_supports ("avx2") && __builtin_cpu_supports ("fma");
 #endif
    }

    ZT_AVX2_TARGET float dotAvx2 (const float* a, const float* b, int n) noexcept
    {
        __m256 s0 = _mm256_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
        int i = 0;
        for (; i + 32 <= n; i += 32)
        {
            s0 = _mm256_fmadd_ps (_mm256_loadu_ps (a + i), _mm256_loadu_ps (b + i), s0);
            s1 = _mm256_fmadd_ps (_mm256_loadu_ps (a + i + 8), _mm256_loadu_ps (b + i + 8), s1);
            s2 = _mm256_fmadd_ps (_mm256_loadu_ps (a + i + 16), _mm256_loadu_ps (b + i + 16), s2);
            s3 = _mm256_fmadd_ps (_mm256_loadu_ps (a + i + 24), _mm256_loadu_ps (b + i + 24), s3);
        }
        for (; i < n; i += 8)
            s0 = _mm256_fmadd_ps (_mm256_loadu_ps (a + i), _mm256_loadu_ps (b + i), s0);
        const __m256 s = _mm256_add_ps (_mm256_add_ps (s0, s1), _mm256_add_ps (s2, s3));
        __m128 h = _mm_add_ps (_mm256_castps256_ps128 (s), _mm256_extractf128_ps (s, 1));
        h = _mm_add_ps (h, _mm_movehl_ps (h, h));
        h = _mm_add_ss (h, _mm_shuffle_ps (h, h, 1));
        const float out = _mm_cvtss_f32 (h);
        _mm256_zeroupper();
        return out;
    }

    ZT_AVX2_TARGET void lerpAvx2 (float* out, const float* start, const float* diff, float t, int n) noexcept
    {
        const __m256 tt = _mm256_set1_ps (t);
        for (int i = 0; i < n; i += 8)
            _mm256_storeu_ps (out + i, _mm256_fmadd_ps (tt, _mm256_loadu_ps (diff + i), _mm256_loadu_ps (start + i)));
        _mm256_zeroupper();
    }

    ZT_AVX2_TARGET void combineAvx2 (float* out, const float* c, const float* x, int stride, int count, int n) noexcept
    {
        int k = 0;
        for (; k + 32 <= n; k += 32)
        {
            __m256 s0 = _mm256_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
            const float* p = x + k;
            for (int i = 0; i < count; ++i, p += stride)
            {
                const __m256 w = _mm256_broadcast_ss (c + i);
                s0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p), s0);
                s1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 8), s1);
                s2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 16), s2);
                s3 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 24), s3);
            }
            _mm256_storeu_ps (out + k, s0);
            _mm256_storeu_ps (out + k + 8, s1);
            _mm256_storeu_ps (out + k + 16, s2);
            _mm256_storeu_ps (out + k + 24, s3);
        }
        for (; k < n; k += 8)
        {
            __m256 s = _mm256_setzero_ps();
            const float* p = x + k;
            for (int i = 0; i < count; ++i, p += stride)
                s = _mm256_fmadd_ps (_mm256_broadcast_ss (c + i), _mm256_loadu_ps (p), s);
            _mm256_storeu_ps (out + k, s);
        }
        _mm256_zeroupper();
    }

    ZT_AVX2_TARGET double dotAvx2 (const double* a, const double* b, int n) noexcept
    {
        __m256d s0 = _mm256_setzero_pd(), s1 = s0, s2 = s0, s3 = s0;
        int i = 0;
        for (; i + 16 <= n; i += 16)
        {
            s0 = _mm256_fmadd_pd (_mm256_loadu_pd (a + i), _mm256_loadu_pd (b + i), s0);
            s1 = _mm256_fmadd_pd (_mm256_loadu_pd (a + i + 4), _mm256_loadu_pd (b + i + 4), s1);
            s2 = _mm256_fmadd_pd (_mm256_loadu_pd (a + i + 8), _mm256_loadu_pd (b + i + 8), s2);
            s3 = _mm256_fmadd_pd (_mm256_loadu_pd (a + i + 12), _mm256_loadu_pd (b + i + 12), s3);
        }
        for (; i + 4 <= n; i += 4)
            s0 = _mm256_fmadd_pd (_mm256_loadu_pd (a + i), _mm256_loadu_pd (b + i), s0);
        const __m256d s = _mm256_add_pd (_mm256_add_pd (s0, s1), _mm256_add_pd (s2, s3));
        __m128d h = _mm_add_pd (_mm256_castpd256_pd128 (s), _mm256_extractf128_pd (s, 1));
        h = _mm_add_sd (h, _mm_unpackhi_pd (h, h));
        double out = _mm_cvtsd_f64 (h);
        _mm256_zeroupper();
        for (; i < n; ++i)
            out += a[i] * b[i];
        return out;
    }

    ZT_AVX2_TARGET double interpolate12Avx2 (const double* t0, const double* t1, double fr, const double* x) noexcept
    {
        const __m256d f = _mm256_set1_pd (fr);
        __m256d acc = _mm256_setzero_pd();
        for (int j = 0; j < 12; j += 4)
        {
            const __m256d a = _mm256_loadu_pd (t0 + j);
            const __m256d tap = _mm256_fmadd_pd (f, _mm256_sub_pd (_mm256_loadu_pd (t1 + j), a), a);
            acc = _mm256_fmadd_pd (tap, _mm256_loadu_pd (x + j), acc);
        }
        __m128d h = _mm_add_pd (_mm256_castpd256_pd128 (acc), _mm256_extractf128_pd (acc, 1));
        h = _mm_add_sd (h, _mm_unpackhi_pd (h, h));
        const double out = _mm_cvtsd_f64 (h);
        _mm256_zeroupper();
        return out;
    }

 #if defined(_MSC_VER)
    // The vector exp / sincos of the compiler's short-vector math library (1 - 4 ulp).
    ZT_AVX2_TARGET void expComplexAvx2 (std::complex<double>* z, int n) noexcept
    {
        double* d = reinterpret_cast<double*> (z);
        int k = 0;
        for (; k + 4 <= n; k += 4)
        {
            const __m256d a = _mm256_loadu_pd (d + 2 * k), b = _mm256_loadu_pd (d + 2 * k + 4);
            const __m256d re = _mm256_unpacklo_pd (a, b), im = _mm256_unpackhi_pd (a, b); // z0 z2 z1 z3
            __m256d cosine;
            const __m256d sine = _mm256_sincos_pd (&cosine, im);
            const __m256d e = _mm256_exp_pd (re);
            const __m256d outRe = _mm256_mul_pd (e, cosine), outIm = _mm256_mul_pd (e, sine);
            _mm256_storeu_pd (d + 2 * k, _mm256_unpacklo_pd (outRe, outIm));
            _mm256_storeu_pd (d + 2 * k + 4, _mm256_unpackhi_pd (outRe, outIm));
        }
        _mm256_zeroupper();
        for (; k < n; ++k)
            z[k] = std::exp (z[k]);
    }

    ZT_AVX2_TARGET void logAvx2 (const float* x, float* y, int n) noexcept
    {
        for (int k = 0; k < n; k += 8)
            _mm256_storeu_ps (y + k, _mm256_log_ps (_mm256_loadu_ps (x + k)));
        _mm256_zeroupper();
    }

    ZT_AVX2_TARGET void expRealAvx2 (const double* x, double* y, int n) noexcept
    {
        int k = 0;
        for (; k + 4 <= n; k += 4)
            _mm256_storeu_pd (y + k, _mm256_exp_pd (_mm256_loadu_pd (x + k)));
        _mm256_zeroupper();
        for (; k < n; ++k)
            y[k] = std::exp (x[k]);
    }
 #endif

    float dotSse (const float* a, const float* b, int n) noexcept
    {
        __m128 s0 = _mm_setzero_ps(), s1 = s0;
        for (int i = 0; i < n; i += 8)
        {
            s0 = _mm_add_ps (s0, _mm_mul_ps (_mm_loadu_ps (a + i), _mm_loadu_ps (b + i)));
            s1 = _mm_add_ps (s1, _mm_mul_ps (_mm_loadu_ps (a + i + 4), _mm_loadu_ps (b + i + 4)));
        }
        __m128 h = _mm_add_ps (s0, s1);
        h = _mm_add_ps (h, _mm_movehl_ps (h, h));
        h = _mm_add_ss (h, _mm_shuffle_ps (h, h, 1));
        return _mm_cvtss_f32 (h);
    }

    void lerpSse (float* out, const float* start, const float* diff, float t, int n) noexcept
    {
        const __m128 tt = _mm_set1_ps (t);
        for (int i = 0; i < n; i += 4)
            _mm_storeu_ps (out + i, _mm_add_ps (_mm_loadu_ps (start + i), _mm_mul_ps (tt, _mm_loadu_ps (diff + i))));
    }

    const bool avx2 = detect();
#endif
} // namespace

bool hasAvx2() noexcept
{
#if ZT_X64
    return avx2;
#else
    return false;
#endif
}

float dot (const float* a, const float* b, int n) noexcept
{
#if ZT_X64
    return avx2 ? dotAvx2 (a, b, n) : dotSse (a, b, n);
#else
    float s = 0.0f;
    for (int i = 0; i < n; ++i)
        s += a[i] * b[i];
    return s;
#endif
}

double dot (const double* a, const double* b, int n) noexcept
{
#if ZT_X64
    if (avx2)
        return dotAvx2 (a, b, n);
#endif
    return dotProduct (a, b, n);
}

double interpolate12 (const double* t0, const double* t1, double fr, const double* x) noexcept
{
#if ZT_X64
    if (avx2)
        return interpolate12Avx2 (t0, t1, fr, x);
#endif
    double v = 0.0;
    for (int k = 0; k < 12; ++k)
        v += (t0[k] + fr * (t1[k] - t0[k])) * x[k];
    return v;
}

void combine (float* out, const float* c, const float* x, int stride, int count, int n) noexcept
{
#if ZT_X64
    if (avx2)
    {
        combineAvx2 (out, c, x, stride, count, n);
        return;
    }
#endif
    for (int k = 0; k < n; ++k)
        out[k] = 0.0f;
    for (int i = 0; i < count; ++i)
        for (int k = 0; k < n; ++k)
            out[k] += c[i] * x[i * stride + k];
}

void log (const float* x, float* y, int n) noexcept
{
#if ZT_X64 && defined(_MSC_VER)
    if (avx2)
    {
        logAvx2 (x, y, n);
        return;
    }
#endif
    for (int k = 0; k < n; ++k)
        y[k] = std::log (x[k]);
}

void exp (std::complex<double>* z, int n) noexcept
{
#if ZT_X64 && defined(_MSC_VER)
    if (avx2)
    {
        expComplexAvx2 (z, n);
        return;
    }
#endif
    for (int k = 0; k < n; ++k)
        z[k] = std::exp (z[k]);
}

void exp (const double* x, double* y, int n) noexcept
{
#if ZT_X64 && defined(_MSC_VER)
    if (avx2)
    {
        expRealAvx2 (x, y, n);
        return;
    }
#endif
    for (int k = 0; k < n; ++k)
        y[k] = std::exp (x[k]);
}

void lerp (float* out, const float* start, const float* diff, float t, int n) noexcept
{
#if ZT_X64
    if (avx2)
        lerpAvx2 (out, start, diff, t, n);
    else
        lerpSse (out, start, diff, t, n);
#else
    for (int i = 0; i < n; ++i)
        out[i] = start[i] + t * diff[i];
#endif
}
} // namespace zygote::tune::simd
