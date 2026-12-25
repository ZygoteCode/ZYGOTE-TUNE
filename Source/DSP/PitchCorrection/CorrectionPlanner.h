#pragma once

#include "DSP/Core/MathUtils.h"
#include "DSP/HarmonicContext/KeyDetector.h"
#include "DSP/PitchCorrection/IntentDecoder.h"
#include "DSP/PitchCorrection/MelodyDecoder.h"
#include "DSP/PitchCorrection/NoteTracker.h"
#include "DSP/PitchCorrection/VibratoObserver.h"
#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Studio/StudioPlan.h"

#include <array>
#include <bitset>
#include <complex>
#include <cstdint>
#include <vector>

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

/** How the correction relates to the performance (set by the operating mode). */
enum class Strategy : std::uint8_t
{
    Decoupled = 0,   // ZVIA: only the note centre is corrected; vibrato/micro have their own gains
    Classic,         // the whole instantaneous pitch is pulled to the target: speed and vibrato coupled
    Manual,          // no automatic duration-dependent adaptation: every control acts literally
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

enum class ChordMode : std::uint8_t
{
    Off = 0,
    Midi,            // held MIDI notes are the current chord (when MIDI Mode is Off)
    Manual,          // chord root and type chosen by the user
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

/** Chord types as pitch-class sets relative to the root (bit i = root + i semitones). */
inline constexpr std::array<std::uint16_t, 9> kChordMasks {
    0x091, // major      0 4 7
    0x089, // minor      0 3 7
    0x491, // dominant 7 0 4 7 10
    0x891, // major 7    0 4 7 11
    0x489, // minor 7    0 3 7 10
    0x049, // diminished 0 3 6
    0x111, // augmented  0 4 8
    0x085, // sus2       0 2 7
    0x0A1, // sus4       0 5 7
};
inline constexpr std::array<const char*, 9> kChordNames { "Major", "Minor", "Dominant 7", "Major 7", "Minor 7", "Diminished", "Augmented", "Sus2", "Sus4" };

/** User-facing settings of the ZYGOTE Adaptive Pitch Trajectory Engine (ZAPTE). Units are the
    natural ones; every value has a documented meaning (docs/MATHEMATICAL_MODEL.md section 5). */
struct CorrectionSettings
{
    Strategy strategy = Strategy::Decoupled;

    // Out Of Control: the note logic of 0.4.1 and earlier, with its wandering targets and inverted vibratos,
    // as an effect. Off: notes are tracked as notes (NoteTracker), smears are corrected, vibrato is separated.
    bool outOfControl = false;

    // Musical context
    int keyRoot = 0;                      // 0 = C
    std::uint16_t scaleMask = 0xFFF;      // relative pitch-class set (bit i = root + i)
    double referenceHz = 440.0;           // A4
    double transposeCents = 0.0;
    ChordMode chordMode = ChordMode::Off;
    int chordRoot = 0;
    int chordType = 0;                    // index into kChordMasks
    double chordGravity = 0.5;            // 0..1: chord tones attract ambiguous pitches (up to 50 cents)

    // Rescue: for singers who are far off key. The note is not the nearest one but the one that was meant.
    bool rescue = false;
    double rescueAmount = 0.6;            // 0..1: how far off key: how much key, chord and habit decide against the pitch sung
    double rescueLearn = 1.0;             // 0..1: learns how sharp or flat the singer is and how squeezed the intervals
    double rescueHold = 0.6;              // 0..1: one note per syllable, however much the voice wanders in it
    bool rescueGuide = false;             // the melody is the one of the guide input (setGuide), in the singer's octave
    bool rescueAuto = false;              // Rescue steps back while the singer shows to be in tune (rescueNeed)
    bool rescueMemory = false;            // the note is read from the whole song (IntentDecoder; needs prepareIntent)
    bool smartNotes = false;              // the same in the normal mode, where it may only overrule the nearest note when it is sure
    bool listenTrack = false;             // the side-chain is a backing track (unless rescueGuide): its key counts when none is set, its chords always
    bool trackTuning = true;              // and the note grid follows its tuning

    // Speed, strength, tolerance
    double retuneMs = 20.0;               // > 0 lag (90 % time), 0 instant, < 0 anticipation (needs lookahead)
    RetuneCurve retuneCurve = RetuneCurve::Exponential;
    double strength = 1.0;                // 0..1 fraction of the (flexed) centre error removed
    double flexCents = 0.0;               // tolerance zone around the target
    double flexKneeCents = 10.0;          // soft knee width of the tolerance edge
    double dynamicFlex = 0.0;             // 0..1: wider zone for low confidence and passing notes
    double confidenceGate = 0.35;         // correction fades out below this confidence (0..1)

    // Transitions and stabiliser
    TransitionStyle transition = TransitionStyle::Natural;
    double transitionMs = 80.0;
    double stabilizer = 0.5;              // 0..1 macro of hysteresis and persistence
    double stabilizerHysteresisMax = 40.0;  // cents at stabilizer 100 %
    double stabilizerPersistenceMax = 60.0; // ms at stabilizer 100 %
    bool holdNote = false;                // freeze the current target

    // Expression (gains: 1 keeps, 0 removes, 2 doubles; below 0 inverts, only Out Of Control)
    bool vibratoEnabled = true;           // false: no vibrato at all, neither the singer's nor an added one
    double vibratoAmount = 1.0;           // natural vibrato
    double microAmount = 1.0;             // fine fluctuation and residual wobble
    double vibratoRateScale = 1.0;        // 0.5..2: natural vibrato resynthesised at a scaled rate

    // Note duration intelligence
    double sustainThresholdMs = 400.0;    // body -> sustain
    double durationSensitivity = 0.5;     // 0..1: how quickly notes count as sustained
    double shortNoteResponse = 0.0;       // 0..1: faster retune of onsets/short notes, 1 = instant
    double longNoteResponse = 0.0;        // 0..1: slower correction of sustained notes (up to 9x)
    double naturalSustain = 0.0;          // 0..1: restores natural expression on sustained notes
    double sustainLock = 0.0;             // 0..1: "Pitch Sustain" - drift control of sustained notes
    double releasePreservation = 0.5;     // 0..1: correction fades in the release of notes (lookahead)

    // Humanisation (each component is scaled by humanize)
    double humanize = 0.0;                // 0..1 master amount
    double naturalness = 1.0;             // gentler correction and intonation wander on long notes
    double expressiveness = 0.5;          // keep the singer's onset scoops
    double pitchVariation = 1.0;          // seeded micro-variation where the natural one is missing
    double transitionHumanize = 0.5;      // natural overshoot added to artificial transitions

    // Vibrato to add: the depth wanted on held notes. Where the singer already has a vibrato that one is
    // deepened instead: there are never two at the same time.
    double vibratoDepthCents = 0.0;       // 0 = off
    double vibratoRateHz = 5.5;
    double vibratoRateSyncHz = 0.0;       // > 0: tempo-synced rate (computed by the host side)
    VibratoShape vibratoShape = VibratoShape::Sine;
    double vibratoDelayMs = 250.0;
    double vibratoAttackMs = 350.0;
    double vibratoReleaseMs = 80.0;
    double vibratoVariation = 0.6;        // 0..1 seeded variation of rate and depth, from note to note and inside a note

    // Formants
    double formantShiftCents = 0.0;       // independent formant offset
    double formantPreserve = 1.0;         // 1 = envelope kept when pitch moves, 0 = follows pitch

    // MIDI
    MidiMode midiMode = MidiMode::Off;
    bool midiVelocity = false;            // held-note velocity scales the strength in Target modes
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
    double vibratoRateHz = 0.0, vibratoDepthCents = 0.0, vibratoAsymmetry = 0.0, vibratoOnsetMs = 0.0;
    double driftCentsPerSecond = 0.0;  // slope of the note centre over the current note
    double stabilityCents = 0.0;       // RMS spread of the note centre around its trend
    bool melisma = false;
    bool held = false;
    bool edited = false;               // a Pitch Editing Studio note or curve decided this frame
    double engineWeight = 0.0;         // hybrid resynthesis: 0 voice engine, 1 spectral engine
    VoiceState voiceState = VoiceState::Unvoiced;
    double h1h2Db = 0.0, hnrDb = 0.0;
    bool polyphonic = false, ensemble = false;
    int notes = 1;
    // Rescue: what has been learned about the singer (cents sharp, intervals sung / meant, typical note error)
    double singerOffsetCents = 0.0, singerIntervals = 1.0, singerErrorCents = 0.0; // learned with or without Rescue
    double rescueNeed = 1.0;                                                        // Rescue Auto: < 0.5 = the singer is in tune, Rescue waits
    int guideNote = -1; // note of the guide in the singer's octave (-1: none)
    bool wild = false;  // Out Of Control decided this frame
};

/** ZYGOTE Adaptive Pitch Trajectory Engine (docs/MATHEMATICAL_MODEL.md section 5).

    Works on analysis frames (hop ~2.5 ms). With lookahead L frames it decides frame t - L using
    frames up to t. Per decided frame:
      1. note N being sung (NoteTracker, or MelodyDecoder in Rescue) and pitch split, relative to it, into
         intonation error o, vibrato v (VibratoObserver) and jitter m;
      2. target T = N (Hold Note, MIDI and Studio edits override it);
      3. a quick glide that leads to another note is followed as one clean path; slurs are corrected;
      4. goal g = s * flex(T_traj - p_c) * gate * release factor, with a dynamic tolerance (confidence,
         passing notes, short notes, long-note wander);
      5. centre correction Delta = h_R * g (R > 0 causal 90 % response, R = 0 identity, R < 0 target
         trajectory box-averaged over the next |R|);
      6. output p_out = p_c + Delta + g_v v' + g_m m + vibrato to add + humanisation + transpose
         (v' = natural vibrato, optionally resynthesised at a scaled rate); with the vibrato turned down
         the note is held still whether or not its movement was recognised as a vibrato. The Classic
         strategy pulls the instantaneous pitch instead (speed and vibrato coupled).
    Out Of Control keeps the rules of 0.4.1 (moving average, hysteresis, zero crossings), bit for bit.
    Melismas (>= 3 note changes within 600 ms) are corrected note by note. Deterministic (seeded
    variation), no allocation. */
class CorrectionPlanner
{
public:
    static constexpr int kCapacity = 512;     // frames of history + lookahead
    static constexpr int kMaxLookahead = 160;

    void prepare (double sampleRate, double hopSeconds, int lookaheadFrames) noexcept;
    void reset() noexcept;
    void setSettings (const CorrectionSettings& s) noexcept { settings = s; }
    [[nodiscard]] const CorrectionSettings& getSettings() const noexcept { return settings; }

    /** Held MIDI notes (note-on/off state) and the highest held velocity (0..1). */
    void setHeldNotes (const std::bitset<128>& notes) noexcept { held = notes; }
    void setHeldVelocity (double maxVelocity01) noexcept { heldVelocity = clamp01 (maxVelocity01); }

    /** Pitch of the guide input at the frame of the next push() (Rescue with a guide). */
    void setGuide (double cents, double confidence, bool voiced) noexcept
    {
        guideCents = cents;
        guideConfidence = confidence;
        guideVoiced = voiced;
    }

    /** Feeds one analysis frame with its Pitch Editing Studio override (inactive by default);
        returns true and fills out when a frame is decided. */
    bool push (const PitchFrame& in, CorrectionFrame& out, const NoteOverride& edit = NoteOverride {}) noexcept;

    [[nodiscard]] int getLookaheadFrames() const noexcept { return lookahead; }
    [[nodiscard]] double getMaxAnticipationMs() const noexcept { return lookahead * hop * 1000.0; }
    [[nodiscard]] KeyDetector::Result getKeyEstimate() const noexcept { return keyDetector.evaluate(); }
    void resetKeyDetection() noexcept { keyDetector.reset(); }
    /** For rescueMemory. model may be null: the exact filter alone. Allocates: not for the audio thread. */
    void prepareIntent (std::shared_ptr<const IntentModel> model = nullptr)
    {
        intent.prepare (std::move (model));
        intent.setPatient (true);
    }
    /** Between two frames, kThoughts times: a piece of the work that reading the song leaves at the end of a note, so that it never falls into one audio
        block. What was not asked for is done at the beginning of push(): the answers do not depend on it. */
    static constexpr int kThoughts = 4;
    void think() noexcept
    {
        if (owed > 0)
        {
            --owed;
            intent.work();
        }
    }
    /** What is known of the singer and of the song (for the session), and the song beginning with it. */
    [[nodiscard]] SongFilter::Memory rememberSong() const noexcept { return intent.remember(); }
    void beginSong (const SongFilter::Memory& m) noexcept { intent.begin (m); }
    [[nodiscard]] const IntentDecoder& getIntent() const noexcept { return intent; }
    /** What is heard in the backing track, nullptr when none is listened to. It must live as long as it is set. */
    void setBacking (const BackingHarmony* harmony, double rate) noexcept
    {
        backing = harmony;
        intent.setBacking (harmony, rate);
        if (harmony == nullptr)
            trackKey = -1;
    }
    /** The track plays on: the scale it is in counts as the one to sing in, once it is sure and as long as no other is surer. */
    void followTrack() noexcept;
    [[nodiscard]] int getTrackKey() const noexcept { return trackKey; }
    /** READ TAKE (Studio/StudioReader): every stretch is only measured and put here when it is over, no note is decided. nullptr: as usual. */
    void setStretchLog (std::vector<IntentDecoder::Stretch>* log) noexcept { stretchLog = log; }
    /** The last stretch of singing that is over, whoever decides the notes (FIND KEY); its count says whether it is a new one. */
    [[nodiscard]] const IntentDecoder::Stretch& lastStretch() const noexcept { return ended; }
    /** Notes are read from the whole song: rescueMemory or smartNotes, whichever the mode is. */
    [[nodiscard]] bool readsSong() const noexcept;
    /** Rescue: forgets what it has learned about the singer. */
    void forgetSinger() noexcept
    {
        decoder.reset();
        intent.reset();
        stretchSum = stretchFrames = 0.0;
    }

    /** Nearest allowed note (cents) to p under the current scale/MIDI/chord context. */
    [[nodiscard]] double nearestAllowed (double cents) const noexcept;
    /** Active chord pitch classes (absolute), 0 when there is no chord context. */
    [[nodiscard]] std::uint16_t chordMask() const noexcept;

private:
    const BackingHarmony* backing = nullptr;
    int trackKey = -1; // the key taken from the track, -1 for none

    struct Slot
    {
        PitchFrame in {};
        NoteOverride edit {};
        double centre = 0.0, slow = 0.0, goal = 0.0;
        double note = 0.0;    // note being sung (cents) as the tracker knows it
        int noteNumber = -1;  // the same as a note number (-1: none yet)
        std::complex<double> phasor; // vibrato seen at this frame (VibratoObserver)
        double vibratoRate = 0.0, share = 0.0;
        double evidence = 0.0; // pitch without the known vibrato, on the note grid
        int guide = -1;        // note of the guide input (-1: silent)
        bool valid = false;
    };

    /** The vibrato around a frame. */
    struct Separation
    {
        std::complex<double> phasor; // vibrato at the frame: 2 Re (phasor)
        double share = 0.0;          // 0..1: how much of the movement is a regular vibrato
        double rate = 0.0, extent = 0.0;
    };

    [[nodiscard]] Slot& slot (long long i) noexcept { return ring[(std::size_t) (i & (kCapacity - 1))]; }
    [[nodiscard]] const Slot& slot (long long i) const noexcept { return ring[(std::size_t) (i & (kCapacity - 1))]; }
    [[nodiscard]] bool voicedAt (long long i) const noexcept;
    [[nodiscard]] double centreAt (long long i, int halfPeriodFrames) const noexcept;
    [[nodiscard]] double windowMean (long long i, int back, int fwd, double limit) const noexcept;
    [[nodiscard]] bool fitVibrato (long long i, int back, int fwd, double& centre, double& vib) const noexcept;
    [[nodiscard]] std::uint16_t allowedMask() const noexcept;
    [[nodiscard]] double flex (double error, double tolerance) const noexcept;
    [[nodiscard]] double targetAt (long long i, double fallback) const noexcept;
    [[nodiscard]] double stableOnsetPitch (long long i) const noexcept;
    [[nodiscard]] bool isStableDegree (double targetCents) const noexcept;
    void detectVibrato (long long i) noexcept;
    void track() noexcept;                                                // newest frame -> note path
    [[nodiscard]] Separation separate (long long i) const noexcept;
    /** Cents from the note with the jitter and a share of the vibrato removed; speed in cents per second. */
    [[nodiscard]] double rescueNeed() const noexcept;
    [[nodiscard]] double fastCentre (long long i, const Separation& vibrato, double share, double& speed) const noexcept;
    [[nodiscard]] double bridgedOffset (long long i, double own, double speed, bool& gliding) const noexcept;
    [[nodiscard]] NoteTracker::NoteSet allowedNotes() const noexcept;
    void decide (long long i, CorrectionFrame& out) noexcept;
    void registerSwitch (long long i) noexcept;
    [[nodiscard]] double nextNoise() noexcept;

    CorrectionSettings settings;
    std::bitset<128> held;
    double heldVelocity = 1.0;
    double fs = 48000.0, hop = 0.0025, frameRate = 400.0;
    int lookahead = 0;

    std::array<Slot, kCapacity> ring {};
    long long newest = -1;

    // Note tracking and separation (everything but Out Of Control)
    NoteTracker tracker;
    VibratoObserver observer;                 // centre and vibrato at the newest frame
    double vibratoShare = 0.0;                // smoothed Separation::share
    double slowOffset = 0.0;                  // offset of the note body, smoothed over ~80 ms, carried across a glide
    long long trackedRunStart = 0;            // start of the voiced run at the newest frame
    double flat = 0.0, flat2 = 0.0;           // retune response of the vibrato-free path
    MelodyDecoder decoder;                    // Rescue: what the singer meant; it survives reset() (a stop)
    bool decoderReady = false;
    [[nodiscard]] int meantNote (long long i) noexcept;
    [[nodiscard]] bool readsNow() const noexcept; // readsSong(), and no notes are given
    void teach() noexcept;                        // the stretch up to `lastSung` is over: ended -> intent, once
    [[nodiscard]] double sinceTaught (long long i) const noexcept; // seconds from the end of that stretch to frame i
    void trackGuide() noexcept;               // newest guide frame -> its note path
    [[nodiscard]] NoteTracker::NoteSet guideNotes (long long i, bool entering) const noexcept; // what the guide allows at a frame
    NoteTracker guideTracker;
    VibratoObserver guideObserver;
    double guideCents = 0.0, guideConfidence = 0.0;
    bool guideVoiced = false, guideWasVoiced = false;
    double octaveSum = 0.0, octaveWeight = 0.0; // singer minus guide, in cents
    int octave = 0;                           // of the singer against the guide
    int meant = -1, stretchNote = -1;         // decoded note and tracked note of the stretch being decided
    long long stretchStart = 0;
    double stretchSum = 0.0, stretchFrames = 0.0;
    IntentDecoder intent;                     // research: Rescue with the memory of the phrases
    long long lastSung = -1;                  // newest frame meantNote() has seen
    long long stretchBegin = 0, sungAt = 0;   // input samples: where the stretch began, and that frame
    long long taughtEnd = -1;                 // last frame of the stretch intent learned last
    bool taught = false;                      // the stretch going on is over, and learned
    int owed = 0;                             // pieces of work left before the next frame
    bool informed = false;                    // the stretch going on was judged with what the one before it taught
    std::vector<IntentDecoder::Stretch>* stretchLog = nullptr;
    IntentDecoder::Stretch ended;
    double loud = -200.0, quiet = -200.0;     // level before and inside a dip (syllables)
    bool inDip = false;
    bool wasGliding = false;                  // the previous decided frame was between two notes
    double lastNote = 0.0;                    // its note

    // Decision state (frame being decided)
    bool wasVoiced = false;
    long long runStart = 0, noteStart = 0, noteIndex = 0;
    double target = 0.0, candidate = 0.0;
    int candidateFrames = 0;
    double delta = 0.0, delta2 = 0.0, linearSlope = 0.0, lastGoalTarget = 0.0, lastGoal = 0.0;
    double prevShift = 0.0, wet = 0.0;
    double transitionFrom = 0.0;
    long long transitionStart = -1, lastSwitchFrame = -1;
    double lastInterval = 0.0;
    int studioNote = -1; // studio note id of the previous decided frame (-1: automatic target)
    double engineW = 0.0; // smoothed spectral-engine weight

    // Melisma detection: frames of the most recent target switches
    std::array<long long, 8> switches {};
    int switchCount = 0;
    bool melisma = false;

    // Note statistics (drift and stability of the current note centre)
    double noteSumT = 0.0, noteSumC = 0.0, noteSumTT = 0.0, noteSumTC = 0.0, noteSumCC = 0.0;
    int noteFrames = 0;

    // Vibrato analysis and resynthesis
    bool vibratoOn = false;
    double vibratoRate = 5.5, vibratoDepth = 0.0, vibratoAsym = 0.0, vibratoOnsetMs = 0.0;
    double vibAmp = 0.0, vibResPhase = 0.0, prevV = 0.0;
    bool vibResActive = false;

    // Artificial vibrato and humanisation
    double vibPhase = 0.0, vibRateJitter = 0.0, vibDepthJitter = 0.0, vibReleaseEnv = 1.0;
    [[nodiscard]] double addedVibrato (double ageMs, double remainingMs, double naturalShare) noexcept;
    double vibLevel = 0.0, slowRate = 0.0, slowDepth = 0.0, slowGain = 1.0; // depth reached (cents), wandering of rate and depth
    std::uint64_t noiseState = 0x5DEECE66Dull;
    double humanA = 0.0, humanB = 0.0, humanGain = 1.0;
    double microRms = 0.0;

    KeyDetector keyDetector;
    long long lastKeyNote = -1;
};

} // namespace zygote::tune
