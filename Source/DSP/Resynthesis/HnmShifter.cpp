#include "DSP/Resynthesis/HnmShifter.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kHopSeconds = 0.0025;
    constexpr double kMaxVoicedHz = 8000.0;
    constexpr double kTaperStart = 0.85;          // taper c(f): 1 below 0.85 F_max, raised cosine to 0 at F_max
    constexpr double kPeriods = 3.0;              // analysis window length in periods
    constexpr double kWindowMargin = 1.11;        // chirp (4 %), refinement (3 %) and F0 tolerance (3 %)
    constexpr double kMaxChirp = 0.08;            // |relative F0 change| over half a window
    constexpr double kMaxRefine = 0.03;           // |relative F0 correction| per pass
    constexpr double kJumpCents = 60.0;           // larger F0 steps between frames: fade out / fade in
    constexpr double kMinHarmonicity = 0.6;       // fraction of the in-band energy on the harmonic bins
    constexpr double kRolloffNepersPerOctave = 1.3815510557964274; // 12 dB / octave above f_K
    constexpr double kLogFloor = -46.0;           // log(1e-20)
    constexpr double kRelativeFloor = 20.0;       // envelope floor below the strongest harmonic (nepers, 174 dB)
    constexpr double kSignificance = 12.66;       // harmonics more than 110 dB below the strongest get G = 0
    constexpr double kPhaseTrustCents = 100.0;    // noisy source phases are trusted as exp(-|shift| / this)
    constexpr double kRateBeta = 10.0;            // Kaiser beta of the rate-conversion filters
    constexpr double kWarpBeta = 6.5;             // Kaiser beta of the 16-tap warp interpolator (< -71 dB to 0.33 fs_i)

    double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        const double q = 0.25 * x * x;
        for (int k = 1; k < 64; ++k)
        {
            term *= q / ((double) k * (double) k);
            sum += term;
            if (term < 1.0e-17 * sum)
                break;
        }
        return sum;
    }

    double kaiser (double x, double beta) noexcept // x in [-1, 1]
    {
        const double a = 1.0 - x * x;
        return a <= 0.0 ? 0.0 : besselI0 (beta * std::sqrt (a)) / besselI0 (beta);
    }

    double sinc (double x) noexcept
    {
        if (std::abs (x) < 1.0e-12)
            return 1.0;
        return std::sin (kPi * x) / (kPi * x);
    }

    double wrapPhase (double p) noexcept
    {
        return p - kTwoPi * std::floor ((p + kPi) / kTwoPi);
    }

    int decimationFor (double fs) noexcept
    {
        int d = 1;
        while (fs / (2.0 * d) >= 20000.0 && d < 16)
            d *= 2;
        return d;
    }

    int hopFor (double fsi) noexcept { return std::max (8, (int) std::lround (kHopSeconds * fsi)); }

    double maxVoicedFor (double fsi) noexcept { return std::min (kMaxVoicedHz, 0.4 * fsi); }

    int halfWindowFor (double fsi, double minHz) noexcept
    {
        return (int) std::ceil (0.5 * kPeriods * kWindowMargin * fsi / std::clamp (minHz, 20.0, 2000.0));
    }

    int rateTapsFor (int d, int taps) noexcept { return d > 1 ? taps : 0; }
} // namespace

int HnmShifter::minimumLatency (double sampleRate, double minHz) noexcept
{
    const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int d = decimationFor (rate);
    const double fsiLocal = rate / d;
    const int m = rateTapsFor (d, kRateTaps);
    return d * (2 * m + hopFor (fsiLocal) + halfWindowFor (fsiLocal, minHz) + kKernelHalf + 4);
}

int HnmShifter::fftOrder (int n) const noexcept
{
    int o = 0;
    while ((1 << o) < n)
        ++o;
    return o;
}

void HnmShifter::prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, kMaxChannels);
    dec = decimationFor (fs);
    fsi = fs / dec;
    hop = hopFor (fsi);
    fMax = maxVoicedFor (fsi);
    taperLo = kTaperStart * fMax;
    const double lo = std::clamp (minHz, 20.0, 2000.0);
    minF0 = 0.97 * lo;
    maxF0 = std::min (0.5 * fMax, std::max (4000.0, std::clamp (maxHz, lo, 8000.0)));
    latency = std::max (latencySamples, minimumLatency (fs, minHz));

    kCap = (int) std::ceil (fMax / (0.9 * minF0)) + 2;
    jCap = 2 * kCap + 2;

    // Analysis sizes: N_w >= 3 (F_max + fs_i / 2) / F0 for the lowest F0 the refinement can reach.
    nwMax = Fft::nextPowerOfTwo ((int) std::ceil (kPeriods * (fMax + 0.5 * fsi) / (0.97 * minF0)));
    nwMax = std::max (nwMax, 64);
    ncep = Fft::nextPowerOfTwo (std::max (256, (int) std::ceil (fsi / 50.0)));
    for (int o = 6; o <= fftOrder (std::max (nwMax, ncep)); ++o)
    {
        ffts[(std::size_t) o].prepare (1 << o);
        ffts[(std::size_t) o].setFast (! legacy);
    }

    // Rate-conversion filters: Kaiser windowed sinc, cut-off fs_i / 2, length 2 D M + 1.
    const int m = rateTapsFor (dec, kRateTaps);
    if (dec > 1)
    {
        const int length = 2 * dec * m + 1;
        decTaps.assign ((std::size_t) length, 0.0);
        double sum = 0.0;
        for (int l = 0; l < length; ++l)
        {
            const double n = (double) (l - dec * m);
            decTaps[(std::size_t) l] = sinc (n / dec) * kaiser (n / (dec * m), kRateBeta);
            sum += decTaps[(std::size_t) l];
        }
        for (auto& t : decTaps)
            t /= sum;
        intTaps = decTaps;
        for (auto& t : intTaps)
            t *= dec; // zero-stuffed upsampling: unity passband gain
    }
    else
    {
        decTaps.assign (1, 1.0);
        intTaps.assign (1, 1.0);
    }

    // Warp interpolator: h(x) = sinc (x) kaiser (x / half), polyphase rows p = 0..osr-1 holding
    // h(k - p / osr) for the taps k = -half+1..half, followed by the deltas to row p + 1.
    {
        constexpr int taps = 2 * kKernelHalf;
        auto h = [] (double x) { return std::abs (x) >= kKernelHalf ? 0.0 : sinc (x) * kaiser (x / kKernelHalf, kWarpBeta); };
        kernel.assign ((std::size_t) (kKernelOversampling * 2 * taps), 0.0);
        for (int p = 0; p < kKernelOversampling; ++p)
            for (int t = 0; t < taps; ++t)
            {
                const double x = (double) (t - kKernelHalf + 1) - (double) p / kKernelOversampling;
                const double v = h (x);
                kernel[(std::size_t) (p * 2 * taps + t)] = v;
                kernel[(std::size_t) (p * 2 * taps + taps + t)] = h (x - 1.0 / kKernelOversampling) - v;
            }
    }

    // Rings.
    const int hw = halfWindowFor (fsi, minHz);
    halfWindow = hw;
    const long long inSize = Fft::nextPowerOfTwo (latency + 2 * dec * m + 64);
    const long long lowSize = Fft::nextPowerOfTwo (latency / dec + 2 * hw + 2 * hop + 4 * kKernelHalf + 4 * m + 64);
    const long long diffSize = Fft::nextPowerOfTwo (4 * m + 4 * hop + 64);
    inMask = inSize - 1;
    lowMask = lowSize - 1;
    diffMask = diffSize - 1;
    for (auto& v : in)
        v.assign ((std::size_t) inSize, 0.0);
    for (auto& v : low)
        v.assign ((std::size_t) lowSize, 0.0);
    for (auto& v : diff)
        v.assign ((std::size_t) diffSize, 0.0);

    // Frames and work buffers.
    for (auto& f : frames)
        for (auto& c : f.ch)
        {
            c.amp.assign ((std::size_t) kCap, 0.0);
            c.logAmp.assign ((std::size_t) kCap, kLogFloor);
            c.logRaw.assign ((std::size_t) kCap, kLogFloor);
            c.psiRe.assign ((std::size_t) kCap, 1.0);
            c.psiIm.assign ((std::size_t) kCap, 0.0);
            c.ampOut.assign ((std::size_t) jCap, 0.0);
            c.psiOutRe.assign ((std::size_t) jCap, 1.0);
            c.psiOutIm.assign ((std::size_t) jCap, 0.0);
        }
    work.assign ((std::size_t) std::max (nwMax, ncep), {});
    cep.assign ((std::size_t) ncep, {});
    warped.assign ((std::size_t) nwMax, 0.0);
    warped2.assign ((std::size_t) nwMax, 0.0);
    hann.assign ((std::size_t) nwMax, 0.0);
    hannD.assign ((std::size_t) nwMax, 0.0);
    for (int n = 0; n < nwMax; ++n)
    {
        hann[(std::size_t) n] = 0.5 - 0.5 * std::cos (kTwoPi * n / nwMax);
        hannD[(std::size_t) n] = (kPi / nwMax) * std::sin (kTwoPi * n / nwMax);
    }
    segment.assign ((std::size_t) hop, 0.0);
    phiGrid0.assign ((std::size_t) ncep / 2 + 1, 0.0);
    phiGrid1.assign ((std::size_t) ncep / 2 + 1, 0.0);
    logGrid0.assign ((std::size_t) ncep / 2 + 1, 0.0);
    logGrid1.assign ((std::size_t) ncep / 2 + 1, 0.0);
    exRe.assign ((std::size_t) kCap, 1.0);
    exIm.assign ((std::size_t) kCap, 0.0);
    powK.assign ((std::size_t) kCap, 0.0);
    noiseK.assign ((std::size_t) kCap, 0.0);
    for (auto& g : gainState)
        g.assign ((std::size_t) kCap, 1.0);
    reset();
}

void HnmShifter::reset() noexcept
{
    for (auto& v : in)
        std::fill (v.begin(), v.end(), 0.0);
    for (auto& v : low)
        std::fill (v.begin(), v.end(), 0.0);
    for (auto& v : diff)
        std::fill (v.begin(), v.end(), 0.0);
    for (auto& f : frames)
    {
        f.index = -1;
        f.voiced = f.continuous = false;
        f.identity = true;
        f.f0 = f.w = f.wOut = f.theta = f.delta = 0.0;
        f.ratio = f.beta = 1.0;
        for (auto& c : f.ch)
            c.k = c.j = 0;
    }
    now = -1;
    analysed = -1;
    synthesised = -1;
    lastRefinedF0 = 0.0;
}

double HnmShifter::delayedInput (int channel) const noexcept
{
    const long long t = now - latency;
    if (t < 0)
        return 0.0;
    return in[(std::size_t) std::clamp (channel, 0, channels - 1)][(std::size_t) (t & inMask)];
}

//==============================================================================
// Rate conversion
//==============================================================================
void HnmShifter::pushDecimators() noexcept
{
    if (dec == 1)
    {
        for (int s = 0; s <= kMaxChannels; ++s)
            low[(std::size_t) s][(std::size_t) (now & lowMask)] = in[(std::size_t) s][(std::size_t) (now & inMask)];
        return;
    }
    if (now % dec != 0)
        return;
    const long long q = now / dec;
    const int length = (int) decTaps.size();
    for (int s = 0; s <= kMaxChannels; ++s)
    {
        if (s >= channels && s != kMaxChannels)
            continue; // unused channel slot (the mono stream lives in slot kMaxChannels)
        const auto& ring = in[(std::size_t) s];
        double acc = 0.0;
        for (int l = 0; l < length; ++l)
            acc += decTaps[(std::size_t) l] * ring[(std::size_t) ((now - l) & inMask)];
        low[(std::size_t) s][(std::size_t) (q & lowMask)] = acc;
    }
}

double HnmShifter::interpolateOutput (int c, long long outputTime) const noexcept
{
    const auto& ring = diff[(std::size_t) c];
    if (dec == 1)
        return ring[(std::size_t) (outputTime & diffMask)];
    const int m = kRateTaps;
    const long long np = outputTime + 2LL * dec * m; // zero-stuffed index on the internal timeline
    const long long q0 = np / dec;
    const int p = (int) (np - q0 * dec);
    const int length = (int) intTaps.size();
    double acc = 0.0;
    for (int i = 0, l = p; l < length; ++i, l += dec)
        acc += intTaps[(std::size_t) l] * ring[(std::size_t) ((q0 - i) & diffMask)];
    return acc;
}

//==============================================================================
// Analysis
//==============================================================================
double HnmShifter::taper (double f) const noexcept
{
    if (f <= taperLo)
        return 1.0;
    if (f >= fMax)
        return 0.0;
    return 0.5 + 0.5 * std::cos (kPi * (f - taperLo) / (fMax - taperLo));
}

void HnmShifter::warp (const std::vector<double>* rings, int count, double centre, double f0Hz, double kappa, int nw,
                       double* const* out) const noexcept
{
    constexpr int taps = 2 * kKernelHalf;
    static_assert (taps % 4 == 0);
    const double period = fsi / f0Hz;
    const auto size = (long long) rings[0].size();
    double w[taps];
    for (int n = 0; n < nw; ++n)
    {
        const double a = (-0.5 * kPeriods + kPeriods * n / nw) * period;
        const double tau = 2.0 * a / (1.0 + std::sqrt (std::max (0.25, 1.0 + 2.0 * kappa * a)));
        const double pos = centre + tau;
        const double fl = std::floor (pos);
        const long long i0 = (long long) fl;
        // polyphase rows: row p holds h(k - p / osr) for k = -half+1..half, plus the row-to-row delta
        const double ph = (pos - fl) * kKernelOversampling;
        const int p = std::min ((int) ph, kKernelOversampling - 1);
        const double pf = ph - p;
        const double* row = kernel.data() + (std::size_t) p * 2 * taps;
        for (int k = 0; k < taps; ++k)
            w[k] = row[k] + pf * row[taps + k];
        const long long first = (i0 - kKernelHalf + 1) & lowMask;
        for (int c = 0; c < count; ++c)
        {
            const double* ring = rings[c].data();
            double a0 = 0.0, a1 = 0.0, a2 = 0.0, a3 = 0.0; // independent chains (taps is a multiple of 4)
            if (first + taps <= size)
            {
                const double* s = ring + first;
                for (int k = 0; k < taps; k += 4)
                {
                    a0 += w[k] * s[k];
                    a1 += w[k + 1] * s[k + 1];
                    a2 += w[k + 2] * s[k + 2];
                    a3 += w[k + 3] * s[k + 3];
                }
            }
            else
            {
                for (int k = 0; k < taps; k += 4)
                {
                    a0 += w[k] * ring[(std::size_t) ((first + k) & lowMask)];
                    a1 += w[k + 1] * ring[(std::size_t) ((first + k + 1) & lowMask)];
                    a2 += w[k + 2] * ring[(std::size_t) ((first + k + 2) & lowMask)];
                    a3 += w[k + 3] * ring[(std::size_t) ((first + k + 3) & lowMask)];
                }
            }
            out[c][n] = (a0 + a1) + (a2 + a3);
        }
    }
}

double HnmShifter::refineF0 (double centre, double f0Hz, double kappa) noexcept
{
    double f = f0Hz;
    for (int pass = 0; pass < 3; ++pass)
    {
        const int harmonics = std::min (kCap, (int) std::floor (fMax / f));
        if (harmonics < 1)
            return f;
        const int nw = std::clamp (Fft::nextPowerOfTwo ((int) std::ceil (kPeriods * (fMax + 0.5 * fsi) / f)), 64, nwMax);
        const int stride = nwMax / nw;
        double* dst[1] { warped.data() };
        warp (&low[(std::size_t) kMaxChannels], 1, centre, f, kappa, nw, dst);
        for (int n = 0; n < nw; ++n)
        {
            const double s = warped[(std::size_t) n];
            work[(std::size_t) n] = { hann[(std::size_t) (n * stride)] * s, stride * hannD[(std::size_t) (n * stride)] * s };
        }
        ffts[(std::size_t) fftOrder (nw)].forward (work.data());

        double strongest = 0.0;
        for (int k = 1; k <= harmonics; ++k)
        {
            const auto zb = work[(std::size_t) (3 * k)];
            const auto zn = std::conj (work[(std::size_t) (nw - 3 * k)]);
            strongest = std::max (strongest, std::norm (0.5 * (zb + zn)));
        }
        if (! (strongest > 1.0e-24))
            return f;
        double num = 0.0, den = 0.0, eps = 0.0;
        for (int k = 1; k <= harmonics; ++k)
        {
            const auto zb = work[(std::size_t) (3 * k)];
            const auto zn = std::conj (work[(std::size_t) (nw - 3 * k)]);
            const auto xw = 0.5 * (zb + zn);
            const auto xd = std::complex<double> (0.0, -0.5) * (zb - zn);
            const double p = std::norm (xw);
            if (p < 1.0e-6 * strongest)
                continue;
            const double d = -(nw / kTwoPi) * std::imag (xd / xw);
            if (std::abs (d - 3.0 * k * eps) < 0.75)
            {
                num += p * 3.0 * k * d;
                den += p * 9.0 * k * k;
                eps = num / den;
            }
        }
        f = f0Hz * std::clamp (f * (1.0 + eps) / f0Hz, 1.0 - kMaxRefine, 1.0 + kMaxRefine);
        if (std::abs (eps) < 0.002)
            break;
    }
    return f;
}

double HnmShifter::measureHarmonics (Frame& fr, double centre, double kappa) noexcept
{
    const double f = fr.f0;
    const int harmonics = std::min (kCap, (int) std::floor (fMax / f));
    const int nw = std::clamp (Fft::nextPowerOfTwo ((int) std::ceil (kPeriods * (fMax + 0.5 * fsi) / f)), 64, nwMax);
    const int stride = nwMax / nw;
    double* dst[2] { warped.data(), warped2.data() };
    warp (low.data(), channels, centre, f, kappa, nw, dst);
    for (int n = 0; n < nw; ++n)
    {
        const double w = hann[(std::size_t) (n * stride)];
        work[(std::size_t) n] = { w * warped[(std::size_t) n], channels > 1 ? w * warped2[(std::size_t) n] : 0.0 };
    }
    ffts[(std::size_t) fftOrder (nw)].forward (work.data());

    // Harmonicity: a harmonic on bin 3k puts |X|^2 (1 + 2/4) into bins 3k-1..3k+1; noise spreads
    // evenly (ratio ~0.5), a wrong F0 misses the bins.
    double inBand = 0.0, onHarmonics = 0.0;
    for (int b = 1; b <= 3 * harmonics + 1; ++b)
    {
        const auto zb = work[(std::size_t) b];
        const auto zn = std::conj (work[(std::size_t) (nw - b)]);
        const double e = std::norm (0.5 * (zb + zn)) + (channels > 1 ? std::norm (0.5 * (zb - zn)) : 0.0);
        inBand += e;
        if (b % 3 == 0)
            onHarmonics += 1.5 * e;
    }

    const double scale = 4.0 / nw;
    const std::complex<double> eTheta = std::polar (1.0, -fr.theta);
    for (int c = 0; c < channels; ++c)
    {
        auto& ch = fr.ch[(std::size_t) c];
        ch.k = harmonics;
        auto bin = [&] (int b) {
            const auto zb = work[(std::size_t) b];
            const auto zn = std::conj (work[(std::size_t) (nw - b)]);
            return c == 0 ? 0.5 * (zb + zn) : std::complex<double> (0.0, -0.5) * (zb - zn);
        };
        // Deterministic part (Wiener weight). A stationary harmonic on bin 3k gives X(3k +- 1) = -X(3k)/2
        // with the periodic Hann window; the misfit e_k = |X(3k-1) + X(3k)/2|^2 + |X(3k+1) + X(3k)/2|^2
        // measures the noise: E[e_k] = (7/6) P_n for white noise of per-bin power P_n.
        for (int k = 1; k <= harmonics; ++k)
        {
            const auto x0 = bin (3 * k);
            powK[(std::size_t) k - 1] = std::norm (x0);
            noiseK[(std::size_t) k - 1] = (std::norm (bin (3 * k - 1) + 0.5 * x0) + std::norm (bin (3 * k + 1) + 0.5 * x0)) * (6.0 / 7.0);
        }
        // Raw amplitudes and phases; the peak sets the significance gate and the floors.
        std::complex<double> rot = 1.0; // e^{-i k Theta}
        double peak = kLogFloor;
        for (int k = 1; k <= harmonics; ++k)
        {
            rot *= eTheta;
            const auto i = (std::size_t) (k - 1);
            const auto x = bin (3 * k) * ((k & 1) ? -scale : scale);
            const double a = std::abs (x);
            ch.logRaw[i] = a > 1.0e-300 ? std::log (a) : -690.0;
            peak = std::max (peak, ch.logRaw[i]);
            const auto psi = a > 1.0e-30 ? (x / a) * rot : rot;
            ch.psiRe[i] = psi.real();
            ch.psiIm[i] = psi.imag();
        }
        // Wiener weight G_k = snr / (1 + snr), noise averaged over +-2 harmonics, lightly smoothed in
        // time; harmonics more than 110 dB below the peak are numerical residue (empty bands of
        // band-limited material) and get G = 0.
        auto& state = gainState[(std::size_t) c];
        for (int k = 1; k <= harmonics; ++k)
        {
            const auto i = (std::size_t) (k - 1);
            double raw = 0.0;
            if (ch.logRaw[i] > peak - kSignificance)
            {
                double noise = 0.0;
                int count = 0;
                for (int n = std::max (1, k - 2); n <= std::min (harmonics, k + 2); ++n, ++count)
                    noise += noiseK[(std::size_t) n - 1];
                noise /= count;
                const double p = powK[i];
                const double snr = noise > 1.0e-30 * p ? std::max (0.0, p - noise) / noise : 1.0e30;
                raw = snr / (1.0 + snr);
            }
            const double g = fr.continuous ? 0.5 * (state[i] + raw) : raw;
            state[i] = g;
            // Floors 20 nepers below the peak (both sums use them, so the identity stays exact).
            const double logG = g > 1.0e-300 ? std::log (g) : -690.0;
            ch.logAmp[i] = std::max (ch.logRaw[i] + logG, peak - kRelativeFloor);
            ch.logRaw[i] = std::max (ch.logRaw[i], peak - kRelativeFloor);
            ch.amp[i] = std::exp (ch.logAmp[i]) * taper (k * f);
        }
    }
    return inBand > 1.0e-30 ? onHarmonics / inBand : 0.0;
}

double HnmShifter::logEnvelope (const std::vector<double>& logA, int k, double f0Hz, double f) noexcept
{
    if (k <= 0)
        return kLogFloor;
    const double u = f / f0Hz - 1.0; // position in harmonic-index space, 0 = first harmonic
    if (u <= 0.0)
        return logA[0];
    if (u >= k - 1)
        return logA[(std::size_t) (k - 1)] - kRolloffNepersPerOctave * std::log2 ((u + 1.0) / k);
    const int i = (int) u;
    const double t = u - i;
    const double p0 = logA[(std::size_t) std::max (i - 1, 0)];
    const double p1 = logA[(std::size_t) i];
    const double p2 = logA[(std::size_t) (i + 1)];
    const double p3 = logA[(std::size_t) std::min (i + 2, k - 1)];
    // Catmull-Rom (exact at the harmonics, C1; a formant peak between two harmonics may rise above
    // both), with the excursion bounded to 1 neper around the neighbours: next to a deep notch an
    // unbounded spline would bulge by tens of dB.
    const double v = p1 + 0.5 * t * ((p2 - p0) + t * ((2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) + t * (3.0 * (p1 - p2) + p3 - p0)));
    return std::clamp (v, std::min (p1, p2) - 1.0, std::max (p1, p2) + 1.0);
}

void HnmShifter::computeSystemPhase (Frame& fr) noexcept
{
    const int n = ncep, half = ncep / 2;
    for (int b = 0; b <= half; ++b)
    {
        const double f = b * fsi / n;
        logGrid0[(std::size_t) b] = logEnvelope (fr.ch[0].logRaw, fr.ch[0].k, fr.f0, f);
        logGrid1[(std::size_t) b] = channels > 1 ? logEnvelope (fr.ch[1].logRaw, fr.ch[1].k, fr.f0, f) : 0.0;
    }
    for (int b = 0; b < n; ++b)
    {
        const int s = b <= half ? b : n - b; // even extension
        cep[(std::size_t) b] = { logGrid0[(std::size_t) s], logGrid1[(std::size_t) s] };
    }
    const auto& fft = ffts[(std::size_t) fftOrder (n)];
    fft.inverse (cep.data()); // real cepstra of both channels (real and imaginary parts)
    for (int b = 1; b < half; ++b)
        cep[(std::size_t) b] *= 2.0;
    for (int b = half + 1; b < n; ++b)
        cep[(std::size_t) b] = 0.0;
    fft.forward (cep.data()); // log E + i Phi_min, two channels packed
    for (int b = 0; b <= half; ++b)
    {
        const auto zb = cep[(std::size_t) b];
        const auto zn = std::conj (cep[(std::size_t) ((n - b) % n)]);
        phiGrid0[(std::size_t) b] = std::imag (0.5 * (zb + zn));
        phiGrid1[(std::size_t) b] = std::imag (std::complex<double> (0.0, -0.5) * (zb - zn));
    }
}

double HnmShifter::systemPhase (int channel, double f) const noexcept
{
    const auto& grid = channel == 0 ? phiGrid0 : phiGrid1;
    const int half = ncep / 2;
    const double x = std::clamp (f * ncep / fsi, 0.0, (double) half);
    const int i = std::min ((int) x, half - 1);
    const double t = x - i;
    return grid[(std::size_t) i] + t * (grid[(std::size_t) i + 1] - grid[(std::size_t) i]);
}

void HnmShifter::computeOutput (Frame& fr) noexcept
{
    const double r = fr.ratio, beta = fr.beta, f = fr.f0, fo = r * f;
    const bool sourceFilter = phaseModel == PhaseModel::SourceFilter;
    const double gain = std::sqrt (r);
    int count = (int) std::floor (fMax / fo);
    double taperScale = 1.0;
    if (count > jCap)
    {
        taperScale = fMax / (jCap * fo); // extreme downward shifts: keep a smooth top edge
        count = jCap;
    }
    for (int c = 0; c < channels; ++c)
    {
        auto& ch = fr.ch[(std::size_t) c];
        const int k = ch.k;
        ch.j = count;
        // excitation phases eps_k = psi_k - Phi(f_k)
        for (int i = 0; i < k; ++i)
        {
            if (sourceFilter)
            {
                const auto e = std::complex<double> (ch.psiRe[(std::size_t) i], ch.psiIm[(std::size_t) i])
                               * std::polar (1.0, -systemPhase (c, (i + 1) * f));
                exRe[(std::size_t) i] = e.real();
                exIm[(std::size_t) i] = e.imag();
            }
            else
            {
                exRe[(std::size_t) i] = ch.psiRe[(std::size_t) i];
                exIm[(std::size_t) i] = ch.psiIm[(std::size_t) i];
            }
        }
        // Mean excitation group delay (phase step per harmonic), weighted by the deterministic amplitudes.
        std::complex<double> step = 1.0;
        if (k >= 2)
        {
            std::complex<double> sum = 0.0;
            for (int i = 1; i < k; ++i)
            {
                const std::complex<double> e1 (exRe[(std::size_t) i], exIm[(std::size_t) i]);
                const std::complex<double> e0 (exRe[(std::size_t) i - 1], exIm[(std::size_t) i - 1]);
                sum += ch.amp[(std::size_t) i] * ch.amp[(std::size_t) i - 1] * e1 * std::conj (e0);
            }
            const double mag = std::abs (sum);
            step = mag > 0.0 ? sum / mag : std::complex<double> (1.0, 0.0);
        }
        // Output harmonic j takes the excitation phase of input harmonic j with the trust
        // w_j = s_j + (1 - s_j) exp(-|shift| / 100 cents), s_j = smoothstep(G_j; 0.5, 0.95)
        // (1 at zero shift, so the identity stays exact);
        // the rest, and everything above f_K, continues from harmonic j - 1 with the mean group delay.
        // Noisy or empty source harmonics therefore never scramble strong output partials (large
        // downward shifts map high, noisy source indices onto strong low partials).
        const double trustShift = std::exp (-std::abs (1200.0 * std::log2 (r)) / kPhaseTrustCents);
        const auto& weights = gainState[(std::size_t) c];
        std::complex<double> prev = k > 0 ? std::complex<double> (exRe[0], exIm[0]) : 1.0;
        for (int j = 1; j <= count; ++j)
        {
            const double g = j * fo;
            const double logEnv = logEnvelope (ch.logAmp, k, f, g / beta);
            ch.ampOut[(std::size_t) j - 1] = gain * taper (g * taperScale) * std::exp (logEnv);
            std::complex<double> e = j == 1 ? prev : prev * step;
            if (j <= k)
            {
                const double gj = smoothstep (weights[(std::size_t) j - 1], 0.5, 0.95);
                const double w = gj + (1.0 - gj) * trustShift;
                const std::complex<double> measured (exRe[(std::size_t) j - 1], exIm[(std::size_t) j - 1]);
                const auto blend = w * measured + (1.0 - w) * e;
                const double mag = std::abs (blend);
                e = mag > 1.0e-12 ? blend / mag : e;
            }
            prev = e;
            if (sourceFilter)
                e *= std::polar (1.0, systemPhase (c, g / beta));
            ch.psiOutRe[(std::size_t) j - 1] = e.real();
            ch.psiOutIm[(std::size_t) j - 1] = e.imag();
        }
    }
}

void HnmShifter::analyseFrame (long long m, const F0Track& f0, const ShiftTrack& shift) noexcept
{
    Frame& prev = frameAt (m - 1);
    const bool havePrev = prev.index == m - 1;
    Frame& fr = frameAt (m);
    fr.index = m;
    fr.voiced = fr.continuous = false;
    fr.theta = fr.delta = 0.0;
    for (auto& c : fr.ch)
        c.k = c.j = 0;

    const double tm = (double) (m * hop * dec);                       // input time of the frame centre
    const double centre = (double) (m * hop + rateTapsFor (dec, kRateTaps)); // internal index of the centre

    const auto sv = shift.at (tm);
    const double cents = std::isfinite (sv[0]) ? std::clamp (sv[0], -2400.0, 2400.0) : 0.0;
    const double beta = std::isfinite (sv[1]) ? std::clamp (sv[1], 0.5, 2.0) : 1.0;
    fr.ratio = centsToRatio (cents);
    fr.beta = beta;
    fr.identity = cents == 0.0 && beta == 1.0;

    const auto fv = f0.at (tm);
    const double f0Hz = std::isfinite (fv[0]) ? fv[0] : 0.0;
    const double voicing = std::isfinite (fv[1]) ? fv[1] : 0.0;
    if (! (f0Hz >= minF0 && f0Hz <= maxF0 && voicing >= 0.5))
        return;

    // Never analyse beyond the available input (cannot happen with latency >= minimumLatency()).
    if ((centre + halfWindow + kKernelHalf) * dec > (double) now)
        return;

    // Local chirp from the F0 track (relative F0 change per internal sample).
    const double periodIn = fs / f0Hz;
    const auto fa = f0.at (tm - 0.75 * periodIn), fb = f0.at (tm + 0.75 * periodIn);
    const double fA = std::isfinite (fa[0]) && fa[1] >= 0.5 ? fa[0] : 0.0;
    const double fB = std::isfinite (fb[0]) && fb[1] >= 0.5 ? fb[0] : 0.0;
    double kappa = 0.0;
    if (fA > 0.0 && fB > 0.0)
        kappa = (fB - fA) / (1.5 * periodIn * f0Hz);
    else if (fB > 0.0)
        kappa = (fB - f0Hz) / (0.75 * periodIn * f0Hz);
    else if (fA > 0.0)
        kappa = (f0Hz - fA) / (0.75 * periodIn * f0Hz);
    const double kappaLimit = kMaxChirp / (0.5 * kPeriods * periodIn);
    kappa = std::clamp (kappa, -kappaLimit, kappaLimit) * dec;

    const double refined = refineF0 (centre, f0Hz, kappa);
    if (! (refined >= 0.9 * minF0 && refined <= maxF0))
        return;
    fr.f0 = refined;
    fr.w = kTwoPi * refined / fsi;
    fr.wOut = fr.w * fr.ratio;

    fr.continuous = havePrev && prev.voiced && std::abs (std::log2 (refined / prev.f0)) * 1200.0 < kJumpCents;
    if (fr.continuous)
    {
        fr.theta = wrapPhase (prev.theta + 0.5 * (prev.w + fr.w) * hop);
        fr.delta = wrapPhase (prev.delta + 0.5 * ((prev.wOut - prev.w) + (fr.wOut - fr.w)) * hop);
    }

    lastHarmonicity = measureHarmonics (fr, centre, kappa);
    if (lastHarmonicity < kMinHarmonicity)
    {
        // Not harmonic at this F0 (noise, or an F0 interpolated across a voicing boundary): dry.
        fr.continuous = false;
        for (auto& c : fr.ch)
            c.k = c.j = 0;
        return;
    }
    fr.voiced = true;
    lastRefinedF0 = refined;
    if (phaseModel == PhaseModel::SourceFilter)
        computeSystemPhase (fr);
    computeOutput (fr);
}

//==============================================================================
// Synthesis
//==============================================================================
namespace
{
    struct Partials
    {
        int countA = 0, countB = 0;
        const double *ampA = nullptr, *reA = nullptr, *imA = nullptr;
        const double *ampB = nullptr, *reB = nullptr, *imB = nullptr;
    };

    /** Adds sign * sum_k A_k(tau) cos(k Theta(tau) + psi_k(tau)) to seg, Theta = theta0 + w0 tau + acc tau^2,
        A_k linear and psi_k linear (wrapped difference) from the A values to the B values. Each partial is
        a quadratic-phase oscillator driven by two complex rotators. */
    void addPartials (double* seg, int length, const Partials& p, double theta0, double w0, double acc, double sign) noexcept
    {
        const int count = std::max (p.countA, p.countB);
        if (count <= 0)
            return;
        const double invLength = 1.0 / length;
        const double eTr = std::cos (theta0), eTi = std::sin (theta0);
        const double eIr = std::cos (w0 + acc), eIi = std::sin (w0 + acc);
        const double eAr = std::cos (2.0 * acc), eAi = std::sin (2.0 * acc);
        double pTr = 1.0, pTi = 0.0, pIr = 1.0, pIi = 0.0, pAr = 1.0, pAi = 0.0; // e^{ik theta0}, e^{ik (w0 + acc)}, e^{2ik acc}
        for (int k = 1; k <= count; ++k)
        {
            double t = pTr * eTr - pTi * eTi;
            pTi = pTr * eTi + pTi * eTr;
            pTr = t;
            t = pIr * eIr - pIi * eIi;
            pIi = pIr * eIi + pIi * eIr;
            pIr = t;
            t = pAr * eAr - pAi * eAi;
            pAi = pAr * eAi + pAi * eAr;
            pAr = t;

            const auto i = (std::size_t) (k - 1);
            const bool inA = k <= p.countA, inB = k <= p.countB;
            const double a0 = inA ? p.ampA[i] : 0.0;
            const double a1 = inB ? p.ampB[i] : 0.0;
            if (a0 == 0.0 && a1 == 0.0)
                continue;
            const double r0 = inA ? p.reA[i] : p.reB[i], i0 = inA ? p.imA[i] : p.imB[i];
            const double r1 = inB ? p.reB[i] : r0, i1 = inB ? p.imB[i] : i0;
            const double dpsi = std::atan2 (i1 * r0 - r1 * i0, r1 * r0 + i1 * i0) * invLength;
            const double dr = std::cos (dpsi), di = std::sin (dpsi);

            double zr = pTr * r0 - pTi * i0, zi = pTr * i0 + pTi * r0;   // e^{i (k theta0 + psi_A)}
            double ur = pIr * dr - pIi * di, ui = pIr * di + pIi * dr;   // e^{i inc(0)}
            const double vr = pAr, vi = pAi;                              // e^{i 2 k acc}
            double amp = sign * a0;
            const double damp = sign * (a1 - a0) * invLength;
            for (int n = 0; n < length; ++n)
            {
                seg[n] += amp * zr;
                const double nzr = zr * ur - zi * ui;
                zi = zr * ui + zi * ur;
                zr = nzr;
                const double nur = ur * vr - ui * vi;
                ui = ur * vi + ui * vr;
                ur = nur;
                amp += damp;
            }
        }
    }
} // namespace

void HnmShifter::synthesiseSegment (long long m) noexcept
{
    const Frame& a = frameAt (m);
    const Frame& b = frameAt (m + 1);
    const long long q0 = m * hop + rateTapsFor (dec, kRateTaps);
    const bool aActive = a.index == m && a.voiced;
    const bool bActive = b.index == m + 1 && b.voiced;
    const bool silent = (! aActive || a.identity) && (! bActive || b.identity);

    for (int c = 0; c < channels; ++c)
    {
        double* seg = segment.data();
        std::fill (segment.begin(), segment.end(), 0.0);
        if (! silent)
        {
            const auto& ca = a.ch[(std::size_t) c];
            const auto& cb = b.ch[(std::size_t) c];
            if (aActive && bActive && b.continuous)
            {
                const double acc = (b.w - a.w) / (2.0 * hop);
                const double accOut = (b.wOut - a.wOut) / (2.0 * hop);
                Partials orig { ca.k, cb.k, ca.amp.data(), ca.psiRe.data(), ca.psiIm.data(), cb.amp.data(), cb.psiRe.data(), cb.psiIm.data() };
                Partials out { ca.j, cb.j, ca.ampOut.data(), ca.psiOutRe.data(), ca.psiOutIm.data(), cb.ampOut.data(), cb.psiOutRe.data(), cb.psiOutIm.data() };
                addPartials (seg, hop, orig, a.theta, a.w, acc, -1.0);
                addPartials (seg, hop, out, a.theta + a.delta, a.wOut, accOut, 1.0);
            }
            else
            {
                if (aActive) // fade out frame m at its own frequencies
                {
                    Partials orig { ca.k, 0, ca.amp.data(), ca.psiRe.data(), ca.psiIm.data(), nullptr, nullptr, nullptr };
                    Partials out { ca.j, 0, ca.ampOut.data(), ca.psiOutRe.data(), ca.psiOutIm.data(), nullptr, nullptr, nullptr };
                    addPartials (seg, hop, orig, a.theta, a.w, 0.0, -1.0);
                    addPartials (seg, hop, out, a.theta + a.delta, a.wOut, 0.0, 1.0);
                }
                if (bActive) // fade in frame m + 1, phases anchored at its centre
                {
                    Partials orig { 0, cb.k, nullptr, nullptr, nullptr, cb.amp.data(), cb.psiRe.data(), cb.psiIm.data() };
                    Partials out { 0, cb.j, nullptr, nullptr, nullptr, cb.ampOut.data(), cb.psiOutRe.data(), cb.psiOutIm.data() };
                    addPartials (seg, hop, orig, b.theta - b.w * hop, b.w, 0.0, -1.0);
                    addPartials (seg, hop, out, b.theta + b.delta - b.wOut * hop, b.wOut, 0.0, 1.0);
                }
            }
        }
        auto& ring = diff[(std::size_t) c];
        for (int n = 0; n < hop; ++n)
            ring[(std::size_t) ((q0 + n) & diffMask)] = seg[n];
    }
}

//==============================================================================
// Processing
//==============================================================================
void HnmShifter::process (const double* input, double monoIn, double* output, const F0Track& f0, const ShiftTrack& shift) noexcept
{
    ++now;
    const auto w = (std::size_t) (now & inMask);
    for (int c = 0; c < channels; ++c)
        in[(std::size_t) c][w] = sanitise (input[c]);
    in[(std::size_t) kMaxChannels][w] = sanitise (monoIn);
    pushDecimators();

    const long long outputTime = now - latency;
    if (outputTime < 0)
    {
        for (int c = 0; c < channels; ++c)
            output[c] = 0.0;
        return;
    }

    // Synthesise every segment the interpolator needs for this output sample (just in time).
    const int m0 = rateTapsFor (dec, kRateTaps);
    const long long need = dec > 1 ? (outputTime + 2LL * dec * m0) / dec : outputTime;
    for (int guard = 0; guard < 8; ++guard)
    {
        const long long seg = synthesised + 1;
        if (seg * hop + m0 > need)
            break;
        while (analysed < seg + 1)
        {
            ++analysed;
            analyseFrame (analysed, f0, shift);
        }
        synthesiseSegment (seg);
        synthesised = seg;
    }

    const auto o = (std::size_t) (outputTime & inMask);
    for (int c = 0; c < channels; ++c)
        output[c] = in[(std::size_t) c][o] + interpolateOutput (c, outputTime);
}

} // namespace zygote::tune
