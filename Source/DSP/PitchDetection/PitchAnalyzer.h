#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/RealFft.h"
#include "DSP/PitchDetection/PolyphonyAnalyzer.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Core/Svf.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** One decided analysis frame of the ZVIA Multi-Estimator Pitch Consensus (MEPC). */
/** Phonation estimate of a frame (docs/MATHEMATICAL_MODEL.md section 4.6). */
enum class VoiceState : std::uint8_t
{
    Unvoiced = 0,
    Modal,      // regular voice, balanced H1-H2
    Breathy,    // audible aspiration: low harmonics-to-noise ratio
    Head,       // head voice / falsetto: dominant fundamental (large H1-H2)
    Fry         // vocal fry / creak: very low, irregular pulses (no musical pitch)
};

struct PitchFrame
{
    long long centreSample = 0;  // host-rate sample index the estimate refers to
    double f0Hz = 0.0;           // decided F0, 0 when unvoiced
    double cents = 0.0;          // 1200 log2(f0 / fref) (MIDI cents), valid when voiced
    double confidence = 0.0;     // 0..1, calibrated by benchmarks (docs/VALIDATION.md)
    double voicing = 0.0;        // 0..1 voicing probability
    bool voiced = false;         // decision with hysteresis
    double periodicity = 0.0;    // 1 - CMNDF at the best lag
    double harmonicity = 0.0;    // normalised harmonic-minus-interharmonic evidence of the decision
    double levelDb = kFloorDb;   // frame level (analysis band)
    double yinHz = 0.0;          // preferred F0 of each estimator alone (diagnostics, agreement)
    double nccfHz = 0.0;
    double spectralHz = 0.0;
    int candidates = 0;
    bool outOfRange = false;     // a periodic note above the voice range (left uncorrected)
    double interHarmonic = 0.0;  // inter-harmonic / harmonic magnitude ratio of the decision
    bool polyphonic = false;     // the decision looks like two notes (missing fundamental, sparse harmonics)
    VoiceState voiceState = VoiceState::Unvoiced;
    bool ensemble = false;       // unison ensemble (choir, doubled takes): one note, several voices
    int notes = 1;               // notes found by the multi-F0 analysis (long window)
    double h1h2Db = 0.0;         // level of the fundamental minus the second harmonic
    double hnrDb = 0.0;          // harmonics-to-noise ratio from the periodicity, 10 log10(r / (1 - r))
    // rule inputs (diagnostics of the voicing context rules and the octave correction)
    double ihrLow = 0.0;         // inter-harmonic ratio of the first three harmonics only
    double halfPeak = 0.0;       // peaks half-way between the harmonics over their quarter-point valleys
    double octaveCorr = 0.0;     // correlation at half the period of the decision (one octave above it)
    double oddEven = 0.0;        // dB, odd harmonics of the decision over its even ones (the voice an octave above)
    double zcr = 0.0;            // zero crossings per sample of the analysis frame
    double levelToVoiceDb = 0.0; // level relative to the voice's running peak (4 dB/s decay)
    double offRegister = 0.0;    // octaves between the decision and the voice's running register
    bool octaveCorrected = false; // the decision was halved (an octave-up error)
    bool octaveHeld = false;      // the decision was doubled (an octave-down error, a period doubling)
    double nowHz = 0.0;          // Live tracking: the pitch LiveTracking::targetSeconds before the newest sample (0 = none)
    double nowQuality = 0.0;     // 0..1, periodicity evidence of the short window behind nowHz
};

/** Low-delay pitch for the Live correction (docs/MATHEMATICAL_MODEL.md 10.3). The decision (voicing, octave)
    needs a window sized for the lowest note, centred ~20 ms in the past with a wide range; once it is
    known, a window of a few periods of the note being sung, taken from the newest samples, measures the
    pitch a few ms in the past, and its slope carries it to the sample the engine is about to play. */
struct LiveTracking
{
    bool enabled = false;
    double targetSeconds = 0.0; // the time of interest, before the newest sample (the engine's mean delay)
    double periods = 1.0;       // comparison window in periods ...
    double minSeconds = 0.002;  // ... and at least this long
    int slopeFrames = 3;        // frames of the slope regression
    double damping = 1.0;       // share of the extrapolation that is applied ...
    double maxLeadCents = 12.0; // ... and its limit: where the pitch jumps, a prediction runs past the note
};

struct PitchAnalyzerSettings
{
    double minHz = 70.0;         // voice-profile range
    double maxHz = 1100.0;
    int lookaheadFrames = 0;     // fixed-lag decoding depth, 0 = causal decisions
    double hopSeconds = 0.0025;
    /** Robustness rules (research ablations; 1, 2, 4 and 8 on in the plug-in): 1 out-of-range,
        2 inter-harmonic, 4 missing-fundamental interval patterns, 8 multi-F0 polyphony, 16 second
        harmonic series. Research variants: 32 inter-harmonic rule only for harmonic lock, 64
        out-of-range without the empty-subharmonic test (0.3.0), 128 interval patterns without
        multi-F0 confirmation (0.3.0). */
    // 16 (second harmonic series) is off: it fired on reverb tails of real singing. 256: voicing context
    // rules (voiced consonants and note edges kept, quiet and off-register noise dropped); 512: octave-up
    // decisions corrected. Both on since 0.4.1. 1024: the octave is held through period doublings
    // (octave-down errors), on since 0.5.0.
    int checks = 0x70F;
    bool legacyTransforms = false; // sessions saved before 0.5.0: the complex transforms of 0.4.1, for identical output
    LiveTracking live;           // never changes the decision itself, only fills PitchFrame::nowHz
};

/** ZVIA Multi-Estimator Pitch Consensus (docs/MATHEMATICAL_MODEL.md section 2).

    Per hop, on a decimated analysis signal (16-24 kHz):
      E1  YIN cumulative-mean-normalised difference d'(tau)       (de Cheveigne & Kawahara 2002)
      E2  normalised cross-correlation phi(tau)                   (as in RAPT, Talkin 1995)
      E3  harmonic-minus-interharmonic spectral evidence S(f)      (SWIPE-style kernel idea,
          Camacho & Harris 2008: positive weight at harmonics, negative between them)
    share one FFT-based correlation; candidates are the d' minima, the phi maxima and the octave
    relatives of the best ones. Each candidate gets an emission cost
        J(f) = 0.4 min(d', 1) + 0.2 min(1 - phi, 1) + 0.4 E_S(f) + E_dip(f)
    and frames are linked by a continuity cost in cents with an explicit octave-jump term. With
    lookahead L > 0 a fixed-lag Viterbi decides frame t - L from frames up to t; with L = 0 the
    decision is causal. Voicing combines periodicity and level above a tracked floor, with
    hysteresis; confidence combines voicing, the decision's cost and estimator agreement.
    prepare() allocates; pushSample() never does. Deterministic. */
class PitchAnalyzer
{
public:
    static constexpr int kMaxCandidates = 12;
    static constexpr int kMaxLookahead = 64;
    static constexpr int kFifoSize = 64;

    void prepare (double sampleRate, const PitchAnalyzerSettings& settings);
    void reset() noexcept;

    /** Feeds one host-rate sample of the mono analysis signal. */
    void pushSample (double x) noexcept;

    /** Next decided frame, oldest first. */
    bool popFrame (PitchFrame& frame) noexcept;

    /** Samples between the newest input sample and the centre of the frame decided at that time. */
    [[nodiscard]] int getAnalysisDelaySamples() const noexcept;
    /** Latest multi-F0 / ensemble analysis (diagnostics). */
    [[nodiscard]] const PolyphonyAnalyzer::Result& getPolyphony() const noexcept { return poly.result(); }
    /** Live tracking: how far before the newest sample the engine is reading (PitchFrame::nowHz). */
    void setLiveTarget (double seconds) noexcept { settings.live.targetSeconds = seconds; }
    [[nodiscard]] int getHopInputSamples() const noexcept { return hop * decimation; }
    [[nodiscard]] double getAnalysisRate() const noexcept { return analysisRate; }
    [[nodiscard]] int getDecimationFactor() const noexcept { return decimation; }
    [[nodiscard]] const PitchAnalyzerSettings& getSettings() const noexcept { return settings; }

private:
    struct Candidate
    {
        double hz = 0.0, tau = 0.0, cmndf = 1.0, nccf = 0.0, spectral = 0.0, emission = 1.0, ihr = 0.0;
        bool fromDip = false;
        bool chordLike = false;   // missing fundamental with a sparse harmonic pattern (an interval)
        bool secondSeries = false; // a second strong harmonic series beside this F0
        double h1h2 = 0.0;      // dB, from the compressed spectrum of the candidate's own frame
        double ihrLow = 1.0, halfPeak = 0.0; // see PitchFrame
        double octaveCorr = 0.0, oddEven = 0.0;
    };

    struct Frame
    {
        std::array<Candidate, kMaxCandidates> c {};
        std::array<double, kMaxCandidates> cum {};
        std::array<int, kMaxCandidates> back {};
        int count = 0;
        bool linked = false;       // connected to the previous frame in the trellis
        long long centre = 0;
        double voicing = 0.0, periodicity = 0.0, levelDb = kFloorDb;
        double yinHz = 0.0, nccfHz = 0.0, spectralHz = 0.0;
        bool aboveRange = false;
        bool polyphonic = false, ensemble = false; // multi-F0 analysis (latest long window)
        int notes = 1;
        double polyMainHz = 0.0;                    // dominant F0 of the long window
        double zcr = 0.0;
    };

    void analyse() noexcept;
    void addCandidate (Frame& f, double tau, bool fromDip) noexcept;
    [[nodiscard]] double interpolate (const std::vector<double>& v, double tau) const noexcept;
    [[nodiscard]] double spectralEvidence (double hz, double* interHarmonic = nullptr) const noexcept;
    [[nodiscard]] bool chordPattern (double hz) const noexcept;
    [[nodiscard]] bool secondVoice (double hz) const noexcept;
    [[nodiscard]] double magnitudeAt (double hz) const noexcept;
    [[nodiscard]] static double transitionCost (double fromHz, double toHz) noexcept;
    void emit (const Frame& f, int chosen) noexcept;

    PitchAnalyzerSettings settings;
    double fs = 48000.0, analysisRate = 24000.0;
    int decimation = 2;
    Decimator decimator;

    int tauMin = 2, tauMax = 300, window = 300, corrLen = 600, specLen = 800, hop = 60;
    void newestOf (int count, double* to) const noexcept;

    std::vector<double> ring;
    int ringMask = 0, ringWrite = 0;
    long long decimatedCount = 0, inputCount = 0;
    int hopCounter = 0;

    RealFft corrFft, specFft; // every sequence analysed is real: real FFTs, about a quarter of the work
    std::vector<double> realA, realB, realS, corr;
    std::vector<std::complex<double>> specA, specB, specS;
    Fft corrFftLegacy, specFftLegacy; // legacyTransforms: the complex transforms of 0.4.1 - 0.6.0
    std::vector<std::complex<double>> bufA, bufB, bufS;
    std::vector<double> frameBuf, prefix, cmndf, nccf, magnitude, hann;
    double magnitudeMean = 0.0;
    double voicedPeakDb = -200.0; // peak level of clearly periodic frames, 4 dB/s decay
    double registerLog2 = 0.0;    // running register of the voice (log2 Hz, 1 s), from confident frames
    int registerFrames = 0;       // confident frames so far (cumulative mean while the 1 s mean warms up)
    static constexpr int kRegisterMin = 20; // 50 ms of confident voice before the register is trusted
    // Octave hold: the run of continuous decisions being emitted, and how it started.
    enum class RunStart : std::uint8_t { Other, OctaveDrop, Onset };
    [[nodiscard]] bool holdOctave (const Candidate& c, double off) noexcept;
    static constexpr int kDropEntry = 13, kOnsetEntry = 4; // frames in which a hold may start
    RunStart runStart = RunStart::Other;
    double runHz = 0.0;           // the last decision, before the hold (0 = no voiced frame yet)
    int runAge = 0;               // voiced frames since the run started
    int unvoicedFrames = 0;       // frames since the last voiced one
    bool runHeld = false;
    // ... and whether the voice holds notes: share of its frames whose last 100 ms stay within a semitone.
    static constexpr int kSteadyFrames = 40;
    std::array<double, kSteadyFrames> steadyCents {};
    int steadyCount = 0, steadyPos = 0, noteFrames = 0;
    double noteShare = 0.0;
    bool lastHalved = false;
    double lastRawHz = 0.0;       // the uncorrected decision of the previous voiced frame
    struct Neighbour
    {
        double hz = 0.0, voicing = 0.0, ihr = 1.0;
    };
    static constexpr int kContext = 4; // frames of context on each side (10 ms)
    std::array<Neighbour, kContext> recent {}, ahead {};
    int recentPos = 0, aheadCount = 0;

    // Live tracking: recent short-window estimates (newest last), continuous in pitch.
    void trackNow (PitchFrame& out, double decisionHz) noexcept;
    static constexpr int kNowHistory = 12;
    std::array<double, kNowHistory> nowCents {}, nowAge {}; // cents, and how far before its frame each was centred (s)
    int nowCount = 0;
    std::vector<double> nowBuffer; // the newest samples, newest first
    double frameZcr = 0.0;

    std::array<Frame, kMaxLookahead + 1> trellis {};
    int trellisHead = -1, framesSeen = 0, lag = 0;

    std::array<PitchFrame, kFifoSize> fifo {};
    int fifoRead = 0, fifoWrite = 0;

    double floorDb = -80.0;
    double voicedLevelDb = 0.0;
    bool voicedLevelValid = false;
    bool lastVoiced = false;
    double lastVoicedHz = 0.0;
    PolyphonyAnalyzer poly;
    int polyCounter = 0;
    int intervalRun = 0;
    bool intervalState = false;
};

} // namespace zygote::tune
