// The vector kernels do what the plain loops did, to the last bit: sessions of older versions depend on it.
#include "DSP/Core/Fft.h"
#include "DSP/Core/RealFft.h"
#include "DSP/Core/SimdKernels.h"
#include "DSP/Resynthesis/TimeTrack.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

using namespace zygote::tune;
using zygote::test::Noise;

namespace
{
using Complex = std::complex<double>;

std::vector<double> noise (std::size_t n, Noise& source)
{
    std::vector<double> x (n);
    for (auto& v : x)
        v = source.next();
    return x;
}

/** The radix-2 passes one operation after the other, as they were before the kernels. */
void plainPasses (std::vector<double>& r, std::vector<double>& i, int n)
{
    for (int len = 2; len <= n; len <<= 1)
        for (int s = 0; s < n; s += len)
            for (int k = 0; k < len / 2; ++k)
            {
                const auto a = (std::size_t) (s + k), b = a + (std::size_t) len / 2;
                double vr = r[b], vi = i[b];
                if (len == 4 && k == 1)
                {
                    vr = i[b];
                    vi = -r[b];
                }
                else if (len > 4)
                {
                    const double wr = std::cos (kTwoPi * k / len), wi = -std::sin (kTwoPi * k / len);
                    vr = r[b] * wr - i[b] * wi;
                    vi = r[b] * wi + i[b] * wr;
                }
                r[b] = r[a] - vr;
                i[b] = i[a] - vi;
                r[a] += vr;
                i[a] += vi;
            }
}
} // namespace

TEST_CASE ("The passes of the transform are the same to the last bit", "[kernels]")
{
    Noise source;
    for (int n = 8; n <= 2048; n *= 2)
    {
        auto r = noise ((std::size_t) n, source), i = noise ((std::size_t) n, source);
        r[3] = i[5] = 0.0;
        auto pr = r, pi = i;
        std::vector<double> wr, wi;
        for (int len = 8; len <= n; len <<= 1)
            for (int k = 0; k < len / 2; ++k)
            {
                wr.push_back (std::cos (kTwoPi * k / len));
                wi.push_back (-std::sin (kTwoPi * k / len));
            }
        simd::fftPasses (r.data(), i.data(), wr.data(), wi.data(), n);
        plainPasses (pr, pi, n);
        CHECK (r == pr);
        CHECK (i == pi);
    }
}

TEST_CASE ("Real transforms are right, both ways", "[kernels]")
{
    Noise source;
    for (int n : { 8, 16, 64, 1024 })
    {
        const auto x = noise ((std::size_t) n, source);
        RealFft fft;
        fft.prepare (n);
        std::vector<Complex> X ((std::size_t) n / 2 + 1);
        fft.forward (x.data(), X.data());
        double worst = 0.0;
        for (int k = 0; k <= n / 2; ++k)
        {
            Complex sum;
            for (int t = 0; t < n; ++t)
                sum += x[(std::size_t) t] * std::polar (1.0, -kTwoPi * (double) ((long long) k * t % n) / n);
            worst = std::max (worst, std::abs (sum - X[(std::size_t) k]));
        }
        CHECK (worst < 1.0e-11);
        std::vector<double> y ((std::size_t) n);
        fft.inverse (X.data(), y.data());
        for (std::size_t t = 0; t < x.size(); ++t)
            CHECK (std::abs (x[t] - y[t]) < 1.0e-13);
    }
}

TEST_CASE ("Half spectra are put together and taken apart as with std::complex", "[kernels]")
{
    Noise source;
    for (int m : { 8, 32, 1024 })
    {
        const auto zr = noise ((std::size_t) m, source), zi = noise ((std::size_t) m, source);
        std::vector<double> wr ((std::size_t) m + 1), wi ((std::size_t) m + 1), real ((std::size_t) m + 1), sr ((std::size_t) m), si ((std::size_t) m);
        for (int k = 0; k <= m; ++k)
        {
            const auto w = std::polar (1.0, -kTwoPi * k / (2 * m));
            wr[(std::size_t) k] = w.real();
            wi[(std::size_t) k] = w.imag();
        }
        std::vector<Complex> X ((std::size_t) m + 1), Y = X;
        simd::realFromSplit (zr.data(), zi.data(), wr.data(), wi.data(), X.data(), real.data(), m);
        simd::realFromComplex (zr.data(), zi.data(), wr.data(), wi.data(), Y.data(), m);
        for (int k = 1; k < m; ++k)
        {
            const auto a = (std::size_t) k, b = (std::size_t) (m - k);
            const Complex z (zr[a], zi[a]), c (zr[b], -zi[b]), w (wr[a], wi[a]);
            const Complex want = 0.5 * (z + c) + w * (Complex (0.0, -0.5) * (z - c));
            CHECK (X[a] == want);
            CHECK (real[a] == want.real());
            CHECK (std::abs (Y[a] - want) < 1.0e-15);
        }
        X[0] = { 0.3, 0.0 };
        X[(std::size_t) m] = { -0.2, 0.0 };
        simd::splitFromReal (X.data(), wr.data(), wi.data(), sr.data(), si.data(), m);
        for (int k = 0; k < m; ++k)
        {
            const auto a = (std::size_t) k;
            const Complex x = X[a], c = std::conj (X[(std::size_t) (m - k)]);
            const Complex want = 0.5 * (x + c) + Complex (0.0, 1.0) * (0.5 * (x - c) * std::conj (Complex (wr[a], wi[a])));
            CHECK (sr[a] == want.real());
            CHECK (si[a] == -want.imag());
        }
    }
}

TEST_CASE ("The loops of the pitch analysis are the same to the last bit", "[kernels]")
{
    Noise source;
    constexpr int n = 403, window = 100;
    std::vector<Complex> z ((std::size_t) n);
    for (auto& v : z)
        v = { source.next(), source.next() };
    std::vector<double> y ((std::size_t) n), high = noise ((std::size_t) n, source), other = noise ((std::size_t) n, source), top ((std::size_t) n);
    simd::rootMagnitude (z.data(), y.data(), n);
    for (std::size_t k = 0; k < z.size(); ++k)
        CHECK (y[k] == std::sqrt (std::sqrt (std::norm (z[k]))));
    simd::maximum (high.data(), other.data(), top.data(), n);
    for (std::size_t k = 0; k < top.size(); ++k)
        CHECK (top[k] == std::max (high[k], other[k]));

    std::vector<double> energy ((std::size_t) n + 1, 0.0), d ((std::size_t) n), c ((std::size_t) n);
    for (std::size_t k = 0; k < high.size(); ++k)
        energy[k + 1] = energy[k] + high[k] * high[k];
    const int last = n - window;
    simd::differences (other.data(), energy.data(), window, last, d.data(), c.data());
    for (int t = 1; t <= last; ++t)
    {
        const auto a = (std::size_t) t;
        const double ea = energy[(std::size_t) window], eb = energy[(std::size_t) (t + window)] - energy[a];
        CHECK (d[a] == std::max (0.0, ea + eb - 2.0 * other[a]));
        CHECK (c[a] == other[a] / std::sqrt (ea * eb + 1.0e-20));
    }
}

TEST_CASE ("A time track answers every question as a search would", "[kernels]")
{
    Noise source;
    TimeTrack<64, 2> track;
    std::vector<double> times;
    double t = 0.0;
    const auto want = [&times] (double at) { // held beyond both ends of what is remembered
        const std::size_t first = times.size() > 64 ? times.size() - 64 : 0;
        if (at <= times[first])
            return std::sin (times[first]);
        if (at >= times.back())
            return std::sin (times.back());
        const auto b = std::upper_bound (times.begin() + (std::ptrdiff_t) first, times.end(), at);
        const double t0 = *(b - 1), t1 = *b, fr = (at - t0) / (t1 - t0);
        return std::sin (t0) + fr * (std::sin (t1) - std::sin (t0));
    };
    int wrong = 0;
    for (int k = 0; k < 400; ++k)
    {
        t += 1.0 + source.next() * 0.9;
        times.push_back (t);
        track.push (t, { std::sin (t), 1.0 });
        for (int q = 0; q < 40; ++q)
        {
            const double at = q % 4 == 0 ? t - 90.0 * std::abs (source.next()) : q % 4 == 1 ? times[times.size() / 2] : t - 0.13 * q;
            wrong += track.at (at)[0] != want (at);
        }
    }
    CHECK (wrong == 0);
}
