#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Resynthesis/Tracks.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** ZVIA spectral resynthesis: a real-time phase-locked phase vocoder that shifts the pitch of the whole
    spectrum by moving spectral peaks (Laroche & Dolson, WASPAA 1997 and 1999) and keeps the spectral
    envelope (true envelope, Imai & Abe 1979; Roebel & Rodet 2005). It is the safety-net engine for
    material where the period-based engines are unreliable (uncertain voicing, bleed, polyphonic
    leakage, exotic effects): it needs no pitch marks and its cost does not depend on the shift. Same
    interface as PsolaShifter, so the orchestrator can swap engines.

    STFT (streaming, fixed latency)
      N = 2^round(log2(2048 fs / 48000)) (2048 at 44.1/48 kHz, 4096 at 88.2/96 kHz), hop H = N/4 (75 %
      overlap: fractional shifts need it, LD 1999), periodic Hann w(i) = 1/2 - 1/2 cos(2 pi i / N).
      Frame u covers input [e_u - N + 1, e_u] with e_u = u H - 1, centre c_u = e_u - N/2 + 1, and is
      transformed zero-phase (time origin at c_u):  X_u(k) = sum_tau w(tau + N/2) x(c_u + tau) e^{-2 pi j k tau / N}.
      Synthesis: y(t) = (2/3) sum_u w(t - c_u + N/2) IDFT{Y_u}(t - c_u); sum_u w^2 = 3/2 at 75 %, so
      Y = X is perfect reconstruction. Latency L = max(requested, N): frames are analysed at
      e = now - (L - N), so latency beyond N becomes lookahead for the analysis / plan tracks.

    Peaks and regions of influence (on the mid signal: every channel shares them, so the stereo image
    and the inter-channel phases are kept)
      M(k) = |X_mid(k)|; peak where M(k) > M(k-1), M(k-2) and M(k) >= M(k+1), M(k+2), above max M - 90 dB;
      region of a peak = bins down to the spectral minimum between it and its neighbours.
      Peak frequency (bins): phase-vocoder estimate when the previous frame is continuous,
        f_p = k_p + (N / 2 pi H) princarg(arg X_u(k_p) - arg X_{u-1}(k_p) - 2 pi k_p H / N)   (bias-free
        on stationary partials, so shifted harmonics stay exactly harmonic), otherwise a parabola
        on ln M around k_p.

    Pitch shift in the frequency domain (LD 1999), r = 2^(cents/1200), for every region p:
      D_p = (r - 1) f_p,  d_p = round(D_p),  e_p = D_p - d_p,
      Y(k + d_p) += X(k) G_p(k) e^{j phi_p}   for every bin k of region p (bins below 0 Hz are folded
      back conjugated, bins above Nyquist dropped). The region keeps its analysis phases (identity
      phase locking, LD 1997: vertical coherence inside the region) and turns as one block:
        phi_p(u) = phi_q(u-1) + pi (D_q(u-1) + D_p(u)) H / N,
      q = the previous frame's region that contained bin k_p (peak tracking; trapezoidal phase
      advance, so consecutive frames agree in the middle of their overlap even while the shift
      moves). The integer bin move and the exact phase advance render the fractional part e_p;
      the overlap-add then loses 0 .. 0.85 dB (|e| = 0 .. 0.5), compensated per region by
      1 / g(e), g(e) = < |sum_u w^2(tau_u) e^{-2 pi j e tau_u / N}| / sum_u w^2(tau_u) > (tabulated
      at prepare). Cost is independent of the shift.

    Formant (spectral-envelope) preservation
      E = true envelope of ln M: start A = max(ln M, hull), hull = linear interpolation (in ln) of the
      peaks that dominate +-F0/2; V = cepstral smoothing of A with cutoff n_c = fs / (2 F0) (the
      harmonic sampling limit) and a raised-cosine taper over [0.6 n_c, n_c]; repeat A <- max(A, V),
      V <- smooth(A) until every bin within 60 dB of the maximum is at most 1 dB above V (<= 3 passes).
      F0 is the analysis F0 at c_u, or sqrt(minHz maxHz) when unvoiced (smooth, conservative envelope).
      Gain: G_p(k) = exp(clamp(V((k + d_p) / beta) - V(k), -50 dB, +30 dB)) / g(e_p), i.e.
        |Y| = shifted(|X| / E) E(f / beta)     (beta = 1 keeps the formants, beta > 1 raises them).
      The envelope ratio redistributes energy across the spectrum; a frame gain
      sqrt(sum |X|^2 / sum |X G_env|^2) over the mapped bins (lightly smoothed) keeps the total level.

    Transients (onset-anchored phase reset, in the spirit of Roebel, DAFx 2003)
      A causal high-frequency-content flux detector runs on the mid input: the energy of the first
      difference (HFC weighting ~ w^2) in blocks of B = 1.33 ms is compared with the mean of the
      previous 8 blocks; a jump >= +10 dB above a -100 dB floor is an onset (50 ms refractory), dated
      at the first sample of the block that exceeds the per-sample threshold. A frame whose centre
      lies within [-H/2, 3H/2) of an onset t_on is an onset frame: each region whose energy rose by
      >= 6 dB against the last pre-onset frame (a per-region spectral flux) restarts its phase from
        phi_p = -2 pi d_p (t_on - c_u) / N,
      which puts every region in phase at the onset instant (the attack stays sharp and its
      pre-onset parts keep cancelling); regions dominated by sustained partials keep their tracked
      phase (no glitch on held notes). Accumulation continues from there, so later frames stay
      coherent with the onset frame. Silent frames (< -120 dBFS) reset all phases.
      Pre-echo limiter: the narrow regions (~F0 wide) spread an attack over a few ms on both sides
      and the shifted regions no longer cancel before it. Onsets are known L samples before they
      reach the output, so in the 1.25 H preceding each onset the output power (1 ms one-pole) is
      capped at 4x (+6 dB) the latency-aligned input power: a pitch shifter never needs to be louder
      than its input there, so the gain only acts on pre-echo.

    Transparency: with shift 0 and beta 1 and no accumulated phase the frame is passed through
    (perfect reconstruction, only FFT rounding). After a shifted passage the region phases are
    unwound towards 0 at 0.02 rad per frame (a 0.3 Hz offset at 48 kHz, inaudible) and reset at
    onsets and silences, so the engine returns to an exact identity.

    Real time: every buffer is allocated in prepare(); process() never allocates, locks or does I/O;
    double precision, deterministic; non-finite inputs are replaced by zero. Mono or stereo. */
class SpectralShifter
{
public:
    static constexpr int kMaxChannels = 2;

    void prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples);
    void reset() noexcept;
    /** Sessions saved before 0.5.0: the transforms of 0.4.1 (identical output); otherwise the fast FFT path. */
    void setLegacy (bool on) noexcept
    {
        legacy = on;
        fftHalf.setFast (! on);
    }

    /** Pushes input sample n (all channels plus the mono analysis value) and writes output sample
        n - latency. f0 gives the analysis F0 at input times; shift the planned transformation. */
    void process (const double* input, double mono, double* output, const F0Track& f0, const ShiftTrack& shift) noexcept;

    /** Input delayed by the latency (the dry path of the consonant-preservation crossfade). */
    [[nodiscard]] double delayedInput (int channel) const noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }
    [[nodiscard]] static int minimumLatency (double sampleRate, double minHz) noexcept;

    /** STFT window (= FFT) length used at a sample rate. */
    [[nodiscard]] static int windowLength (double sampleRate) noexcept;
    [[nodiscard]] int getWindowLength() const noexcept { return n; }
    [[nodiscard]] int getHopLength() const noexcept { return hop; }

    /** Diagnostics and tests: onsets found so far; transient processing can be switched off. */
    [[nodiscard]] long long getOnsetCount() const noexcept { return onsetsDetected; }
    void setTransientProcessing (bool enabled) noexcept { transients = enabled; }

    /** Spectral-envelope processing on top of the formant ratio (docs/MATHEMATICAL_MODEL.md 8.1):
        contrast in [-1, 1] scales the log envelope around its mean over 100 Hz - 8 kHz (-1 flat,
        +1 formant peaks doubled in dB); freeze holds the envelope captured from the next voiced
        frame (the timbre / vowel stays while the pitch moves). Off: exact previous behaviour. */
    void setEnvelopeProcessing (double contrast, bool freeze) noexcept
    {
        envContrast = std::clamp (contrast, -1.0, 1.0);
        envFreeze = freeze;
    }
    [[nodiscard]] bool isEnvelopeFrozen() const noexcept { return frozenValid; }

private:
    using Complex = std::complex<double>;
    static constexpr int kBlockRing = 16;
    static constexpr int kOnsetRing = 32;
    static constexpr int kFracTable = 65;

    void detectOnset (double monoIn) noexcept;
    void processFrame (long long frameEnd, const F0Track& f0, const ShiftTrack& shift) noexcept;
    void passThrough() noexcept;
    void transform (double ratio, double beta, double f0Hz, double centre, double maxMag, bool voiced) noexcept;
    [[nodiscard]] bool transientRegion (int p) const noexcept;
    [[nodiscard]] int findPeaks (double maxMag) noexcept;
    [[nodiscard]] double peakFrequency (int k, bool usePhase) const noexcept;
    void estimateEnvelope (double f0Hz, double maxMag) noexcept;
    void smooth (const double* a, double* v) noexcept;
    void setLifter (int cutoff) noexcept;
    void realForward (const double* x, Complex* spectrum) noexcept;
    void realInverse (const Complex* spectrum, double* x) noexcept;
    void realEvenTransform (const double* halfSequence, double* halfOut) noexcept;
    [[nodiscard]] double fractionalGain (double e) const noexcept;
    [[nodiscard]] long long onsetNear (double centre) const noexcept;
    [[nodiscard]] bool onsetAhead (long long t) const noexcept;

    // configuration
    double fs = 48000.0, minF0 = 70.0, maxF0 = 1100.0, defaultF0 = 277.0;
    int channels = 1, latency = 0, extra = 0;
    int n = 2048, half = 1024, hop = 512;
    int block = 64, refractory = 2400, minCutoff = 6, maxCutoff = 1000;
    double windowPower = 768.0, levelCoefficient = 0.5;
    bool transients = true;

    // streaming state
    std::array<std::vector<double>, kMaxChannels> in, ola;
    std::vector<double> monoRing;
    long long mask = 0, now = -1;

    // transforms and spectra
    Fft fftHalf;
    bool legacy = false;
    std::vector<Complex> twiddle, work;
    std::vector<double> twiddleRe, twiddleIm, splitRe, splitIm; // the same in two arrays, for the vector kernels
    std::vector<double> window, synthesisWindow, frame, evenScratch;
    std::array<std::vector<Complex>, kMaxChannels> spectrum, output;
    std::vector<Complex> monoSpectrum, previousMono;
    std::vector<double> magnitude, referenceMagnitude;

    // envelope
    std::vector<double> logMagnitude, envelopeA, envelopeV, logTarget, hull, dilated, cepstrum, lifter, frozenV;
    double envContrast = 0.0;
    bool envFreeze = false, frozenValid = false;
    int freezeVoicedFrames = 0; // consecutive voiced frames before the capture (settled note)
    std::vector<int> dequeIndex;
    int lifterCutoff = -1;

    // peaks, regions, tracked phases
    std::vector<int> peakBin, regionLo, regionHi, peakMove;
    std::vector<double> peakDelta, peakPhase, peakGain;
    std::vector<double> previousPhase, previousDelta, currentPhase, currentDelta;
    bool phasesZero = true, previousValid = false, referenceValid = false;
    double levelGain = 1.0;
    std::array<double, kFracTable> fracGain {};

    // onset detector
    std::array<double, kBlockRing> blockEnergy {};
    std::array<long long, kOnsetRing> onsets {};
    double blockSum = 0.0, loudThreshold = 0.0, previousMonoSample = 0.0;
    double gatePowerIn = 0.0, gatePowerOut = 0.0, gateCoefficient = 0.02;
    int preEchoSpan = 640;
    long long blockFirstLoud = -1, refractoryUntil = 0, onsetsDetected = 0;
    int blockPos = 0, blockHead = 0, blockFill = 0, onsetHead = 0, onsetCount = 0;
};

} // namespace zygote::tune
