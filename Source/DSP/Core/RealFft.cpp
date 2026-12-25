#include "DSP/Core/RealFft.h"

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Core/SimdKernels.h"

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
    simd::fftPasses (r, i, stageRe.data(), stageIm.data(), m);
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
    simd::realFromComplex (re.data(), im.data(), postRe.data(), postIm.data(), X, m);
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
