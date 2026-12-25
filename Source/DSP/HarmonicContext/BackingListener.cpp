#include "DSP/HarmonicContext/BackingListener.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kSilence = 1.0e-7;        // mean power of a window under which nothing is playing (-70 dB)
    constexpr double kTuningSpread = 10.0;     // cents: how far a partial lies from its note
    constexpr double kTuningTrust = 0.2;       // what a frame counts (neighbouring frames hear the same notes)
    constexpr double kTuningMemory = 60.0;     // seconds
    constexpr int kTuningFrames = 20;          // a second of it before the tuning is said to be known
} // namespace

void BackingListener::prepare (double sampleRate)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    const int factor = std::max (1, (int) std::lround (fs / 12000.0));
    rate = fs / factor;
    for (auto& d : decimators)
        d.prepare (fs, factor);
    for (auto& r : ring)
        r.assign (kSize, 0.0);
    work.assign (kSize, 0.0);
    spectrum.assign (kSize / 2 + 1, {});
    power.assign (kSize / 2 + 1, 0.0);
    fft.prepare (kSize);
    // Rises over three quarters, falls over the last one: the resolution of a long window, the delay of a short one.
    window.assign (kSize, 0.0);
    const int peak = 3 * kSize / 4;
    double sum = 0.0, moment = 0.0;
    for (int i = 0; i < kSize; ++i)
    {
        const double w = i < peak ? 0.5 - 0.5 * std::cos (kPi * i / peak) : 0.5 + 0.5 * std::cos (kPi * (i - peak) / (kSize - peak));
        window[(std::size_t) i] = w;
        sum += w * w;
        moment += w * w * (kSize - 1 - i);
    }
    centreDelay = moment / sum * factor;
    for (int b = 0; b < kBins; ++b)
    {
        const double hz = 440.0 * std::pow (2.0, (kFirst + (double) b / kPer - 69.0) / 12.0), x = hz * kSize / rate;
        const int i = std::min ((int) x, kSize / 2 - 1);
        picks[(std::size_t) b] = { i, (float) (1.0 - (x - i)), (float) (x - i) };
    }
    assumeTuning (0.0, false);
    reset();
}

void BackingListener::reset (long long at) noexcept
{
    for (auto& d : decimators)
        d.reset();
    for (auto& r : ring)
        std::fill (r.begin(), r.end(), 0.0);
    writePos = sinceHop = stage = 0;
    inputCount = hopEnd = at;
    newest = {};
    ready = false;
}

void BackingListener::assumeTuning (double cents, bool known) noexcept
{
    // One track in ten is somewhere else after all.
    double sum = 0.0;
    for (std::size_t k = 0; k < tunings.size(); ++k)
    {
        double c = -50.0 + 5.0 * (double) k - cents;
        c -= 100.0 * std::nearbyint (c / 100.0);
        sum += tunings[k] = 0.9 * std::exp (-0.5 * c * c / 36.0) / 3.0 + 0.1 / (double) tunings.size();
    }
    for (auto& p : tunings)
        p /= sum;
    tunedFrames = known ? kTuningFrames : 0;
}

void BackingListener::push (double left, double right) noexcept
{
    double l = 0.0, r = 0.0;
    ++inputCount;
    const bool a = decimators[0].process (sanitise (left), l), b = decimators[1].process (sanitise (right), r);
    if (! a || ! b)
        return;
    ring[0][(std::size_t) writePos] = l;
    ring[1][(std::size_t) writePos] = r;
    writePos = (writePos + 1) & (kSize - 1);
    // The left channel at the hop, the right one a little later, the rest later still: never all of it in one audio block.
    if (++sinceHop >= kHop)
    {
        sinceHop = 0;
        stage = 1;
        hopEnd = inputCount;
        transform (0);
    }
    else if (stage == 1 && sinceHop == 48)
    {
        stage = 2;
        transform (1);
    }
    else if (stage == 2 && sinceHop == 96)
    {
        stage = 0;
        finish();
    }
}

bool BackingListener::pop (BackingFrame& f) noexcept
{
    if (! ready)
        return false;
    f = newest;
    ready = false;
    return true;
}

void BackingListener::transform (int channel) noexcept
{
    const auto& r = ring[(std::size_t) channel];
    const int back = channel == 0 ? 0 : 48; // the right channel is as old as the left one was
    for (int i = 0; i < kSize; ++i)
        work[(std::size_t) i] = window[(std::size_t) i] * r[(std::size_t) ((writePos - back + i) & (kSize - 1))];
    if (back > 0) // the oldest samples have been overwritten: the window is nearly closed there
        std::fill (work.begin(), work.begin() + back, 0.0);
    fft.forward (work.data(), spectrum.data());
    for (std::size_t k = 0; k < power.size(); ++k)
        power[k] = (channel == 0 ? 0.0 : power[k]) + std::norm (spectrum[k]);
}

void BackingListener::tune() noexcept
{
    // The five strongest peaks of the frame, each with the distance of its frequency from the nearest semitone.
    struct Peak { double strength = 0.0, cents = 0.0; };
    std::array<Peak, 5> peaks {};
    const int lo = (int) (100.0 * kSize / rate), hi = std::min (kSize / 2 - 2, (int) (2100.0 * kSize / rate));
    for (int k = lo; k < hi; ++k)
    {
        const double p = power[(std::size_t) k];
        if (! (p > power[(std::size_t) k - 1] && p >= power[(std::size_t) k + 1]) || p <= peaks.back().strength)
            continue;
        const double a = std::log (power[(std::size_t) k - 1] + 1.0e-30), b = std::log (p + 1.0e-30), c = std::log (power[(std::size_t) k + 1] + 1.0e-30);
        const double den = a - 2.0 * b + c, x = k + (den < -1.0e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0);
        const double cents = 1200.0 * std::log2 (x * rate / kSize / 440.0);
        peaks.back() = { p, cents - 100.0 * std::nearbyint (cents / 100.0) };
        std::sort (peaks.begin(), peaks.end(), [] (const Peak& u, const Peak& v) { return u.strength > v.strength; });
    }
    const double forget = std::exp (-kHop / rate / kTuningMemory);
    double sum = 0.0;
    std::array<double, 20> ln {};
    for (std::size_t t = 0; t < tunings.size(); ++t)
    {
        const double at = -50.0 + 5.0 * (double) t;
        ln[t] = forget * std::log (tunings[t] + 1.0e-12);
        for (const auto& p : peaks)
        {
            if (p.strength <= 0.0)
                continue;
            double d = p.cents - at;
            d -= 100.0 * std::nearbyint (d / 100.0);
            ln[t] += kTuningTrust * std::log (0.6 * std::exp (-0.5 * d * d / (kTuningSpread * kTuningSpread)) / (kTuningSpread * 2.5066) + 0.4 / 100.0);
        }
    }
    const double top = *std::max_element (ln.begin(), ln.end());
    for (std::size_t t = 0; t < tunings.size(); ++t)
        sum += tunings[t] = std::exp (ln[t] - top);
    std::complex<double> mean = 0.0;
    for (std::size_t t = 0; t < tunings.size(); ++t)
    {
        tunings[t] /= sum;
        mean += tunings[t] * std::polar (1.0, kTwoPi * (-50.0 + 5.0 * (double) t) / 100.0);
    }
    newest.tuningCents = std::arg (mean) * 100.0 / kTwoPi;
    tunedFrames = std::min (tunedFrames + 1, kTuningFrames);
    newest.tuningSure = std::abs (mean) * tunedFrames / kTuningFrames;
}

void BackingListener::finish() noexcept
{
    newest.time = (double) hopEnd - centreDelay;
    newest.chroma.fill (0.0f);
    newest.bass.fill (0.0f);
    ready = true;
    double all = 0.0;
    for (std::size_t k = 4; k < power.size(); ++k)
        all += power[k];
    newest.sounding = all / ((double) kSize * kSize) > kSilence;
    if (! newest.sounding)
        return;
    tune();

    for (int b = 0; b < kBins; ++b)
    {
        const auto& p = picks[(std::size_t) b];
        lines[(std::size_t) b] = std::sqrt (p.a * power[(std::size_t) p.bin] + p.b * power[(std::size_t) p.bin + 1]);
    }
    // What stands out of the octave around it.
    constexpr int half = 6 * kPer;
    for (int b = 0; b < kBins; ++b)
    {
        double w = 0.0, m = 0.0, v = 0.0;
        for (int j = std::max (0, b - half); j <= std::min (kBins - 1, b + half); ++j)
        {
            const double h = 0.54 + 0.46 * std::cos (kPi * (j - b) / (half + 1));
            w += h;
            m += h * lines[(std::size_t) j];
            v += h * lines[(std::size_t) j] * lines[(std::size_t) j];
        }
        m /= w;
        v = std::max (0.0, v / w - m * m);
        standing[(std::size_t) b] = std::max (0.0, (lines[(std::size_t) b] - m) / std::sqrt (v + 1.0e-20));
    }
    const double shift = newest.tuningSure > 0.0 ? newest.tuningCents * kPer / 100.0 : 0.0;
    std::array<double, 12> high {}, low {};
    for (int n = 1; n + 1 < kNotes; ++n)
    {
        double s = 0.0;
        for (int d = -1; d <= 1; ++d) // the semitone: its middle bin and half of those beside it
        {
            const double x = std::clamp (n * kPer + d + shift, 0.0, kBins - 1.001);
            const int i = (int) x;
            s += (d == 0 ? 1.0 : 0.5) * (standing[(std::size_t) i] + (x - i) * (standing[(std::size_t) i + 1] - standing[(std::size_t) i]));
        }
        const int midi = kFirst + n;
        if (midi >= 48)
            high[(std::size_t) (midi % 12)] += s;
        if (midi <= 60)
            low[(std::size_t) (midi % 12)] += s;
    }
    const auto unit = [] (const std::array<double, 12>& from, std::array<float, 12>& to) {
        const double top = *std::max_element (from.begin(), from.end());
        for (std::size_t k = 0; k < 12; ++k)
            to[k] = top > 0.0 ? (float) (from[k] / top) : 0.0f;
    };
    unit (high, newest.chroma);
    unit (low, newest.bass);
}
} // namespace zygote::tune
