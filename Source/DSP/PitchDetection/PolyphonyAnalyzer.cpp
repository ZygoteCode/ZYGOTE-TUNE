#include "DSP/PitchDetection/PolyphonyAnalyzer.h"

#include "DSP/Core/SimdKernels.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kNoteRatio = 0.35;     // salience of a further note relative to the first
    constexpr double kCentsPerLn = 1731.234; // 1200 / ln 2
    constexpr double kSteadySpreadSq = 0.36; // squared rms spread (bins) of a steady sinusoid, Hann
    constexpr int kHistoryNeeded = 10;

    bool octaveEquivalent (double a, double b) noexcept
    {
        const double semis = std::abs (12.0 * std::log2 (a / b));
        const double toOctave = std::abs (semis - 12.0 * std::round (semis / 12.0));
        return toOctave < 0.6;
    }
} // namespace

void PolyphonyAnalyzer::prepare (double analysisRate, double minHz, double maxHz)
{
    rate = analysisRate > 0.0 ? analysisRate : 24000.0;
    binHz = rate / kWindow;
    fLo = std::max (55.0, 0.8 * minHz);
    fHi = std::clamp (maxHz, fLo * 2.0, std::min (1500.0, 0.2 * rate));
    ring.assign ((std::size_t) kWindow, 0.0);
    fft.prepare (kWindow);
    work.assign ((std::size_t) kWindow, {});
    hann.resize ((std::size_t) kWindow);
    for (int i = 0; i < kWindow; ++i)
        hann[(std::size_t) i] = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / kWindow);
    const std::size_t bins = (std::size_t) kWindow / 2 + 1;
    power.assign (bins, 0.0);
    comp.assign (bins, 0.0);
    white.assign (bins, 0.0);
    residual.assign (bins, 0.0);
    prefix.assign (bins + 1, 0.0);
    grid.clear();
    for (double f = fLo; f <= fHi; f *= std::exp2 (1.0 / 96.0))
        grid.push_back (f);
    harmBands.clear();
    harmStart.assign (grid.size() + 1, 0);
    const int last = (int) bins - 1;
    for (std::size_t g = 0; g < grid.size(); ++g)
    {
        const double f = grid[g];
        harmStart[g] = (int) harmBands.size();
        const int harmonics = std::min (20, (int) std::floor (std::min (5000.0, 0.45 * rate) / f));
        for (int m = 1; m <= harmonics; ++m)
        {
            const double c = m * f / binHz;
            const int d = std::max (1, (int) std::lround (0.015 * c));
            const int k0 = std::max (1, (int) std::lround (c) - d), k1 = std::min (last, (int) std::lround (c) + d);
            int level = 0;
            while ((2 << level) <= k1 - k0 + 1)
                ++level;
            harmBands.push_back ({ k0, k1, (f + 27.0) / (m * f + 320.0), level, k1 - (1 << level) + 1 });
        }
    }
    harmStart[grid.size()] = (int) harmBands.size();
    for (std::size_t g = 0; g < grid.size(); ++g)
    {
        double rest = 0.0;
        for (int h = harmStart[g + 1] - 1; h >= harmStart[g]; --h)
            harmBands[(std::size_t) h].rest = rest += harmBands[(std::size_t) h].weight;
    }
    most.assign (bins, 0.0);
    hint = 0;
    maxLevel = 0;
    for (const auto& b : harmBands)
        maxLevel = std::max (maxLevel, b.level);
    rangeMax.assign ((std::size_t) maxLevel + 1, std::vector<double> (bins, 0.0));
    reset();
}

void PolyphonyAnalyzer::reset() noexcept
{
    std::fill (ring.begin(), ring.end(), 0.0);
    count = 0;
    polyRun = 0;
    polyState = false;
    mainHist.fill (0.0);
    mainSal.fill (0.0);
    mainPos = 0;
    lastNotes.fill (0.0);
    spreadHist.fill (0.0);
    centroidHist.fill (0.0);
    histCount = histPos = 0;
    res = Result {};
}

void PolyphonyAnalyzer::push (double x) noexcept
{
    ring[(std::size_t) (count & (kWindow - 1))] = x;
    ++count;
}

double PolyphonyAnalyzer::salience (const std::vector<double>& y, double f) const noexcept
{
    const int harmonics = std::min (20, (int) std::floor (std::min (5000.0, 0.45 * rate) / f));
    const int last = (int) y.size() - 1;
    double s = 0.0;
    for (int m = 1; m <= harmonics; ++m)
    {
        const double c = m * f / binHz;
        const int d = std::max (1, (int) std::lround (0.015 * c));
        const int k0 = std::max (1, (int) std::lround (c) - d), k1 = std::min (last, (int) std::lround (c) + d);
        double peak = 0.0;
        for (int k = k0; k <= k1; ++k)
            peak = std::max (peak, y[(std::size_t) k]);
        s += (f + 27.0) / (m * f + 320.0) * peak;
    }
    return s;
}

double PolyphonyAnalyzer::bestF0 (const std::vector<double>& y, double& sal) noexcept
{
    // Sparse table: rangeMax[l][k] = max y[k .. k + 2^l - 1]; a band's maximum is the larger of two
    // overlapping power-of-two blocks (exact, so the search returns what direct scanning would).
    const int n = (int) y.size();
    for (int l = 1; l <= maxLevel; ++l)
    {
        const auto& prev = l == 1 ? y : rangeMax[(std::size_t) l - 1];
        auto& cur = rangeMax[(std::size_t) l];
        const int half = 1 << (l - 1);
        simd::maximum (prev.data(), prev.data() + half, cur.data(), std::max (0, n - 2 * half + 1));
    }
    // What the harmonics still to come can add at most: their weights times the largest value from there up. A candidate that cannot reach the
    // salience of the note found the last time is given up at once; the result is that of the whole search.
    most[(std::size_t) n - 1] = y[(std::size_t) n - 1];
    for (int k = n - 2; k >= 0; --k)
        most[(std::size_t) k] = std::max (most[(std::size_t) k + 1], y[(std::size_t) k]);
    const auto of = [&] (int h) {
        const auto& b = harmBands[(std::size_t) h];
        const auto& t = b.level == 0 ? y : rangeMax[(std::size_t) b.level];
        return b.weight * std::max (0.0, std::max (t[(std::size_t) b.k0], t[(std::size_t) b.k1b]));
    };
    double reached = 0.0;
    for (int h = harmStart[hint]; h < harmStart[hint + 1]; ++h)
        reached += of (h);
    reached *= 1.0 - 1.0e-9;
    sal = 0.0;
    double best = 0.0;
    for (std::size_t g = 0; g < grid.size(); ++g)
    {
        double s = 0.0;
        int h = harmStart[g];
        const int end = harmStart[g + 1];
        for (; h < end; ++h)
        {
            const auto& b = harmBands[(std::size_t) h];
            if (s + b.rest * std::max (0.0, most[(std::size_t) b.k0]) < reached)
                break;
            s += of (h);
        }
        if (h == end && s > sal)
        {
            sal = s;
            best = grid[g];
            reached = std::max (reached, s * (1.0 - 1.0e-9));
            hint = g;
        }
    }
    return best;
}

void PolyphonyAnalyzer::cancel (std::vector<double>& y, double f) const noexcept
{
    // Spectral smoothness (Klapuri 2003/2006): a note's partial is expected near the mean of its
    // neighbouring harmonics; only that much is removed, so a partial shared with another note
    // (stronger than its neighbours) leaves the excess in the residual.
    const int last = (int) y.size() - 1;
    constexpr int kMax = 40;
    std::array<double, kMax + 2> amp {};
    int harmonics = 0;
    for (int m = 1; m <= kMax && m * f < 0.45 * rate; ++m)
    {
        const double c = m * f / binHz;
        const int d = std::max (2, (int) std::lround (0.03 * c)); // main lobe plus vibrato smear
        double peak = 0.0;
        for (int k = std::max (0, (int) std::lround (c) - d); k <= std::min (last, (int) std::lround (c) + d); ++k)
            peak = std::max (peak, y[(std::size_t) k]);
        amp[(std::size_t) m] = peak;
        harmonics = m;
    }
    for (int m = 1; m <= harmonics; ++m)
    {
        const double prev = amp[(std::size_t) m - 1 > 0 ? (std::size_t) m - 1 : (std::size_t) m + 1];
        const double next = m < harmonics ? amp[(std::size_t) m + 1] : amp[(std::size_t) m - 1];
        const double expected = std::min (amp[(std::size_t) m], (prev + amp[(std::size_t) m] + next) / 3.0);
        const double c = m * f / binHz;
        const int d = std::max (2, (int) std::lround (0.03 * c));
        for (int k = std::max (0, (int) std::lround (c) - d); k <= std::min (last, (int) std::lround (c) + d); ++k)
            y[(std::size_t) k] = std::max (0.0, y[(std::size_t) k] - expected);
    }
}

int PolyphonyAnalyzer::supportedHarmonics (const std::vector<double>& y, double f) const noexcept
{
    double top = 0.0;
    for (double v : y)
        top = std::max (top, v);
    if (top <= 0.0)
        return 0;
    const int last = (int) y.size() - 1;
    int n = 0;
    for (int m = 1; m <= 6 && m * f < 0.45 * rate; ++m)
    {
        const double c = m * f / binHz;
        const int d = std::max (1, (int) std::lround (0.015 * c));
        double peak = 0.0;
        for (int k = std::max (1, (int) std::lround (c) - d); k <= std::min (last, (int) std::lround (c) + d); ++k)
            peak = std::max (peak, y[(std::size_t) k]);
        n += peak >= 0.25 * top ? 1 : 0;
    }
    return n;
}

void PolyphonyAnalyzer::analyse (double periodicity, double trackedHz, double trackedHz2) noexcept
{
    if (count < kWindow)
        return;
    for (int i = 0; i < kWindow; ++i)
        work[(std::size_t) i] = { ring[(std::size_t) ((count - kWindow + i) & (kWindow - 1))] * hann[(std::size_t) i], 0.0 };
    fft.forward (work.data());
    const int bins = kWindow / 2 + 1;
    double total = 0.0, maxPow = 0.0;
    for (int k = 0; k < bins; ++k)
    {
        power[(std::size_t) k] = std::norm (work[(std::size_t) k]);
        comp[(std::size_t) k] = std::sqrt (std::sqrt (power[(std::size_t) k]));
        prefix[(std::size_t) k + 1] = prefix[(std::size_t) k] + comp[(std::size_t) k];
        total += power[(std::size_t) k];
        maxPow = std::max (maxPow, power[(std::size_t) k]);
    }
    if (total < 1.0e-12)
    {
        res = Result {};
        res.notes = 0;
        polyRun = std::max (0, polyRun - 1);
        polyState = polyState && polyRun > 0;
        res.polyphonic = polyState;
        return;
    }
    const int w = std::max (2, (int) std::lround (100.0 / binHz));
    for (int k = 0; k < bins; ++k)
    {
        const int lo = std::max (0, k - w), hi = std::min (bins, k + w + 1);
        const double mean = (prefix[(std::size_t) hi] - prefix[(std::size_t) lo]) / (hi - lo);
        white[(std::size_t) k] = std::max (0.0, comp[(std::size_t) k] - mean);
    }

    // Notes: iterative estimation and cancellation.
    double s1 = 0.0;
    const double f1 = bestF0 (white, s1);
    Result r;
    r.mainHz = f1;
    std::array<double, 3> extra { f1, 0.0, 0.0 };
    r.notes = s1 > 0.0 ? 1 : 0;
    if (s1 > 0.0)
    {
        // Period doubling (diplophonia, the onset of fry) puts energy at f1 / 2 and its odd
        // multiples: then 3/2 and 5/2 of f1 are that subharmonic's harmonics, not a fifth. A real
        // fifth has no energy at the common subharmonic.
        auto peakNear = [this] (double hz) {
            const double c = hz / binHz;
            const int d = std::max (1, (int) std::lround (0.015 * c));
            double p = 0.0;
            for (int k = std::max (1, (int) std::lround (c) - d); k <= std::min ((int) white.size() - 1, (int) std::lround (c) + d); ++k)
                p = std::max (p, white[(std::size_t) k]);
            return p;
        };
        const bool subharmonic = 0.5 * f1 >= 0.8 * fLo && peakNear (0.5 * f1) >= 0.3 * peakNear (f1);
        residual = white;
        cancel (residual, f1);
        auto& accepted = extra;
        accepted = { f1, 0.0, 0.0 };
        for (int it = 1; it < 3; ++it)
        {
            double s = 0.0;
            const double f = bestF0 (residual, s);
            if (f <= 0.0 || s < kNoteRatio * s1 || supportedHarmonics (residual, f) < 3)
                break;
            bool newClass = true;
            for (int a = 0; a < it; ++a)
                newClass = newClass && ! octaveEquivalent (f, accepted[(std::size_t) a]);
            // A previous main note still sounding (reverb tail, legato overlap) decays; a chord tone
            // keeps its salience. Compare the candidate's salience on the whole spectrum with its
            // salience the last time it was the main note.
            bool echo = false;
            for (int i = 1; i <= kMainHistory; ++i)
            {
                const auto idx = (std::size_t) ((mainPos - i + kMainHistory) % kMainHistory); // newest first
                const double h = mainHist[idx];
                if (h > 0.0 && std::abs (12.0 * std::log2 (f / h)) < 0.5)
                {
                    echo = salience (white, f) < 0.6 * mainSal[idx];
                    break;
                }
            }
            const double half = 2.0 * f / f1;
            const bool oddHalf = std::abs (half - std::round (half)) < 0.03 && ((long long) std::llround (half)) % 2 == 1;
            // An integer relation (f1 = n f or f = n f1, n <= 6) is one harmonic series: a subharmonic
            // component or a strong harmonic, never a separate note.
            const double q = f > f1 ? f / f1 : f1 / f;
            const bool harmonicRelated = std::round (q) <= 6.0 && std::abs (q - std::round (q)) < 0.03 * std::round (q);
            cancel (residual, f);
            if (! newClass || harmonicRelated || echo || (subharmonic && oddHalf))
                continue;
            accepted[(std::size_t) r.notes] = f;
            if (r.notes == 1)
                r.secondHz = f;
            ++r.notes;
        }
    }
    mainHist[(std::size_t) mainPos] = f1;
    mainSal[(std::size_t) mainPos] = s1;
    mainPos = (mainPos + 1) % kMainHistory;

    // Pure tones (sine synthesis, whistles): spectral peaks within 20 dB of the strongest bin with no
    // harmonics of their own (nothing above -50 dB at 2f and 3f) and no lower tone they could be a
    // harmonic of (nothing above -20 dB at f/2 ... f/6). When the strongest peak of the frame is such a
    // tone, two or more of distinct pitch classes are a chord whatever common subharmonic they suggest:
    // a voice on that subharmonic would show more partials, and a voice's strongest partial always
    // has harmonics. Noise cannot pass for a pure tone (it has energy at 2f and 3f).
    bool pureChord = false;
    {
        auto bandMax = [this, bins] (double hz, int halfWidth) {
            const int c = (int) std::lround (hz / binHz);
            double m = 0.0;
            for (int k = std::max (1, c - halfWidth); k <= std::min (bins - 1, c + halfWidth); ++k)
                m = std::max (m, power[(std::size_t) k]);
            return m;
        };
        const int kLo = std::max (2, (int) std::ceil (fLo / binHz)), kHi = std::min (bins - 3, (int) std::floor (fHi / binHz));
        auto pureAt = [&] (int k, double& hz) {
            const double p = power[(std::size_t) k];
            const double la = std::log (power[(std::size_t) k - 1] + 1.0e-300), lb = std::log (p + 1.0e-300);
            const double lc = std::log (power[(std::size_t) k + 1] + 1.0e-300);
            const double den = la - 2.0 * lb + lc;
            hz = (k + (den < 0.0 ? std::clamp (0.5 * (la - lc) / den, -0.5, 0.5) : 0.0)) * binHz;
            if (2.0 * hz >= 0.48 * rate || bandMax (2.0 * hz, 3) > 1.0e-5 * p || (3.0 * hz < 0.48 * rate && bandMax (3.0 * hz, 3) > 1.0e-5 * p))
                return false;
            for (int m = 2; m <= 6; ++m)
                if (hz / m >= 0.5 * fLo && bandMax (hz / m, 1) > 1.0e-2 * p)
                    return false;
            return true;
        };
        int kTop = kLo;
        for (int k = kLo; k <= kHi; ++k)
            if (power[(std::size_t) k] > power[(std::size_t) kTop])
                kTop = k;
        double topHz = 0.0;
        if (kHi > kLo + 2 && power[(std::size_t) kTop] >= 0.01 * maxPow && pureAt (kTop, topHz))
        {
            std::array<double, 3> pureHz { topHz, 0.0, 0.0 };
            int pure = 1;
            for (int k = kLo; k <= kHi && pure < 3; ++k)
            {
                const double p = power[(std::size_t) k];
                if (k == kTop || p < 0.01 * maxPow || p < power[(std::size_t) k - 1] || p < power[(std::size_t) k + 1]
                    || p < power[(std::size_t) k - 2] || p < power[(std::size_t) k + 2])
                    continue;
                double hz = 0.0;
                if (! pureAt (k, hz))
                    continue;
                bool fresh = true;
                for (int i = 0; i < pure; ++i)
                    fresh = fresh && ! octaveEquivalent (hz, pureHz[(std::size_t) i]);
                if (fresh)
                    pureHz[(std::size_t) pure++] = hz;
            }
            if (pure >= 2 && pure > r.notes)
            {
                pureChord = true;
                extra = pureHz;
                r.notes = pure;
                r.secondHz = pureHz[1];
            }
        }
    }

    // A chord concentrates the (whitened) spectrum on its notes' harmonics; breath and noise put
    // random "notes" on a spectrum they do not explain. Below 55 % explained: no chord evidence.
    if (r.notes >= 2)
    {
        const int k0 = std::max (1, (int) std::lround (80.0 / binHz)), k1 = std::min (bins - 1, (int) std::lround (5000.0 / binHz));
        double all = 0.0, explained = 0.0;
        for (int k = k0; k <= k1; ++k)
        {
            const double hz = k * binHz;
            bool onHarmonic = false;
            for (int a = 0; a < r.notes && ! onHarmonic; ++a)
            {
                const double h = std::round (hz / extra[(std::size_t) a]);
                onHarmonic = h >= 1.0 && std::abs (hz - h * extra[(std::size_t) a]) <= std::max (2.0 * binHz, 0.03 * h * extra[(std::size_t) a]);
            }
            all += white[(std::size_t) k];
            explained += onHarmonic ? white[(std::size_t) k] : 0.0;
        }
        r.explained = all > 0.0 ? explained / all : 0.0;
        r.rawNotes = r.notes;
        // Consistency with the frame's pitch analysis (needed to switch the chord state on; a
        // confirmed chord keeps it): one of the notes must be an octave of the tracked F0 (best
        // candidate or YIN); for a chord the tracker follows a chord tone or the common subharmonic.
        bool consistent = pureChord || polyState || (trackedHz <= 0.0 && trackedHz2 <= 0.0);
        for (int a = 0; a < r.notes && ! consistent; ++a)
            consistent = (trackedHz > 0.0 && octaveEquivalent (extra[(std::size_t) a], trackedHz))
                         || (trackedHz2 > 0.0 && octaveEquivalent (extra[(std::size_t) a], trackedHz2));
        if (periodicity < 0.3 || ! consistent)
            r.notes = 1;
    }
    // Stable: the same chord as in the previous analysis, i.e. at least two pitch classes in common
    // (0.6 semitone tolerance: detuned ensemble voices, octave alternations, a rotating main note).
    int shared = 0;
    for (int a = 0; a < r.notes; ++a)
    {
        bool found = false;
        for (double prev : lastNotes)
        {
            if (prev <= 0.0)
                continue;
            const double semis = 12.0 * std::log2 (extra[(std::size_t) a] / prev);
            found = found || std::abs (semis - 12.0 * std::round (semis / 12.0)) < 0.6;
        }
        shared += found ? 1 : 0;
    }
    const bool stableChord = r.notes >= 2 && shared >= 2;
    lastNotes = { r.notes >= 1 ? extra[0] : 0.0, r.notes >= 2 ? extra[1] : 0.0, r.notes >= 3 ? extra[2] : 0.0 };
    if (stableChord)
        polyRun = std::min (polyRun + 1, 25);
    else if (r.notes < 2)
        // a confirmed chord survives a one-note analysis, unless that analysis is a clean, highly
        // periodic single voice (a chord mixture is far less periodic)
        polyRun = std::max (polyRun - (polyState && periodicity < 0.85 ? 1 : (polyState ? 4 : 3)), 0);
    if (polyRun >= 15)
        polyState = true;
    else if (polyRun <= 10)
        polyState = false;
    r.polyphonic = polyState;

    // Ensemble: excess spread of the upper partials and the motion of their centroid.
    if (r.notes == 1 && f1 > 0.0)
    {
        double spreadSum = 0.0, centroidSum = 0.0;
        int used = 0;
        for (int m = 4; m <= 10; ++m)
        {
            const double fm = m * f1;
            if (fm < 800.0 || fm > 0.45 * rate)
                continue;
            const double c = fm / binHz;
            const int d = std::max (3, (int) std::lround (0.029 * c));
            const int k0 = std::max (1, (int) std::lround (c) - d), k1 = std::min (bins - 1, (int) std::lround (c) + d);
            double peak = 0.0;
            int kp = k0;
            for (int k = k0; k <= k1; ++k)
                if (power[(std::size_t) k] > peak)
                {
                    peak = power[(std::size_t) k];
                    kp = k;
                }
            // The partial must exist: a peak standing above the local mean of the compressed
            // spectrum, within 50 dB of the strongest bin. Window sidelobes of a pure tone or the
            // noise floor have a stationary "spread" of their own and would pass for an ensemble.
            if (peak < 1.0e-5 * maxPow || white[(std::size_t) kp] < 0.25 * comp[(std::size_t) kp])
                continue;
            double sw = 0.0, sk = 0.0, skk = 0.0;
            for (int k = k0; k <= k1; ++k)
            {
                const double p = power[(std::size_t) k];
                if (p < 0.1 * peak)
                    continue;
                sw += p;
                sk += p * k;
                skk += p * k * k;
            }
            if (sw <= 0.0)
                continue;
            const double mean = sk / sw;
            const double var = std::max (0.0, skk / sw - mean * mean);
            const double excess = std::sqrt (std::max (0.0, var - kSteadySpreadSq));
            spreadSum += excess * binHz / fm * kCentsPerLn;
            centroidSum += 1200.0 * std::log2 (mean * binHz / m);
            ++used;
        }
        if (used >= 3)
        {
            spreadHist[(std::size_t) histPos] = spreadSum / used;
            centroidHist[(std::size_t) histPos] = centroidSum / used;
            histPos = (histPos + 1) % kHistory;
            histCount = std::min (histCount + 1, kHistory);
        }
        else
        {
            histCount = std::max (0, histCount - 1); // no upper partials to judge: the evidence fades
        }
    }
    else
    {
        histCount = std::max (0, histCount - 1); // polyphony or silence: the ensemble evidence fades
    }
    if (histCount >= kHistoryNeeded)
    {
        double sm = 0.0, cm = 0.0;
        for (int i = 0; i < histCount; ++i)
        {
            const int idx = (histPos - 1 - i + kHistory) % kHistory;
            sm += spreadHist[(std::size_t) idx];
            cm += centroidHist[(std::size_t) idx];
        }
        sm /= histCount;
        cm /= histCount;
        double cv = 0.0;
        for (int i = 0; i < histCount; ++i)
        {
            const int idx = (histPos - 1 - i + kHistory) % kHistory;
            const double dlt = centroidHist[(std::size_t) idx] - cm;
            cv += dlt * dlt;
        }
        r.spreadCents = sm;
        r.motionCents = std::sqrt (cv / histCount);
        r.ensemble = ! r.polyphonic && sm > 12.0 && r.motionCents < 0.5 * sm;
    }
    res = r;
}

} // namespace zygote::tune
