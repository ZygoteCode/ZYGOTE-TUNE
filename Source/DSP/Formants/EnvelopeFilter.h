#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/RealFft.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Core/Svf.h"
#include "DSP/Formants/GrainEqualiser.h"
#include "DSP/Resynthesis/PsolaShifter.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** Constants of the harmonic envelope used by the Live engine. */
struct LiveFormants
{
    bool enabled = true;           // off = up to 0.4.1: the formants follow the pitch
    int hop = 256;                 // samples between two filter designs at 44.1 / 48 kHz (scaled with the rate)
    double smoothSeconds = 0.008;  // time constant of the log envelope
    double dipDb = 12.0;           // a harmonic counts at most this far below the mean of its neighbours
    double fromCents = 20.0;       // pitch shift below which the formants are left where the engine puts them ...
    double fullCents = 50.0;       // ... and above which they are fully put back (up to 0.7.0: 40 and 100)
    double trim = 1.0;             // share of the pitch drift of the moving filter that the engine takes back
    double exactCents = 50.0;      // formants to be moved back by up to this: the gain is worked out for the harmonics that come out, straight in between ...
    double wholeCents = 150.0;     // ... and from here on at every frequency, as always up to 0.7.0 (0: only so)
};

/** Constants of what the voice engine gives back to its grains (GrainEqualiser). */
struct GrainConstants
{
    double smoothSeconds = 0.012;             // time constant of the gains
    int centre = 124;                         // samples at 48 kHz: half the length of the zero-phase filter
    double soft = 0.25;                       // share of that half that fades out
    double fromCents = 5.0, fullCents = 15.0; // no correction this small loses anything ... and from here on all of it is given back
};

/** Engine-independent spectral-envelope processing for the period-based engines (PSOLA, HNM) and the
    Live engine: Formant Contrast and Formant Freeze, and for Live the formant position itself, as a
    time-varying minimum-phase FIR on the engine output (docs/MATHEMATICAL_MODEL.md section 8.3).

    Live resamples, which moves the whole envelope by the pitch ratio r: E_out(f) = E_in(f / r). The
    gain ln E_in(f / beta) - ln E_in(f / r) puts it where the formant ratio beta asks. An LPC envelope
    of a high voice follows its harmonics instead of its formants, so Live draws the envelope through
    the harmonics themselves, measured on exactly the two newest periods. A tone without harmonics (a whistle) has no formants and is
    left alone, and so are the unvoiced segments.

    Every kHop output samples the input envelope is estimated around the input sample that is
    leaving the engine latency (LPC of order 18 at ~16 kHz on a 32 ms Hann window, so the filter is
    aligned with the audio it shapes and adds no latency), warped by the formant ratio beta the
    engine applies (E_out(f) = E_in(f / beta)). Target: T = E_out, or the frozen envelope (captured
    after 6 consecutive voiced updates, also warped); contrast scales T around its linear trend in
    log frequency over 150 Hz - 6 kHz (formant peaks sharpened or flattened, overall tilt kept).
    Gain ln G = T' - E_out, tapered to 0 below 80 Hz and above 7.5 kHz, energy-neutral over
    300 Hz - 4 kHz, limited to -24 / +18 dB; minimum-phase FIR (folded real cepstrum, 512-point
    grid, 256 taps, twice as many above 100 kHz); coefficients interpolated towards each new design sample by sample. Off:
    bit-exact pass-through. Real time: no allocation after prepare(). */
class EnvelopeFilter
{
public:
    static constexpr int kMaxTaps = 512;  // 256 up to 100 kHz, 512 above
    static constexpr int kMaxGrid = 1024; // twice the taps
    static constexpr int kHop = 256;
    static constexpr int kMaxChannels = 2;

    void prepare (double sampleRate, int numChannels, int latencySamples);
    void prepareLive (double sampleRate, int numChannels, const LiveFormants& constants);
    /** The voice engine since 0.8.0: a filter that turns no phase (symmetric, so a gain that moves cannot bend the pitch). It delays by
        the value returned, by which the engine must run ahead (PsolaShifter::setAhead). Off the audio thread, after prepare(). */
    int prepareVoice (const GrainConstants& constants) noexcept;
    void reset() noexcept;
    void setProcessing (double contrast, bool freeze) noexcept
    {
        envContrast = std::clamp (contrast, -1.0, 1.0);
        envFreeze = freeze;
        if (! freeze)
        {
            frozenValid = false;
            voicedUpdates = 0;
        }
    }

    /** True while filtering (including the fade back to identity after switching off). */
    [[nodiscard]] int designAhead() const noexcept { return hop; }
    [[nodiscard]] bool isActive() const noexcept { return envContrast != 0.0 || envFreeze || ! identity; }
    [[nodiscard]] bool isFrozen() const noexcept { return frozenValid; }

    /** Engine input (mono, AC) of the current sample. */
    void pushInput (double monoIn) noexcept;

    /** Filters the engine output of the current sample in place. beta: formant ratio the engine
        applies to that sample; voiced: analysis voicing at that sample. */
    void process (double* io, int numChannels, double beta, bool voiced) noexcept
    {
        run (io, numChannels, beta, beta, voiced, 0.0, envContrast != 0.0 || envFreeze);
    }

    /** The same for the Live engine, which moves the envelope by its pitch ratio: beta is the formant
        ratio wanted, f0Hz the pitch of the input (0 when unvoiced: the filter fades to identity). */
    void processLive (double* io, int numChannels, double beta, double pitchRatio, double f0Hz) noexcept
    {
        if (! (f0Hz > 0.0))
            voicedUpdates = 0;
        run (io, numChannels, beta, pitchRatio, f0Hz > 0.0, f0Hz,
             f0Hz > 0.0 && (envContrast != 0.0 || envFreeze || std::abs (beta - pitchRatio) > 1.0e-5));
    }

    /** The same for the voice engine since 0.8.0: besides contrast and freeze it gives back what the grains lose at the new pitch
        (GrainEqualiser). beta, pitchRatio: of the sample heard designAhead() later, when a filter designed now is fully in place. A
        correction of less than 5 cents loses nothing that could be heard and passes untouched. */
    void processVoice (double* io, int numChannels, const PsolaShifter& engine, double beta, double pitchRatio, bool voiced) noexcept;

    /** Factor for the pitch ratio of the Live engine: a filter that changes turns the phase of every
        harmonic, which bends the pitch by a few cents; the engine bends it back. 1 at rest. */
    [[nodiscard]] double pitchTrim() const noexcept { return trimRatio; }

    /** The part of the current output below 20 Hz, which passed unfiltered. */
    [[nodiscard]] double subsonicPart (int channel) const noexcept { return low[(std::size_t) channel]; }

private:
    void updateTrim (double outputHz, bool wanted) noexcept;
    void run (double* io, int numChannels, double beta, double engineBeta, bool voiced, double f0Hz, bool wanted) noexcept;
    void design (double beta, double engineBeta, bool voiced, bool wanted, double f0Hz) noexcept;
    void designVoice (double beta, bool voiced, bool wanted) noexcept;
    bool shape (double beta, double engineBeta, bool voiced, double f0Hz) noexcept; // ln gain of contrast, freeze and the Live formants
    void build (double f0Hz, double engineBeta) noexcept;                           // the FIR of logGain
    bool lpcEnvelope() noexcept;                  // fills logEnv; false: not enough input or silence
    bool harmonicEnvelope (double f0Hz, bool draw) noexcept; // same, and sets envWeight; draw: also between the harmonics, in logEnv
    [[nodiscard]] double warped (const std::array<double, kMaxGrid / 2 + 1>& env, int k, double inverseBeta) const noexcept;

    double fs = 48000.0;
    int channels = 1, latency = 0;
    int decimation = 3;
    double lpcRate = 16000.0;
    Decimator decimator;
    std::vector<double> ring;
    int ringMask = 0;
    long long inputCount = 0, decimatedCount = 0;

    static constexpr int kOrder = 18;
    static constexpr int kWindow = 512;
    std::array<double, kWindow> hann {};
    int envBins = 0;                        // grid bins below 0.45 of the LPC rate ...
    std::vector<double> cosTable, sinTable; // ... and their cos / sin (w i), i = 0..kOrder
    std::array<double, kMaxGrid / 2 + 1> logEnv {}, logFrozen {}, logGain {};
    std::array<double, kMaxGrid / 2 + 1> gridOctave {}, contrastBand {}, gainBand {}; // log2 f and the two frequency tapers
    bool frozenValid = false;
    int voicedUpdates = 0;

    static constexpr int kHarmonicFft = 512; // points in two periods
    static constexpr int kMaxHarmonics = 120;
    static constexpr int kInterpTaps = 12, kInterpPhases = 64;
    RealFft harmonicFft;
    std::array<double, kHarmonicFft> harmonicIn {};
    std::array<std::complex<double>, kHarmonicFft / 2 + 1> harmonicSpec {};
    std::vector<double> interpTable;
    std::array<double, kHarmonicFft> harmonicCos {};
    LiveFormants tuning;
    bool liveMode = false;    // prepared by prepareLive
    bool envHarmonic = false; // logEnv holds a harmonic envelope (smoothed over time)
    bool envDrawn = false;    // ... of the last design
    double envWeight = 1.0;   // 0 for a tone without harmonics
    std::array<double, kMaxHarmonics + 1> harmonicLevel {}, harmonicPhase {}; // input level (ln), phase of the current design
    std::array<double, kMaxHarmonics + 2> lineLevel {};                       // the same, dips filled, smoothed over the designs
    int lineCount = 0;
    std::array<double, kMaxHarmonics + 1> harmonicPower {};                    // exp (2 harmonicLevel)
    std::array<double, 32> tailTaper {};                                       // raised cosine over the last 32 taps
    int harmonicCount = 0;
    double trimRatio = 1.0;

    RealFft fft;                                            // the cepstral design, all of it on real sequences
    std::array<double, kMaxGrid> cepstrum {};
    std::array<std::complex<double>, kMaxGrid / 2 + 1> spectrum {};
    std::array<double, kMaxTaps> hTarget {};                // the newest design
    std::array<float, kMaxTaps> hNow {}, hStart {}, hDiff {}; // the taps in use, moving from hStart by hDiff
    int taps = 256, grid = 512;
    int hop = kHop;             // samples between two designs
    int settleUpdates = 6;      // voiced designs before Freeze captures the envelope (~32 ms)
    int interpStep = 0;         // 0..hop samples of the coefficient interpolation
    bool identity = true;       // current filter is the unit impulse
    bool toIdentity = false;    // the current design fades to it
    int hopCounter = 0;
    std::array<std::array<float, 2 * kMaxTaps>, kMaxChannels> history {}; // newest first, written twice
    std::array<Svf, kMaxChannels> subsonic; // below 20 Hz: passes unfiltered
    std::array<double, kMaxChannels> low {};
    int silentRun = 0, silentNeeded = 32; // Live: samples of digital silence so far, and how many stop the subsonic part
    double lowFade = 1.0, fadeStep = 1.0 / 48.0;
    int historyPos = 0;

    double envContrast = 0.0;
    bool envFreeze = false;

    // The voice engine (processVoice).
    GrainConstants grainTuning;
    const PsolaShifter* grains = nullptr; // during the call only
    GrainEqualiser equaliser;
    int centre = 0, length = 256; // of the zero-phase filter (0: minimum phase); taps in use, a multiple of 8
    std::array<std::vector<double>, kMaxChannels> delayed;                  // exact samples for the way past the filter
    std::array<std::array<double, kMaxTaps>, kMaxChannels> lowDelayed {};
    double grainRatio = 1.0, grainWeight = 0.0;
    double grainLevel = 0.0;                                 // ln, the same at every frequency
    std::array<double, kMaxGrid / 2 + 1> grainGain {};       // ln, smoothed over the designs
    std::array<double, 2 * GrainEqualiser::kMaxHarmonics + 1> grainLines {};
    bool grainRunning = false;
};

} // namespace zygote::tune
