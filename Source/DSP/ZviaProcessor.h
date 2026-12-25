#pragma once

#include "DSP/Resynthesis/HarmonyVoices.h"
#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/Analysis/VoiceCalibration.h"
#include "DSP/Core/LockFree.h"
#include "DSP/Core/Svf.h"
#include "DSP/Studio/StudioPlan.h"
#include "DSP/Formants/EnvelopeFilter.h"
#include "DSP/Formants/FormantAnalyzer.h"
#include "DSP/Formants/LegacyEnvelopeFilter.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "DSP/PitchCorrection/KeyFinder.h"
#include "DSP/PitchDetection/PitchAnalyzer.h"
#include "DSP/Resynthesis/HnmShifter.h"
#include "DSP/Resynthesis/LiveShifter.h"
#include "DSP/Resynthesis/PsolaShifter.h"
#include "DSP/Resynthesis/SpectralShifter.h"
#include "DSP/Resynthesis/Tracks.h"

#include <bitset>
#include <memory>

namespace zygote::tune
{
/** Processing quality: each mode fixes the analysis decoding lag, the correction lookahead and
    hence the latency reported to the host (docs/LATENCY.md). */
enum class QualityMode : std::uint8_t
{
    Live = 0,   // low-latency engine for tracking (~3 ms): causal decisions, pitch of the audio being played
    Standard,   // aligned analysis, 10 ms decoding lag, 20 ms correction lookahead
    High,       // 20 ms decoding lag, 100 ms lookahead: centred vibrato analysis, anticipation
    Ultra,      // 40 ms decoding lag, 200 ms lookahead: mixing / rendering
    Count
};

const char* qualityName (QualityMode q) noexcept;

/** Resynthesis engine (docs/MATHEMATICAL_MODEL.md section 8). Auto runs the period-based voice
    engine and the phase-locked spectral engine side by side and crossfades per analysis frame by
    the reliability of the pitch analysis: clean voice -> voice engine (PSOLA), breathy, noisy,
    bleeding or polyphonic material -> spectral engine. Live always uses the low-latency engine. */
enum class ResynthesisEngine : std::uint8_t
{
    Auto = 0,
    Voice,      // formant-preserving PSOLA
    Spectral,   // phase-locked vocoder with true-envelope formant preservation
    Hnm,        // harmonic-plus-noise: only the harmonic part moves, breath and consonants stay
    Count
};

const char* engineName (ResynthesisEngine e) noexcept;

/** Every user-facing setting of the engine. */
struct ZviaParameters
{
    CorrectionSettings correction;
    double inputGainDb = 0.0;
    double outputGainDb = 0.0;
    double mix = 1.0;              // 0..1, latency-aligned dry/wet
    bool bypass = false;
    double formantContrast = 0.0;  // -1..1, spectral-envelope contrast
    bool formantFreeze = false;    // hold the spectral envelope
    bool limiter = true;           // output safety limiter (stereo-linked, no added latency)
    double limiterCeilingDb = -0.3;
    bool melodyOut = false;        // MIDI output of the notes the voice is tuned to (0.7.0)
    TuningTable tuning {};         // twelve-note tuning relative to the key (0.7.0); equal = no change at all
    HarmonyVoices::Settings harmony {}; // harmony voices (0.7.0); every voice off = nothing runs
};

/** A note of the melody being tuned, for the plug-in's MIDI output. sample: output sample index at which it is heard. */
struct MelodyEvent
{
    long long sample = 0;
    int note = 0;
    int velocity = 0; // 1..127 for a note-on
    bool on = false;
};

/** Layout-dependent configuration (changes require prepare(), off the audio thread). */
struct ZviaConfiguration
{
    QualityMode quality = QualityMode::Standard;
    double minHz = 70.0;
    double maxHz = 1100.0;
    ResynthesisEngine engine = ResynthesisEngine::Auto;
    bool liveTracking = true;    // Live: correct the pitch being played (short window and prediction); off = 0.4.1
    LiveTracking live;           // its constants (research)
    LiveFormants liveFormants;   // Live: formant position, contrast and freeze (its constants: research)
    bool legacy041 = false;      // a session saved before 0.5.0: the engine of 0.4.1 (note logic, analysis, PSOLA, Live)
    bool lowestLatency = false;  // Live: 0.5 ms splices and an output stage without lookahead (instantaneous soft clip)
    GrainConstants grains;       // Standard, High, Ultra: what the voice engine gives back to its grains (its constants: research)
    bool sound070 = false;       // a session saved by 0.5.0 - 0.7.0: the sound of 0.7.0
    std::shared_ptr<const IntentModel> intentModel; // for rescueMemory and smartNotes: the network that reads the song live, or none
};

/** What is known of the singer, of the key of the song and of its backing track: kept in the session, so that the first notes are read as the last ones were. */
struct SongMemory
{
    SongFilter::Memory singer;
    BackingHarmony::Memory track;
    float trackCents = 0.0f;
};

/** Snapshot for the user interface, published by the audio thread through a triple buffer. */
struct ZviaStatus
{
    KeyDetector::Result key {};
    int latencySamples = 0;
    double inputLevelDb = -120.0, outputLevelDb = -120.0;
    double limiterDb = 0.0;        // largest gain reduction of the safety limiter in the last 100 ms
    bool trackHeard = false;       // a backing track is listened to and has been heard:
    int trackKey = 0;              // its likeliest key, major from C and then minor,
    double trackKeySure = 0.0;     // how likely the notes of that key are the right ones,
    double trackCents = 0.0;       // and how far the note grid was moved to be in tune with it
    std::array<float, 24> trackKeys {}; // log P (key | track)
    double trackSeconds = 0.0;     // heard of it
    bool songRead = false;         // the notes are read from the whole song (Smart Notes):
    bool songKeyFree = false;      // nobody set a key, and
    int songKey = 0;               // this is the likeliest one so far, major from C and then minor;
    double songKeySure = 0.0;      // how likely its notes are the right ones
};

/** ZYGOTE Vocal Intelligence Architecture — top-level processor.

    Input conditioning -> Multi-Estimator Pitch Consensus (PitchAnalyzer) -> ZAPTE
    (CorrectionPlanner) -> resynthesis -> consonant-preservation crossfade with the latency-aligned
    dry signal -> mix and output. Resynthesis: the formant-preserving PSOLA engine in Standard,
    High and Ultra; the variable-rate pitch-synchronous LiveShifter in Live mode. Stereo is analysed as mid and
    resynthesised with shared marks. Real-time contract: no allocation, locks or I/O in process();
    the latency is fixed by prepare() and constant while processing. */
class ZviaProcessor
{
public:
    void prepare (double sampleRate, int maxBlockSize, int numChannels, const ZviaConfiguration& configuration);
    void reset() noexcept;

    void setParameters (const ZviaParameters& p) noexcept;
    void setHeldNotes (const std::bitset<128>& notes) noexcept { planner.setHeldNotes (notes); }
    void setHeldVelocity (double maxVelocity01) noexcept { planner.setHeldVelocity (maxVelocity01); }
    void resetKeyDetection() noexcept { resetKeyRequested = true; }
    /** Rescue: forgets what it has learned about the singer (any thread). */
    void forgetSinger() noexcept { forgetSingerRequested.store (true, std::memory_order_relaxed); }

    /** guide: the side-chain (same length), or nullptr: the melody to follow in Rescue (a voice or an instrument), or with listenTrack a
        backing track, whose key, chords and tuning are heard. It is only
        analysed while Rescue uses it, and never heard. */
    void process (float* const* channels, int numChannels, int numSamples, const float* const* guide = nullptr, int guideChannels = 0) noexcept;

    /** Latency reported to the host: the engine latency plus the fixed output stage (true-peak
        lookahead), identical whatever the limiter setting. */
    [[nodiscard]] int getLatencySamples() const noexcept { return latency + outputDelay; }

    /** Output stage: 4x-oversampled true-peak detection (16 taps per phase) and a lookahead
        limiter with a kLimiterLookahead-sample attack ramp; delays every path by kOutputDelay. */
    static constexpr int kTruePeakTaps = 16;
    static constexpr int kLimiterLookahead = 24;
    static constexpr int kOutputDelay = kLimiterLookahead - 1 + kTruePeakTaps / 2;
    [[nodiscard]] const ZviaConfiguration& getConfiguration() const noexcept { return config; }
    [[nodiscard]] double getSampleRate() const noexcept { return fs; }

    /** GUI side (one consumer thread). */
    bool popFrame (CorrectionFrame& f) noexcept { return frames->pop (f); }
    /** Melody events heard before output sample `endSample`, oldest first (melodyOut). Returns how many were written. */
    int popMelodyEvents (long long endSample, MelodyEvent* out, int capacity) noexcept;
    [[nodiscard]] long long getSampleIndex() const noexcept { return sampleIndex; }

    /** Pitch Editing Studio. The edit plans are published by the message thread and owned by the
        caller (set once, before processing starts). setTimeline() gives the host transport for
        the next process() call; while capture is on, the raw analysis of the playing timeline is
        queued for the message thread (popCapture). */
    void setStudioPlans (SnapshotBuffer<StudioPlan>* plans) noexcept { studioPlans = plans; }
    void setTimeline (bool playing, double hostSeconds) noexcept
    {
        transportPlaying = playing;
        transportSeconds = hostSeconds;
    }
    void setCaptureEnabled (bool on) noexcept { captureOn.store (on, std::memory_order_relaxed); }
    bool popCapture (CaptureFrame& f) noexcept { return capture->pop (f); }
    /** Every stretch of singing when it is over (message thread): for FIND KEY. */
    bool popSung (KeyFinder::Sung& s) noexcept { return sung->pop (s); }
    /** What the backing track was playing meanwhile, when one is listened to. */
    bool popTrackCapture (TrackFrame& f) noexcept { return trackCapture->pop (f); }
    void readStatus (ZviaStatus& s) noexcept { status.read (s); }
    /** Message thread: what to save in the session, and what a session that was opened says. */
    void readMemory (SongMemory& m) noexcept { memoryOut.read (m); }
    void recall (const SongMemory& m) noexcept
    {
        memoryIn.write (m);
        recallRequested.store (true, std::memory_order_release);
    }
    /** They are measured only while somebody asks, and a second longer; the first ones come a moment after the first question. */
    void readFormants (FormantSnapshot& s) noexcept
    {
        formantsAsked.store (true, std::memory_order_relaxed);
        formantStatus.read (s);
    }

    /** Voice calibration: analyses the next `voicedSeconds` of confident voiced input. */
    void requestCalibration (double voicedSeconds) noexcept { calibrationRequest.store (voicedSeconds); }
    void cancelCalibration() noexcept { calibrationRequest.store (-1.0); }
    void readCalibration (CalibrationResult& r) noexcept { calibrationStatus.read (r); }

    static int lookaheadFrames (QualityMode q) noexcept;
    static int decodingLagFrames (QualityMode q) noexcept;

private:
    double fs = 48000.0;
    int channels = 2, latency = 0;
    int outputDelay = kOutputDelay; // 0 with lowestLatency in Live: no lookahead in the output stage
    ZviaConfiguration config;
    ZviaParameters params;
    bool prepared = false;

    PitchAnalyzer analyzer;
    CorrectionPlanner planner;
    std::array<int, CorrectionPlanner::kThoughts> thinkAt {}; // so many samples after a frame of the analysis the planner thinks: not in the same small block
    std::size_t nextThought = 0;
    int sinceFrame = 0;
    // A backing track in the side-chain: what it plays, its key and its tuning, which the note grid follows slowly.
    BackingListener listener;
    BackingHarmony backing;
    bool listening = false;
    double trackCents = 0.0, trackGoal = 0.0; // how far the grid is from Reference because of the track, and where it goes
    void applyGrid() noexcept;                // params, trackCents -> planner, gridOffset
    void followTuning (const BackingFrame& f) noexcept;

    std::unique_ptr<PitchAnalyzer> guideAnalyzer; // Rescue with a guide (made by prepare)
    Svf guideHp;
    PitchFrame guideFrame;
    bool guideRunning = false;
    PsolaShifter psola;
    LiveShifter live;
    bool useLive = false;
    F0Track f0Track;
    ShiftTrack shiftTrack;
    TimeTrack<1024, 1> engineTrack; // spectral-engine weight per frame (Auto)
    // The voice engine since 0.8.0 fades into the dry signal kWetHold frames outside the voice, not at its edge, where the sound is
    // still strong and two pitches would beat: the largest weight of the frames within that distance.
    static constexpr int kWetHold = 4;
    TimeTrack<1024, 1> wetTrack;
    std::array<double, 2 * kWetHold + 1> wetNear {}, wetTimes {};
    SpectralShifter spectral;
    HnmShifter hnm;
    bool useSpectral = false, useHnm = false;

    // Input conditioning and output integrity (docs/MATHEMATICAL_MODEL.md section 8.5):
    // a 30 Hz high-pass for the analysis; per channel a 4th-order 3 Hz low-pass DC estimate that
    // bypasses the shifters (they only see the AC part) and is re-added after the latency, so a
    // DC offset is neither modulated nor turned into a buzz and the dry path stays exact; and an
    // adaptive wet/dry energy match (+-3 dB) for the level changes of the resynthesis.
    Svf analysisHp;
    std::array<Svf, PsolaShifter::kMaxChannels> dcLp1 {}, dcLp2 {};
    std::array<std::vector<double>, PsolaShifter::kMaxChannels> dcDelay;
    int dcPos = 0;
    double levelDry = 0.0, levelWet = 0.0, levelGain = 1.0, aLevel = 0.0, aLevelGain = 0.0;
    std::array<double, PsolaShifter::kMaxChannels> lastInput {}; // the last finite input sample of each channel
    double inputFade = 0.995;                                    // per non-finite sample, scaled with the rate
    EnvelopeFilter envFilter; // Formant Contrast / Freeze for the period-based engines (PSOLA, HNM)
    LegacyEnvelopeFilter legacyEnvFilter; // the same as in 0.4.1, for sessions saved before 0.5.0
    double limiterGain = 1.0, aLimiterRelease = 0.0, limiterMinGain = 1.0;
    // Cost savings that leave the output bit-identical: no 4x interpolation while every sample of the
    // interpolation window is below ceiling / truePeakBound (no true peak can reach the ceiling),
    // no hold/box loops while the last 2 x kLimiterLookahead required gains are all 1.
    double truePeakBound = 1.0, lastCeiling = -1.0;
    int hotSamples = 0;
    long long outCounter = 0, lastLimitedAt = -(1LL << 40);
    static constexpr int kOutRing = 64; // >= kOutputDelay + kTruePeakTaps, power of two
    std::array<std::array<double, kTruePeakTaps>, 3> truePeakPhase {};
    std::array<std::array<double, kOutRing>, PsolaShifter::kMaxChannels> processedRing {}, bypassRing {};
    std::array<double, kOutRing> gainRequired {}, gainHeld {};
    int outPos = 0;

    double gIn = 1.0, gOut = 1.0, mixNow = 1.0, bypassMix = 0.0;
    double gInTarget = 1.0, gOutTarget = 1.0, aGain = 0.0, bypassStep = 0.0;
    long long sampleIndex = 0;
    // MIDI output of the melody: the note being held (-1: none), voiceless frames since it was last heard, and a queue of
    // events waiting for the output sample at which they are heard.
    int melodyNote = -1, melodyGap = 0;
    PitchWarp warp;            // the tuning: the note logic sees equal-tempered pitches (MATHEMATICAL_MODEL 4.1b)
    HarmonyVoices harmony;
    double gridOffset = 0.0;   // reference offset of the planner's semitone grid
    double lastRealShift = 0.0;
    std::array<MelodyEvent, 256> melodyQueue {};
    int melodyHead = 0, melodyCount = 0;
    void pushMelody (long long sample, int note, int velocity, bool on) noexcept;
    double sumIn = 0.0, sumOut = 0.0;
    int statusCounter = 0, statusInterval = 4800, levelCount = 0;
    bool resetKeyRequested = false;
    std::atomic<bool> forgetSingerRequested { false }, recallRequested { false };
    TripleBuffer<SongMemory> memoryOut, memoryIn;
    void applyMemory() noexcept;

    // On the heap: together they are a third of a megabyte.
    const std::unique_ptr<SpscFifo<CorrectionFrame, 512>> frames = std::make_unique<SpscFifo<CorrectionFrame, 512>>(); // 1.3 s of frames for a GUI polling at 30 Hz
    const std::unique_ptr<SpscFifo<CaptureFrame, 8192>> capture = std::make_unique<SpscFifo<CaptureFrame, 8192>>();    // ~20 s of capture for a message thread polling at 10 Hz
    const std::unique_ptr<SpscFifo<TrackFrame, 512>> trackCapture = std::make_unique<SpscFifo<TrackFrame, 512>>();       // ~25 s
    const std::unique_ptr<SpscFifo<KeyFinder::Sung, 256>> sung = std::make_unique<SpscFifo<KeyFinder::Sung, 256>>();
    long long sungCount = 0;
    SnapshotBuffer<StudioPlan>* studioPlans = nullptr;
    TimelineMap timeline;
    bool transportPlaying = false;
    double transportSeconds = 0.0;
    std::atomic<bool> captureOn { false };
    TripleBuffer<ZviaStatus> status;
    FormantAnalyzer formants;
    TripleBuffer<FormantSnapshot> formantStatus;
    std::atomic<bool> formantsAsked { false };
    int formantHold = 0; // samples for which they are still measured
    VoiceCalibration calibration;
    TripleBuffer<CalibrationResult> calibrationStatus;
    std::atomic<double> calibrationRequest { 0.0 };
};

} // namespace zygote::tune
