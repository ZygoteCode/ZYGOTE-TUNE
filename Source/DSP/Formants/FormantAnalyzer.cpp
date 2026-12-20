#include "DSP/Formants/FormantAnalyzer.h"

#include "DSP/Core/Fft.h"

#include <algorithm>
#include <complex>

namespace zygote::tune
{
void FormantAnalyzer::prepare (double sampleRate)
{
    const double fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Formants live below ~5 kHz: analyse at 10-12 kHz so all poles serve that band.
    int k = 1;
    while (fs / (k * 2) >= 10000.0)
        k *= 2;
    analysisRate = fs / k;
    decIn.prepare (fs, k);
    decOut.prepare (fs, k);
    frameLength = (int) std::lround (0.030 * analysisRate);
    hop = (int) std::lround (0.020 * analysisRate);
    const int size = Fft::nextPowerOfTwo (frameLength + 8);
    ringMask = size - 1;
    ringIn.assign ((std::size_t) size, 0.0);
    ringOut.assign ((std::size_t) size, 0.0);
    frame.assign ((std::size_t) frameLength, 0.0);
    window.resize ((std::size_t) frameLength);
    for (int i = 0; i < frameLength; ++i)
        window[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / frameLength);
    reset();
}

void FormantAnalyzer::reset() noexcept
{
    std::fill (ringIn.begin(), ringIn.end(), 0.0);
    std::fill (ringOut.begin(), ringOut.end(), 0.0);
    decIn.reset();
    decOut.reset();
    write = counter = 0;
    snap = {};
}

bool FormantAnalyzer::envelope (const std::vector<double>& ring, std::array<float, FormantSnapshot::kBins>& db,
                                std::array<float, 3>& peaks) noexcept
{
    // Pre-emphasised, windowed frame of the newest samples.
    double prev = ring[(std::size_t) ((write - frameLength - 1) & ringMask)];
    double energy = 0.0;
    for (int i = 0; i < frameLength; ++i)
    {
        const double x = ring[(std::size_t) ((write - frameLength + i) & ringMask)];
        frame[(std::size_t) i] = (x - 0.9 * prev) * window[(std::size_t) i];
        prev = x;
        energy += frame[(std::size_t) i] * frame[(std::size_t) i];
    }
    if (energy < 1.0e-10)
        return false;

    // Autocorrelation and Levinson-Durbin.
    std::array<double, kOrder + 1> r {}, a {}, tmp {};
    for (int lag = 0; lag <= kOrder; ++lag)
    {
        double s = 0.0;
        for (int i = lag; i < frameLength; ++i)
            s += frame[(std::size_t) i] * frame[(std::size_t) (i - lag)];
        r[(std::size_t) lag] = s;
    }
    r[0] *= 1.0 + 1.0e-9; // white-noise correction for numerical safety
    a[0] = 1.0;
    double err = r[0];
    for (int i = 1; i <= kOrder; ++i)
    {
        double acc = r[(std::size_t) i];
        for (int j = 1; j < i; ++j)
            acc += a[(std::size_t) j] * r[(std::size_t) (i - j)];
        const double k = -acc / std::max (err, 1.0e-20);
        tmp = a;
        for (int j = 1; j < i; ++j)
            a[(std::size_t) j] = tmp[(std::size_t) j] + k * tmp[(std::size_t) (i - j)];
        a[(std::size_t) i] = k;
        err *= 1.0 - k * k;
        if (err <= 0.0)
            return false;
    }

    // Envelope |1 / A(e^jw)| at log-spaced bins, level-normalised.
    double mean = 0.0;
    for (int b = 0; b < FormantSnapshot::kBins; ++b)
    {
        const double w = kTwoPi * FormantSnapshot::binHz (b) / analysisRate;
        std::complex<double> s (1.0, 0.0);
        for (int j = 1; j <= kOrder; ++j)
            s += a[(std::size_t) j] * std::polar (1.0, -w * j);
        const double v = -20.0 * std::log10 (std::max (std::abs (s), 1.0e-9));
        db[(std::size_t) b] = (float) v;
        mean += v;
    }
    mean /= FormantSnapshot::kBins;
    for (auto& v : db)
        v = (float) (v - mean);

    peaks = { 0.0f, 0.0f, 0.0f };
    int found = 0;
    for (int b = 1; b + 1 < FormantSnapshot::kBins && found < 3; ++b)
    {
        const double hz = FormantSnapshot::binHz (b);
        if (hz < 200.0)
            continue;
        if (db[(std::size_t) b] > db[(std::size_t) b - 1] && db[(std::size_t) b] >= db[(std::size_t) b + 1])
            peaks[(std::size_t) found++] = (float) hz;
    }
    return true;
}

bool FormantAnalyzer::push (double input, double output, double f0Hz, double voicing) noexcept
{
    double a = 0.0, b = 0.0;
    const bool gotIn = decIn.process (sanitise (input), a);
    decOut.process (sanitise (output), b);
    if (! gotIn)
        return false;
    ringIn[(std::size_t) write] = a;
    ringOut[(std::size_t) write] = b;
    write = (write + 1) & ringMask;
    lastF0 = f0Hz;
    lastVoicing = voicing;
    if (++counter < hop)
        return false;
    counter = 0;

    FormantSnapshot s;
    const bool okIn = envelope (ringIn, s.inputDb, s.inputHz);
    const bool okOut = envelope (ringOut, s.outputDb, s.outputHz);
    s.valid = okIn && okOut;
    if (s.valid)
    {
        double sq = 0.0;
        int n = 0;
        for (int i = 0; i < FormantSnapshot::kBins; ++i)
        {
            const double hz = FormantSnapshot::binHz (i);
            if (hz >= 200.0 && hz <= 4000.0)
            {
                const double d = s.outputDb[(std::size_t) i] - s.inputDb[(std::size_t) i];
                sq += d * d;
                ++n;
            }
        }
        s.differenceDb = (float) std::sqrt (sq / std::max (1, n));
        double disp = 0.0;
        int m = 0;
        for (int i = 0; i < 2; ++i)
            if (s.inputHz[(std::size_t) i] > 0.0f && s.outputHz[(std::size_t) i] > 0.0f)
            {
                disp += std::abs (s.outputHz[(std::size_t) i] / s.inputHz[(std::size_t) i] - 1.0);
                ++m;
            }
        s.displacementPct = m > 0 ? (float) (100.0 * disp / m) : 0.0f;
        s.confidence = (float) (clamp01 (lastVoicing) * (1.0 - smoothstep (lastF0, 300.0, 600.0)));
    }
    snap = s;
    return true;
}

} // namespace zygote::tune
