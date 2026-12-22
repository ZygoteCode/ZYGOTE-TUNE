#include "DSP/Resynthesis/HarmonyVoices.h"

#include "DSP/Core/MathUtils.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
void HarmonyVoices::prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples, bool isLive,
                             bool shortSplices, const LiveFormants& formants)
{
    live = isLive;
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, PsolaShifter::kMaxChannels);
    latency = latencySamples;
    liveFormants = formants;
    if (engines == nullptr)
        engines = std::make_unique<Engines>();
    for (int v = 0; v < kVoices; ++v)
    {
        if (live)
        {
            engines->live[(std::size_t) v].prepare (fs, channels, minHz, maxHz, shortSplices);
            engines->formant[(std::size_t) v].prepareLive (fs, channels, formants);
        }
        else
        {
            engines->psola[(std::size_t) v].prepare (fs, channels, minHz, maxHz, latencySamples);
        }
    }
    reset();
}

void HarmonyVoices::resetVoice (int v) noexcept
{
    running[(std::size_t) v] = false;
    if (engines == nullptr)
        return;
    if (live)
    {
        engines->live[(std::size_t) v].reset();
        engines->formant[(std::size_t) v].reset();
    }
    else
    {
        engines->psola[(std::size_t) v].reset();
    }
    running[(std::size_t) v] = false;
}

void HarmonyVoices::reset() noexcept
{
    noise = 0x1234567u; // the drift starts from the same place after every reset: the same output for the same input
    for (int v = 0; v < kVoices; ++v)
    {
        resetVoice (v);
        tracks[(std::size_t) v].reset ({ 0.0, 1.0, 0.0 });
        drift[(std::size_t) v] = lastShift[(std::size_t) v] = 0.0;
    }
}

bool HarmonyVoices::active() const noexcept
{
    for (const auto& v : settings.voices)
        if (v.interval > 0 && v.interval < (int) kHarmonyIntervals.size() && v.gain > 0.0)
            return true;
    return false;
}

int HarmonyVoices::intervalSemitones (int index, int note, int keyRoot, std::uint16_t scaleMask) noexcept
{
    const auto& iv = kHarmonyIntervals[(std::size_t) std::clamp (index, 0, (int) kHarmonyIntervals.size() - 1)];
    const std::uint16_t mask = scaleMask & 0xFFF;
    if (iv.fixed || mask == 0xFFF || mask == 0 || iv.steps == 0)
        return iv.semitones;
    // Count degrees of the key from the lead's note (a note outside the key starts from where it is).
    auto inKey = [&] (int n) { return ((mask >> ((((n - keyRoot) % 12) + 12) % 12)) & 1u) != 0; };
    const int dir = iv.steps > 0 ? 1 : -1;
    int n = note;
    for (int s = 0; s < std::abs (iv.steps); ++s)
    {
        int guard = 0;
        do
        {
            n += dir;
        } while (! inKey (n) && ++guard < 12);
    }
    return n - note;
}

void HarmonyVoices::plan (long long time, bool voiced, double leadShiftCents, double gridTargetCents, double offsetCents,
                          double formantRatio, double wet, int keyRoot, std::uint16_t scaleMask, const PitchWarp& warp) noexcept
{
    const double human = clamp01 (settings.humanize);
    for (int v = 0; v < kVoices; ++v)
    {
        const auto& voice = settings.voices[(std::size_t) v];
        // A slow wander of a few cents (one-pole smoothed noise, ~0.5 Hz at 400 frames per second) and a constant detune.
        noise = noise * 1664525u + 1013904223u;
        const double r = ((double) (noise >> 8) / 16777216.0) * 2.0 - 1.0;
        drift[(std::size_t) v] += 0.008 * (r * 6.0 * human - drift[(std::size_t) v]);
        if (! voiced || voice.interval <= 0)
        {
            tracks[(std::size_t) v].push ((double) time, { lastShift[(std::size_t) v], formantRatio, voice.interval > 0 && voiced ? wet : 0.0 });
            continue;
        }
        const int note = (int) std::lround ((gridTargetCents - offsetCents) / 100.0);
        const double step = 100.0 * intervalSemitones (voice.interval, note, keyRoot, scaleMask);
        double interval = step;
        if (warp.isActive()) // the interval in the tuning: from the lead's tuned note to the harmony's tuned note
            interval = warp.fromGrid (gridTargetCents + step) - warp.fromGrid (gridTargetCents);
        const double detune = human * (v == 0 ? 4.0 : -5.0);
        lastShift[(std::size_t) v] = leadShiftCents + interval + detune + drift[(std::size_t) v];
        tracks[(std::size_t) v].push ((double) time, { lastShift[(std::size_t) v], formantRatio, wet });
    }
}

void HarmonyVoices::process (const double* input, double monoAc, int numChannels, const F0Track& f0, long long sampleIndex,
                             double* out) noexcept
{
    const int C = std::min (numChannels, channels);
    if (engines == nullptr)
        return;
    for (int v = 0; v < kVoices; ++v)
    {
        const auto& voice = settings.voices[(std::size_t) v];
        if (voice.interval <= 0 || voice.gain <= 0.0)
        {
            if (running[(std::size_t) v])
                resetVoice (v); // off: no work, and a clean start when it comes back
            continue;
        }
        running[(std::size_t) v] = true;
        double y[PsolaShifter::kMaxChannels] {};
        double wet = 0.0;
        if (live)
        {
            const auto& sh = tracks[(std::size_t) v].latest();
            const auto& f = f0.latest();
            const bool voiced = f[0] > 0.0 && f[1] >= 0.5;
            const double shift = std::clamp (sh[0], -2400.0, 2400.0), ratio = centsToRatio (shift);
            auto& filter = engines->formant[(std::size_t) v];
            filter.pushInput (monoAc);
            engines->live[(std::size_t) v].process (input, y, ratio * filter.pitchTrim(), voiced ? fs / f[0] : 0.0, voiced);
            // As for the lead: the resampling moved the formants with the pitch, the filter puts them back.
            const double kept = clamp01 (settings.formantPreserve) * shift;
            const double small = 1.0 - smoothstep (std::abs (kept), liveFormants.fromCents, liveFormants.fullCents);
            filter.processLive (y, C, sh[1] * centsToRatio (small * kept), ratio, voiced ? f[0] : 0.0);
            wet = sh[2];
        }
        else
        {
            engines->psola[(std::size_t) v].process (input, monoAc, y, f0, tracks[(std::size_t) v]);
            wet = tracks[(std::size_t) v].at ((double) (sampleIndex - latency))[2];
        }
        double mono = 0.0;
        for (int c = 0; c < C; ++c)
            mono += y[c];
        mono *= clamp01 (wet) * voice.gain / C;
        if (numChannels >= 2)
        {
            const double theta = (std::clamp (voice.pan, -1.0, 1.0) + 1.0) * 0.25 * kPi; // constant power, unity in the middle
            out[0] += mono * std::cos (theta) * 1.4142135623730951;
            out[1] += mono * std::sin (theta) * 1.4142135623730951;
        }
        else
        {
            out[0] += mono;
        }
    }
}

} // namespace zygote::tune
