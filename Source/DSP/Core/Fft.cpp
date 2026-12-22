#include "DSP/Core/Fft.h"

#include "DSP/Core/MathUtils.h"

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
    int offset = 0;
    for (int len = 8; len <= n; len <<= 1)
    {
        const int half = len / 2;
        const double* wr = stageRe.data() + offset;
        const double* wi = stageIm.data() + offset;
        for (int s = 0; s < n; s += len)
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
    const double scale = inverse ? 1.0 / n : 1.0;
    for (int a = 0; a < n; ++a)
        data[a] = { r[a] * scale, sign * i[a] * scale };
}

} // namespace zygote::tune
