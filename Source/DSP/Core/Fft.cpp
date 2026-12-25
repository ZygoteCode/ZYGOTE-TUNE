#include "DSP/Core/Fft.h"

#include "DSP/Core/MathUtils.h"
#include "DSP/Core/SimdKernels.h"

#include <cmath>
#include <utility>

namespace zygote::tune
{
int Fft::nextPowerOfTwo (int x) noexcept
{
    int p = 1;
    while (p < x)
        p <<= 1;
    return p;
}

void Fft::prepare (int sizePowerOfTwo)
{
    n = nextPowerOfTwo (std::max (2, sizePowerOfTwo));
    logN = 0;
    while ((1 << logN) < n)
        ++logN;

    twiddles.resize ((std::size_t) n / 2);
    for (int k = 0; k < n / 2; ++k)
        twiddles[(std::size_t) k] = std::polar (1.0, -kTwoPi * k / n);

    bitReverse.resize ((std::size_t) n);
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < logN; ++b)
            if (i & (1 << b))
                r |= 1 << (logN - 1 - b);
        bitReverse[(std::size_t) i] = r;
    }

    stageRe.clear();
    stageIm.clear();
    for (int len = 8; len <= n; len <<= 1)
        for (int k = 0; k < len / 2; ++k)
        {
            stageRe.push_back (std::cos (kTwoPi * k / len));
            stageIm.push_back (-std::sin (kTwoPi * k / len));
        }
    re.assign ((std::size_t) n, 0.0);
    im.assign ((std::size_t) n, 0.0);
    fast = fast && n >= 8;
}

void Fft::transform (std::complex<double>* data, bool inverse) const noexcept
{
    if (fast)
    {
        fastTransform (data, inverse);
        return;
    }
    for (int i = 0; i < n; ++i)
    {
        const int r = bitReverse[(std::size_t) i];
        if (r > i)
            std::swap (data[i], data[r]);
    }

    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len / 2;
        const int step = n / len;
        for (int start = 0; start < n; start += len)
        {
            for (int k = 0; k < half; ++k)
            {
                auto w = twiddles[(std::size_t) (k * step)];
                if (inverse)
                    w = std::conj (w);
                const auto u = data[start + k];
                const auto v = data[start + k + half] * w;
                data[start + k] = u + v;
                data[start + k + half] = u - v;
            }
        }
    }

    if (inverse)
    {
        const double s = 1.0 / n;
        for (int i = 0; i < n; ++i)
            data[i] *= s;
    }
}

void Fft::forwardSplit (const double* x, const double*& real, const double*& imaginary) const noexcept
{
    double *r = re.data(), *i = im.data();
    for (int a = 0; a < n; ++a)
    {
        const double* v = x + 2 * bitReverse[(std::size_t) a];
        r[a] = v[0];
        i[a] = v[1];
    }
    simd::fftPasses (r, i, stageRe.data(), stageIm.data(), n);
    real = r;
    imaginary = i;
}

void Fft::inverseSplit (const double* zr, const double* zi, double* x) const noexcept
{
    double *r = re.data(), *i = im.data();
    for (int a = 0; a < n; ++a)
    {
        const auto b = (std::size_t) bitReverse[(std::size_t) a];
        r[a] = zr[b];
        i[a] = zi[b];
    }
    simd::fftPasses (r, i, stageRe.data(), stageIm.data(), n);
    const double scale = 1.0 / n;
    for (int a = 0; a < n; ++a)
    {
        x[2 * a] = r[a] * scale;
        x[2 * a + 1] = -i[a] * scale;
    }
}

void Fft::fastTransform (std::complex<double>* data, bool inverse) const noexcept
{
    // The inverse is the conjugate of the forward transform of the conjugate, over n.
    double* r = re.data();
    double* i = im.data();
    const double sign = inverse ? -1.0 : 1.0;
    for (int a = 0; a < n; ++a)
    {
        const auto& v = data[bitReverse[(std::size_t) a]];
        r[a] = v.real();
        i[a] = sign * v.imag();
    }
    simd::fftPasses (r, i, stageRe.data(), stageIm.data(), n);
    const double scale = inverse ? 1.0 / n : 1.0;
    for (int a = 0; a < n; ++a)
        data[a] = { r[a] * scale, sign * i[a] * scale };
}

} // namespace zygote::tune
