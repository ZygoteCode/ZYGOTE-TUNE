// The vector kernels do what the plain loops did, to the last bit: sessions of older versions depend on it.
#include "DSP/Core/Fft.h"
#include "DSP/Core/RealFft.h"
#include "DSP/Core/SimdKernels.h"
#include "DSP/PitchCorrection/SongKernels.h"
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

TEST_CASE ("The loops that read the song do what plain loops do", "[kernels]")
{
    namespace song = songmath;
    Noise source;
    const auto fill = [&source] (std::size_t n) {
        std::vector<float> x (n);
        for (auto& v : x)
            v = 0.5f + 0.5f * (float) source.next();
        return x;
    };
    const auto near = [] (float a, float b) { return std::abs (a - b) <= 1.0e-5f * std::max (1.0f, std::abs (b)); };

    // Sums and combinations of every width.
    for (int n = 8; n <= 160; n += 8)
    {
        const auto x = fill ((std::size_t) (11 * 168)), c = fill (11);
        std::vector<float> out ((std::size_t) n + 8, -1.0f), e ((std::size_t) n);
        simd::combine (out.data(), c.data(), x.data(), 168, 11, n);
        simd::exp (x.data(), e.data(), n);
        double all = 0.0;
        bool good = true;
        for (int k = 0; k < n; ++k)
        {
            double sum = 0.0;
            for (int i = 0; i < 11; ++i)
                sum += (double) c[(std::size_t) i] * x[(std::size_t) (i * 168 + k)];
            good = good && near (out[(std::size_t) k], (float) sum) && near (e[(std::size_t) k], std::exp (x[(std::size_t) k]));
            all += x[(std::size_t) k];
        }
        INFO (n);
        CHECK (good);
        CHECK (out[(std::size_t) n] == -1.0f); // nothing beyond the end
        CHECK (near (simd::sum (x.data(), n), (float) all));
    }

    constexpr auto G = (std::size_t) song::kGroup, L = (std::size_t) song::kLanes, K = (std::size_t) song::kKeysOfGroup;
    // What was heard.
    {
        auto x = fill (G), all = fill (G);
        const auto was = x, before = all, says = fill (G), counts = fill (L);
        std::array<const float*, K> rows {};
        for (std::size_t r = 0; r < K; ++r)
            rows[r] = says.data() + (r * 5 % K) * L;
        const float total = song::hear (x.data(), rows.data(), 0.7f, counts.data(), all.data());
        double sum = 0.0;
        bool good = true;
        for (std::size_t i = 0; i < G; ++i)
        {
            const float v = was[i] * rows[i / L][i % L] * 0.7f;
            sum += v;
            good = good && near (x[i], v) && near (all[i], before[i] + v * counts[i % L]);
        }
        CHECK (good);
        CHECK (near (total, (float) sum));
    }
    // One stretch on.
    {
        const auto places = fill (song::kPaths * G), way = fill (song::kPaths * L), all = fill (G), jump = fill (L), begin = fill (L);
        auto turn = fill (K);
        turn[0] = turn[6] = turn[8] = 0.0f;
        song::Step s {};
        for (std::size_t k = 0; k < (std::size_t) song::kPaths; ++k)
            s.from[k] = places.data() + k * G;
        s.way = way.data();
        s.all = all.data();
        s.jump = jump.data();
        s.turn = turn.data();
        s.begin = begin.data();
        s.anew = 0.3f;
        std::vector<float> out (G);
        song::step (s, out.data());
        bool good = true;
        for (std::size_t r = 0; r < K; ++r)
            for (std::size_t l = 0; l < L; ++l)
            {
                double v = 0.3 * begin[l] + (double) jump[l] * all[r * L + l];
                for (std::size_t k = 0; k < (std::size_t) song::kPaths; ++k)
                    v += (double) way[k * L + l] * places[k * G + r * L + l];
                for (std::size_t j = 0; j < K; ++j)
                    v += (double) turn[j] * places[2 * G + (r + K - j) % K * L + l];
                good = good && near (out[r * L + l], (float) v);
            }
        CHECK (good);
    }
    // Gathered.
    {
        const auto x = fill (G), counts = fill (L);
        auto room = fill (K * 30);
        const auto before = room;
        std::array<float*, K> to {};
        std::array<float, K> sum {}, counted {};
        for (std::size_t r = 0; r < K; ++r)
            to[r] = room.data() + 30 * r + 3;
        song::gather (x.data(), counts.data(), to.data(), sum.data(), counted.data());
        bool good = true;
        for (std::size_t r = 0; r < K; ++r)
        {
            double a = 0.0, b = 0.0;
            for (std::size_t l = 0; l < L; ++l)
            {
                a += x[r * L + l];
                b += (double) x[r * L + l] * counts[l];
                good = good && near (to[r][l], before[30 * r + 3 + l] + x[r * L + l]);
            }
            good = good && near (sum[r], (float) a) && near (counted[r], (float) b) && room[30 * r] == before[30 * r] && room[30 * r + 28] == before[30 * r + 28];
        }
        CHECK (good);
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
