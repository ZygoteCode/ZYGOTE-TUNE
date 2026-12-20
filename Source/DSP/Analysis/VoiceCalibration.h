#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/Formants/FormantAnalyzer.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"

#include <array>

namespace zygote::tune
{
/** Result of a voice calibration (docs/MATHEMATICAL_MODEL.md section 9). */
struct CalibrationResult
{
    bool running = false, complete = false;
    double progress = 0.0;            // 0..1 of the voiced time requested
    double lowHz = 0.0, typicalHz = 0.0, highHz = 0.0;   // 5th, 50th, 95th percentile of the F0
    double suggestedMinHz = 0.0, suggestedMaxHz = 0.0;   // search range with safety margins
    double intonationCents = 0.0;     // median |centre - nearest note| (how in tune the singer is)
    double vibratoRateHz = 0.0, vibratoDepthCents = 0.0, vibratoShare = 0.0; // typical vibrato and time share
    double brightnessDb = 0.0;        // envelope level above 2 kHz minus below 1 kHz
    double f1Hz = 0.0, f2Hz = 0.0;    // mean formant estimates (confidence-weighted)
    double voicedSeconds = 0.0;
};

/** Accumulates the statistics of a voice calibration from the engine's own analysis: planned
    frames (confident voiced frames only) and formant snapshots. Fixed-size histogram of the F0 in
    10-cent bins (MIDI 20-100), no allocation, deterministic. */
class VoiceCalibration
{
public:
    void start (double voicedSecondsWanted) noexcept
    {
        *this = VoiceCalibration {};
        wanted = std::max (1.0, voicedSecondsWanted);
        result.running = true;
    }

    void stop() noexcept { result.running = false; }

    void addFrame (const CorrectionFrame& f, double hopSeconds) noexcept
    {
        if (! result.running || ! f.voiced || f.confidence < 0.6)
            return;
        const int bin = std::clamp ((int) std::lround ((f.inputCents - kLowCents) / 10.0), 0, kBins - 1);
        pitchHist[(std::size_t) bin] += 1.0;
        const double dev = std::abs (f.centreCents - 100.0 * std::round (f.centreCents / 100.0));
        devHist[(std::size_t) std::clamp ((int) dev, 0, 50)] += 1.0;
        if (f.vibrato)
        {
            vibFrames += 1.0;
            vibRateSum += f.vibratoRateHz;
            vibDepthSum += f.vibratoDepthCents;
        }
        frames += 1.0;
        result.voicedSeconds += hopSeconds;
        result.progress = clamp01 (result.voicedSeconds / wanted);
        if (result.voicedSeconds >= wanted)
            finish();
    }

    void addFormants (const FormantSnapshot& s) noexcept
    {
        if (! result.running || ! s.valid || s.confidence < 0.5)
            return;
        double lo = 0.0, hi = 0.0;
        int nl = 0, nh = 0;
        for (int i = 0; i < FormantSnapshot::kBins; ++i)
        {
            const double hz = FormantSnapshot::binHz (i);
            if (hz < 1000.0)
            {
                lo += s.inputDb[(std::size_t) i];
                ++nl;
            }
            else if (hz > 2000.0)
            {
                hi += s.inputDb[(std::size_t) i];
                ++nh;
            }
        }
        brightSum += s.confidence * (hi / std::max (1, nh) - lo / std::max (1, nl));
        if (s.inputHz[0] > 0.0f && s.inputHz[1] > 0.0f)
        {
            f1Sum += s.confidence * s.inputHz[0];
            f2Sum += s.confidence * s.inputHz[1];
            formantWeight += s.confidence;
        }
        brightWeight += s.confidence;
    }

    [[nodiscard]] const CalibrationResult& get() const noexcept { return result; }

private:
    static constexpr int kBins = 801;          // 10-cent bins from MIDI 20 to MIDI 100
    static constexpr double kLowCents = 2000.0;

    double percentileCents (double q) const noexcept
    {
        double total = 0.0;
        for (double v : pitchHist)
            total += v;
        double acc = 0.0;
        for (int i = 0; i < kBins; ++i)
        {
            acc += pitchHist[(std::size_t) i];
            if (acc >= q * total)
                return kLowCents + 10.0 * i;
        }
        return kLowCents + 10.0 * (kBins - 1);
    }

    void finish() noexcept
    {
        result.running = false;
        result.complete = true;
        const double lo = percentileCents (0.05), mid = percentileCents (0.5), hi = percentileCents (0.95);
        result.lowHz = centsToHz (lo);
        result.typicalHz = centsToHz (mid);
        result.highHz = centsToHz (hi);
        // Search range: 5 semitones below the 5th percentile, 7 above the 95th (room for scoops,
        // falls, ad-libs), limited to the engine's range.
        result.suggestedMinHz = std::clamp (centsToHz (lo - 500.0), 40.0, 1000.0);
        result.suggestedMaxHz = std::clamp (centsToHz (hi + 700.0), result.suggestedMinHz * 2.0, 2500.0);
        double total = 0.0;
        for (double v : devHist)
            total += v;
        double acc = 0.0;
        for (int i = 0; i <= 50; ++i)
        {
            acc += devHist[(std::size_t) i];
            if (acc >= 0.5 * total)
            {
                result.intonationCents = i + 0.5;
                break;
            }
        }
        result.vibratoShare = frames > 0.0 ? vibFrames / frames : 0.0;
        result.vibratoRateHz = vibFrames > 0.0 ? vibRateSum / vibFrames : 0.0;
        result.vibratoDepthCents = vibFrames > 0.0 ? vibDepthSum / vibFrames : 0.0;
        result.brightnessDb = brightWeight > 0.0 ? brightSum / brightWeight : 0.0;
        result.f1Hz = formantWeight > 0.0 ? f1Sum / formantWeight : 0.0;
        result.f2Hz = formantWeight > 0.0 ? f2Sum / formantWeight : 0.0;
    }

    CalibrationResult result;
    double wanted = 8.0;
    std::array<double, kBins> pitchHist {};
    std::array<double, 51> devHist {};
    double frames = 0.0, vibFrames = 0.0, vibRateSum = 0.0, vibDepthSum = 0.0;
    double brightSum = 0.0, brightWeight = 0.0, f1Sum = 0.0, f2Sum = 0.0, formantWeight = 0.0;
};

} // namespace zygote::tune
