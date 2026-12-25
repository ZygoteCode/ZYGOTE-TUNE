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

    ZT_AVX2_TARGET float sumAvx2 (const float* x, int n) noexcept
    {
        __m256 s0 = _mm256_setzero_ps(), s1 = s0, s2 = s0, s3 = s0;
        int i = 0;
        for (; i + 32 <= n; i += 32)
        {
            s0 = _mm256_add_ps (_mm256_loadu_ps (x + i), s0);
            s1 = _mm256_add_ps (_mm256_loadu_ps (x + i + 8), s1);
            s2 = _mm256_add_ps (_mm256_loadu_ps (x + i + 16), s2);
            s3 = _mm256_add_ps (_mm256_loadu_ps (x + i + 24), s3);
        }
        for (; i < n; i += 8)
            s0 = _mm256_add_ps (_mm256_loadu_ps (x + i), s0);
        const __m256 s = _mm256_add_ps (_mm256_add_ps (s0, s1), _mm256_add_ps (s2, s3));
        __m128 h = _mm_add_ps (_mm256_castps256_ps128 (s), _mm256_extractf128_ps (s, 1));
        h = _mm_add_ps (h, _mm_movehl_ps (h, h));
        const float out = _mm_cvtss_f32 (_mm_add_ss (h, _mm_shuffle_ps (h, h, 1)));
        _mm256_zeroupper();
        return out;
    }

    ZT_AVX2_TARGET void fftPassesAvx2 (double* r, double* i, const double* wr, const double* wi, int n) noexcept
    {
        // Twiddles 1, then 1 and -i, four points at a time: x + (-y) is x - y to the last bit.
        const __m256d odd = _mm256_setr_pd (0.0, -0.0, 0.0, -0.0), upper = _mm256_setr_pd (0.0, 0.0, -0.0, -0.0), middle = _mm256_setr_pd (0.0, -0.0, -0.0, 0.0);
        for (int s = 0; s < n; s += 4)
        {
            const __m256d a = _mm256_loadu_pd (r + s), b = _mm256_loadu_pd (i + s);
            const __m256d u = _mm256_add_pd (_mm256_movedup_pd (a), _mm256_xor_pd (_mm256_permute_pd (a, 0xF), odd));
            const __m256d v = _mm256_add_pd (_mm256_movedup_pd (b), _mm256_xor_pd (_mm256_permute_pd (b, 0xF), odd));
            const __m256d u2 = _mm256_permute2f128_pd (u, u, 0x11), v2 = _mm256_permute2f128_pd (v, v, 0x11);
            _mm256_storeu_pd (r + s, _mm256_add_pd (_mm256_permute2f128_pd (u, u, 0x00), _mm256_xor_pd (_mm256_blend_pd (u2, v2, 0xA), upper)));
            _mm256_storeu_pd (i + s, _mm256_add_pd (_mm256_permute2f128_pd (v, v, 0x00), _mm256_xor_pd (_mm256_blend_pd (v2, u2, 0xA), middle)));
        }
        for (int len = 8; len <= n; len <<= 1)
        {
            const int half = len / 2;
            for (int s = 0; s < n; s += len)
            {
                double *ra = r + s, *ia = i + s, *rb = ra + half, *ib = ia + half;
                for (int k = 0; k < half; k += 4)
                {
                    const __m256d br = _mm256_loadu_pd (rb + k), bi = _mm256_loadu_pd (ib + k), cr = _mm256_loadu_pd (wr + k), ci = _mm256_loadu_pd (wi + k);
                    const __m256d vr = _mm256_sub_pd (_mm256_mul_pd (br, cr), _mm256_mul_pd (bi, ci)), vi = _mm256_add_pd (_mm256_mul_pd (br, ci), _mm256_mul_pd (bi, cr));
                    const __m256d ar = _mm256_loadu_pd (ra + k), ai = _mm256_loadu_pd (ia + k);
                    _mm256_storeu_pd (rb + k, _mm256_sub_pd (ar, vr));
                    _mm256_storeu_pd (ib + k, _mm256_sub_pd (ai, vi));
                    _mm256_storeu_pd (ra + k, _mm256_add_pd (ar, vr));
                    _mm256_storeu_pd (ia + k, _mm256_add_pd (ai, vi));
                }
            }
            wr += half;
            wi += half;
        }
        _mm256_zeroupper();
    }

    ZT_AVX2_TARGET int realFromComplexAvx2 (const double* zr, const double* zi, const double* wr, const double* wi, double* X, int m) noexcept
    {
        const __m256d half = _mm256_set1_pd (0.5), minus = _mm256_set1_pd (-0.5);
        int k = 1;
        for (; k + 4 <= m; k += 4)
        {
            // The mirror of k .. k + 3 is m - k .. m - k - 3; its imaginary part changes sign.
            const __m256d ar = _mm256_loadu_pd (zr + k), ai = _mm256_loadu_pd (zi + k);
            const __m256d cr = _mm256_permute4x64_pd (_mm256_loadu_pd (zr + m - k - 3), 0x1B), ci = _mm256_permute4x64_pd (_mm256_loadu_pd (zi + m - k - 3), 0x1B);
            const __m256d er = _mm256_mul_pd (half, _mm256_add_pd (ar, cr)), ei = _mm256_mul_pd (half, _mm256_sub_pd (ai, ci));
            const __m256d hr = _mm256_mul_pd (half, _mm256_add_pd (ai, ci)), hi = _mm256_mul_pd (minus, _mm256_sub_pd (ar, cr));
            const __m256d tr = _mm256_loadu_pd (wr + k), ti = _mm256_loadu_pd (wi + k);
            const __m256d xr = _mm256_sub_pd (_mm256_add_pd (er, _mm256_mul_pd (tr, hr)), _mm256_mul_pd (ti, hi));
            const __m256d xi = _mm256_add_pd (_mm256_add_pd (ei, _mm256_mul_pd (tr, hi)), _mm256_mul_pd (ti, hr));
            const __m256d lo = _mm256_unpacklo_pd (xr, xi), up = _mm256_unpackhi_pd (xr, xi);
            _mm256_storeu_pd (X + 2 * k, _mm256_permute2f128_pd (lo, up, 0x20));
            _mm256_storeu_pd (X + 2 * k + 4, _mm256_permute2f128_pd (lo, up, 0x31));
        }
        _mm256_zeroupper();
        return k;
    }

    ZT_AVX2_TARGET int realFromSplitAvx2 (const double* zr, const double* zi, const double* wr, const double* wi, double* X, double* real, int m) noexcept
    {
        const __m256d half = _mm256_set1_pd (0.5), minus = _mm256_set1_pd (-0.5);
        int k = 1;
        for (; k + 4 <= m; k += 4)
        {
            const __m256d ar = _mm256_loadu_pd (zr + k), ai = _mm256_loadu_pd (zi + k);
            const __m256d cr = _mm256_permute4x64_pd (_mm256_loadu_pd (zr + m - k - 3), 0x1B), ci = _mm256_permute4x64_pd (_mm256_loadu_pd (zi + m - k - 3), 0x1B);
            const __m256d er = _mm256_mul_pd (half, _mm256_add_pd (ar, cr)), hr = _mm256_mul_pd (half, _mm256_add_pd (ai, ci)), hi = _mm256_mul_pd (minus, _mm256_sub_pd (ar, cr));
            const __m256d tr = _mm256_loadu_pd (wr + k), ti = _mm256_loadu_pd (wi + k);
            const __m256d xr = _mm256_add_pd (er, _mm256_sub_pd (_mm256_mul_pd (tr, hr), _mm256_mul_pd (ti, hi)));
            if (real != nullptr)
                _mm256_storeu_pd (real + k, xr);
            if (X != nullptr)
            {
                const __m256d ei = _mm256_mul_pd (half, _mm256_sub_pd (ai, ci));
                const __m256d xi = _mm256_add_pd (ei, _mm256_add_pd (_mm256_mul_pd (tr, hi), _mm256_mul_pd (ti, hr)));
                const __m256d lo = _mm256_unpacklo_pd (xr, xi), up = _mm256_unpackhi_pd (xr, xi);
                _mm256_storeu_pd (X + 2 * k, _mm256_permute2f128_pd (lo, up, 0x20));
                _mm256_storeu_pd (X + 2 * k + 4, _mm256_permute2f128_pd (lo, up, 0x31));
            }
        }
        _mm256_zeroupper();
        return k;
    }

    ZT_AVX2_TARGET int splitFromRealAvx2 (const double* X, const double* wr, const double* wi, double* zr, double* zi, int m) noexcept
    {
        const __m256d half = _mm256_set1_pd (0.5), sign = _mm256_set1_pd (-0.0);
        int k = 1;
        for (; k + 4 <= m; k += 4)
        {
            const __m256d a = _mm256_loadu_pd (X + 2 * k), b = _mm256_loadu_pd (X + 2 * k + 4);
            const __m256d c = _mm256_loadu_pd (X + 2 * (m - k - 3)), d = _mm256_loadu_pd (X + 2 * (m - k - 3) + 4);
            const __m256d xr = _mm256_permute4x64_pd (_mm256_unpacklo_pd (a, b), 0xD8), xi = _mm256_permute4x64_pd (_mm256_unpackhi_pd (a, b), 0xD8);
            const __m256d cr = _mm256_permute4x64_pd (_mm256_permute4x64_pd (_mm256_unpacklo_pd (c, d), 0xD8), 0x1B);
            const __m256d ci = _mm256_permute4x64_pd (_mm256_permute4x64_pd (_mm256_unpackhi_pd (c, d), 0xD8), 0x1B); // its sign changes
            const __m256d er = _mm256_mul_pd (half, _mm256_add_pd (xr, cr)), ei = _mm256_mul_pd (half, _mm256_sub_pd (xi, ci));
            const __m256d dr = _mm256_mul_pd (half, _mm256_sub_pd (xr, cr)), di = _mm256_mul_pd (half, _mm256_add_pd (xi, ci));
            const __m256d tr = _mm256_loadu_pd (wr + k), ti = _mm256_xor_pd (sign, _mm256_loadu_pd (wi + k));
            const __m256d hr = _mm256_sub_pd (_mm256_mul_pd (dr, tr), _mm256_mul_pd (di, ti)), hi = _mm256_add_pd (_mm256_mul_pd (dr, ti), _mm256_mul_pd (di, tr));
            _mm256_storeu_pd (zr + k, _mm256_sub_pd (er, hi));
            _mm256_storeu_pd (zi + k, _mm256_xor_pd (sign, _mm256_add_pd (ei, hr)));
        }
        _mm256_zeroupper();
        return k;
    }

    ZT_AVX2_TARGET int maximumAvx2 (const double* a, const double* b, double* y, int n) noexcept
    {
        int k = 0;
        for (; k + 4 <= n; k += 4)
            _mm256_storeu_pd (y + k, _mm256_max_pd (_mm256_loadu_pd (a + k), _mm256_loadu_pd (b + k)));
        _mm256_zeroupper();
        return k;
    }

    ZT_AVX2_TARGET int rootMagnitudeAvx2 (const double* z, double* y, int n) noexcept
    {
        int k = 0;
        for (; k + 4 <= n; k += 4)
        {
            const __m256d a = _mm256_loadu_pd (z + 2 * k), b = _mm256_loadu_pd (z + 2 * k + 4);
            const __m256d re = _mm256_unpacklo_pd (a, b), im = _mm256_unpackhi_pd (a, b);
            const __m256d s = _mm256_permute4x64_pd (_mm256_add_pd (_mm256_mul_pd (re, re), _mm256_mul_pd (im, im)), 0xD8);
            _mm256_storeu_pd (y + k, _mm256_sqrt_pd (_mm256_sqrt_pd (s)));
        }
        _mm256_zeroupper();
        return k;
    }

    ZT_AVX2_TARGET int differencesAvx2 (const double* r, const double* e, int window, int last, double* difference, double* normalised) noexcept
    {
        const __m256d ea = _mm256_set1_pd (e[window]), two = _mm256_set1_pd (2.0), tiny = _mm256_set1_pd (1.0e-20), none = _mm256_setzero_pd();
        int t = 1;
        for (; t + 3 <= last; t += 4)
        {
            const __m256d c = _mm256_loadu_pd (r + t), eb = _mm256_sub_pd (_mm256_loadu_pd (e + t + window), _mm256_loadu_pd (e + t));
            _mm256_storeu_pd (difference + t, _mm256_max_pd (_mm256_sub_pd (_mm256_add_pd (ea, eb), _mm256_mul_pd (two, c)), none));
            _mm256_storeu_pd (normalised + t, _mm256_div_pd (c, _mm256_sqrt_pd (_mm256_add_pd (_mm256_mul_pd (ea, eb), tiny))));
        }
        _mm256_zeroupper();
        return t;
    }

    ZT_AVX2_TARGET void lerpAvx2 (float* out, const float* start, const float* diff, float t, int n) noexcept
    {
        const __m256 tt = _mm256_set1_ps (t);
        for (int i = 0; i < n; i += 8)
            _mm256_storeu_ps (out + i, _mm256_fmadd_ps (tt, _mm256_loadu_ps (diff + i), _mm256_loadu_ps (start + i)));
        _mm256_zeroupper();
    }

    // As many sums side by side as the processor can keep under way: every one is made of the same operations in the same order whatever their number.
    ZT_AVX2_TARGET void combineAvx2 (float* out, const float* c, const float* x, int stride, int count, int n) noexcept
    {
        int k = 0;
        for (; k + 64 <= n; k += 64)
        {
            __m256 s0 = _mm256_setzero_ps(), s1 = s0, s2 = s0, s3 = s0, s4 = s0, s5 = s0, s6 = s0, s7 = s0;
            const float* p = x + k;
            for (int i = 0; i < count; ++i, p += stride)
            {
                const __m256 w = _mm256_broadcast_ss (c + i);
                s0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p), s0);
                s1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 8), s1);
                s2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 16), s2);
                s3 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 24), s3);
                s4 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 32), s4);
                s5 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 40), s5);
                s6 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 48), s6);
                s7 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + 56), s7);
            }
            _mm256_storeu_ps (out + k, s0);
            _mm256_storeu_ps (out + k + 8, s1);
            _mm256_storeu_ps (out + k + 16, s2);
            _mm256_storeu_ps (out + k + 24, s3);
            _mm256_storeu_ps (out + k + 32, s4);
            _mm256_storeu_ps (out + k + 40, s5);
            _mm256_storeu_ps (out + k + 48, s6);
            _mm256_storeu_ps (out + k + 56, s7);
        }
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
        if (k < n) // up to three times eight
        {
            const int more = n - k > 8 ? 8 : 0, last = n - k > 16 ? 16 : 0;
            __m256 s0 = _mm256_setzero_ps(), s1 = s0, s2 = s0;
            const float* p = x + k;
            for (int i = 0; i < count; ++i, p += stride)
            {
                const __m256 w = _mm256_broadcast_ss (c + i);
                s0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p), s0);
                s1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + more), s1);
                s2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (p + last), s2);
            }
            _mm256_storeu_ps (out + k, s0);
            if (more != 0)
                _mm256_storeu_ps (out + k + 8, s1);
            if (last != 0)
                _mm256_storeu_ps (out + k + 16, s2);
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

    ZT_AVX2_TARGET void expAvx2 (const float* x, float* y, int n) noexcept
    {
        for (int k = 0; k < n; k += 8)
            _mm256_storeu_ps (y + k, _mm256_exp_ps (_mm256_loadu_ps (x + k)));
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

float sum (const float* x, int n) noexcept
{
#if ZT_X64
    if (avx2)
        return sumAvx2 (x, n);
#endif
    float s = 0.0f;
    for (int i = 0; i < n; ++i)
        s += x[i];
    return s;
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

void exp (const float* x, float* y, int n) noexcept
{
#if ZT_X64 && defined(_MSC_VER)
    if (avx2)
    {
        expAvx2 (x, y, n);
        return;
    }
#endif
    for (int k = 0; k < n; ++k)
        y[k] = std::exp (x[k]);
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

void fftPasses (double* r, double* i, const double* wr, const double* wi, int n) noexcept
{
#if ZT_X64
    if (avx2)
    {
        fftPassesAvx2 (r, i, wr, wi, n);
        return;
    }
#endif
    for (int s = 0; s < n; s += 2) // twiddle 1
    {
        const double ar = r[s], ai = i[s], br = r[s + 1], bi = i[s + 1];
        r[s] = ar + br;
        i[s] = ai + bi;
        r[s + 1] = ar - br;
        i[s + 1] = ai - bi;
    }
    for (int s = 0; s < n; s += 4) // twiddles 1 and -i
    {
        double ar = r[s], ai = i[s], br = r[s + 2], bi = i[s + 2];
        r[s] = ar + br;
        i[s] = ai + bi;
        r[s + 2] = ar - br;
        i[s + 2] = ai - bi;
        ar = r[s + 1];
        ai = i[s + 1];
        br = i[s + 3];  // (-i) b: real part
        bi = -r[s + 3]; // imaginary part
        r[s + 1] = ar + br;
        i[s + 1] = ai + bi;
        r[s + 3] = ar - br;
        i[s + 3] = ai - bi;
    }
    for (int len = 8; len <= n; len <<= 1)
    {
        const int half = len / 2;
        for (int s = 0; s < n; s += len)
        {
            double *ra = r + s, *ia = i + s, *rb = ra + half, *ib = ia + half;
            for (int k = 0; k < half; ++k)
            {
                const double vr = rb[k] * wr[k] - ib[k] * wi[k];
                const double vi = rb[k] * wi[k] + ib[k] * wr[k];
                rb[k] = ra[k] - vr;
                ib[k] = ia[k] - vi;
                ra[k] += vr;
                ia[k] += vi;
            }
        }
        wr += half;
        wi += half;
    }
}

void realFromComplex (const double* zr, const double* zi, const double* wr, const double* wi, std::complex<double>* X, int m) noexcept
{
    int k = 1;
#if ZT_X64
    if (avx2)
        k = realFromComplexAvx2 (zr, zi, wr, wi, reinterpret_cast<double*> (X), m);
#endif
    for (; k < m; ++k)
    {
        // Even and odd halves from Z[k] and conj (Z[m - k]); then X = Fe + W^k Fo.
        const double cr = zr[m - k], ci = -zi[m - k];
        const double er = 0.5 * (zr[k] + cr), ei = 0.5 * (zi[k] + ci);
        const double orr = 0.5 * (zi[k] - ci), oi = -0.5 * (zr[k] - cr);
        X[k] = { er + wr[k] * orr - wi[k] * oi, ei + wr[k] * oi + wi[k] * orr };
    }
}

void realFromSplit (const double* zr, const double* zi, const double* wr, const double* wi, std::complex<double>* X, double* real, int m) noexcept
{
    int k = 1;
#if ZT_X64
    if (avx2)
        k = realFromSplitAvx2 (zr, zi, wr, wi, reinterpret_cast<double*> (X), real, m);
#endif
    for (; k < m; ++k)
    {
        const double cr = zr[m - k], ci = -zi[m - k];
        const double er = 0.5 * (zr[k] + cr), ei = 0.5 * (zi[k] + ci), hr = 0.5 * (zi[k] - ci), hi = -0.5 * (zr[k] - cr);
        const double xr = er + (wr[k] * hr - wi[k] * hi);
        if (real != nullptr)
            real[k] = xr;
        if (X != nullptr)
            X[k] = { xr, ei + (wr[k] * hi + wi[k] * hr) };
    }
}

void splitFromReal (const std::complex<double>* X, const double* wr, const double* wi, double* zr, double* zi, int m) noexcept
{
    const auto one = [&] (int k) {
        const double xr = X[k].real(), xi = X[k].imag(), cr = X[m - k].real(), ci = X[m - k].imag();
        const double er = 0.5 * (xr + cr), ei = 0.5 * (xi - ci), dr = 0.5 * (xr - cr), di = 0.5 * (xi + ci), ti = -wi[k];
        const double hr = dr * wr[k] - di * ti, hi = dr * ti + di * wr[k];
        zr[k] = er - hi;
        zi[k] = -(ei + hr);
    };
    int k = 1;
    one (0);
#if ZT_X64
    if (avx2)
        k = splitFromRealAvx2 (reinterpret_cast<const double*> (X), wr, wi, zr, zi, m);
#endif
    for (; k < m; ++k)
        one (k);
}

void maximum (const double* a, const double* b, double* y, int n) noexcept
{
    int k = 0;
#if ZT_X64
    if (avx2)
        k = maximumAvx2 (a, b, y, n);
#endif
    for (; k < n; ++k)
        y[k] = a[k] < b[k] ? b[k] : a[k];
}

void rootMagnitude (const std::complex<double>* z, double* y, int n) noexcept
{
    int k = 0;
#if ZT_X64
    if (avx2)
        k = rootMagnitudeAvx2 (reinterpret_cast<const double*> (z), y, n);
#endif
    for (; k < n; ++k)
        y[k] = std::sqrt (std::sqrt (z[k].real() * z[k].real() + z[k].imag() * z[k].imag()));
}

void differences (const double* r, const double* e, int window, int last, double* difference, double* normalised) noexcept
{
    int t = 1;
#if ZT_X64
    if (avx2)
        t = differencesAvx2 (r, e, window, last, difference, normalised);
#endif
    const double ea = e[window];
    for (; t <= last; ++t)
    {
        const double eb = e[t + window] - e[t], d = ea + eb - 2.0 * r[t];
        difference[t] = d > 0.0 ? d : 0.0;
        normalised[t] = r[t] / std::sqrt (ea * eb + 1.0e-20);
    }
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
