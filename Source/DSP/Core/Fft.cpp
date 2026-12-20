#include "DSP/Core/Fft.h"

#include "DSP/Core/MathUtils.h"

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
}

void Fft::transform (std::complex<double>* data, bool inverse) const noexcept
{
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

} // namespace zygote::tune
