#include "DSP/Core/RealFft.h"

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace zygote::tune
{
void RealFft::prepare (int sizePowerOfTwo)
{
    n = Fft::nextPowerOfTwo (std::max (8, sizePowerOfTwo));
    m = n / 2;
    re.assign ((std::size_t) m, 0.0);
    im.assign ((std::size_t) m, 0.0);

    int bits = 0;
    while ((1 << bits) < m)
        ++bits;
    bitReverse.resize ((std::size_t) m);
    for (int i = 0; i < m; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            if (i & (1 << b))
                r |= 1 << (bits - 1 - b);
        bitReverse[(std::size_t) i] = r;
    }

    stageRe.clear();
    stageIm.clear();
    for (int len = 8; len <= m; len <<= 1)
        for (int k = 0; k < len / 2; ++k)
        {
            stageRe.push_back (std::cos (kTwoPi * k / len));
            stageIm.push_back (-std::sin (kTwoPi * k / len));
        }
    postRe.resize ((std::size_t) m + 1);
    postIm.resize ((std::size_t) m + 1);
    for (int k = 0; k <= m; ++k)
    {
        postRe[(std::size_t) k] = std::cos (kTwoPi * k / n);
        postIm[(std::size_t) k] = -std::sin (kTwoPi * k / n);
    }
}

void RealFft::complexForward() noexcept
{
    double* r = re.data();
    double* i = im.data();
    for (int a = 0; a < m; ++a)
        if (const int b = bitReverse[(std::size_t) a]; b > a)
        {
            std::swap (r[a], r[b]);
            std::swap (i[a], i[b]);
        }
    for (int s = 0; s < m; s += 2) // twiddle 1
    {
        const double ar = r[s], ai = i[s], br = r[s + 1], bi = i[s + 1];
        r[s] = ar + br;
        i[s] = ai + bi;
        r[s + 1] = ar - br;
        i[s + 1] = ai - bi;
    }
    for (int s = 0; s < m; s += 4) // twiddles 1 and -i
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
    int offset = 0;
    for (int len = 8; len <= m; len <<= 1)
    {
        const int half = len / 2;
        const double* wr = stageRe.data() + offset;
        const double* wi = stageIm.data() + offset;
        for (int s = 0; s < m; s += len)
        {
            double* ra = r + s;
            double* ia = i + s;
            double* rb = ra + half;
            double* ib = ia + half;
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
        offset += half;
    }
}

void RealFft::forward (const double* x, std::complex<double>* X) noexcept
{
    for (int k = 0; k < m; ++k)
    {
        re[(std::size_t) k] = x[2 * k];
        im[(std::size_t) k] = x[2 * k + 1];
    }
    complexForward();
    X[0] = { re[0] + im[0], 0.0 };
    X[m] = { re[0] - im[0], 0.0 };
    for (int k = 1; k < m; ++k)
    {
        // Even and odd halves from Z[k] and conj (Z[m - k]); then X = Fe + W^k Fo.
        const double zr = re[(std::size_t) k], zi = im[(std::size_t) k];
        const double cr = re[(std::size_t) (m - k)], ci = -im[(std::size_t) (m - k)];
        const double er = 0.5 * (zr + cr), ei = 0.5 * (zi + ci);
        const double orr = 0.5 * (zi - ci), oi = -0.5 * (zr - cr);
        const double wr = postRe[(std::size_t) k], wi = postIm[(std::size_t) k];
        X[k] = { er + wr * orr - wi * oi, ei + wr * oi + wi * orr };
    }
}

void RealFft::inverse (const std::complex<double>* X, double* x) noexcept
{
    for (int k = 0; k < m; ++k)
    {
        // Fe = (X[k] + conj X[m-k]) / 2, Fo = (X[k] - conj X[m-k]) / 2 * W^-k, Z = Fe + i Fo; the transform of conj Z
        // conjugated is m times the inverse.
        const double xr = X[k].real(), xi = k == 0 ? 0.0 : X[k].imag();
        const double cr = X[m - k].real(), ci = k == 0 ? 0.0 : -X[m - k].imag();
        const double er = 0.5 * (xr + cr), ei = 0.5 * (xi + ci);
        const double dr = 0.5 * (xr - cr), di = 0.5 * (xi - ci);
        const double wr = postRe[(std::size_t) k], wi = -postIm[(std::size_t) k];
        const double orr = dr * wr - di * wi, oi = dr * wi + di * wr;
        re[(std::size_t) k] = er - oi;    // Fe + i Fo, real part
        im[(std::size_t) k] = -(ei + orr); // conjugated imaginary part
    }
    complexForward();
    const double s = 1.0 / m;
    for (int k = 0; k < m; ++k)
    {
        x[2 * k] = re[(std::size_t) k] * s;
        x[2 * k + 1] = -im[(std::size_t) k] * s;
    }
}

} // namespace zygote::tune
