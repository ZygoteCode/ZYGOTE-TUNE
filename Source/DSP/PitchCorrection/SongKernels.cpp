#include "DSP/PitchCorrection/SongKernels.h"

#include "DSP/Core/SimdKernels.h"

#if defined(_M_X64) || defined(__x86_64__)
 #include <immintrin.h>
 #if defined(_MSC_VER)
  #define ZT_AVX2_TARGET
 #else
  #define ZT_AVX2_TARGET __attribute__ ((target ("avx2,fma")))
 #endif
 #define ZT_X64 1
#else
 #define ZT_X64 0
#endif

namespace zygote::tune::songmath
{
namespace
{
#if ZT_X64
    ZT_AVX2_TARGET float sumOf (__m256 v) noexcept
    {
        __m128 h = _mm_add_ps (_mm256_castps256_ps128 (v), _mm256_extractf128_ps (v, 1));
        h = _mm_add_ps (h, _mm_movehl_ps (h, h));
        return _mm_cvtss_f32 (_mm_add_ss (h, _mm_shuffle_ps (h, h, 1)));
    }

    ZT_AVX2_TARGET float hearAvx2 (float* x, const float* const* says, float by, const float* counts, float* all) noexcept
    {
        const __m256 b = _mm256_set1_ps (by), c0 = _mm256_loadu_ps (counts), c1 = _mm256_loadu_ps (counts + 8), c2 = _mm256_loadu_ps (counts + 16);
        __m256 total = _mm256_setzero_ps();
        for (int r = 0; r < kKeysOfGroup; ++r, x += kLanes, all += kLanes)
        {
            const float* s = says[r];
            const __m256 v0 = _mm256_mul_ps (_mm256_mul_ps (_mm256_loadu_ps (x), _mm256_loadu_ps (s)), b);
            const __m256 v1 = _mm256_mul_ps (_mm256_mul_ps (_mm256_loadu_ps (x + 8), _mm256_loadu_ps (s + 8)), b);
            const __m256 v2 = _mm256_mul_ps (_mm256_mul_ps (_mm256_loadu_ps (x + 16), _mm256_loadu_ps (s + 16)), b);
            _mm256_storeu_ps (x, v0);
            _mm256_storeu_ps (x + 8, v1);
            _mm256_storeu_ps (x + 16, v2);
            _mm256_storeu_ps (all, _mm256_fmadd_ps (v0, c0, _mm256_loadu_ps (all)));
            _mm256_storeu_ps (all + 8, _mm256_fmadd_ps (v1, c1, _mm256_loadu_ps (all + 8)));
            _mm256_storeu_ps (all + 16, _mm256_fmadd_ps (v2, c2, _mm256_loadu_ps (all + 16)));
            total = _mm256_add_ps (total, _mm256_add_ps (v0, _mm256_add_ps (v1, v2)));
        }
        const float out = sumOf (total);
        _mm256_zeroupper();
        return out;
    }

    ZT_AVX2_TARGET void stepAvx2 (const Step& s, float* to) noexcept
    {
        // The same for every key.
        __m256 begin[3], jump[3];
        const __m256 anew = _mm256_set1_ps (s.anew);
        for (int v = 0; v < 3; ++v)
        {
            begin[v] = _mm256_mul_ps (anew, _mm256_loadu_ps (s.begin + 8 * v));
            jump[v] = _mm256_loadu_ps (s.jump + 8 * v);
        }
        int up[kKeysOfGroup], ups = 0;
        for (int j = 0; j < kKeysOfGroup; ++j)
            if (s.turn[j] != 0.0f)
                up[ups++] = j;
        const float* here = s.from[kPaths / 2];
        for (int r = 0; r < kKeysOfGroup; r += 2)
        {
            // Two keys side by side, each in two sums: twelve numbers under way at a time keep the processor busy.
            const float *e = s.all + r * kLanes, *f = e + kLanes;
            __m256 a0 = begin[0], a1 = begin[1], a2 = begin[2], c0 = a0, c1 = a1, c2 = a2;
            __m256 b0 = _mm256_mul_ps (jump[0], _mm256_loadu_ps (e)), b1 = _mm256_mul_ps (jump[1], _mm256_loadu_ps (e + 8)), b2 = _mm256_mul_ps (jump[2], _mm256_loadu_ps (e + 16));
            __m256 d0 = _mm256_mul_ps (jump[0], _mm256_loadu_ps (f)), d1 = _mm256_mul_ps (jump[1], _mm256_loadu_ps (f + 8)), d2 = _mm256_mul_ps (jump[2], _mm256_loadu_ps (f + 16));
            for (int k = 0; k < kPaths; ++k)
            {
                const float *x = s.from[k] + r * kLanes, *w = s.way + k * kLanes;
                const __m256 w0 = _mm256_loadu_ps (w), w1 = _mm256_loadu_ps (w + 8), w2 = _mm256_loadu_ps (w + 16);
                a0 = _mm256_fmadd_ps (w0, _mm256_loadu_ps (x), a0);
                a1 = _mm256_fmadd_ps (w1, _mm256_loadu_ps (x + 8), a1);
                a2 = _mm256_fmadd_ps (w2, _mm256_loadu_ps (x + 16), a2);
                c0 = _mm256_fmadd_ps (w0, _mm256_loadu_ps (x + kLanes), c0);
                c1 = _mm256_fmadd_ps (w1, _mm256_loadu_ps (x + kLanes + 8), c1);
                c2 = _mm256_fmadd_ps (w2, _mm256_loadu_ps (x + kLanes + 16), c2);
            }
            a0 = _mm256_add_ps (a0, b0);
            a1 = _mm256_add_ps (a1, b1);
            a2 = _mm256_add_ps (a2, b2);
            c0 = _mm256_add_ps (c0, d0);
            c1 = _mm256_add_ps (c1, d1);
            c2 = _mm256_add_ps (c2, d2);
            b0 = b1 = b2 = d0 = d1 = d2 = _mm256_setzero_ps();
            int i = 0;
            for (; i + 2 <= ups; i += 2)
            {
                const auto of = [here] (int key, int below) { return here + (key >= below ? key - below : key - below + kKeysOfGroup) * kLanes; };
                const __m256 w = _mm256_broadcast_ss (s.turn + up[i]), v = _mm256_broadcast_ss (s.turn + up[i + 1]);
                const float *x = of (r, up[i]), *y = of (r + 1, up[i]), *p = of (r, up[i + 1]), *q = of (r + 1, up[i + 1]);
                a0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x), a0);
                a1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x + 8), a1);
                a2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x + 16), a2);
                c0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y), c0);
                c1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y + 8), c1);
                c2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y + 16), c2);
                b0 = _mm256_fmadd_ps (v, _mm256_loadu_ps (p), b0);
                b1 = _mm256_fmadd_ps (v, _mm256_loadu_ps (p + 8), b1);
                b2 = _mm256_fmadd_ps (v, _mm256_loadu_ps (p + 16), b2);
                d0 = _mm256_fmadd_ps (v, _mm256_loadu_ps (q), d0);
                d1 = _mm256_fmadd_ps (v, _mm256_loadu_ps (q + 8), d1);
                d2 = _mm256_fmadd_ps (v, _mm256_loadu_ps (q + 16), d2);
            }
            for (; i < ups; ++i)
            {
                const __m256 w = _mm256_broadcast_ss (s.turn + up[i]);
                const float* x = here + (r >= up[i] ? r - up[i] : r - up[i] + kKeysOfGroup) * kLanes;
                const float* y = here + (r + 1 >= up[i] ? r + 1 - up[i] : r + 1 - up[i] + kKeysOfGroup) * kLanes;
                a0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x), a0);
                a1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x + 8), a1);
                a2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (x + 16), a2);
                c0 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y), c0);
                c1 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y + 8), c1);
                c2 = _mm256_fmadd_ps (w, _mm256_loadu_ps (y + 16), c2);
            }
            float* o = to + r * kLanes;
            _mm256_storeu_ps (o, _mm256_add_ps (a0, b0));
            _mm256_storeu_ps (o + 8, _mm256_add_ps (a1, b1));
            _mm256_storeu_ps (o + 16, _mm256_add_ps (a2, b2));
            _mm256_storeu_ps (o + kLanes, _mm256_add_ps (c0, d0));
            _mm256_storeu_ps (o + kLanes + 8, _mm256_add_ps (c1, d1));
            _mm256_storeu_ps (o + kLanes + 16, _mm256_add_ps (c2, d2));
        }
        _mm256_zeroupper();
    }

    /** The sums of four vectors. */
    ZT_AVX2_TARGET __m128 sumsOf (__m256 a, __m256 b, __m256 c, __m256 d) noexcept
    {
        const __m256 s = _mm256_hadd_ps (_mm256_hadd_ps (a, b), _mm256_hadd_ps (c, d));
        return _mm_add_ps (_mm256_castps256_ps128 (s), _mm256_extractf128_ps (s, 1));
    }

    ZT_AVX2_TARGET void gatherAvx2 (const float* x, const float* counts, float* const* to, float* sum, float* counted) noexcept
    {
        const __m256 c0 = _mm256_loadu_ps (counts), c1 = _mm256_loadu_ps (counts + 8), c2 = _mm256_loadu_ps (counts + 16);
        for (int r = 0; r < kKeysOfGroup; r += 4)
        {
            __m256 s[4], w[4];
            for (int i = 0; i < 4; ++i, x += kLanes)
            {
                float* t = to[r + i];
                const __m256 v0 = _mm256_loadu_ps (x), v1 = _mm256_loadu_ps (x + 8), v2 = _mm256_loadu_ps (x + 16);
                _mm256_storeu_ps (t, _mm256_add_ps (_mm256_loadu_ps (t), v0));
                _mm256_storeu_ps (t + 8, _mm256_add_ps (_mm256_loadu_ps (t + 8), v1));
                _mm256_storeu_ps (t + 16, _mm256_add_ps (_mm256_loadu_ps (t + 16), v2));
                s[i] = _mm256_add_ps (v0, _mm256_add_ps (v1, v2));
                w[i] = _mm256_fmadd_ps (v0, c0, _mm256_fmadd_ps (v1, c1, _mm256_mul_ps (v2, c2)));
            }
            _mm_storeu_ps (sum + r, sumsOf (s[0], s[1], s[2], s[3]));
            _mm_storeu_ps (counted + r, sumsOf (w[0], w[1], w[2], w[3]));
        }
        _mm256_zeroupper();
    }
#endif
}

float hear (float* x, const float* const* says, float by, const float* counts, float* all) noexcept
{
#if ZT_X64
    if (simd::hasAvx2())
        return hearAvx2 (x, says, by, counts, all);
#endif
    float total = 0.0f;
    for (int r = 0; r < kKeysOfGroup; ++r)
        for (int l = 0; l < kLanes; ++l)
        {
            float& v = x[r * kLanes + l];
            v *= says[r][l] * by;
            all[r * kLanes + l] += v * counts[l];
            total += v;
        }
    return total;
}

void step (const Step& s, float* to) noexcept
{
#if ZT_X64
    if (simd::hasAvx2())
    {
        stepAvx2 (s, to);
        return;
    }
#endif
    for (int r = 0; r < kKeysOfGroup; ++r)
        for (int l = 0; l < kLanes; ++l)
        {
            float v = s.anew * s.begin[l] + s.jump[l] * s.all[r * kLanes + l];
            for (int k = 0; k < kPaths; ++k)
                v += s.way[k * kLanes + l] * s.from[k][r * kLanes + l];
            for (int j = 0; j < kKeysOfGroup; ++j)
                v += s.turn[j] * s.from[kPaths / 2][((r - j + kKeysOfGroup) % kKeysOfGroup) * kLanes + l];
            to[r * kLanes + l] = v;
        }
}

void gather (const float* x, const float* counts, float* const* to, float* sum, float* counted) noexcept
{
#if ZT_X64
    if (simd::hasAvx2())
    {
        gatherAvx2 (x, counts, to, sum, counted);
        return;
    }
#endif
    for (int r = 0; r < kKeysOfGroup; ++r)
    {
        float all = 0.0f, some = 0.0f;
        for (int l = 0; l < kLanes; ++l)
        {
            const float v = x[r * kLanes + l];
            to[r][l] += v;
            all += v;
            some += v * counts[l];
        }
        sum[r] = all;
        counted[r] = some;
    }
}
} // namespace zygote::tune::songmath
