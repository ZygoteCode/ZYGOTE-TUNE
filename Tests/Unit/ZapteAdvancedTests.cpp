#include "DSP/HarmonicContext/Scales.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <functional>
#include <vector>

using namespace zygote::tune;

namespace
{
constexpr double kFs = 48000.0;
constexpr double kHop = 0.0025;

std::vector<CorrectionFrame> run (const CorrectionSettings& s, int lookahead, double seconds, const std::function<double (double)>& centsAt,
                                  const std::function<bool (double)>& voicedAt = [] (double) { return true; },
                                  const std::bitset<128>& held = {}, double velocity = 1.0)
{
    CorrectionPlanner p;
    p.prepare (kFs, kHop, lookahead);
    p.setSettings (s);
    p.setHeldNotes (held);
    p.setHeldVelocity (velocity);
    std::vector<CorrectionFrame> out;
    for (int k = 0; k < (int) std::lround (seconds / kHop); ++k)
    {
        const double t = k * kHop;
        PitchFrame f;
        f.centreSample = (long long) std::llround (t * kFs);
        f.voiced = voicedAt (t);
        f.cents = centsAt (t);
        f.f0Hz = f.voiced ? centsToHz (f.cents) : 0.0;
        f.confidence = f.voiced ? 0.9 : 0.0;
        f.voicing = f.voiced ? 0.95 : 0.0;
        CorrectionFrame c;
        if (p.push (f, c))
            out.push_back (c);
    }
    return out;
}

double valueAt (const std::vector<CorrectionFrame>& v, double t, double CorrectionFrame::*field)
{
    const long long s = (long long) std::llround (t * kFs);
    for (const auto& f : v)
        if (f.time >= s)
            return f.*field;
    return v.back().*field;
}

std::pair<double, double> span (const std::vector<CorrectionFrame>& v, double t0, double t1)
{
    double lo = 1.0e9, hi = -1.0e9;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        if (t >= t0 && t <= t1 && f.voiced)
        {
            lo = std::min (lo, f.outputCents);
            hi = std::max (hi, f.outputCents);
        }
    }
    return { lo, hi };
}

double zeroCrossingRate (const std::vector<CorrectionFrame>& v, double t0, double t1, double centre)
{
    int crossings = 0;
    double prev = 0.0;
    bool first = true;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        if (t < t0 || t > t1 || ! f.voiced)
            continue;
        const double d = f.outputCents - centre;
        if (! first && ((d > 0.0) != (prev > 0.0)))
            ++crossings;
        prev = d;
        first = false;
    }
    return crossings / (2.0 * (t1 - t0));
}

auto vibrato (double centre, double rate, double extent)
{
    return [=] (double t) { return centre + extent * std::sin (kTwoPi * rate * t); };
}
} // namespace

TEST_CASE ("Classic strategy couples speed and vibrato; Decoupled keeps the vibrato at retune 0", "[zapte][strategy]")
{
    CorrectionSettings s;
    s.retuneMs = 0.0;
    s.stabilizer = 1.0; // classic tuners flutter on wide vibrato without a stabiliser
    s.strategy = Strategy::Classic;
    const auto classic = run (s, 40, 2.0, vibrato (5730.0, 5.5, 80.0));
    const auto [cLo, cHi] = span (classic, 0.8, 1.9);
    CHECK (cHi - cLo < 5.0);              // pulled flat onto A3
    CHECK (std::abs (0.5 * (cLo + cHi) - 5700.0) < 3.0);

    s.strategy = Strategy::Decoupled;
    const auto decoupled = run (s, 40, 2.0, vibrato (5730.0, 5.5, 80.0));
    const auto [dLo, dHi] = span (decoupled, 0.8, 1.9);
    CHECK (dHi - dLo > 120.0);            // vibrato (+-80 cents) kept
}

TEST_CASE ("Melismas are corrected note by note while glides keep the singer's portamento", "[zapte][melisma]")
{
    CorrectionSettings s; // Natural transitions, chromatic, retune 20 ms
    s.stabilizer = 0.3;
    // Run of 110 ms notes, each sung 30 cents sharp, with 15 ms slides between them.
    const int notes[] = { 60, 62, 64, 65, 67, 65, 64, 62, 60, 62, 64, 65 };
    auto runPitch = [&] (double t) {
        const int k = std::min ((int) (t / 0.11), 11);
        const double into = t - k * 0.11;
        const double from = 100.0 * notes[std::max (0, k - 1)] + 30.0, to = 100.0 * notes[k] + 30.0;
        return into < 0.015 && k > 0 ? from + (to - from) * into / 0.015 : to;
    };
    const auto v = run (s, 8, 1.32, runPitch);
    // Inside the plateaus of the later notes the output must be on the notes (within 8 cents).
    int checked = 0, onNote = 0;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        const int k = std::min ((int) (t / 0.11), 11);
        const double into = t - k * 0.11;
        if (k >= 4 && into > 0.06 && into < 0.1 && f.voiced)
        {
            ++checked;
            if (std::abs (f.outputCents - 100.0 * notes[k]) < 8.0)
                ++onNote;
        }
    }
    REQUIRE (checked > 20);
    CHECK (onNote >= (int) (0.9 * checked));
    CHECK (std::any_of (v.begin(), v.end(), [] (const CorrectionFrame& f) { return f.melisma; }));

    // A glide of 90 ms between two long notes stays a glide in the Natural style when the lookahead shows where
    // it leads: same middle, but it leaves the first note and lands on the second one cleanly, and in tune.
    auto glide = [] (double t) { return t < 0.6 ? 5730.0 : (t < 0.69 ? 5730.0 + 300.0 * (t - 0.6) / 0.09 : 6030.0); };
    const auto g = run (s, 40, 1.6, glide);
    auto out = [&] (const std::vector<CorrectionFrame>& f, double t) { return valueAt (f, t, &CorrectionFrame::outputCents); };
    CHECK (std::abs (out (g, 0.645) - 5850.0) < 40.0); // half-way when the singer is
    CHECK (std::abs (out (g, 0.612) - 5700.0) < 15.0); // still on the first note
    CHECK (std::abs (out (g, 0.685) - 6000.0) < 15.0); // already on the second one
    double steepest = 0.0, back = 0.0;
    for (double t = 0.59; t < 0.71; t += kHop)
    {
        steepest = std::max (steepest, out (g, t + kHop) - out (g, t));
        back = std::min (back, out (g, t + kHop) - out (g, t));
    }
    CHECK (steepest < 30.0); // no jump: at most a little over three times as fast as it was sung
    CHECK (back > -3.0);
    CHECK (std::abs (out (g, 1.1) - 6000.0) < 3.0);

    // A slur of 300 ms over a third is not a portamento: it moves from note to note.
    auto slur = [] (double t) { return t < 0.6 ? 5730.0 : (t < 0.9 ? 5730.0 + 400.0 * (t - 0.6) / 0.3 : 6130.0); };
    const auto h = run (s, 40, 1.6, slur);
    int resting = 0, frames = 0;
    for (double t = 0.6; t < 0.9; t += kHop)
    {
        const double y = out (h, t);
        resting += std::abs (y - 100.0 * std::round (y / 100.0)) < 15.0;
        ++frames;
    }
    CHECK (resting > (int) (0.7 * frames));
    CHECK (std::abs (out (h, 1.1) - 6100.0) < 3.0);
}

TEST_CASE ("With lookahead the onset target comes from the stable part, so scoops are corrected", "[zapte][onset]")
{
    // Note starting 150 cents low and scooping up over 60 ms to A3 + 20 cents.
    auto scoop = [] (double t) { return t < 0.3 ? 0.0 : (t < 0.36 ? 5570.0 + 150.0 * (t - 0.3) / 0.06 : 5720.0); };
    auto voiced = [] (double t) { return t >= 0.3; };
    CorrectionSettings s;
    s.retuneMs = 0.0;
    const auto v = run (s, 40, 1.0, scoop, voiced);
    CHECK (std::abs (valueAt (v, 0.302, &CorrectionFrame::targetCents) - 5700.0) < 1.0); // target A3 from the first frame
    CHECK (std::abs (valueAt (v, 0.32, &CorrectionFrame::outputCents) - 5700.0) < 2.0);  // scoop removed

    const auto causal = run (s, 0, 1.0, scoop, voiced);
    CHECK (std::abs (valueAt (causal, 0.302, &CorrectionFrame::targetCents) - 5600.0) < 1.0); // without lookahead the scoop picks G#3
}

TEST_CASE ("Hold Note freezes the target", "[zapte][hold]")
{
    CorrectionSettings s;
    s.holdNote = true;
    const auto v = run (s, 0, 1.0, [] (double t) { return t < 0.5 ? 5710.0 : 5810.0; });
    CHECK (std::abs (valueAt (v, 0.9, &CorrectionFrame::targetCents) - 5700.0) < 1.0);
    CHECK (std::all_of (v.begin(), v.end(), [] (const CorrectionFrame& f) { return f.held; }));
}

TEST_CASE ("Dynamic Flex widens the zone for passing notes and keeps tonic triad notes tight", "[zapte][flex]")
{
    CorrectionSettings s;
    s.keyRoot = 0;
    s.scaleMask = kScales[1].mask; // C major
    s.dynamicFlex = 1.0;
    s.flexKneeCents = 0.0;
    const auto passing = run (s, 0, 0.8, [] (double) { return 6208.0; }); // D4 + 8 cents (degree 2)
    CHECK (std::abs (valueAt (passing, 0.6, &CorrectionFrame::outputCents) - 6208.0) < 0.5);
    const auto tonic = run (s, 0, 0.8, [] (double) { return 6008.0; });   // C4 + 8 cents (tonic)
    CHECK (std::abs (valueAt (tonic, 0.6, &CorrectionFrame::outputCents) - 6000.8) < 1.0); // only the confidence term (0.8 ct) left
}

TEST_CASE ("Long Note Response slows the correction of sustained notes only", "[zapte][duration]")
{
    // A sustained note that jumps 30 cents inside the same target at t = 1.0 s.
    auto pitch = [] (double t) { return t < 1.0 ? 5700.0 : 5730.0; };
    CorrectionSettings s;
    s.stabilizer = 1.0;
    s.retuneMs = 20.0;
    s.transition = TransitionStyle::Quantize; // isolate the duration logic from the glide protection
    const auto fast = run (s, 0, 1.4, pitch);
    s.longNoteResponse = 1.0;
    const auto slow = run (s, 0, 1.4, pitch);
    const double errFast = std::abs (valueAt (fast, 1.08, &CorrectionFrame::outputCents) - 5700.0);
    const double errSlow = std::abs (valueAt (slow, 1.08, &CorrectionFrame::outputCents) - 5700.0);
    CHECK (errFast < 3.0);
    CHECK (errSlow > 8.0);
}

TEST_CASE ("The natural vibrato can be resynthesised at a scaled rate", "[zapte][vibrato]")
{
    CorrectionSettings s;
    s.vibratoRateScale = 2.0;
    const auto v = run (s, 40, 2.5, vibrato (5700.0, 5.0, 60.0));
    const double rate = zeroCrossingRate (v, 1.2, 2.3, 5700.0);
    INFO ("output vibrato rate " << rate << " Hz");
    CHECK (std::abs (rate - 10.0) < 1.5);
}

TEST_CASE ("Chord tones attract ambiguous pitches", "[zapte][chords]")
{
    CorrectionSettings s; // chromatic
    s.chordMode = ChordMode::Manual;
    s.chordRoot = 0;
    s.chordType = 0; // C major: C E G
    s.chordGravity = 1.0;
    const auto v = run (s, 0, 0.8, [] (double) { return 6340.0; }); // nearer D#4, but E4 is a chord tone
    CHECK (std::abs (valueAt (v, 0.6, &CorrectionFrame::targetCents) - 6400.0) < 1.0);
    s.chordGravity = 0.0;
    const auto w = run (s, 0, 0.8, [] (double) { return 6340.0; });
    CHECK (std::abs (valueAt (w, 0.6, &CorrectionFrame::targetCents) - 6300.0) < 1.0);
}

TEST_CASE ("MIDI velocity can scale the correction strength", "[zapte][midi]")
{
    CorrectionSettings s;
    s.midiMode = MidiMode::TargetOctave;
    s.midiVelocity = true;
    std::bitset<128> held;
    held.set (57); // A3
    const auto v = run (s, 0, 0.8, [] (double) { return 5740.0; }, [] (double) { return true; }, held, 0.5);
    CHECK (std::abs (valueAt (v, 0.6, &CorrectionFrame::outputCents) - 5720.0) < 1.0); // half way
}

TEST_CASE ("Transition humanisation adds a natural overshoot to quantised note changes", "[zapte][humanize]")
{
    CorrectionSettings s;
    s.retuneMs = 0.0;
    s.transition = TransitionStyle::Quantize;
    s.stabilizer = 0.0;
    s.humanize = 1.0;
    s.transitionHumanize = 1.0;
    s.pitchVariation = 0.0;
    const auto v = run (s, 0, 1.2, [] (double t) { return t < 0.5 ? 5700.0 : 5900.0; });
    double peak = 0.0;
    double peakTime = 0.0;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        if (t > 0.5 && t < 0.9 && f.outputCents - 5900.0 > peak)
        {
            peak = f.outputCents - 5900.0;
            peakTime = t;
        }
    }
    INFO ("overshoot " << peak << " cents at " << peakTime << " s");
    CHECK (std::abs (peak - 26.0) < 4.0);              // 13 % of 200 cents
    CHECK (std::abs (peakTime - 0.5 - 0.107) < 0.03);  // ~107 ms after the change
}

TEST_CASE ("Tempo-synced artificial vibrato uses the host-derived rate", "[zapte][vibrato]")
{
    CorrectionSettings s;
    s.vibratoDepthCents = 50.0;
    s.vibratoRateSyncHz = 4.0;
    s.vibratoDelayMs = 0.0;
    s.vibratoAttackMs = 1.0;
    s.vibratoAmount = 0.0;
    s.microAmount = 0.0;
    const auto v = run (s, 0, 2.0, [] (double) { return 5700.0; });
    CHECK (std::abs (zeroCrossingRate (v, 0.5, 1.9, 5700.0) - 4.0) < 0.4);
}

TEST_CASE ("Note drift and stability are measured", "[zapte][analysis]")
{
    CorrectionSettings s;
    s.stabilizer = 1.0;
    const auto v = run (s, 0, 1.5, [] (double t) { return 5700.0 + 20.0 * t; }); // 20 cents/s drift
    CHECK (std::abs (valueAt (v, 1.4, &CorrectionFrame::driftCentsPerSecond) - 20.0) < 2.0);
    CHECK (valueAt (v, 1.4, &CorrectionFrame::stabilityCents) < 2.0);
}
