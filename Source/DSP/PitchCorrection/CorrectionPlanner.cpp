#include "DSP/PitchCorrection/CorrectionPlanner.h"

#include "DSP/HarmonicContext/Scales.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace zygote::tune
{
namespace
{
    constexpr double kOnsetMs = 40.0;
    constexpr double kReleaseMs = 80.0;
    constexpr double kShortNoteMs = 150.0;
    constexpr double kScoopWindowMs = 80.0;
    constexpr double kLn10 = 2.30258509299404568402;
    constexpr double kNinetyPercentSmooth = 3.88972;   // t/tau where 1-(1+t/tau)e^{-t/tau} = 0.9
    constexpr double kOvershootRatio = 0.13;           // Saitou et al. (2005) model, derived peak
    constexpr double kOvershootPeakS = 0.107;          // ... about 107 ms after the note change
    constexpr double kEuler = 2.71828182845904523536;
    constexpr double kVibratoWander = 0.25;            // seconds: how slowly rate and depth of an added vibrato wander
    constexpr double kGlideEdge = 0.25;                // share of an interval that still belongs to the note
    constexpr long long kLongestGlide = 200;           // frames (half a second): longer ones are not one glide
    constexpr double kGlideSpeed = 250.0;              // cents per second: slower, the voice is not on its way anywhere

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

    double referenceOffset (double referenceHz) noexcept
    {
        return 1200.0 * std::log2 (std::clamp (referenceHz, 380.0, 500.0) / 440.0);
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
    // The same for the slow wandering of an added vibrato: a one-pole low-pass over uniform noise.
    const double aSlow = 1.0 - std::exp (-hop / kVibratoWander);
    slowGain = std::sqrt (3.0 * (2.0 - aSlow) / aSlow);

    tracker.prepare (hop, lookahead);
    observer.prepare (hop);
    guideTracker.prepare (hop, lookahead);
    guideObserver.prepare (hop);
    if (! decoderReady)
        decoder.reset();
    decoderReady = true;
    reset();
}

void CorrectionPlanner::reset() noexcept
{
    for (auto& s : ring)
        s = Slot {};
    newest = -1;
    owed = 0;
    informed = false;
    wasVoiced = false;
    studioNote = -1;
    engineW = 0.0;
    runStart = noteStart = 0;
    noteIndex = 0;
    target = candidate = 0.0;
    candidateFrames = 0;
    delta = delta2 = linearSlope = lastGoalTarget = 0.0;
    prevShift = wet = 0.0;
    transitionFrom = 0.0;
    transitionStart = lastSwitchFrame = -1;
    lastInterval = 0.0;
    switches.fill (-1000000);
    switchCount = 0;
    melisma = false;
    noteSumT = noteSumC = noteSumTT = noteSumTC = noteSumCC = 0.0;
    noteFrames = 0;
    vibratoOn = false;
    vibratoRate = 5.5;
    vibratoDepth = vibratoAsym = vibratoOnsetMs = 0.0;
    vibAmp = vibResPhase = prevV = 0.0;
    vibResActive = false;
    vibPhase = vibRateJitter = vibDepthJitter = 0.0;
    vibReleaseEnv = 1.0;
    vibLevel = slowRate = slowDepth = 0.0;
    tracker.reset();
    observer.reset();
    guideTracker.reset();
    guideObserver.reset();
    guideVoiced = guideWasVoiced = false;
    octaveSum = octaveWeight = 0.0;
    octave = 0;
    meant = stretchNote = -1;
    stretchStart = 0;
    stretchSum = stretchFrames = 0.0;
    stretchBegin = sungAt = 0;
    lastSung = -1;
    taughtEnd = -1;
    if (intent.ready()) // from the beginning, by the same singer
        intent.begin (intent.remember());
    loud = quiet = -200.0;
    inDip = false;
    trackedRunStart = 0;
    vibratoShare = 0.0;
    slowOffset = flat = flat2 = 0.0;
    wasGliding = false;
    lastNote = 0.0;
    noiseState = 0x5DEECE66Dull;
    humanA = humanB = 0.0;
    microRms = 0.0;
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
    // No scale chosen, and a backing track that says which one: only where the note is the nearest one. The engine that reads the song weighs it itself.
    if (trackKey >= 0 && (settings.scaleMask & 0xFFF) == 0xFFF && ! readsSong())
        return BackingHarmony::scaleOf (trackKey);
    const std::uint16_t m = absoluteMask (settings.scaleMask, settings.keyRoot);
    return m != 0 ? m : (std::uint16_t) 0xFFF;
}

bool CorrectionPlanner::readsSong() const noexcept
{
    return intent.ready() && (settings.rescue ? settings.rescueMemory && ! settings.rescueGuide : settings.smartNotes);
}

void CorrectionPlanner::followTrack() noexcept
{
    if (backing == nullptr || ! backing->heard())
        return;
    const auto of = [this] (int key) { // P (one of the two keys with these notes)
        const int relative = key < 12 ? 12 + (key + 9) % 12 : (key + 3) % 12;
        return std::exp ((double) backing->keys()[(std::size_t) key]) + std::exp ((double) backing->keys()[(std::size_t) relative]);
    };
    if (const double sure = backing->sure(); sure > 0.85 && (trackKey < 0 || of (trackKey) < 0.25))
        trackKey = backing->best();
}

std::uint16_t CorrectionPlanner::chordMask() const noexcept
{
    if (settings.chordMode == ChordMode::Manual)
        return absoluteMask (kChordMasks[(std::size_t) std::clamp (settings.chordType, 0, (int) kChordMasks.size() - 1)], settings.chordRoot);
    if (settings.chordMode == ChordMode::Midi && settings.midiMode == MidiMode::Off && held.count() >= 2)
    {
        std::uint16_t m = 0;
        for (int n = 0; n < 128; ++n)
            if (held.test ((std::size_t) n))
                m = (std::uint16_t) (m | (1u << (n % 12)));
        return m;
    }
    return 0;
}

double CorrectionPlanner::nearestAllowed (double cents) const noexcept
{
    const double offset = referenceOffset (settings.referenceHz);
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
    const std::uint16_t chord = midiTarget ? (std::uint16_t) 0 : chordMask();
    const double gravity = chord != 0 ? 50.0 * clamp01 (settings.chordGravity) : 0.0;
    const int n0 = (int) std::lround (x / 100.0);
    double best = 1.0e9, bestCents = 100.0 * n0;
    for (int n = n0 - 7; n <= n0 + 7; ++n)
    {
        const int pc = ((n % 12) + 12) % 12;
        if (! (mask & (1u << pc)))
            continue;
        const double cost = std::abs (100.0 * n - x) - ((chord >> pc) & 1u ? gravity : 0.0);
        if (cost < best)
        {
            best = cost;
            bestCents = 100.0 * n;
        }
    }
    return bestCents + offset;
}

bool CorrectionPlanner::isStableDegree (double targetCents) const noexcept
{
    const int note = (int) std::lround ((targetCents - referenceOffset (settings.referenceHz)) / 100.0);
    const int pc = ((note % 12) + 12) % 12;
    if (const auto chord = chordMask(); chord != 0)
        return (chord >> pc) & 1u;
    const int degree = ((pc - settings.keyRoot) % 12 + 12) % 12;
    const bool majorThird = (settings.scaleMask >> 4) & 1u;
    return degree == 0 || degree == 7 || degree == (majorThird ? 4 : 3);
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

bool CorrectionPlanner::fitVibrato (long long i, int back, int fwd, double& centre, double& vib) const noexcept
{
    // Least-squares fit of x(k) = a + b k/back + c sin(wk) + d cos(wk) over the last vibrato period
    // (plus the available lookahead) at the measured rate: a causal vibrato-free centre a and the
    // vibrato value d at the decided frame, where a centred one-period mean is not available.
    const double w = kTwoPi * vibratoRate * hop;
    double A[4][5] {};
    int n = 0;
    const int first = (int) std::max<long long> (-back, runStart - i);
    for (int k = first; k <= fwd; ++k)
    {
        if (! voicedAt (i + k))
            continue;
        const double x = slot (i + k).in.cents;
        const double phi[4] { 1.0, (double) k / back, std::sin (w * k), std::cos (w * k) };
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
                A[r][c] += phi[r] * phi[c];
            A[r][4] += phi[r] * x;
        }
        ++n;
    }
    if (n < (3 * back) / 4)
        return false;
    for (int col = 0; col < 4; ++col) // Gaussian elimination with partial pivoting
    {
        int piv = col;
        for (int r = col + 1; r < 4; ++r)
            if (std::abs (A[r][col]) > std::abs (A[piv][col]))
                piv = r;
        if (std::abs (A[piv][col]) < 1.0e-9)
            return false;
        if (piv != col)
            for (int c = 0; c < 5; ++c)
                std::swap (A[col][c], A[piv][c]);
        for (int r = 0; r < 4; ++r)
        {
            if (r == col)
                continue;
            const double f = A[r][col] / A[col][col];
            for (int c = col; c < 5; ++c)
                A[r][c] -= f * A[col][c];
        }
    }
    centre = A[0][4] / A[0][0];
    vib = A[3][4] / A[3][3];
    return std::isfinite (centre) && std::isfinite (vib) && std::abs (vib) < 400.0;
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
    if (const auto& e = slot (j).edit; e.active && ! e.bypass)
        return e.targetCents;
    if (! settings.outOfControl)
        return settings.holdNote ? fallback : slot (j).note;
    const int halfP = vibratoOn ? std::clamp ((int) std::lround (0.5 / vibratoRate * frameRate), 8, 80) : 8;
    return nearestAllowed (centreAt (j, halfP));
}

NoteTracker::NoteSet CorrectionPlanner::allowedNotes() const noexcept
{
    const bool midiTarget = (settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave) && held.any();
    if (midiTarget && settings.midiMode == MidiMode::TargetOctave)
        return held;
    std::uint16_t mask = allowedMask();
    if (midiTarget)
    {
        mask = 0;
        for (int n = 0; n < NoteTracker::kNotes; ++n)
            if (held.test ((std::size_t) n))
                mask = (std::uint16_t) (mask | (1u << (n % 12)));
    }
    NoteTracker::NoteSet set;
    for (int n = 0; n < NoteTracker::kNotes; ++n)
        if (mask & (1u << (n % 12)))
            set.set ((std::size_t) n);
    return set;
}

void CorrectionPlanner::track() noexcept
{
    const long long k = newest;
    const double offset = referenceOffset (settings.referenceHz);
    auto& s = slot (k);
    if (voicedAt (k))
    {
        if (! voicedAt (k - 1))
        {
            trackedRunStart = k;
            observer.reset();
        }
        // A movement already known to be a vibrato is no evidence for another note.
        const auto& seen = observer.push (s.in.cents);
        s.phasor = seen.phasor;
        s.vibratoRate = seen.rate;
        s.share = seen.share;

        const std::uint16_t chord = settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave ? (std::uint16_t) 0 : chordMask();
        std::array<double, NoteTracker::kNotes> attraction;
        if (chord != 0)
            for (int n = 0; n < NoteTracker::kNotes; ++n)
                attraction[(std::size_t) n] = (chord >> (n % 12)) & 1u ? 50.0 * clamp01 (settings.chordGravity) : 0.0;

        // Evidence needed for a change: the Note Stabilizer. The first 80 ms of a run settle faster.
        const double ageMs = (double) (k - trackedRunStart) * hop * 1000.0;
        double cost = 4.0 + 100.0 * clamp01 (settings.stabilizer)
                                * (0.5 * std::max (0.0, settings.stabilizerHysteresisMax) / 40.0 + 0.5 * std::max (0.0, settings.stabilizerPersistenceMax) / 60.0);
        // ... unless the lookahead shows where the onset leads: then a scoop is one note, not two.
        const double early = 0.35 + 0.65 * smoothstep ((double) lookahead * hop * 1000.0, 20.0, 80.0);
        if (settings.rescue)
            cost *= 1.0 + 3.0 * clamp01 (settings.rescueHold) * rescueNeed();
        cost *= (melisma ? 0.6 : 1.0) * (early + (1.0 - early) * smoothstep (ageMs, 40.0, 100.0));
        // A pitch that rests says more than one that moves.
        double speed = 0.0;
        if (voicedAt (k - 3) && voicedAt (k - 6))
            speed = std::max (std::abs (s.in.cents - slot (k - 3).in.cents), std::abs (slot (k - 3).in.cents - slot (k - 6).in.cents)) / (3.0 * hop);
        const double rest = 1.0 + 1.5 * (1.0 - smoothstep (speed, 200.0, 600.0));
        s.evidence = s.in.cents - offset - seen.hint * seen.vibrato;
        if (settings.rescue)
            s.evidence += rescueNeed() * (decoder.straighten (s.evidence) - s.evidence);
        tracker.pushVoiced (s.evidence, rest * std::clamp (s.in.confidence / 0.6, 0.25, 1.0), cost,
                            clamp01 (settings.stabilizer) * std::max (0.0, settings.stabilizerHysteresisMax), allowedNotes(),
                            chord != 0 ? attraction.data() : nullptr);
    }
    else
    {
        tracker.pushUnvoiced();
    }
    // The best path may change its mind about frames already played. From the note played last on, it is
    // followed note by note: one that lasts less than 30 ms on the way to another is passed over.
    const int first = (int) std::min<long long> (lookahead, k);
    int playing = k - first >= 1 ? slot (k - first - 1).noteNumber : -1;
    for (int back = first; back >= 0; --back)
    {
        const int n = tracker.noteAt (back);
        if (n >= 0 && n != playing)
        {
            // Never against the way the voice is moving.
            const long long at = k - back, later = std::min (k, at + 6);
            const double moved = voicedAt (at - 6) && voicedAt (later) ? slot (later).in.cents - slot (at - 6).in.cents : 0.0;
            const bool against = lookahead >= 12 && playing >= 0 && moved * (n - playing) < 0.0 && std::abs (moved) > kGlideSpeed * hop * (double) (later - at + 6);
            int lasts = 1;
            while (back - lasts >= 0 && lasts < 12 && tracker.noteAt (back - lasts) == n)
                ++lasts;
            if (playing < 0 || ! voicedAt (at - 1) || (! against && (lasts >= 12 || back - lasts < 0)))
                playing = n;
        }
        auto& f = slot (k - back);
        f.noteNumber = playing;
        if (playing >= 0)
            f.note = 100.0 * playing + offset;
    }
}

void CorrectionPlanner::trackGuide() noexcept
{
    // The guide is sung or played by somebody who can: the nearest note of the key, tracked like the input.
    slot (newest).guide = -1;
    if (! guideVoiced)
    {
        guideWasVoiced = false;
        guideTracker.pushUnvoiced();
    }
    else
    {
        if (! guideWasVoiced)
            guideObserver.reset();
        guideWasVoiced = true;
        const auto& seen = guideObserver.push (guideCents);
        guideTracker.pushVoiced (guideCents - referenceOffset (settings.referenceHz) - seen.hint * seen.vibrato,
                                 std::clamp (guideConfidence / 0.6, 0.25, 1.0), 40.0, 0.0, allowedNotes());
        slot (newest).guide = guideTracker.noteAt (0);
    }
    // The path may have changed its mind about the frames not yet decided.
    const int depth = (int) std::min<long long> (lookahead, newest);
    for (int back = 0; back <= depth; ++back)
        if (auto& g = slot (newest - back).guide; g >= 0)
            g = guideTracker.noteAt (back);
}

NoteTracker::NoteSet CorrectionPlanner::guideNotes (long long i, bool entering) const noexcept
{
    // The singer may come in a little early or late: just after a change of the guide both notes are possible,
    // and a syllable that begins just before one may already be the next note.
    NoteTracker::NoteSet set;
    const long long first = std::max (i - (long long) std::lround (0.08 * frameRate), newest - kCapacity + 1);
    const long long last = entering ? std::min (newest, i + (long long) std::lround (0.06 * frameRate)) : i;
    for (long long k = std::max<long long> (first, 0); k <= last; ++k)
        if (const int g = slot (k).guide; g >= 0)
            if (const int n = g + 12 * octave; n >= 0 && n < NoteTracker::kNotes)
                set.set ((std::size_t) n);
    return set;
}

double CorrectionPlanner::sinceTaught (long long i) const noexcept
{
    return taughtEnd >= 0 && taughtEnd < i ? std::min ((double) (i - taughtEnd - 1) * hop, 10.0) : 1.0;
}

bool CorrectionPlanner::readsNow() const noexcept
{
    const bool played = (settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave) && held.any(); // the notes are given
    return ! played && readsSong();
}

void CorrectionPlanner::teach() noexcept
{
    // Here passing notes count too: they are links of the melody. It is told how long each one rested.
    const double lasted = (double) (lastSung - stretchStart + 1) * hop;
    if (taught || stretchFrames <= 0.0 || lasted <= 0.03)
        return;
    const long long count = ended.count + 1;
    ended = { stretchSum / stretchFrames, lasted, sinceTaught (stretchStart), stretchFrames * hop, stretchBegin, sungAt, count };
    if (stretchLog != nullptr)
        stretchLog->push_back (ended);
    else if (readsNow())
        intent.learn (ended);
    taughtEnd = lastSung;
    taught = true;
}

int CorrectionPlanner::meantNote (long long i) noexcept
{
    const auto& s = slot (i);
    const double offset = referenceOffset (settings.referenceHz);
    // A syllable: the level drops by 6 dB and comes back by 5.
    bool syllable = false;
    const double level = s.in.levelDb;
    if (i == runStart)
    {
        loud = level;
        inDip = false;
    }
    if (inDip)
    {
        quiet = std::min (quiet, level);
        if (level > quiet + 5.0)
        {
            syllable = true;
            inDip = false;
            loud = level;
        }
    }
    else
    {
        loud = std::max (level, loud - 40.0 * hop); // falls by 40 dB per second
        if (level < loud - 6.0)
        {
            inDip = true;
            quiet = level;
        }
    }

    const bool reading = readsNow();
    if (i == runStart || s.noteNumber != stretchNote || syllable)
    {
        const double seconds = stretchFrames * hop;
        if (seconds > 0.06) // passing notes teach nothing
            decoder.learn (stretchSum / stretchFrames, seconds);
        teach();
        taught = false;
        stretchNote = s.noteNumber;
        stretchStart = i;
        stretchBegin = s.in.centreSample;
        stretchSum = stretchFrames = 0.0;
        informed = false;
        intent.begins (sinceTaught (i));
        // The same note may go on: it only has to give way more easily now.
        if (i == runStart)
            meant = -1;
    }
    lastSung = i;
    sungAt = s.in.centreSample;
    // Pitch of the stretch so far and, with lookahead, of what follows. Its first 40 ms (a scoop) and the
    // frames where the pitch is on its way somewhere count little.
    const auto weightAt = [this] (long long k) {
        if ((double) (k - stretchStart) * hop < 0.04)
            return 0.15;
        const double speed = voicedAt (k - 6) ? std::abs (slot (k).in.cents - slot (k - 6).in.cents) / (6.0 * hop) : 0.0;
        return 0.15 + 0.85 * (1.0 - smoothstep (speed, 200.0, 600.0));
    };
    double sum = stretchSum, n = stretchFrames;
    const double w = weightAt (i);
    stretchSum += w * (s.in.cents - offset);
    stretchFrames += w;
    const double age = (double) (i - stretchStart) * hop;
    if (stretchLog != nullptr)
        return s.noteNumber;
    if (! settings.rescue)
    {
        // Only learning the singer (for the read-out): the notes and the key it learns against, no note to decide.
        MelodyDecoder::Settings d;
        d.amount = clamp01 (settings.rescueAmount);
        d.tonal = settings.scaleMask != 0xFFF && settings.midiMode != MidiMode::Scale;
        d.learn = clamp01 (settings.rescueLearn);
        decoder.setSettings (d);
        decoder.setContext (allowedNotes(), ((settings.keyRoot % 12) + 12) % 12,
                            ((settings.scaleMask >> 3) & 1u) != 0 && ((settings.scaleMask >> 4) & 1u) == 0, chordMask());
        if (! reading)
            return s.noteNumber;
    }

    // A guide: the octave the singer sings it in, from the distance of the two voices over some seconds.
    NoteTracker::NoteSet guided;
    if (settings.rescue && settings.rescueGuide)
    {
        if (const int g = s.guide; g >= 0)
        {
            const double keep = std::exp (-hop / 5.0);
            octaveSum = keep * octaveSum + (s.in.cents - offset - 100.0 * g);
            octaveWeight = keep * octaveWeight + 1.0;
            const double apart = octaveSum / octaveWeight;
            if (std::abs (apart - 1200.0 * octave) > (octaveWeight * hop < 0.3 ? 600.0 : 750.0))
                octave = (int) std::lround (apart / 1200.0);
        }
        guided = guideNotes (i, age < 0.06);
        // The guide is silent: a syllable that goes on keeps its note.
        if (guided.none() && meant >= 0 && age > 0.0)
            return meant;
    }
    // What the last stretch taught takes one or two frames to be understood (think). In Rescue a note that follows another without a breath waits for it: one
    // answer 5 ms later, not two one after the other. In the normal mode the first answer is nearly always the nearest note, and stands.
    const bool news = reading && intent.hasNews(), anew = age <= 0.0 || (news && ! informed);
    if (reading && settings.rescue && meant >= 0 && ! informed && intent.pondering())
        return meant;
    informed = informed || news || (reading && ! intent.pondering());
    if (meant >= 0 && age > 0.0 && ! news && ((i - stretchStart) & 3) != 0 && (guided.none() || guided.test ((std::size_t) meant)))
        return meant;
    long long ahead = i;
    for (long long k = i; k <= newest && voicedAt (k) && slot (k).noteNumber == s.noteNumber; ++k)
    {
        sum += weightAt (k) * (slot (k).in.cents - offset);
        n += weightAt (k);
        ahead = k;
    }

    const int root = ((settings.keyRoot % 12) + 12) % 12;
    const bool minorKey = ((settings.scaleMask >> 3) & 1u) != 0 && ((settings.scaleMask >> 4) & 1u) == 0;
    const double pitch = sum / std::max (n, 1.0e-9);
    const IntentDecoder::Stretch now { pitch, (double) (ahead - stretchStart + 1) * hop, sinceTaught (stretchStart), n * hop, stretchBegin, slot (ahead).in.centreSample };
    if (reading)
        intent.setContext ({ root, (std::uint16_t) (((allowedMask() >> root) | (allowedMask() << (12 - root))) & 0xFFF), minorKey, chordMask(), settings.rescue, clamp01 (settings.rescueAmount),
                             clamp01 (settings.rescueLearn) });
    if (! settings.rescue)
        return meant = intent.overrule (now, s.noteNumber, anew ? -1 : meant);
    MelodyDecoder::Settings d;
    d.amount = clamp01 (settings.rescueAmount);
    d.tonal = settings.scaleMask != 0xFFF && settings.midiMode != MidiMode::Scale; // no key: only the learned habits
    d.learn = clamp01 (settings.rescueLearn);
    if (guided.any())
        d.tonal = false;
    decoder.setSettings (d);
    decoder.setContext (guided.any() ? guided : allowedNotes(), root, minorKey, guided.any() ? (std::uint16_t) 0 : chordMask());
    double better = 1.0;
    const int note = reading ? intent.decode (now, meant, better) : decoder.decode (pitch, meant, better);
    // While a stretch is young its reading may still change; later only strong evidence moves it. The newer engine weighs what a mistake
    // costs, not only which note is likelier: a note far from the voice, taken from the first moments, is not held for the rest of the syllable.
    const double hold = clamp01 (settings.rescueHold), late = smoothstep (age, 0.06, 0.5);
    const double need = reading ? 0.03 + 0.55 * hold * late : 1.2 * std::pow (1.0 + 10.0 * hold, late);
    if (meant < 0 || (note != meant && better > (reading && anew && age > 0.0 ? 0.0 : need)))
        meant = note;
    return meant;
}

CorrectionPlanner::Separation CorrectionPlanner::separate (long long i) const noexcept
{
    // The vibrato around frame i: every observation from i on, turned back to it, averaged. Without
    // lookahead this is the observation itself; with it, a vibrato is known from its first swing.
    Separation r;
    // How fast it really turns: the observers sit half a hertz apart, their phasors turn with the voice.
    std::complex<double> turning;
    long long last = i;
    for (long long k = i - 24; k <= std::min (newest, i + 36); ++k)
    {
        const bool here = voicedAt (k) && std::abs (slot (k).note - slot (i).note) <= 1.0;
        if (k > i && ! here)
            break;
        if (k >= i && here)
            last = k;
        if (here && voicedAt (k - 1) && slot (k).vibratoRate == slot (k - 1).vibratoRate)
            turning += slot (k).share * slot (k).phasor * std::conj (slot (k - 1).phasor);
    }
    double weight = 0.0, share = 0.0, rate = 0.0, most = 0.0;
    for (long long k = i; k <= last; ++k)
    {
        most = std::max (most, slot (k).share);
        weight += 1.0;
        share += slot (k).share;
        rate += slot (k).share * slot (k).vibratoRate;
    }
    if (share <= 1.0e-6)
        return r;
    const double grid = rate / share, measured = std::abs (turning) > 1.0e-9 ? std::arg (turning) / (kTwoPi * hop) : grid;
    r.rate = std::clamp (measured, grid - 0.75, grid + 0.75);
    std::complex<double> response (1.0, 0.0);
    double of = 0.0;
    for (long long k = i; k <= last; ++k)
    {
        const auto& s = slot (k);
        if (last - i >= 8 && s.vibratoRate != of) // an observer half-way between two rates sees the swing a little late
        {
            of = s.vibratoRate;
            response = observer.response (of, r.rate);
        }
        const double w = kTwoPi * r.rate * hop * (double) (k - i);
        r.phasor += s.share * s.phasor / response * std::complex<double> (std::cos (w), -std::sin (w));
    }
    r.phasor /= share;
    // The mean favours what lasts, the largest one what has just begun.
    r.share = 0.5 * (share / weight + most);
    r.extent = 2.0 * std::abs (r.phasor);
    return r;
}

double CorrectionPlanner::rescueNeed() const noexcept
{
    // Rescue Auto: how far off key this singer has shown to be, from what Rescue has learned (0: in tune, 1: off).
    // A singer who stays within ~20 cents of the notes, with true intervals and small errors, gets no Rescue at all.
    if (! settings.rescueAuto)
        return 1.0;
    const double off = std::max ({ std::abs (decoder.getOffset()) / 40.0, (1.0 / std::max (decoder.getSqueeze(), 0.1) - 1.0) / 0.12,
                                   (decoder.getError() - 22.0) / 25.0 });
    return smoothstep (off, 0.5, 0.95);
}

double CorrectionPlanner::fastCentre (long long i, const Separation& vibrato, double share, double& speed) const noexcept
{
    // A straight line through 40 ms around the frame (as far as the lookahead goes), inside one note, with
    // the vibrato taken out: only the jitter is removed, and a pitch that moves is not followed late.
    const int fwd = (int) std::min<long long> (8, newest - i);
    const double note = slot (i).note, w = kTwoPi * vibrato.rate * hop;
    double n = 0.0, sx = 0.0, sxx = 0.0, sy = 0.0, sxy = 0.0;
    auto add = [&] (int k) {
        if (! voicedAt (i + k) || std::abs (slot (i + k).note - note) > 1.0)
            return false;
        double y = slot (i + k).in.cents - note;
        if (share > 0.0)
            y -= share * 2.0 * (vibrato.phasor * std::complex<double> (std::cos (w * k), std::sin (w * k))).real();
        n += 1.0;
        sx += k;
        sxx += (double) k * k;
        sy += y;
        sxy += k * y;
        return true;
    };
    add (0);
    for (int k = 1; k <= fwd && add (k); ++k) {}
    for (int k = 1; k <= 15 - fwd && add (-k); ++k) {}
    // The speed looks across a note change, the offset does not.
    speed = 0.0;
    if (const int ahead = std::min (fwd, 6); voicedAt (i - 6) && voicedAt (i + ahead))
    {
        auto clean = [&] (int k) { return slot (i + k).in.cents - share * 2.0 * (vibrato.phasor * std::complex<double> (std::cos (w * k), std::sin (w * k))).real(); };
        speed = (0.5 * (clean (ahead) + clean (std::max (ahead - 1, -5))) - 0.5 * (clean (-6) + clean (-5))) / ((ahead + 5.0) * hop);
    }
    const double det = n * sxx - sx * sx;
    if (n < 5.0 || det < 1.0e-9)
        return sy / std::max (n, 1.0);
    const double slope = (n * sxy - sx * sy) / det;
    return (sy - slope * sx) / n;
}

double CorrectionPlanner::bridgedOffset (long long i, double own, double speed, bool& gliding) const noexcept
{
    // Between two notes the voice is far from both. If it really is on its way to another note, the way is sung:
    // the output leaves the first note and lands on the second one cleanly, and is in the middle when the voice
    // is. A slide that comes back to its note, and a pitch that stops between two notes, never get here: they
    // are smears, and are corrected. A slide too slow for the lookahead to see its end moves from note to note.
    gliding = false;
    if (std::abs (speed) < kGlideSpeed)
        return own;
    const double here = slot (i).note, p = slot (i).in.cents, way = speed > 0.0 ? 1.0 : -1.0;
    const auto moving = [&] (long long k) {
        const long long a = std::max (k - 4, runStart), b = std::min (k + 4, newest);
        return voicedAt (a) && voicedAt (b) && (slot (b).in.cents - slot (a).in.cents) * way > 0.5 * kGlideSpeed * hop * (double) (b - a);
    };
    long long start = i, end = i;
    while (start > runStart && i - start < kLongestGlide && voicedAt (start - 1) && moving (start - 1))
        --start;
    while (end < newest && end - start < kLongestGlide && voicedAt (end + 1) && moving (end + 1))
        ++end;
    const bool landsInSight = end + 6 <= newest && voicedAt (end + 6);
    const double from = slot (start).note, to = landsInSight ? slot (end + 6).note : here;
    if ((to - from) * way < 50.0)
        return own;

    // The error of a note: the mean distance of the frames around its end of the glide.
    const auto errorOf = [this] (long long first, long long step, double note, double most) {
        double sum = 0.0;
        int n = 0;
        for (long long k = first; k >= runStart && k <= newest && n < 12 && voicedAt (k); k += step)
        {
            if (std::abs (slot (k).note - note) > 1.0)
                break;
            const double e = slot (k).in.cents - note;
            if (std::abs (e) < most)
            {
                sum += e;
                ++n;
            }
        }
        return n >= 4 ? sum / n : slowOffset;
    };
    const double most = 0.25 * std::abs (to - from);
    const double a = from + errorOf (start, -1, from, most), b = to + errorOf (landsInSight ? end : i, 1, to, most);
    if ((b - a) * way < 20.0)
        return own;
    gliding = true;
    return p - (from + smoothstep ((p - a) / (b - a), kGlideEdge, 1.0 - kGlideEdge) * (to - from));
}

double CorrectionPlanner::stableOnsetPitch (long long i) const noexcept
{
    // First 20 ms stretch inside the next 120 ms (lookahead permitting) where the pitch moves
    // slower than 150 cents/s: the intended note after a scoop or a preparation.
    const int scan = (int) std::min<long long> ((long long) std::lround (0.120 * frameRate), newest - i);
    const int need = std::max (2, (int) std::lround (0.020 * frameRate));
    int run = 0;
    double sum = 0.0;
    for (int k = 4; k <= scan; ++k)
    {
        if (! voicedAt (i + k))
            break;
        const double v = std::abs (slot (i + k).in.cents - slot (i + k - 4).in.cents) / (4.0 * hop);
        if (v < 150.0)
        {
            sum += slot (i + k).in.cents;
            if (++run >= need)
                return sum / run;
        }
        else
        {
            run = 0;
            sum = 0.0;
        }
    }
    return slot (i).in.cents;
}

void CorrectionPlanner::detectVibrato (long long i) noexcept
{
    // Deviation from the slow centres over the last 0.6 s of the current voiced run.
    const int window = std::min<int> ((int) std::lround (0.6 * frameRate), kCapacity - kMaxLookahead - 8);
    double sumSq = 0.0, maxD = 0.0, minD = 0.0;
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
        maxD = std::max (maxD, d);
        minD = std::min (minD, d);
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
    const bool wasOn = vibratoOn;
    vibratoOn = vibratoOn ? keepOn : candidateOn;
    if (vibratoOn)
    {
        vibratoRate = rate;
        vibratoDepth = depth;
        vibratoAsym = (maxD + minD) / std::max (1.0, maxD - minD); // > 0: excursions above the centre are larger
        if (! wasOn)
            vibratoOnsetMs = (double) (i - noteStart) * hop * 1000.0;
    }
}

double CorrectionPlanner::addedVibrato (double ageMs, double remainingMs, double naturalShare) noexcept
{
    // A sung vibrato is not an oscillator (Prame 1994, 1997; Sundberg 1995): it starts a little slow and shallow,
    // opens up while the note is held, never repeats a swing exactly, and hurries in the last ones. At 60 % the
    // swings vary as much as those of the trained singers of VocalSet (period 5 %, depth 11 %). All of it is
    // seeded, so a render can be repeated.
    const double dt = hop, aSlow = 1.0 - std::exp (-dt / kVibratoWander), variation = clamp01 (settings.vibratoVariation);
    slowRate += aSlow * (nextNoise() - slowRate);
    slowDepth += aSlow * (nextNoise() - slowDepth);
    const double grown = smoothstep (ageMs, settings.vibratoDelayMs, settings.vibratoDelayMs + std::max (1.0, settings.vibratoAttackMs));
    const double releaseMs = std::max (1.0, settings.vibratoReleaseMs);
    const double ending = 1.0 - smoothstep (remainingMs, 0.0, 350.0);
    const double bloom = smoothstep (ageMs - settings.vibratoDelayMs - settings.vibratoAttackMs, 0.0, 1500.0);
    const double wander = std::clamp (slowDepth * slowGain, -2.0, 2.0);
    const double depth = std::max (0.0, settings.vibratoDepthCents) * grown * (1.0 - smoothstep (releaseMs - remainingMs, 0.0, releaseMs))
                         * (1.0 + variation * (0.20 * bloom + 0.22 * vibDepthJitter + 0.40 * wander))
                         * (1.0 - smoothstep (naturalShare, 0.2, 0.6)); // the singer's own vibrato takes over
    // Opening follows the attack; closing (a new note, the singer's vibrato) takes a swing, never a jump.
    vibLevel = depth >= vibLevel ? depth : depth + std::exp (-dt / 0.045) * (vibLevel - depth);

    double rate = settings.vibratoRateSyncHz;
    if (rate <= 0.0) // a rate locked to the tempo stays locked
        rate = settings.vibratoRateHz * (1.0 - 0.08 * (1.0 - grown) + 0.10 * ending)
               * (1.0 + variation * (0.12 * vibRateJitter + 0.19 * std::clamp (slowRate * slowGain, -2.0, 2.0)));
    vibPhase += kTwoPi * std::clamp (rate, 0.25, 16.0) * dt;
    if (vibPhase > kTwoPi)
        vibPhase -= kTwoPi;
    return vibLevel * shapeValue (settings.vibratoShape, vibPhase);
}

void CorrectionPlanner::registerSwitch (long long i) noexcept
{
    switches[(std::size_t) (switchCount % (int) switches.size())] = i;
    ++switchCount;
    const long long window = (long long) std::lround (0.6 * frameRate);
    int recent = 0;
    long long oldest = i;
    for (long long s : switches)
        if (i - s <= window)
        {
            ++recent;
            oldest = std::min (oldest, s);
        }
    const double meanDwellMs = recent > 1 ? (double) (i - oldest) / (recent - 1) * hop * 1000.0 : 1.0e9;
    if (recent >= 3 && meanDwellMs < 220.0)
        melisma = true;
}

bool CorrectionPlanner::push (const PitchFrame& in, CorrectionFrame& out, const NoteOverride& edit) noexcept
{
    while (owed > 0)
        think();
    owed = intent.ready() && readsSong() ? kThoughts : 0;
    ++newest;
    auto& s = slot (newest);
    s.in = in;
    s.edit = edit;
    s.centre = in.cents;
    s.slow = in.cents;
    s.goal = 0.0;
    s.note = in.cents;
    s.noteNumber = -1;
    s.phasor = 0.0;
    s.vibratoRate = s.share = 0.0;
    s.guide = -1;
    s.valid = true;
    if (! settings.outOfControl)
        track();
    if (settings.rescue && settings.rescueGuide)
        trackGuide();
    const long long i = newest - lookahead;
    if (i < 0)
        return false;
    decide (i, out);
    return true;
}

void CorrectionPlanner::decide (long long i, CorrectionFrame& out) noexcept
{
    const auto& f = slot (i).in;
    const NoteOverride& edit = slot (i).edit;
    const bool edited = edit.active;
    const bool curve = edited && edit.curve;
    const bool bypassed = edited && edit.bypass && ! curve;
    const double dt = hop;
    const double aFast = std::exp (-dt / 0.005);
    const bool voiced = voicedAt (i);
    const bool classic = settings.strategy == Strategy::Classic;
    const bool manual = settings.strategy == Strategy::Manual;
    const bool wild = settings.outOfControl; // the note logic up to 0.4.1
    const double H = clamp01 (settings.humanize);

    out = CorrectionFrame {};
    out.time = f.centreSample;
    out.voiced = voiced;
    out.inputCents = f.cents;
    out.confidence = f.confidence;
    out.held = settings.holdNote;
    out.edited = edited;
    out.voiceState = f.voiceState;
    out.h1h2Db = f.h1h2Db;
    out.hnrDb = f.hnrDb;
    out.polyphonic = f.polyphonic;
    out.ensemble = f.ensemble;
    out.notes = f.notes;
    keyDetector.decay (dt);

    // Melisma ends when fewer than 2 note changes happened in the last 800 ms.
    if (melisma)
    {
        int recent = 0;
        for (long long s : switches)
            if (i - s <= (long long) std::lround (0.8 * frameRate))
                ++recent;
        if (recent < 2)
            melisma = false;
    }

    const double baseFormant = std::exp2 (std::clamp (settings.formantShiftCents, -2400.0, 2400.0) / 1200.0);
    if (! voiced)
    {
        if (wasVoiced && ! wild && readsNow())
            teach(); // understood by the time the next note begins
        wasVoiced = false;
        studioNote = -1;
        prevShift *= aFast;
        wet *= aFast;
        out.shiftCents = prevShift;
        out.formantRatio = baseFormant;
        out.wet = wet;
        out.phase = NotePhase::Silent;
        out.centreCents = f.cents;
        out.outputCents = f.cents + prevShift;
        out.melisma = melisma;
        out.engineWeight = engineW; // held across unvoiced gaps (no switching on consonants)
        return;
    }
    {
        // Hybrid resynthesis: the period-based engine needs a reliable, periodic pitch; uncertain
        // frames (breath, noise, bleed, polyphony) go to the spectral engine.
        const double reliability = std::min (f.confidence, f.periodicity);
        // A unison ensemble (choir, doubled takes) goes to the spectral engine, which moves every
        // partial of every voice coherently; its centre pitch is still corrected.
        const double wTarget = f.ensemble ? 1.0 : 1.0 - smoothstep (reliability, 0.45, 0.75);
        engineW = wTarget + std::exp (-dt / 0.015) * (engineW - wTarget);
    }

    auto resetNoteStats = [this] {
        noteSumT = noteSumC = noteSumTT = noteSumTC = noteSumCC = 0.0;
        noteFrames = 0;
    };
    if (! wasVoiced)
    {
        runStart = noteStart = i;
        ++noteIndex;
        if (! settings.holdNote)
            target = 0.0;
        candidateFrames = 0;
        delta = delta2 = flat = flat2 = lastGoal = 0.0;
        vibratoShare = 0.0;
        wasGliding = false;
        transitionStart = -1;
        vibPhase = 0.0;
        vibRateJitter = nextNoise();
        vibDepthJitter = nextNoise();
        vibResActive = false;
        vibLevel = 0.0;
        resetNoteStats();
    }
    wasVoiced = true;

    // 1. centre and expressive deviation -------------------------------------------------------
    double pc = 0.0, v = 0.0, micro = 0.0, jitter = 0.0, quick = 0.0, centreVelocity = 0.0;
    double swing = 0.0; // depth of the singer's vibrato (cents)
    bool gliding = false;
    if (! wild)
    {
        // Everything is measured from the note being sung: error (vibrato-free offset), vibrato, jitter.
        const double note = slot (i).note, e = f.cents - note;
        const auto sep = separate (i);
        vibratoShare = sep.share + std::exp (-dt / 0.02) * (vibratoShare - sep.share);
        double speed = 0.0;
        double offset = fastCentre (i, sep, vibratoShare, speed);
        v = vibratoShare * 2.0 * sep.phasor.real();
        quick = offset + v; // all the movement slower than the jitter; the known vibrato bends more than a line can follow
        jitter = e - quick;
        if (i == runStart)
            slowOffset = offset;

        // In Rescue a slide is a search for the note, not a portamento.
        const bool naturalGlides = ! classic && ! curve && ! settings.rescue && settings.transition == TransitionStyle::Natural && settings.retuneMs >= 0.0;
        if (naturalGlides)
            offset = bridgedOffset (i, offset, speed, gliding);
        if (! gliding)
        {
            // A new note has its own error from its first frame; after a glide the old one fades into it.
            const bool jumped = ! wasGliding && std::abs (note - lastNote) > 1.0;
            slowOffset = jumped ? offset : offset + std::exp (-dt / ((double) (i - noteStart) * dt < 0.06 ? 0.02 : 0.08)) * (slowOffset - offset);
        }
        wasGliding = gliding;
        lastNote = note;
        pc = note + offset;
        micro = jitter;
        centreVelocity = speed;
        slot (i).centre = pc;
        swing = sep.extent;
        vibratoOn = vibratoShare > 0.5;
        if (vibratoOn)
        {
            if (vibratoDepth <= 0.0)
                vibratoOnsetMs = (double) (i - noteStart) * hop * 1000.0;
            vibratoRate = sep.rate;
            vibratoDepth = sep.extent;
        }
        else
        {
            vibratoDepth = 0.0;
        }
        microRms = std::sqrt (jitter * jitter + std::exp (-dt / 0.2) * (microRms * microRms - jitter * jitter));
    }
    else
    {
    const int halfP = vibratoOn ? std::clamp ((int) std::lround (0.5 / vibratoRate * frameRate), 8, 80) : 8;
    pc = centreAt (i, halfP);
    double vFit = 0.0;
    const bool fitted = vibratoOn && newest - i < halfP && fitVibrato (i, 2 * halfP, (int) (newest - i), pc, vFit);
    slot (i).centre = pc;
    const int slowHalf = (int) std::lround (0.125 * frameRate);
    slot (i).slow = windowMean (i, slowHalf, (int) std::min<long long> (slowHalf, newest - i), 250.0);
    if ((i & 3) == 0)
        detectVibrato (i);
    const double d = f.cents - pc;
    if (fitted)
    {
        v = vFit;
    }
    else if (vibratoOn)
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
    micro = d - v;
    microRms = std::sqrt (micro * micro + std::exp (-dt / 0.2) * (microRms * microRms - micro * micro));
    if (voicedAt (i - 4)) // cents/s, vibrato-free
        centreVelocity = (pc - slot (i - 4).centre) / (4.0 * dt);
    }

    // 2. target: direction-aware hysteresis, persistence, hold, onset from the stable part ------
    const double ageRunMs = (double) (i - runStart) * dt * 1000.0;
    const bool atOnset = ageRunMs < 20.0;
    double decisionPitch = pc;
    if (classic)
        decisionPitch = windowMean (i, 4, (int) std::min<long long> (4, newest - i), 250.0);
    else if (atOnset)
        decisionPitch = lookahead > 0 ? stableOnsetPitch (i) : f.cents;
    const double cand = nearestAllowed (decisionPitch);
    // The note to correct to: the one being sung, or in Rescue the one that was meant.
    double sungNote = slot (i).note;
    const bool followMidi = (settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave) && held.any();
    // The singer is learned whether or not Rescue is on (its read-out tells how sharp or flat they sing); the note
    // that was meant is the target only with Rescue, and with Rescue Auto only while the singer has shown to need it; in the
    // normal mode where it overrules the nearest one (smartNotes).
    if (! wild && ! edited && ! followMidi && slot (i).noteNumber >= 0)
    {
        const int meantNow = meantNote (i);
        // Who has read the whole take knows better than who hears it for the first time; a guide knows best.
        const int read = settings.rescue && settings.rescueGuide ? -1 : edit.meantBy (slot (i).note);
        if (read >= 0 || (settings.rescue ? settings.rescueGuide || rescueNeed() >= 0.5 : settings.smartNotes && meantNow != slot (i).noteNumber))
            sungNote = 100.0 * (read >= 0 ? read : meantNow) + referenceOffset (settings.referenceHz);
    }
    const double stab = clamp01 (settings.stabilizer);
    double hysteresis = std::max (0.0, settings.stabilizerHysteresisMax) * stab;
    int persist = (int) std::lround (std::max (0.0, settings.stabilizerPersistenceMax) * 1.0e-3 * stab * frameRate);
    if (melisma)
    {
        hysteresis *= 0.5;
        persist = std::max (1, (int) std::lround (0.3 * persist));
    }
    if (edited)
    {
        // Pitch Editing Studio: the note (or curve) sets the target. A new studio note switches
        // like a sung note change (transition styles, overshoot, statistics); a target moved
        // while playing glides through the normal retune response.
        if (curve || target == 0.0)
        {
            if (! curve && studioNote != edit.noteId)
            {
                noteStart = i;
                resetNoteStats();
            }
            target = edit.targetCents;
        }
        else if (edit.noteId != studioNote || std::abs (edit.targetCents - target) > 1.0e-6)
        {
            if (edit.noteId != studioNote)
            {
                noteStart = i;
                ++noteIndex;
                registerSwitch (i);
                vibRateJitter = nextNoise();
                vibDepthJitter = nextNoise();
                resetNoteStats();
            }
            transitionFrom = target;
            lastInterval = edit.targetCents - target;
            target = edit.targetCents;
            transitionStart = i;
            lastSwitchFrame = i;
        }
        studioNote = edit.noteId;
        candidateFrames = 0;
    }
    else if (target == 0.0 || studioNote != -1)
    {
        target = wild ? cand : sungNote; // first frame of a run, or the first automatic frame after a studio edit
        noteStart = i;
        studioNote = -1;
        resetNoteStats();
    }
    else if (! wild)
    {
        // The note tracker has weighed the evidence: a new note is a new note.
        const double sung = sungNote;
        if (! settings.holdNote && std::abs (sung - target) > 1.0e-6)
        {
            transitionFrom = target;
            lastInterval = sung - target;
            target = sung;
            noteStart = i;
            transitionStart = i;
            lastSwitchFrame = i;
            ++noteIndex;
            registerSwitch (i);
            vibRateJitter = nextNoise();
            vibDepthJitter = nextNoise();
            resetNoteStats();
        }
    }
    else if (! settings.holdNote && std::abs (cand - target) > 1.0e-6)
    {
        const double boundary = 0.5 * (target + cand);
        const bool towards = (cand > target) == (centreVelocity > 0.0);
        const double move = smoothstep (std::abs (centreVelocity), 100.0, 600.0);
        const double h = hysteresis * (towards ? 1.0 - 0.5 * move : 1.0 + 0.5 * move);
        const bool beyond = cand > target ? decisionPitch > boundary + h : decisionPitch < boundary - h;
        const bool confident = f.confidence >= 0.5 * settings.confidenceGate;
        if (beyond && confident)
        {
            candidateFrames = (std::abs (cand - candidate) < 1.0e-6) ? candidateFrames + 1 : 1;
            candidate = cand;
            const bool bigJump = std::abs (f.cents - target) > 150.0 + hysteresis;
            if (candidateFrames > persist || (bigJump && candidateFrames >= 2))
            {
                transitionFrom = target;
                lastInterval = cand - target;
                target = cand;
                noteStart = i;
                transitionStart = i;
                lastSwitchFrame = i;
                ++noteIndex;
                candidateFrames = 0;
                registerSwitch (i);
                vibRateJitter = nextNoise();
                vibDepthJitter = nextNoise();
                resetNoteStats();
            }
        }
        else
        {
            candidateFrames = 0;
        }
    }

    // 3. note phase, duration, note statistics ------------------------------------------------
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
    const double ramp = 50.0 + 500.0 * (1.0 - clamp01 (settings.durationSensitivity));
    const double sustainFactor = manual ? 0.0 : smoothstep (ageMs, thr, thr + ramp);

    if (ageMs >= kScoopWindowMs) // the note body: onsets (scoops) are not drift
    {
        const double t = ageMs * 1.0e-3;
        noteSumT += t;
        noteSumC += pc;
        noteSumTT += t * t;
        noteSumTC += t * pc;
        noteSumCC += pc * pc;
        ++noteFrames;
    }
    double drift = 0.0, stability = 0.0;
    if (noteFrames > 20)
    {
        const double n = noteFrames;
        const double varT = noteSumTT / n - (noteSumT / n) * (noteSumT / n);
        const double varC = std::max (0.0, noteSumCC / n - (noteSumC / n) * (noteSumC / n));
        const double cov = noteSumTC / n - (noteSumT / n) * (noteSumC / n);
        drift = varT > 1.0e-9 ? cov / varT : 0.0;
        stability = std::sqrt (std::max (0.0, varC - drift * drift * varT));
    }

    NotePhase phase = NotePhase::Body;
    if (ageMs < kOnsetMs)
        phase = NotePhase::Onset;
    else if (remainingMs < kReleaseMs)
        phase = NotePhase::Release;
    else if (ageMs >= thr)
        phase = NotePhase::Sustain;
    if (wild)
        gliding = std::abs (centreVelocity) > 300.0;
    if (gliding && phase != NotePhase::Onset)
        phase = NotePhase::Transition;

    // 4. target trajectory (transition styles, natural overshoot) and goal ---------------------
    double targetTraj = target;
    bool forced = false;
    const bool artificialTransitions = classic || settings.transition != TransitionStyle::Natural;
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
    }
    const double overshootAmount = H * clamp01 (settings.transitionHumanize);
    if (artificialTransitions && overshootAmount > 0.0 && lastSwitchFrame >= 0)
    {
        // Overshoot of sung note changes (Saitou et al. 2005): a bump of 13 % of the interval
        // peaking ~107 ms after the change, s(t) = A t e^{-t / tp}, A = 0.13 e / tp.
        const double t = (double) (i - lastSwitchFrame) * dt;
        if (t < 6.0 * kOvershootPeakS)
            targetTraj += overshootAmount * lastInterval * kOvershootRatio * kEuler * (t / kOvershootPeakS) * std::exp (-t / kOvershootPeakS);
    }

    double tolerance = settings.flexCents;
    if (remaining >= 0 && ! manual)
    {
        const double totalMs = ageMs + remainingMs;
        tolerance *= 1.0 + smoothstep (kShortNoteMs - totalMs, 0.0, 70.0); // short notes need less precision
    }
    tolerance *= 1.0 - clamp01 (settings.sustainLock) * sustainFactor;
    const double dyn = clamp01 (settings.dynamicFlex);
    if (dyn > 0.0)
        tolerance += dyn * (8.0 * (1.0 - clamp01 (f.confidence)) + (isStableDegree (target) ? 0.0 : 10.0));
    tolerance += H * clamp01 (settings.naturalness) * sustainFactor * 12.0; // long-note intonation wander
    if (edited)
        tolerance = 0.0; // edited notes go exactly to their target (scaled by their strength)

    double strengthNow = clamp01 (settings.strength);
    if (settings.midiVelocity && held.any() && (settings.midiMode == MidiMode::Target || settings.midiMode == MidiMode::TargetOctave))
        strengthNow *= heldVelocity;
    strengthNow += clamp01 (settings.sustainLock) * sustainFactor * (1.0 - strengthNow);
    const double body = smoothstep (ageMs, kScoopWindowMs, kScoopWindowMs + 50.0);
    if (edited)
    {
        // selective quantisation (strength) and drift correction of the note body
        strengthNow = curve ? 1.0 : bypassed ? 0.0 : edit.strength;
        if (! bypassed)
            strengthNow += edit.drift * body * (1.0 - strengthNow);
    }
    // Vocal fry has no musical pitch: it is never corrected (the gate closes, the correction glides out).
    const double gate = (f.voiceState == VoiceState::Fry ? 0.0 : 1.0)
                        * (settings.confidenceGate > 0.0 ? smoothstep (f.confidence, 0.6 * settings.confidenceGate, 1.2 * settings.confidenceGate) : 1.0);
    // Natural style: the singer's glides between notes pass (correction fades while the centre
    // moves fast), except inside melismas, whose short notes are corrected one by one. The onset
    // of a voiced run is not a glide between notes: there the Expressiveness control decides
    // whether a scoop is kept (scoopKeep below) or corrected.
    // Inside an edited studio note (after its onset) the user has fixed the note: fast centre
    // movement there is vibrato or wobble, not a glide to keep.
    const bool glideProtection = wild && ! classic && settings.transition == TransitionStyle::Natural && ageRunMs >= kScoopWindowMs
                                 && ! (edited && ageMs >= kScoopWindowMs);
    const double transitionFactor = glideProtection
                                        ? 1.0 - smoothstep (std::abs (centreVelocity), 300.0, 1200.0) * (melisma ? 0.0 : 1.0)
                                        : 1.0;
    const double releaseFactor = 1.0 - (manual ? 0.0 : clamp01 (settings.releasePreservation)) * smoothstep (kReleaseMs - remainingMs, 0.0, kReleaseMs);
    double scoopKeep = (! classic && ageRunMs < kScoopWindowMs)
                           ? H * clamp01 (settings.expressiveness) * (1.0 - ageRunMs / kScoopWindowMs) * smoothstep (std::abs (f.cents - target), 20.0, 60.0)
                           : 0.0;
    if (edited && ! curve && edit.onsetKeep >= 0.0) // per-note onset (transient) editing
        scoopKeep = ageMs < kScoopWindowMs ? edit.onsetKeep * (1.0 - ageMs / kScoopWindowMs) * smoothstep (std::abs (f.cents - target), 20.0, 60.0) : 0.0;
    const double measured = (classic || curve) ? f.cents : pc;
    const double error = targetTraj - measured;
    double goal = forced ? error : strengthNow * flex (error, tolerance) * gate * transitionFactor * releaseFactor * (1.0 - scoopKeep);
    if (curve)
        goal = gate * error; // drawn curve: the output follows it exactly
    else if (bypassed)
        goal = 0.0;
    slot (i).goal = goal;

    // 5. retune response ------------------------------------------------------------------------
    double r = settings.retuneMs;
    if (r > 0.0 && ! manual)
    {
        if (ageMs < thr)
            r *= (1.0 - clamp01 (settings.shortNoteResponse)) * (melisma ? 0.4 : 1.0);
        else
            r *= (1.0 + 8.0 * H * clamp01 (settings.naturalness) * sustainFactor) * (1.0 + 8.0 * clamp01 (settings.longNoteResponse) * sustainFactor)
                 * (1.0 - 0.9 * clamp01 (settings.sustainLock) * sustainFactor);
    }
    if (edited && edit.transitionMs >= 0.0)
        r = edit.transitionMs * (1.0 - 0.9 * (bypassed ? 0.0 : edit.drift) * body);
    if (! wild && gliding && i > runStart && r > 0.0)
    {
        // A glide is a path, not an error to correct: it is followed without the lag of the retune response,
        // which only goes on closing what was still open.
        delta += goal - lastGoal;
        delta2 += goal - lastGoal;
    }
    lastGoal = goal;
    double anticipated = targetTraj;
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
        // and the correction is taken against the current pitch, so the output ramps towards the
        // next note before the singer reaches it and arrives exactly at the note change.
        const int n = (int) std::min<long long> ((long long) std::lround (-r * 1.0e-3 / dt), newest - i);
        double sum = targetTraj;
        for (int k = 1; k <= n; ++k)
            sum += targetAt (i + k, targetTraj);
        anticipated = sum / (n + 1);
        delta = delta2 = strengthNow * flex (anticipated - measured, tolerance) * gate * releaseFactor;
    }

    // Gains of the singer's own movement. Below 0 a vibrato would be turned upside down: only Out Of Control
    // does that, everywhere else no vibrato means no vibrato.
    double gv = settings.vibratoEnabled ? std::clamp (edited ? edit.vibrato : settings.vibratoAmount, wild ? -1.0 : 0.0, 2.0) : 0.0;
    double gm = std::clamp (settings.microAmount, wild ? -1.0 : 0.0, 2.0);
    const double ns = clamp01 (settings.naturalSustain) * sustainFactor;
    if (! edited)
        gv += ns * (1.0 - gv) * (wild ? 1.0 : clamp01 (gv)); // Natural Sustain never brings back what was switched off
    // Asked for a deeper vibrato than the one that is sung: that one is deepened, not doubled. Unless it has been
    // turned down: then the added one takes its place.
    const double own = wild || ! settings.vibratoEnabled ? 0.0 : vibratoShare * smoothstep (gv, 0.4, 0.9);
    if (own > 0.0 && settings.vibratoDepthCents > 0.0)
        gv += own * smoothstep (vibratoShare, 0.2, 0.6) * std::clamp (settings.vibratoDepthCents / std::max (swing, 10.0) - gv, 0.0, 2.0);
    gm += ns * (1.0 - gm);

    // The held path: the note without any vibrato. The retune response shapes the start of the note; what
    // moves inside it afterwards is taken out at once, whether or not it was recognised as a vibrato.
    const double alive = wild || classic || curve || bypassed ? 1.0 : clamp01 (gv);
    double steadyShift = 0.0;
    if (alive < 1.0)
    {
        const double still = gliding ? pc : slot (i).note + slowOffset;
        const double gates = gate * releaseFactor * (1.0 - scoopKeep);
        if (r < 0.0)
        {
            flat = flat2 = strengthNow * flex (anticipated - still, tolerance) * gate * releaseFactor;
        }
        else
        {
            const double aim = forced ? targetTraj - still : strengthNow * flex (targetTraj - still, tolerance) * gates;
            const double settle = forced ? 0.0 : r * (1.0 - smoothstep (ageMs, r, 2.5 * r)) * 1.0e-3;
            const bool smooth = settings.retuneCurve != RetuneCurve::Exponential;
            const double a = settle > 1.0e-4 ? std::exp (-dt * (smooth ? kNinetyPercentSmooth : kLn10) / settle) : 0.0;
            flat2 = aim + a * (flat2 - aim);
            flat = smooth ? flat2 + a * (flat - flat2) : flat2;
        }
        steadyShift = flat + gate * ((gliding ? 0.0 : slowOffset - quick) + (gm - 1.0) * jitter);
    }

    // 6. expression, artificial vibrato, humanisation ------------------------------------------
    double expression = 0.0;
    if (! classic && ! curve && ! bypassed)
    {
        // Natural vibrato at a scaled rate: same instantaneous amplitude, phase advanced at
        // scale * measured rate from the phase measured when the resynthesis starts.
        double vEff = v;
        const double scale = std::clamp (settings.vibratoRateScale, 0.25, 4.0);
        if (vibratoOn && std::abs (scale - 1.0) > 0.01)
        {
            const double aPow = std::exp (-dt / 0.06);
            vibAmp = std::sqrt (2.0 * v * v + aPow * (vibAmp * vibAmp - 2.0 * v * v));
            if (! vibResActive)
            {
                const double w = kTwoPi * vibratoRate;
                vibResPhase = std::atan2 (v, (v - prevV) / (dt * w));
                vibResActive = true;
            }
            vibResPhase += kTwoPi * vibratoRate * scale * dt;
            if (vibResPhase > kTwoPi)
                vibResPhase -= kTwoPi;
            vEff = vibAmp * std::sin (vibResPhase);
        }
        else
        {
            vibResActive = false;
        }
        prevV = v;
        // Expression changes are measurements of the pitch track: they fade with the confidence. Below 100 % the
        // held path takes the vibrato away (alive), so here it is whole.
        expression = gate * (((alive < 1.0 ? 1.0 : gv) * vEff - v) + (gm - 1.0) * micro);
    }

    double synth = 0.0;
    if (! wild)
    {
        if (settings.vibratoEnabled && ! curve && ! bypassed && (settings.vibratoDepthCents > 0.0 || vibLevel > 0.01))
            synth = addedVibrato (ageMs, remainingMs, own);
    }
    else if (settings.vibratoEnabled && settings.vibratoDepthCents > 0.0 && ! curve && ! bypassed)
    {
        const double releaseMs = std::max (1.0, settings.vibratoReleaseMs);
        const double env = smoothstep (ageMs, settings.vibratoDelayMs, settings.vibratoDelayMs + std::max (1.0, settings.vibratoAttackMs))
                           * (1.0 - smoothstep (releaseMs - remainingMs, 0.0, releaseMs));
        const double var = clamp01 (settings.vibratoVariation);
        const double baseRate = settings.vibratoRateSyncHz > 0.0 ? settings.vibratoRateSyncHz : settings.vibratoRateHz;
        const double rate = std::clamp (baseRate, 0.25, 16.0) * (1.0 + 0.12 * var * vibRateJitter);
        vibPhase += kTwoPi * rate * dt;
        if (vibPhase > kTwoPi)
            vibPhase -= kTwoPi;
        synth = settings.vibratoDepthCents * (1.0 + 0.25 * var * vibDepthJitter) * env * shapeValue (settings.vibratoShape, vibPhase);
    }

    double human = 0.0;
    const double variation = (curve || bypassed) ? 0.0 : H * clamp01 (settings.pitchVariation);
    if (variation > 0.0)
    {
        // Seeded fluctuation band-limited to roughly 10-20 Hz, adaptive: it only fills the part
        // of the target fine fluctuation (8 cents RMS at full amount) that the output lacks.
        const double a1 = std::exp (-dt * kTwoPi * 20.0), a2 = std::exp (-dt * kTwoPi * 10.0);
        const double x = nextNoise();
        humanA = x + a1 * (humanA - x);
        humanB = humanA + a2 * (humanB - humanA);
        const double kept = classic ? 0.0 : std::abs (std::clamp (settings.microAmount, -1.0, 2.0)) * microRms;
        const double wanted = 8.0 * variation;
        const double inject = std::sqrt (std::max (0.0, wanted * wanted - kept * kept));
        human = (humanA - humanB) * humanGain * inject;
    }

    const double shift = steadyShift * (1.0 - alive) + (delta + expression) * alive + synth + human + settings.transposeCents;
    prevShift = shift;
    const double wetTarget = smoothstep (f.voicing, 0.35, 0.65);
    wet = wetTarget + aFast * (wet - wetTarget);

    // 7. key evidence (stable notes only) ------------------------------------------------------
    if ((phase == NotePhase::Body || phase == NotePhase::Sustain) && f.confidence > 0.5)
    {
        const int note = (int) std::lround ((pc - referenceOffset (settings.referenceHz)) / 100.0);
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
    out.vibratoAsymmetry = vibratoOn ? vibratoAsym : 0.0;
    out.vibratoOnsetMs = vibratoOn ? vibratoOnsetMs : 0.0;
    out.driftCentsPerSecond = drift;
    out.stabilityCents = stability;
    out.melisma = melisma;
    out.engineWeight = engineW;
    out.wild = wild;
    if (! wild)
    {
        out.singerOffsetCents = decoder.getOffset();
        out.singerIntervals = decoder.getSqueeze();
        out.singerErrorCents = decoder.getError();
        if (readsSong()) // who reads the notes knows the singer better
        {
            const auto& filter = intent.getFilter();
            const bool known = filter.sungSeconds() > 3.0;
            out.singerOffsetCents = known ? 100.0 * (double) filter.singer()[0] : 0.0;
            out.singerIntervals = known ? 1.0 + (double) filter.singer()[1] : 1.0;
            out.singerErrorCents = known ? 100.0 * std::exp ((double) filter.singer()[2]) : 0.0;
        }
        out.rescueNeed = rescueNeed();
        if (settings.rescueGuide && slot (i).guide >= 0)
            out.guideNote = slot (i).guide + 12 * octave;
    }
}

} // namespace zygote::tune
