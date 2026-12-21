// Regression tests for the defects found by Research/Python/run_quality_benchmark.py
// (Research/Reports/QUALITY_BENCHMARK.md): range handling, chords, DC, level, Live splices.
#include "DSP/Core/Fft.h"
#include "DSP/Core/Svf.h"
#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;

struct AnalysisStats
{
    double voicedShare = 0.0, outOfRangeShare = 0.0, meanConfidence = 0.0, ensembleShare = 0.0, polyShare = 0.0;
};

AnalysisStats analyse (const std::vector<float>& x, double minHz, double maxHz)
{
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = minHz;
    s.maxHz = maxHz;
    s.lookaheadFrames = 4;
    a.prepare (kFs, s);
    int n = 0, voiced = 0, oor = 0, ens = 0, poly = 0;
    double conf = 0.0;
    PitchFrame f;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (f))
            if ((double) f.centreSample / kFs > 0.3)
            {
                ++n;
                voiced += f.voiced ? 1 : 0;
                oor += f.outOfRange ? 1 : 0;
                ens += f.ensemble ? 1 : 0;
                poly += f.polyphonic ? 1 : 0;
                conf += f.confidence;
            }
    }
    return { (double) voiced / std::max (1, n), (double) oor / std::max (1, n), conf / std::max (1, n),
             (double) ens / std::max (1, n), (double) poly / std::max (1, n) };
}

std::vector<float> renderEngine (std::vector<float> x, const ZviaConfiguration& cfg, double transpose, double preserve = 1.0)
{
    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (kFs, 512, 1, cfg);
    ZviaParameters p;
    p.correction.strength = 0.0; // pure transposition: no note correction
    p.correction.transposeCents = transpose;
    p.correction.formantPreserve = preserve;
    z->setParameters (p);
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        float* ch[1] { x.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
    }
    return x;
}

double rmsDb (const std::vector<float>& x, double t0, double t1)
{
    double s = 0.0;
    const auto a = (std::size_t) (t0 * kFs), b = std::min (x.size(), (std::size_t) (t1 * kFs));
    for (auto i = a; i < b; ++i)
        s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / std::max<std::size_t> (1, b - a) + 1.0e-30);
}

/** Energy between the harmonics of f0 relative to the total (60 Hz - 5 kHz), in dB. */
double interHarmonicDb (const std::vector<float>& x, double t0, double f0)
{
    constexpr int n = 16384;
    Fft fft;
    fft.prepare (n);
    std::vector<std::complex<double>> buf ((std::size_t) n);
    const auto start = (std::size_t) (t0 * kFs);
    for (int i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (kTwoPi * (i + 0.5) / n);
        buf[(std::size_t) i] = { start + (std::size_t) i < x.size() ? w * x[start + (std::size_t) i] : 0.0, 0.0 };
    }
    fft.forward (buf.data());
    // The actual output F0 (a harmonic comb search within +-3 % of the expected value), so a small
    // pitch error does not count as inter-harmonic energy.
    auto ratio = [&] (double f) {
        double harm = 0.0, total = 0.0;
        for (int k = (int) (60.0 * n / kFs); k <= (int) (5000.0 * n / kFs); ++k)
        {
            const double hz = k * kFs / n, p = std::norm (buf[(std::size_t) k]);
            total += p;
            const double h = std::round (hz / f);
            if (h >= 1.0 && std::abs (hz - h * f) < std::max (8.0, 0.06 * f))
                harm += p;
        }
        return (total - harm) / std::max (total, 1.0e-30);
    };
    double best = 1.0;
    for (double f = 0.97 * f0; f <= 1.03 * f0; f += 0.0002 * f0)
        best = std::min (best, ratio (f));
    return 10.0 * std::log10 (std::max (1.0e-15, best));
}
} // namespace

TEST_CASE ("Notes above the voice range are flagged and left alone, not tracked an octave low", "[quality][range]")
{
    const auto x = vowel (kFs, 1.2, [] (double) { return 1300.0; });
    const auto st = analyse (x, 65.0, 1200.0);
    INFO ("voiced " << st.voicedShare << ", out of range " << st.outOfRangeShare);
    CHECK (st.outOfRangeShare > 0.8);
    CHECK (st.voicedShare < 0.1);
    const auto y = renderEngine (x, { QualityMode::Standard, 65.0, 1200.0 }, 500.0);
    const double ihn = interHarmonicDb (y, 0.6, 1300.0);
    INFO ("inter-harmonic energy of the output around the untouched 1300 Hz note: " << ihn << " dB");
    CHECK (ihn < -30.0);
}

TEST_CASE ("Notes below the voice range are not locked onto a formant harmonic", "[quality][range]")
{
    const auto x = vowel (kFs, 1.2, [] (double) { return 55.0; });
    const auto wide = analyse (x, 65.0, 1200.0);
    INFO ("voiced share with the Wide range: " << wide.voicedShare);
    CHECK (wide.voicedShare < 0.05);
    const auto bass = analyse (x, 40.0, 400.0);
    INFO ("voiced share with a range that contains the note: " << bass.voicedShare);
    CHECK (bass.voicedShare > 0.9);
}

TEST_CASE ("A two-note chord is not taken for a single voice", "[quality][polyphony]")
{
    const std::vector<double> amps { 1.0, 0.6, 0.45, 0.3, 0.22, 0.15, 0.1, 0.08 };
    auto c4 = harmonicTone (kFs, 1.2, [] (double) { return 261.63; }, amps);
    const auto e4 = harmonicTone (kFs, 1.2, [] (double) { return 329.63; }, amps);
    for (std::size_t i = 0; i < c4.size(); ++i)
        c4[i] = 0.5f * (c4[i] + e4[i]);
    const auto st = analyse (c4, 65.0, 1200.0);
    INFO ("chord: voiced " << st.voicedShare << ", mean confidence " << st.meanConfidence);
    CHECK (st.voicedShare < 0.3);
}

TEST_CASE ("Pure digital DC is not voiced", "[quality][dc]")
{
    const std::vector<float> x ((std::size_t) (1.0 * kFs), 0.25f);
    const auto st = analyse (x, 65.0, 1200.0);
    CHECK (st.voicedShare == 0.0);
}

TEST_CASE ("A DC offset passes untouched: no buzz when the pitch goes down", "[quality][dc]")
{
    const auto x = vowel (kFs, 1.6, [] (double) { return 220.0; });
    auto xdc = x;
    for (auto& v : xdc)
        v += 0.05f;
    for (auto e : { ResynthesisEngine::Voice, ResynthesisEngine::Spectral, ResynthesisEngine::Hnm })
    {
        // The DC must come out unchanged (the defect: 0.05 in, 0.0433 out plus a buzz). Phase
        // vocoder and HNM output may differ in phase between the two renders, so the means are
        // compared, not the waveforms.
        const auto y0 = renderEngine (x, { QualityMode::Standard, 65.0, 1200.0, e }, -500.0, 0.0);
        const auto y1 = renderEngine (xdc, { QualityMode::Standard, 65.0, 1200.0, e }, -500.0, 0.0);
        double m0 = 0.0, m1 = 0.0;
        const auto a = (std::size_t) (0.8 * kFs), b = (std::size_t) (1.5 * kFs);
        for (auto i = a; i < b; ++i)
        {
            m0 += y0[i];
            m1 += y1[i];
        }
        const double dc = (m1 - m0) / (double) (b - a);
        INFO (engineName (e) << ": output DC " << dc);
        CHECK (std::abs (dc - 0.05) < 1.0e-3);
        CHECK (std::abs (rmsDb (y1, 0.8, 1.5) - rmsDb (y0, 0.8, 1.5)) < 1.0); // no added buzz energy beyond the offset
    }
}

TEST_CASE ("The output level does not depend on the shift", "[quality][level]")
{
    const auto x = vowel (kFs, 1.6, [] (double) { return 196.0; });
    const double in = rmsDb (x, 0.6, 1.5);
    for (auto e : { ResynthesisEngine::Voice, ResynthesisEngine::Spectral, ResynthesisEngine::Hnm })
        for (double shift : { 500.0, -500.0 })
            for (double preserve : { 1.0, 0.0 })
            {
                const auto y = renderEngine (x, { QualityMode::Standard, 65.0, 1200.0, e }, shift, preserve);
                const double out = rmsDb (y, 0.6 + 0.07, 1.5 + 0.07);
                INFO (engineName (e) << " shift " << shift << " preserve " << preserve << ": " << out - in << " dB");
                CHECK (std::abs (out - in) < 0.8);
            }
}

TEST_CASE ("Live splices stay aligned on low voices", "[quality][live]")
{
    for (double f0 : { 110.0, 147.0 })
        for (double shift : { 100.0, 500.0 })
        {
            const auto x = vowel (kFs, 1.4, [f0] (double) { return f0; });
            const double reference = interHarmonicDb (x, 0.6, f0); // the test vowel's own noise floor
            const auto y = renderEngine (x, { QualityMode::Live, 65.0, 1200.0 }, shift);
            const double ihn = interHarmonicDb (y, 0.6, f0 * std::exp2 (shift / 1200.0));
            INFO (f0 << " Hz, +" << shift << " cents: inter-harmonic energy " << ihn << " dB (input " << reference << " dB)");
            CHECK (ihn < reference + 2.0); // splices add nothing measurable
        }
}


TEST_CASE ("The stereo image survives an inter-channel delay", "[quality][stereo]")
{
    // Defect 6 of the quality benchmark: L = vowel, R = the same vowel 0.5 ms later and 3 dB lower.
    const auto x = vowel (kFs, 1.6, [] (double) { return 196.0; });
    const int delay = 24;
    std::vector<float> l = x, r (x.size(), 0.0f);
    for (std::size_t i = (std::size_t) delay; i < x.size(); ++i)
        r[i] = 0.7079f * x[i - (std::size_t) delay];
    for (double shift : { 500.0, -500.0 })
    {
        auto z = std::make_unique<ZviaProcessor>();
        z->prepare (kFs, 512, 2, { QualityMode::Standard, 65.0, 1200.0, ResynthesisEngine::Voice });
        ZviaParameters p;
        p.correction.strength = 0.0;
        p.correction.transposeCents = shift;
        z->setParameters (p);
        auto yl = l, yr = r;
        for (std::size_t pos = 0; pos < yl.size(); pos += 512)
        {
            float* ch[2] { yl.data() + pos, yr.data() + pos };
            z->process (ch, 2, (int) std::min<std::size_t> (512, yl.size() - pos));
        }
        const double ild = rmsDb (yl, 0.7, 1.5) - rmsDb (yr, 0.7, 1.5);
        // inter-channel delay of the output: cross-correlation peak within +-2 ms
        const auto a = (std::size_t) (0.7 * kFs), b = (std::size_t) (1.5 * kFs);
        int bestLag = 0;
        double best = -1.0e30;
        for (int lag = -96; lag <= 96; ++lag)
        {
            double s = 0.0;
            for (auto i = a; i < b; ++i)
                s += (double) yl[i] * yr[(std::size_t) ((long long) i + lag)];
            if (s > best)
            {
                best = s;
                bestLag = lag;
            }
        }
        INFO ("shift " << shift << ": output ILD " << ild << " dB (input 3.0), inter-channel delay " << bestLag << " samples (input " << delay << ")");
        CHECK (std::abs (ild - 3.0) < 0.3);
        CHECK (std::abs (bestLag - delay) <= 2);
    }
}

TEST_CASE ("Fourths and fifths are not taken for a single voice", "[quality][polyphony]")
{
    const std::vector<double> amps { 1.0, 0.6, 0.45, 0.3, 0.22, 0.15, 0.1, 0.08 };
    for (double upper : { 392.0 /* G4: fifth */, 349.23 /* F4: fourth */ })
    {
        auto x = harmonicTone (kFs, 1.2, [] (double) { return 261.63; }, amps);
        const auto y = harmonicTone (kFs, 1.2, [upper] (double) { return upper; }, amps);
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] = 0.5f * (x[i] + y[i]);
        const auto st = analyse (x, 65.0, 1200.0);
        INFO ("C4 + " << upper << " Hz: voiced " << st.voicedShare << ", mean confidence " << st.meanConfidence);
        CHECK (st.voicedShare < 0.3);
    }
}

TEST_CASE ("The safety limiter holds the ceiling and is transparent below it", "[quality][limiter]")
{
    auto render = [] (std::vector<float> x, bool limiter) {
        auto z = std::make_unique<ZviaProcessor>();
        z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0, ResynthesisEngine::Voice });
        ZviaParameters p;
        p.correction.strength = 0.0;
        p.correction.transposeCents = -500.0;
        p.correction.formantPreserve = 0.0;
        p.limiter = limiter;
        p.limiterCeilingDb = -6.0;
        z->setParameters (p);
        for (std::size_t pos = 0; pos < x.size(); pos += 512)
        {
            float* ch[1] { x.data() + pos };
            z->process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
        }
        return x;
    };
    auto hot = vowel (kFs, 1.2, [] (double) { return 196.0; });
    for (auto& v : hot)
        v = std::clamp (v * 4.0f, -1.0f, 1.0f); // already clipped at full scale
    const auto off = render (hot, false), on = render (hot, true);
    float peakOff = 0.0f, peakOn = 0.0f;
    for (std::size_t i = 0; i < off.size(); ++i)
    {
        peakOff = std::max (peakOff, std::abs (off[i]));
        peakOn = std::max (peakOn, std::abs (on[i]));
    }
    const float ceiling = (float) std::pow (10.0, -6.0 / 20.0);
    INFO ("peak without limiter " << 20.0 * std::log10 (peakOff) << " dBFS, with limiter " << 20.0 * std::log10 (peakOn) << " dBFS (ceiling -6)");
    CHECK (peakOff > ceiling);                // the limiter has work to do
    CHECK (peakOn <= ceiling + 1.0e-6f);      // and no sample passes the ceiling

    auto quiet = vowel (kFs, 1.2, [] (double) { return 196.0; });
    for (auto& v : quiet)
        v *= 0.25f; // stays below -6 dBFS
    const auto a = render (quiet, false), b = render (quiet, true);
    CHECK (a == b); // bit-identical while the output stays below the ceiling
}

namespace
{
/** True peak (dBFS) by 8x band-limited interpolation (FFT zero padding) of a steady segment. */
double truePeakDb (const std::vector<float>& x, std::size_t start, int n)
{
    Fft fwd, inv;
    fwd.prepare (n);
    inv.prepare (8 * n);
    std::vector<std::complex<double>> a ((std::size_t) n), b ((std::size_t) (8 * n));
    for (int i = 0; i < n; ++i)
        a[(std::size_t) i] = { (double) x[start + (std::size_t) i], 0.0 };
    fwd.forward (a.data());
    for (int k = 0; k < n / 2; ++k)
    {
        b[(std::size_t) k] = a[(std::size_t) k];
        if (k > 0)
            b[(std::size_t) (8 * n - k)] = a[(std::size_t) (n - k)];
    }
    inv.inverse (b.data());
    double peak = 0.0;
    for (int i = 8 * 64; i < 8 * (n - 64); ++i) // skip the circular edges
        peak = std::max (peak, std::abs (b[(std::size_t) i].real()) * 8.0); // inverse is 1/N-normalised
    return 20.0 * std::log10 (std::max (peak, 1.0e-12));
}
} // namespace

TEST_CASE ("The safety limiter catches true (inter-sample) peaks", "[quality][limiter][truepeak]")
{
    // fs/4 sine at phase pi/4: every sample is at 0.707 (-3 dBFS) but the waveform peaks at 0 dBFS.
    std::vector<float> x ((std::size_t) (0.6 * kFs));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = (float) std::sin (0.5 * kPi * (double) i + 0.25 * kPi);
    auto z = std::make_unique<ZviaProcessor>();
    z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0, ResynthesisEngine::Voice });
    ZviaParameters p;
    p.correction.strength = 0.0;
    p.limiterCeilingDb = -1.0;
    z->setParameters (p);
    auto y = x;
    for (std::size_t pos = 0; pos < y.size(); pos += 512)
    {
        float* ch[1] { y.data() + pos };
        z->process (ch, 1, (int) std::min<std::size_t> (512, y.size() - pos));
    }
    const double in = truePeakDb (x, 8192, 8192), out = truePeakDb (y, 16384, 8192);
    INFO ("true peak in " << in << " dBFS, out " << out << " dBFS (ceiling -1)");
    CHECK (in > -0.1);
    CHECK (out <= -1.0 + 0.05);
    CHECK (out > -1.6); // not over-limited
}

namespace
{
std::vector<float> mixTones (const std::vector<double>& hz, double seconds)
{
    const std::vector<double> amps { 1.0, 0.6, 0.45, 0.3, 0.22, 0.15, 0.1, 0.08 };
    std::vector<float> out ((std::size_t) (seconds * kFs), 0.0f);
    for (double f : hz)
    {
        const auto t = harmonicTone (kFs, seconds, [f] (double) { return f; }, amps);
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] += t[i] / (float) hz.size();
    }
    return out;
}

/** Unison ensemble: voices on one note, detuned, each with its own vibrato rate, depth and phase. */
std::vector<float> choir (double hz, int voices, double seconds)
{
    std::vector<float> out ((std::size_t) (seconds * kFs), 0.0f);
    for (int v = 0; v < voices; ++v)
    {
        const double detune = -18.0 + 36.0 * v / std::max (1, voices - 1);
        const double rate = 4.8 + 0.37 * v, depth = 12.0 + 3.0 * (v % 3), phase = 1.7 * v;
        const auto x = vowel (kFs, seconds, [=] (double t) { return hz * std::exp2 ((detune + depth * std::sin (kTwoPi * rate * t + phase)) / 1200.0); });
        for (std::size_t i = 0; i < out.size(); ++i)
            out[i] += x[i] / (float) voices;
    }
    return out;
}
} // namespace

TEST_CASE ("Dense chords are recognised and left uncorrected", "[quality][polyphony][multif0]")
{
    const std::vector<std::vector<double>> chords {
        { 261.63, 329.63, 392.0 },          // C major
        { 220.0, 261.63, 329.63 },          // A minor
        { 261.63, 329.63, 392.0, 466.16 },  // C7
        { 196.0, 246.94, 293.66, 349.23 },  // G7
    };
    for (const auto& c : chords)
    {
        const auto st = analyse (mixTones (c, 1.4), 65.0, 1200.0);
        INFO (c.size() << "-note chord from " << c[0] << " Hz: voiced " << st.voicedShare << ", polyphonic " << st.polyShare);
        CHECK (st.voicedShare < 0.3);
    }
    // a choir singing a chord (three voices per note)
    auto satb = choir (196.0, 3, 1.4);
    for (double hz : { 246.94, 293.66 })
    {
        const auto part = choir (hz, 3, 1.4);
        for (std::size_t i = 0; i < satb.size(); ++i)
            satb[i] = satb[i] + part[i];
    }
    // A detuned choir singing a chord confuses the frame's own pitch tracking, and chord evidence
    // must agree with it (that agreement keeps solo voices free of false chords: zero loss of voicing
    // recall on vocadito): the chord is recognised on part of the frames only.
    const auto st = analyse (satb, 65.0, 1200.0);
    INFO ("choir chord: voiced " << st.voicedShare << ", polyphonic " << st.polyShare);
    CHECK (st.polyShare > 0.35);
    CHECK (st.voicedShare < 0.4);
}

TEST_CASE ("A unison choir is recognised as an ensemble and still corrected", "[quality][polyphony][ensemble]")
{
    const auto st = analyse (choir (220.0, 6, 2.0), 65.0, 1200.0);
    INFO ("unison choir: voiced " << st.voicedShare << ", ensemble " << st.ensembleShare << ", polyphonic " << st.polyShare);
    CHECK (st.voicedShare > 0.8);
    CHECK (st.ensembleShare > 0.5);
    CHECK (st.polyShare < 0.05);
}

TEST_CASE ("A pure tone is a voice, two pure tones are a chord", "[quality][polyphony][ensemble]")
{
    // A pure tone has no upper partials: the window sidelobes and the noise floor must not be read
    // as the spread partials of a choir (which would hand the tone to the spectral engine in Auto).
    // Two pure tones are a chord even when they suggest a common subharmonic (2:3 on 100 Hz) or a
    // non-existent F0 between them (a tempered third, which 0.3.0 corrected as one voice).
    for (double hz : { 110.0, 220.0, 440.0, 880.0 })
    {
        const auto x = harmonicTone (kFs, 2.0, [hz] (double) { return hz; }, { 1.0 });
        const auto st = analyse (x, 65.0, 1200.0);
        INFO (hz << " Hz sine: voiced " << st.voicedShare << ", ensemble " << st.ensembleShare << ", polyphonic " << st.polyShare);
        CHECK (st.ensembleShare < 0.02);
        CHECK (st.polyShare < 0.02);
        CHECK (st.voicedShare > 0.9);
    }
    for (const auto& pair : { std::vector<double> { 200.0, 300.0 }, std::vector<double> { 196.0, 294.0 }, std::vector<double> { 261.6, 329.6 } })
    {
        std::vector<float> x ((std::size_t) (2.0 * kFs), 0.0f);
        for (double hz : pair)
        {
            const auto t = harmonicTone (kFs, 2.0, [hz] (double) { return hz; }, { 1.0 });
            for (std::size_t i = 0; i < x.size(); ++i)
                x[i] += 0.5f * t[i];
        }
        const auto st = analyse (x, 65.0, 1200.0);
        INFO (pair[0] << " + " << pair[1] << " Hz sines: voiced " << st.voicedShare << ", ensemble " << st.ensembleShare << ", polyphonic " << st.polyShare);
        CHECK (st.ensembleShare < 0.02);
        CHECK (st.polyShare > 0.8);
        CHECK (st.voicedShare < 0.15);
    }
}

TEST_CASE ("Single voices are neither chords nor ensembles", "[quality][polyphony][ensemble]")
{
    struct Case
    {
        const char* name;
        std::vector<float> x;
    };
    std::vector<Case> cases;
    cases.push_back ({ "steady vowel", vowel (kFs, 2.0, [] (double) { return 220.0; }) });
    cases.push_back ({ "vibrato +-50 cents", vowel (kFs, 2.0, [] (double t) { return 220.0 * std::exp2 (50.0 * std::sin (kTwoPi * 5.5 * t) / 1200.0); }) });
    cases.push_back ({ "low male vowel", vowel (kFs, 2.0, [] (double) { return 110.0; }) });
    cases.push_back ({ "high vowel", vowel (kFs, 2.0, [] (double) { return 660.0; }) });
    auto breathy = vowel (kFs, 2.0, [] (double) { return 220.0; });
    addNoise (breathy, 0.3, 5);
    cases.push_back ({ "breathy vowel", breathy });
    cases.push_back ({ "glide", vowel (kFs, 2.0, [] (double t) { return 196.0 * std::exp2 (std::min (1.0, t / 1.5)); }) });
    for (const auto& c : cases)
    {
        const auto st = analyse (c.x, 65.0, 1200.0);
        INFO (c.name << ": voiced " << st.voicedShare << ", ensemble " << st.ensembleShare << ", polyphonic " << st.polyShare);
        CHECK (st.polyShare < 0.02);
        CHECK (st.ensembleShare < 0.1);
        CHECK (st.voicedShare > 0.9);
    }
}

namespace
{
struct FrameInfo
{
    double time = 0.0, f0 = 0.0;
    bool voiced = false;
};

/** Frame decisions of the Standard-quality analysis (lag 4). checks 0xF: the 0.4.0 rules. */
std::vector<FrameInfo> analyseFrames (const std::vector<float>& x, int checks = PitchAnalyzerSettings {}.checks)
{
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = 65.0;
    s.maxHz = 1200.0;
    s.lookaheadFrames = 4;
    s.checks = checks;
    a.prepare (kFs, s);
    std::vector<FrameInfo> out;
    PitchFrame f;
    for (float v : x)
    {
        a.pushSample (v);
        while (a.popFrame (f))
            out.push_back ({ (double) f.centreSample / kFs, f.f0Hz, f.voiced });
    }
    return out;
}

double voicedShareBetween (const std::vector<FrameInfo>& frames, double t0, double t1)
{
    int n = 0, v = 0;
    for (const auto& f : frames)
        if (f.time > t0 && f.time < t1)
        {
            ++n;
            v += f.voiced ? 1 : 0;
        }
    return (double) v / std::max (1, n);
}

/** Unit-RMS noise band (24 dB/octave slopes). */
std::vector<double> noiseBand (std::size_t n, double lo, double hi, std::uint32_t seed)
{
    std::mt19937 gen (seed);
    std::normal_distribution<double> gauss;
    std::array<Svf, 2> high, low;
    for (auto& f : high)
        f.setParameters (lo, 0.7071, kFs);
    for (auto& f : low)
        f.setParameters (hi, 0.7071, kFs);
    std::vector<double> y (n);
    double energy = 0.0;
    for (long long i = -4000; i < (long long) n; ++i)
    {
        double v = gauss (gen);
        for (auto& f : high)
            v = f.process (v).hp;
        for (auto& f : low)
            v = f.process (v).lp;
        if (i >= 0)
        {
            y[(std::size_t) i] = v;
            energy += v * v;
        }
    }
    const double g = 1.0 / std::sqrt (std::max (energy / (double) std::max<std::size_t> (n, 1), 1.0e-20));
    for (auto& v : y)
        v *= g;
    return y;
}

/** vowel (0.8 s) + middle + vowel (0.8 s) at 150 Hz, 5 ms fades at the joints. */
std::vector<float> betweenVowels (const std::vector<double>& middle)
{
    const auto v = vowel (kFs, 0.8, [] (double) { return 150.0; });
    std::vector<float> out;
    auto append = [&out] (const auto& part) {
        const std::size_t n = part.size(), k = 240;
        for (std::size_t i = 0; i < n; ++i)
        {
            const double g = std::min ({ 1.0, (double) i / k, (double) (n - 1 - i) / k });
            out.push_back ((float) (g * (double) part[i]));
        }
    };
    append (v);
    append (middle);
    append (v);
    return out;
}
} // namespace

TEST_CASE ("An octave-up decision is moved to the voice's octave without flicker", "[quality][pitch][octave]")
{
    // A voice with weak odd harmonics is read an octave up (the most frequent octave error on real
    // singing); its odd harmonics stand half-way between the harmonics of that decision.
    for (double f0 : { 110.0, 146.8 })
        for (double odd : { 0.065, 0.08, 0.09 })
        {
            std::vector<double> amps;
            for (int h = 1; h <= 16; ++h)
                amps.push_back (h % 2 == 1 ? odd : std::pow (h / 2.0, -0.7));
            const auto x = harmonicTone (kFs, 2.0, [f0] (double) { return f0; }, amps);
            int voiced = 0, right = 0, jumps = 0;
            double last = 0.0;
            for (const auto& f : analyseFrames (x))
            {
                if (f.time < 0.3 || ! f.voiced)
                    continue;
                ++voiced;
                right += std::abs (centsBetween (f.f0, f0)) < 50.0 ? 1 : 0;
                jumps += last > 0.0 && std::abs (centsBetween (f.f0, last)) > 600.0 ? 1 : 0;
                last = f.f0;
            }
            INFO (f0 << " Hz, odd harmonics " << odd << ": voiced " << voiced << ", right octave " << right << ", jumps " << jumps);
            REQUIRE (voiced > 400);
            CHECK (jumps == 0); // a stable octave error is better than a flickering correction
            if (odd >= 0.08)
                CHECK (right > (int) (0.95 * voiced));
        }
}

TEST_CASE ("The octave is held through a period doubling, and released on a real octave drop", "[quality][pitch][octave]")
{
    // A steady voice whose period doubles for 60 ms (every second pulse differs: creak, a rough patch)
    // was read one octave low there. The odd harmonics of the lower octave carry the doubling.
    const double f0 = 196.0, t0 = 0.8, t1 = 0.86;
    auto envelope = [] (double f) {
        auto res = [] (double x, double fc, double bw) { return 1.0 / std::sqrt (1.0 + std::pow ((x - fc) / bw, 2.0)); };
        return 0.05 + res (f, 650.0, 110.0) + 0.6 * res (f, 1150.0, 130.0) + 0.35 * res (f, 2600.0, 180.0);
    };
    auto lowFrames = [&] (const std::vector<FrameInfo>& frames, double from, double to, double expected) {
        int n = 0;
        for (const auto& f : frames)
            n += f.voiced && f.time > from && f.time < to && std::abs (centsBetween (f.f0, expected) + 1200.0) < 100.0 ? 1 : 0;
        return n;
    };
    for (double doubling : { 0.35, 0.5, 0.7 })
    {
        std::vector<float> x ((std::size_t) (1.6 * kFs));
        for (std::size_t i = 0; i < x.size(); ++i)
        {
            const double t = (double) i / kFs, g = std::clamp (std::min ((t - t0) / 0.004, (t1 - t) / 0.004), 0.0, 1.0);
            double v = 0.0;
            for (int h = 1; h * 0.5 * f0 < 9000.0; ++h)
                v += (h % 2 == 0 ? 1.0 : doubling * g) * envelope (0.5 * h * f0) / std::pow (std::max (0.5 * h, 1.0), 0.8)
                     * std::sin (h * kPi * f0 * t + std::fmod (0.4 * h, 3.0));
            x[i] = (float) (0.05 * v);
        }
        const int before = lowFrames (analyseFrames (x, 0x30F), 0.75, 0.95, f0), now = lowFrames (analyseFrames (x), 0.75, 0.95, f0);
        INFO ("doubling " << doubling << ": frames an octave low " << now << ", without the hold " << before);
        CHECK (before >= 12);
        CHECK (now == 0);
    }

    // The singer really drops an octave: the decision follows within 30 ms and stays there.
    for (double high : { 220.0, 392.0, 523.25 })
    {
        const auto x = vowel (kFs, 1.6, [high] (double t) { return t < 0.8 ? high : 0.5 * high; });
        double first = 10.0;
        int right = 0, voiced = 0;
        for (const auto& f : analyseFrames (x))
            if (f.voiced && f.time > 0.8)
            {
                const bool ok = std::abs (centsBetween (f.f0, 0.5 * high)) < 60.0;
                if (ok)
                    first = std::min (first, f.time);
                if (f.time > 0.84)
                {
                    ++voiced;
                    right += ok ? 1 : 0;
                }
            }
        INFO (high << " Hz down an octave: followed after " << 1000.0 * (first - 0.8) << " ms, " << right << " of " << voiced << " frames right from 40 ms on");
        CHECK (first < 0.83);
        CHECK (right == voiced);
        CHECK (voiced > 250);
    }
}

TEST_CASE ("A voiced consonant between two vowels keeps its voicing", "[quality][pitch][voicing]")
{
    // Voice bar (three harmonics) under low-band turbulence and hiss: as much energy between the
    // harmonics as on them, but the low band is a voice at the voice's level and pitch.
    const std::size_t n = (std::size_t) (0.08 * kFs);
    const auto bar = harmonicTone (kFs, 0.08, [] (double) { return 150.0; }, { 1.0, 0.7, 0.4 });
    double barRms = 0.0;
    for (float v : bar)
        barRms += (double) v * v;
    barRms = std::sqrt (barRms / (double) n);
    double now = 0.0, before = 0.0;
    for (std::uint32_t seed = 1; seed <= 6; ++seed)
    {
        const auto low = noiseBand (n, 100.0, 900.0, seed), hiss = noiseBand (n, 1000.0, 6000.0, seed + 100);
        std::vector<double> z (n);
        for (std::size_t i = 0; i < n; ++i)
            z[i] = 0.63 * bar[i] + barRms * 0.63 * (std::pow (10.0, -4.0 / 20.0) * low[i] + std::pow (10.0, -8.0 / 20.0) * hiss[i]);
        const auto x = betweenVowels (z);
        now += voicedShareBetween (analyseFrames (x), 0.81, 0.87) / 6.0;
        before += voicedShareBetween (analyseFrames (x, 0xF), 0.81, 0.87) / 6.0;
    }
    INFO ("voiced share of the consonant " << now << ", with the 0.4.0 rules " << before);
    CHECK (now > 0.85);
    CHECK (now > before + 0.15);
}

TEST_CASE ("Breath between two notes gains no voiced frames", "[quality][pitch][voicing]")
{
    // Resonant breath (band-limited noise) read as a pitch: the voicing context rules must not keep
    // more of it than the 0.4.0 rules did.
    const std::size_t n = (std::size_t) (0.5 * kFs);
    double now = 0.0, before = 0.0;
    int cases = 0;
    for (double level : { -10.0, -16.0, -24.0 })
        for (const auto& band : { std::pair<double, double> { 120.0, 700.0 }, std::pair<double, double> { 300.0, 900.0 }, std::pair<double, double> { 500.0, 1500.0 } })
            for (std::uint32_t seed = 1; seed <= 3; ++seed)
            {
                auto breath = noiseBand (n, band.first, band.second, seed);
                for (std::size_t i = 0; i < n; ++i)
                    breath[i] *= 0.1 * std::pow (10.0, level / 20.0) * (0.5 - 0.5 * std::cos (kTwoPi * (double) i / (double) n));
                const auto x = betweenVowels (breath);
                now += voicedShareBetween (analyseFrames (x), 0.83, 1.27);
                before += voicedShareBetween (analyseFrames (x, 0xF), 0.83, 1.27);
                ++cases;
            }
    INFO ("voiced share of the breath " << now / cases << ", with the 0.4.0 rules " << before / cases);
    CHECK (now <= before + 1.0e-9);
    CHECK (now / cases < 0.1);
}
