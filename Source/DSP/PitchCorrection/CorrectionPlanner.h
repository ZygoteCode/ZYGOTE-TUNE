#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/HarmonicContext/KeyDetector.h"
#include "DSP/PitchDetection/PitchAnalyzer.h"

#include <array>
#include <bitset>
#include <cstdint>

namespace zygote::tune
{
enum class RetuneCurve : std::uint8_t
{
    Exponential = 0, // first order: 90 % of the step after R
    Smooth,          // critically damped second order: 90 % after R, no initial jerk
    Linear,          // constant slope: the whole step in R
    Count
};

enum class TransitionStyle : std::uint8_t
{
    Natural = 0,     // the singer's own glide passes, correction resumes on the new note
    Quantize,        // output steps at the note change; portamento removed until the note settles
    Glide,           // output glides between notes over the transition time (S-curve)
    Steps,           // glide through the intermediate allowed notes (electronic staircase)
    Count
};

enum class VibratoShape : std::uint8_t
{
    Sine = 0,
    Triangle,
    Square,
    Count
};

enum class MidiMode : std::uint8_t
{
    Off = 0,
    Target,          // nearest held note, any octave
    TargetOctave,    // held note in the octave played
    Scale,           // held notes define the allowed pitch classes
    Count
};

enum class NotePhase : std::uint8_t
{
    Silent = 0,
    Onset,
    Body,
    Sustain,
    Release,
    Transition
};

/** User-facing settings of the ZYGOTE Adaptive Pitch Trajectory Engine (ZAPTE). Units are the
    natural ones; every value has a documented meaning (docs/MATHEMATICAL_MODEL.md section 5). */
struct CorrectionSettings
{
    // Musical context
    int keyRoot = 0;                      // 0 = C
    std::uint16_t scaleMask = 0xFFF;      // relative pitch-class set (bit i = root + i)
    double referenceHz = 440.0;           // A4
    double transposeCents = 0.0;

    // Speed, strength, tolerance
    double retuneMs = 20.0;               // > 0 lag (90 % time), 0 instant, < 0 anticipation (needs lookahead)
    RetuneCurve retuneCurve = RetuneCurve::Exponential;
    double strength = 1.0;                // 0..1 fraction of the (flexed) centre error removed
    double flexCents = 0.0;               // tolerance zone around the target
    double flexKneeCents = 10.0;          // soft knee width of the tolerance edge
    double confidenceGate = 0.35;         // correction fades out below this confidence (0..1)

    // Transitions and stabiliser
    TransitionStyle transition = TransitionStyle::Natural;
    double transitionMs = 80.0;
    double stabilizer = 0.5;              // 0..1: target hysteresis 0..40 cents, persistence 0..60 ms

    // Expression (signed gains: 1 keeps, 0 removes, -1 inverts, 2 doubles)
    double vibratoAmount = 1.0;           // natural vibrato
    double microAmount = 1.0;             // fine fluctuation and residual wobble

    // Note duration intelligence
    double sustainThresholdMs = 400.0;    // body -> sustain
    double shortNoteResponse = 0.0;       // 0..1: retune of onsets/short notes, 1 = instant
    double naturalSustain = 0.0;          // 0..1: restores natural expression on sustained notes
    double sustainLock = 0.0;             // 0..1: "Pitch Sustain" - locks the sustained centre to the target
    double humanize = 0.0;                // 0..1: slower correction on long notes + seeded micro-variation
    double releasePreservation = 0.5;     // 0..1: correction fades in the release of notes (lookahead)

    // Artificial vibrato
    double vibratoDepthCents = 0.0;       // 0 = off
    double vibratoRateHz = 5.5;
    VibratoShape vibratoShape = VibratoShape::Sine;
    double vibratoDelayMs = 250.0;
    double vibratoAttackMs = 350.0;
    double vibratoVariation = 0.0;        // 0..1 seeded rate/depth variation

    // Formants
    double formantShiftCents = 0.0;       // independent formant offset
    double formantPreserve = 1.0;         // 1 = envelope kept when pitch moves, 0 = follows pitch

    // MIDI
    MidiMode midiMode = MidiMode::Off;
};

/** Per decided frame: the planned transformation plus diagnostics for meters and the GUI. */
struct CorrectionFrame
{
    long long time = 0;          // host-rate sample index (input timeline)
    bool voiced = false;
    double inputCents = 0.0;
    double centreCents = 0.0;
    double targetCents = 0.0;    // target note (cents), valid when voiced
    double outputCents = 0.0;    // planned output pitch
    double shiftCents = 0.0;     // output - input (applied by the resynthesis)
    double formantRatio = 1.0;
    double wet = 0.0;            // voiced-path weight (consonant preservation)
    double confidence = 0.0;
    NotePhase phase = NotePhase::Silent;
    double noteAgeMs = 0.0;
    bool vibrato = false;
    double vibratoRateHz = 0.0, vibratoDepthCents = 0.0;
};

/** ZYGOTE Adaptive Pitch Trajectory Engine (docs/MATHEMATICAL_MODEL.md section 5).

    Works on analysis frames (hop ~2.5 ms). With lookahead L frames it decides frame t - L using
    frames up to t. Per decided frame:
      1. centre p_c = mean pitch over one vibrato period (centred as far as the lookahead allows,
         restricted to the same voiced run and to frames within 250 cents), so vibrato never moves
         the target; deviation d = p - p_c split into vibrato v (when a 4-8.5 Hz, >= 15 cent,
         >= 2-cycle regular oscillation is present) and residual micro-variation m;
      2. target T = nearest allowed note to p_c (scale/key, MIDI), with hysteresis H and
         persistence P from the Stabilizer, held when the confidence is low;
      3. goal g = s * flex(T_traj - p_c) * gate(confidence) * transition and release factors;
      4. centre correction Delta = h_R * g: R > 0 causal response (curve selectable, 90 % at R),
         R = 0 identity, R < 0 the target trajectory is box-averaged over the next |R| (anti-causal,
         lookahead-limited), so the output ramps towards the next note before the singer reaches
         it and arrives exactly at the note change;
      5. output pitch p_out = p_c + Delta + g_v v + g_m m + vibrato_synth + transpose,
         shift = p_out - p; formant ratio 2^((F + (1 - preserve) shift) / 1200).
    Note phase (onset/body/sustain/release), duration, humanisation and the dual sustain controls
    act on R, s, g_v and g_m as documented. Deterministic (seeded variation), no allocation. */
class CorrectionPlanner
{
public:
    static constexpr int kCapacity = 512;     // frames of history + lookahead
    static constexpr int kMaxLookahead = 160;

    void prepare (double sampleRate, double hopSeconds, int lookaheadFrames) noexcept;
    void reset() noexcept;
    void setSettings (const CorrectionSettings& s) noexcept { settings = s; }
    [[nodiscard]] const CorrectionSettings& getSettings() const noexcept { return settings; }

    /** Held MIDI notes (note-on/off state), used by the MIDI modes. */
    void setHeldNotes (const std::bitset<128>& notes) noexcept { held = notes; }

    /** Feeds one analysis frame; returns true and fills out when a frame is decided. */
    bool push (const PitchFrame& in, CorrectionFrame& out) noexcept;

    [[nodiscard]] int getLookaheadFrames() const noexcept { return lookahead; }
    [[nodiscard]] double getMaxAnticipationMs() const noexcept { return lookahead * hop * 1000.0; }
    [[nodiscard]] KeyDetector::Result getKeyEstimate() const noexcept { return keyDetector.evaluate(); }
    void resetKeyDetection() noexcept { keyDetector.reset(); }

    /** Nearest allowed note (cents) to p under the current scale/MIDI context. */
    [[nodiscard]] double nearestAllowed (double cents) const noexcept;

private:
    struct Slot
    {
        PitchFrame in {};
        double centre = 0.0, slow = 0.0, goal = 0.0;
        bool valid = false;
    };

    [[nodiscard]] Slot& slot (long long i) noexcept { return ring[(std::size_t) (i & (kCapacity - 1))]; }
    [[nodiscard]] const Slot& slot (long long i) const noexcept { return ring[(std::size_t) (i & (kCapacity - 1))]; }
    [[nodiscard]] bool voicedAt (long long i) const noexcept;
    [[nodiscard]] double centreAt (long long i, int halfPeriodFrames) const noexcept;
    [[nodiscard]] double windowMean (long long i, int back, int fwd, double limit) const noexcept;
    [[nodiscard]] std::uint16_t allowedMask() const noexcept;
    [[nodiscard]] double flex (double error, double tolerance) const noexcept;
    [[nodiscard]] double targetAt (long long i, double fallback) const noexcept;
    void detectVibrato (long long i) noexcept;
    void decide (long long i, CorrectionFrame& out) noexcept;
    [[nodiscard]] double nextNoise() noexcept;

    CorrectionSettings settings;
    std::bitset<128> held;
    double fs = 48000.0, hop = 0.0025, frameRate = 400.0;
    int lookahead = 0;

    std::array<Slot, kCapacity> ring {};
    long long newest = -1;

    // Decision state (frame being decided)
    bool wasVoiced = false;
    long long runStart = 0, noteStart = 0, noteIndex = 0;
    double target = 0.0, candidate = 0.0;
    int candidateFrames = 0;
    double delta = 0.0, delta2 = 0.0, linearSlope = 0.0, lastGoalTarget = 0.0;
    double prevShift = 0.0, wet = 0.0;
    double transitionFrom = 0.0;
    long long transitionStart = -1;

    // Vibrato analysis
    bool vibratoOn = false;
    double vibratoRate = 5.5, vibratoDepth = 0.0;

    // Artificial vibrato and humanisation
    double vibPhase = 0.0, vibRateJitter = 0.0, vibDepthJitter = 0.0;
    std::uint64_t noiseState = 0x5DEECE66Dull;
    double humanA = 0.0, humanB = 0.0, humanGain = 1.0;

    KeyDetector keyDetector;
    double keyStableFrames = 0.0;
    long long lastKeyNote = -1;
};

} // namespace zygote::tune
