#include "DSP/PitchCorrection/CorrectionPlanner.h"

#include "DSP/HarmonicContext/Scales.h"

#include <algorithm>

namespace zygote::tune
{
namespace
{
    constexpr double kOnsetMs = 40.0;
    constexpr double kReleaseMs = 80.0;
    constexpr double kShortNoteMs = 150.0;
    constexpr double kLn10 = 2.30258509299404568402;
    constexpr double kNinetyPercentSmooth = 3.88972; // t/tau where 1-(1+t/tau)e^{-t/tau} = 0.9

    double shapeValue (VibratoShape shape, double phase) noexcept
    {
        switch (shape)
        {
            case VibratoShape::Triangle: return 2.0 / kPi * std::asin (std::sin (phase));
            case VibratoShape::Square:   return std::tanh (4.0 * std::sin (phase)) / std::tanh (4.0);
            case VibratoShape::Sine:
            case VibratoShape::Count:    break;
        }
        return std::sin (phase);
    }
} // namespace

void CorrectionPlanner::prepare (double sampleRate, double hopSeconds, int lookaheadFrames) noexcept
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    hop = std::clamp (hopSeconds, 0.0005, 0.02);
    frameRate = 1.0 / hop;
    lookahead = std::clamp (lookaheadFrames, 0, kMaxLookahead);

    // Calibrate the humanisation band-pass so that its output has unit RMS at this frame rate.
    std::uint64_t state = 0x2545F4914F6CDD1Dull;
    double a = 0.0, b = 0.0, sumSq = 0.0;
    const double a1 = std::exp (-hop * kTwoPi * 20.0), a2 = std::exp (-hop * kTwoPi * 10.0);
    const int n = 20000;
    for (int k = 0; k < n; ++k)
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        const double x = ((double) (state >> 11) / 9007199254740992.0) * 2.0 - 1.0;
        a = x + a1 * (a - x);
        b = a + a2 * (b - a);
        if (k >= 1000)
            sumSq += (a - b) * (a - b);
    }
    humanGain = 1.0 / std::sqrt (std::max (sumSq / (n - 1000), 1.0e-12));
    reset();
}

void CorrectionPlanner::reset() noexcept
{
    for (auto& s : ring)
        s = Slot {};
    newest = -1;
    wasVoiced = false;
    runStart = noteStart = 0;
    noteIndex = 0;
    target = candidate = 0.0;
    candidateFrames = 0;
    delta = delta2 = linearSlope = 0.0;
    prevShift = wet = 0.0;
    transitionFrom = 0.0;
    transitionStart = -1;
    vibratoOn = false;
    vibratoRate = 5.5;
    vibratoDepth = 0.0;
    vibPhase = vibRateJitter = vibDepthJitter = 0.0;
    noiseState = 0x5DEECE66Dull;
    humanA = humanB = 0.0;
    keyDetector.reset();
    lastKeyNote = -1;
}

double CorrectionPlanner::nextNoise() noexcept
{
    noiseState = noiseState * 6364136223846793005ull + 1442695040888963407ull;
    return ((double) (noiseState >> 11) / 9007199254740992.0) * 2.0 - 1.0;
}

bool CorrectionPlanner::voicedAt (long long i) const noexcept
{
    if (i < 0 || i > newest || i <= newest - kCapacity)
        return false;
    const auto& s = slot (i);
    return s.valid && s.in.voiced && s.in.f0Hz > 0.0;
}

std::uint16_t CorrectionPlanner::allowedMask() const noexcept
{
    if (settings.midiMode == MidiMode::Scale && held.any())
    {
        std::uint16_t m = 0;
        for (int n = 0; n < 128; ++n)
            if (held.test ((std::size_t) n))
                m = (std::uint16_t) (m | (1u << (n % 12)));
        return m;
    }
    const std::uint16_t m = absoluteMask (settings.scaleMask, settings.keyRoot);
    return m != 0 ? m : (std::uint16_t) 0xFFF;
}

double CorrectionPlanner::nearestAllowed (double cents) const noexcept
{
    const double offset = 1200.0 * std::log2 (std::clamp (settings.referenceHz, 380.0, 500.0) / 440.0);
    const double x = cents - offset;
    const bool midiTarget = (settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave) && held.any();
    if (midiTarget && settings.midiMode == MidiMode::TargetOctave)
    {
        double best = 1.0e9, bestCents = x;
        for (int n = 0; n < 128; ++n)
            if (held.test ((std::size_t) n) && std::abs (100.0 * n - x) < best)
            {
                best = std::abs (100.0 * n - x);
                bestCents = 100.0 * n;
            }
        return bestCents + offset;
    }
    std::uint16_t mask = allowedMask();
    if (midiTarget)
    {
        mask = 0;
        for (int n = 0; n < 128; ++n)
            if (held.test ((std::size_t) n))
                mask = (std::uint16_t) (mask | (1u << (n % 12)));
    }
    const int n0 = (int) std::lround (x / 100.0);
    double best = 1.0e9, bestCents = 100.0 * n0;
    for (int n = n0 - 7; n <= n0 + 7; ++n)
    {
        const int pc = ((n % 12) + 12) % 12;
        if (! (mask & (1u << pc)))
            continue;
        const double d = std::abs (100.0 * n - x);
        if (d < best)
        {
            best = d;
            bestCents = 100.0 * n;
        }
    }
    return bestCents + offset;
}

double CorrectionPlanner::centreAt (long long i, int halfPeriodFrames) const noexcept
{
    const double limit = vibratoOn ? 2.2 * vibratoDepth + 40.0 : 60.0;
    const int fwd = (int) std::min<long long> (halfPeriodFrames, newest - i);
    return windowMean (i, 2 * halfPeriodFrames - fwd, fwd, limit);
}

double CorrectionPlanner::windowMean (long long i, int back, int fwd, double limit) const noexcept
{
    const double pi = slot (i).in.cents;
    double sum = pi;
    int count = 1;
    for (int k = 1; k <= back; ++k)
    {
        if (! voicedAt (i - k))
            break; // never average across a voicing gap
        const double p = slot (i - k).in.cents;
        if (std::abs (p - pi) < limit)
        {
            sum += p;
            ++count;
        }
    }
    for (int k = 1; k <= fwd; ++k)
    {
        if (! voicedAt (i + k))
            break;
        const double p = slot (i + k).in.cents;
        if (std::abs (p - pi) < limit)
        {
            sum += p;
            ++count;
        }
    }
    return sum / count;
}

double CorrectionPlanner::flex (double error, double tolerance) const noexcept
{
    const double f = std::max (0.0, tolerance);
    const double knee = std::min (std::max (0.0, settings.flexKneeCents), 2.0 * f);
    const double a = std::abs (error);
    double r;
    if (a <= f - 0.5 * knee)
        r = 0.0;
    else if (a >= f + 0.5 * knee)
        r = a - f;
    else
        r = (a - f + 0.5 * knee) * (a - f + 0.5 * knee) / (2.0 * knee);
    return error < 0.0 ? -r : r;
}

double CorrectionPlanner::targetAt (long long j, double fallback) const noexcept
{
    // Provisional target of a future frame for anticipation (stateless nearest allowed note).
    if (! voicedAt (j))
        return fallback;
    const int halfP = vibratoOn ? std::clamp ((int) std::lround (0.5 / vibratoRate * frameRate), 8, 80) : 8;
    return nearestAllowed (centreAt (j, halfP));
}

void CorrectionPlanner::detectVibrato (long long i) noexcept
{
    // Deviation from the stored centres over the last 0.6 s of the current voiced run.
    const int window = std::min<int> ((int) std::lround (0.6 * frameRate), kCapacity - kMaxLookahead - 8);
    double sumSq = 0.0;
    int n = 0, crossings = 0, lastSign = 0;
    long long firstCross = -1, lastCross = -1;
    double halfSum = 0.0, halfSumSq = 0.0;
    int halves = 0;
    long long prevCross = -1;
    for (long long k = std::max<long long> (runStart, i - window); k <= i; ++k)
    {
        if (! voicedAt (k))
            continue;
        // Against the slow (+-125 ms) centre, which does not depend on the vibrato decision itself.
        const double d = slot (k).in.cents - slot (k).slow;
        sumSq += d * d;
        ++n;
        const int sign = d > 4.0 ? 1 : (d < -4.0 ? -1 : 0);
        if (sign != 0 && sign != lastSign)
        {
            if (lastSign != 0)
            {
                ++crossings;
                if (firstCross < 0)
                    firstCross = k;
                if (prevCross >= 0)
                {
                    const double h = (double) (k - prevCross);
                    halfSum += h;
                    halfSumSq += h * h;
                    ++halves;
                }
                prevCross = k;
                lastCross = k;
            }
            lastSign = sign;
        }
    }
    if (n < 16 || crossings < 4 || lastCross <= firstCross)
    {
        if (vibratoOn && (n < 16 || crossings < 2))
            vibratoOn = false;
        vibratoDepth *= 0.9;
        return;
    }
    const double rate = (crossings - 1) / (2.0 * (double) (lastCross - firstCross) * hop);
    const double depth = std::sqrt (2.0 * sumSq / n);
    double regularity = 1.0;
    if (halves >= 2)
    {
        const double mean = halfSum / halves;
        const double var = std::max (0.0, halfSumSq / halves - mean * mean);
        regularity = std::sqrt (var) / std::max (mean, 1.0);
    }
    const bool candidateOn = rate >= 4.0 && rate <= 8.5 && depth >= 15.0 && regularity < 0.4;
    const bool keepOn = rate >= 3.5 && rate <= 9.0 && depth >= 10.0;
    vibratoOn = vibratoOn ? keepOn : candidateOn;
    if (vibratoOn)
    {
        vibratoRate = rate;
        vibratoDepth = depth;
    }
}

bool CorrectionPlanner::push (const PitchFrame& in, CorrectionFrame& out) noexcept
{
    ++newest;
    auto& s = slot (newest);
    s.in = in;
    s.centre = in.cents;
    s.goal = 0.0;
    s.valid = true;
    const long long i = newest - lookahead;
    if (i < 0)
        return false;
    decide (i, out);
    return true;
}

void CorrectionPlanner::decide (long long i, CorrectionFrame& out) noexcept
{
    const auto& f = slot (i).in;
    const double dt = hop;
    const double aFast = std::exp (-dt / 0.005);
    const bool voiced = voicedAt (i);

    out = CorrectionFrame {};
    out.time = f.centreSample;
    out.voiced = voiced;
    out.inputCents = f.cents;
    out.confidence = f.confidence;
    keyDetector.decay (dt);

    const double baseFormant = std::exp2 (std::clamp (settings.formantShiftCents, -2400.0, 2400.0) / 1200.0);
    if (! voiced)
    {
        wasVoiced = false;
        prevShift *= aFast;
        wet *= aFast;
        out.shiftCents = prevShift;
        out.formantRatio = baseFormant;
        out.wet = wet;
        out.phase = NotePhase::Silent;
        out.centreCents = f.cents;
        out.outputCents = f.cents + prevShift;
        return;
    }

    if (! wasVoiced)
    {
        runStart = noteStart = i;
        ++noteIndex;
        target = 0.0;
        candidateFrames = 0;
        delta = delta2 = 0.0;
        transitionStart = -1;
        vibPhase = 0.0;
        vibRateJitter = nextNoise();
        vibDepthJitter = nextNoise();
    }
    wasVoiced = true;

    // 1. centre and expressive deviation -------------------------------------------------------
    const int halfP = vibratoOn ? std::clamp ((int) std::lround (0.5 / vibratoRate * frameRate), 8, 80) : 8;
    const double pc = centreAt (i, halfP);
    slot (i).centre = pc;
    const int slowHalf = (int) std::lround (0.125 * frameRate);
    slot (i).slow = windowMean (i, slowHalf, (int) std::min<long long> (slowHalf, newest - i), 250.0);
    if ((i & 3) == 0)
        detectVibrato (i);
    const double d = f.cents - pc;
    double v = 0.0;
    if (vibratoOn)
    {
        // vibrato band: the deviation smoothed over +-1/24 s (fine fluctuation above ~12 Hz removed)
        const int m = std::max (1, (int) std::lround (frameRate / 24.0));
        const int fwd = (int) std::min<long long> (m, newest - i);
        double sum = 0.0;
        int count = 0;
        for (int k = -m; k <= fwd; ++k)
            if (voicedAt (i + k))
            {
                sum += slot (i + k).in.cents;
                ++count;
            }
        v = (count > 0 ? sum / count : f.cents) - pc;
    }
    const double micro = d - v;

    // 2. target with hysteresis and persistence ----------------------------------------------
    const bool atOnset = (double) (i - runStart) * dt * 1000.0 < kOnsetMs * 0.5;
    const double decisionPitch = atOnset ? f.cents : pc;
    const double cand = nearestAllowed (decisionPitch);
    const double hysteresis = 40.0 * clamp01 (settings.stabilizer);
    const int persist = (int) std::lround (0.060 * clamp01 (settings.stabilizer) * frameRate);
    bool switched = false;
    if (target == 0.0)
    {
        target = cand;
        noteStart = i;
    }
    else if (std::abs (cand - target) > 1.0e-6)
    {
        const double boundary = 0.5 * (target + cand);
        const bool beyond = cand > target ? decisionPitch > boundary + hysteresis : decisionPitch < boundary - hysteresis;
        const bool confident = f.confidence >= 0.5 * settings.confidenceGate;
        if (beyond && confident)
        {
            candidateFrames = (std::abs (cand - candidate) < 1.0e-6) ? candidateFrames + 1 : 1;
            candidate = cand;
            const bool bigJump = std::abs (f.cents - target) > 150.0 + hysteresis;
            if (candidateFrames > persist || (bigJump && candidateFrames >= 2))
            {
                transitionFrom = target;
                target = cand;
                noteStart = i;
                transitionStart = i;
                ++noteIndex;
                candidateFrames = 0;
                switched = true;
                vibRateJitter = nextNoise();
                vibDepthJitter = nextNoise();
            }
        }
        else
        {
            candidateFrames = 0;
        }
    }
    (void) switched;

    // 3. note phase, duration, velocity -------------------------------------------------------
    const double ageMs = (double) (i - noteStart) * dt * 1000.0;
    int remaining = -1; // frames until the voiced run ends, if inside the lookahead
    for (long long k = i + 1; k <= newest; ++k)
        if (! voicedAt (k))
        {
            remaining = (int) (k - i);
            break;
        }
    const double remainingMs = remaining >= 0 ? remaining * dt * 1000.0 : 1.0e9;
    const double thr = std::max (50.0, settings.sustainThresholdMs);
    const double sustainFactor = smoothstep (ageMs, thr, thr + 300.0);
    double centreVelocity = 0.0; // cents/s, vibrato-free
    if (voicedAt (i - 4))
        centreVelocity = (pc - slot (i - 4).centre) / (4.0 * dt);

    NotePhase phase = NotePhase::Body;
    if (ageMs < kOnsetMs)
        phase = NotePhase::Onset;
    else if (remainingMs < kReleaseMs)
        phase = NotePhase::Release;
    else if (ageMs >= thr)
        phase = NotePhase::Sustain;
    const bool gliding = std::abs (centreVelocity) > 300.0;
    if (gliding && phase != NotePhase::Onset)
        phase = NotePhase::Transition;

    // 4. target trajectory and goal -----------------------------------------------------------
    double targetTraj = target;
    bool forced = false;
    if (transitionStart >= 0 && settings.transition != TransitionStyle::Natural)
    {
        const double elapsedMs = (double) (i - transitionStart) * dt * 1000.0;
        if (settings.transition == TransitionStyle::Quantize)
        {
            forced = elapsedMs < 150.0 && std::abs (pc - target) > 30.0;
        }
        else
        {
            const double len = std::max (1.0, settings.transitionMs);
            const double u = elapsedMs / len;
            if (u < 1.0)
            {
                forced = true;
                const double lin = transitionFrom + (target - transitionFrom) * (settings.transition == TransitionStyle::Glide ? smoothstep (u, 0.0, 1.0) : u);
                targetTraj = settings.transition == TransitionStyle::Steps ? nearestAllowed (lin) : lin;
            }
        }
        if (! forced)
            transitionStart = -1;
    }

    double tolerance = settings.flexCents;
    if (remaining >= 0)
    {
        const double totalMs = ageMs + remainingMs;
        tolerance *= 1.0 + smoothstep (kShortNoteMs - totalMs, 0.0, 70.0); // short notes need less precision
    }
    tolerance *= 1.0 - clamp01 (settings.sustainLock) * sustainFactor;

    double strengthNow = clamp01 (settings.strength);
    strengthNow += clamp01 (settings.sustainLock) * sustainFactor * (1.0 - strengthNow);
    const double gate = settings.confidenceGate > 0.0 ? smoothstep (f.confidence, 0.6 * settings.confidenceGate, 1.2 * settings.confidenceGate) : 1.0;
    const double transitionFactor = (settings.transition == TransitionStyle::Natural) ? 1.0 - smoothstep (std::abs (centreVelocity), 300.0, 1200.0) : 1.0;
    const double releaseFactor = 1.0 - clamp01 (settings.releasePreservation) * smoothstep (kReleaseMs - remainingMs, 0.0, kReleaseMs);
    const double error = targetTraj - pc;
    const double goal = forced ? error : strengthNow * flex (error, tolerance) * gate * transitionFactor * releaseFactor;
    slot (i).goal = goal;

    // 5. retune response ------------------------------------------------------------------------
    double r = settings.retuneMs;
    if (r > 0.0)
    {
        if (ageMs < thr)
            r *= 1.0 - clamp01 (settings.shortNoteResponse);
        else
            r *= (1.0 + 8.0 * clamp01 (settings.humanize) * sustainFactor) * (1.0 - 0.9 * clamp01 (settings.sustainLock) * sustainFactor);
    }
    if (forced || r == 0.0)
    {
        delta = delta2 = goal;
    }
    else if (r > 0.0)
    {
        const double rs = r * 1.0e-3;
        switch (settings.retuneCurve)
        {
            case RetuneCurve::Smooth:
            {
                const double a = std::exp (-dt * kNinetyPercentSmooth / rs);
                delta2 = goal + a * (delta2 - goal);
                delta = delta2 + a * (delta - delta2);
                break;
            }
            case RetuneCurve::Linear:
            {
                if (std::abs (goal - lastGoalTarget) > 25.0 || linearSlope <= 0.0)
                    linearSlope = std::max (std::abs (goal - delta) / rs, 50.0);
                lastGoalTarget = goal;
                const double step = linearSlope * dt;
                delta = std::abs (goal - delta) <= step ? goal : delta + (goal > delta ? step : -step);
                delta2 = delta;
                break;
            }
            case RetuneCurve::Exponential:
            case RetuneCurve::Count:
            default:
            {
                const double a = std::exp (-dt * kLn10 / rs);
                delta = goal + a * (delta - goal);
                delta2 = delta;
                break;
            }
        }
    }
    else
    {
        // Anticipation: the target trajectory is box-averaged over the next |R| (lookahead-limited)
        // and the correction is taken against the current centre, so the output ramps towards the
        // next note before the singer reaches it and arrives exactly at the note change.
        const int n = (int) std::min<long long> ((long long) std::lround (-r * 1.0e-3 / dt), newest - i);
        double sum = targetTraj;
        for (int k = 1; k <= n; ++k)
            sum += targetAt (i + k, targetTraj);
        const double anticipated = sum / (n + 1);
        delta = delta2 = strengthNow * flex (anticipated - pc, tolerance) * gate * releaseFactor;
    }

    // 6. expression, artificial vibrato, humanisation ------------------------------------------
    double gv = std::clamp (settings.vibratoAmount, -1.0, 2.0);
    double gm = std::clamp (settings.microAmount, -1.0, 2.0);
    const double ns = clamp01 (settings.naturalSustain) * sustainFactor;
    gv += ns * (1.0 - gv);
    gm += ns * (1.0 - gm);

    double synth = 0.0;
    if (settings.vibratoDepthCents > 0.0)
    {
        const double env = smoothstep (ageMs, settings.vibratoDelayMs, settings.vibratoDelayMs + std::max (1.0, settings.vibratoAttackMs))
                           * (1.0 - smoothstep (kReleaseMs - remainingMs, 0.0, kReleaseMs));
        const double var = clamp01 (settings.vibratoVariation);
        const double rate = std::clamp (settings.vibratoRateHz, 0.5, 12.0) * (1.0 + 0.12 * var * vibRateJitter);
        vibPhase += kTwoPi * rate * dt;
        if (vibPhase > kTwoPi)
            vibPhase -= kTwoPi;
        synth = settings.vibratoDepthCents * (1.0 + 0.25 * var * vibDepthJitter) * env * shapeValue (settings.vibratoShape, vibPhase);
    }

    double human = 0.0;
    if (settings.humanize > 0.0)
    {
        // Seeded fluctuation band-limited to roughly 10-20 Hz (two one-pole sections), about
        // 8 cents RMS at full humanise, added where the natural micro-variation was removed.
        const double a1 = std::exp (-dt * kTwoPi * 20.0), a2 = std::exp (-dt * kTwoPi * 10.0);
        const double x = nextNoise();
        humanA = x + a1 * (humanA - x);
        humanB = humanA + a2 * (humanB - humanA);
        human = (humanA - humanB) * humanGain * 8.0 * clamp01 (settings.humanize) * (1.0 - std::min (1.0, std::abs (gm)));
    }

    const double shift = delta + (gv - 1.0) * v + (gm - 1.0) * micro + synth + human + settings.transposeCents;
    prevShift = shift;
    const double wetTarget = smoothstep (f.voicing, 0.35, 0.65);
    wet = wetTarget + aFast * (wet - wetTarget);

    // 7. key evidence (stable notes only) ------------------------------------------------------
    if ((phase == NotePhase::Body || phase == NotePhase::Sustain) && f.confidence > 0.5)
    {
        const double offset = 1200.0 * std::log2 (std::clamp (settings.referenceHz, 380.0, 500.0) / 440.0);
        const int note = (int) std::lround ((pc - offset) / 100.0);
        keyDetector.addEvidence (((note % 12) + 12) % 12, dt, f.confidence, noteIndex != lastKeyNote);
        lastKeyNote = noteIndex;
    }

    // 8. outputs -----------------------------------------------------------------------------------
    out.centreCents = pc;
    out.targetCents = target;
    out.shiftCents = shift;
    out.outputCents = f.cents + shift;
    out.formantRatio = baseFormant * std::exp2 ((1.0 - clamp01 (settings.formantPreserve)) * shift / 1200.0);
    out.wet = wet;
    out.phase = phase;
    out.noteAgeMs = ageMs;
    out.vibrato = vibratoOn;
    out.vibratoRateHz = vibratoOn ? vibratoRate : 0.0;
    out.vibratoDepthCents = vibratoOn ? vibratoDepth : 0.0;
}

} // namespace zygote::tune
