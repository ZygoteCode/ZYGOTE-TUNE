#pragma once

#include "DSP/Core/Fft.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Resynthesis/Tracks.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** ZVIA harmonic-plus-noise resynthesis (HNM family: McAulay & Quatieri 1986, Stylianou 2001), the
    studio-quality pitch shifter. Same interface as PsolaShifter, so the orchestrator can swap them.

    Model. In voiced frames the input of each channel is split into a harmonic part h and a
    residual r = x - h (breath, aspiration, everything above the maximum voiced frequency):

        h(t) = sum_k c(f_k) A_k(t) cos(k Theta(t) + psi_k(t)),      y = x - h + h^ = x + d,

    where h^ is the same harmonic part re-synthesised at the target pitch and d = h^ - h. Only d is
    synthesised: the residual is added back exactly as it was, so at zero shift and beta = 1 the
    engine is an exact identity (d = 0 to rounding) and consonants, breath and noise are untouched.

    Rates. Analysis and synthesis run at an internal rate fs_i = fs / D (D = 1, 2, 4, 8 such that
    fs_i >= 20 kHz): the channels and the mono analysis signal are decimated by linear-phase Kaiser
    windowed-sinc FIRs (cut-off fs_i / 2, M = 12 internal taps per side, beta 10: passband ripple
    < 1e-4 dB to 8 kHz, stopband < -99 dB), and d is interpolated back to fs with the same design.

    Frames. Frame m sits at input time t_m = m H (H = D H_i, H_i ~ 2.5 ms). The F0 track gives
    F0 and the voicing; a frame is voiced when voicing >= 0.5 and F0 is in range.

    Analysis (per frame, all channels at the same frame times and the shared F0):
      1. Time warping. With the local chirp F0(tau) = F0 (1 + kappa tau) (kappa from the F0 track),
         the window covers exactly P = 3 periods: N_w samples at warped phase c_n = -1.5 + 3 n / N_w
         cycles, taken at tau_n = 2 a / (1 + sqrt(1 + 2 kappa a)), a = c_n fs_i / F0, by a 16-tap
         Kaiser windowed-sinc interpolator (polyphase table, complex error < -71 dB up to 0.33 fs_i).
         N_w is the power of two >= 3 (F_max + fs_i / 2) / F0, so nothing aliases onto the band.
         Harmonic k then lies exactly on bin 3k, and with the periodic Hann window the harmonics do
         not leak into each other (its transform vanishes at integer bin offsets >= 2), even under
         vibrato, because the warping removes the frequency modulation inside the window.
      2. F0 refinement (mono signal): time-frequency reassignment with the derivative window,
         d_k = -(N_w / 2 pi) Im(X_w'(3k) / X_w(3k)) bins, robust sequential weighted least squares
         eps = sum w_k 3k d_k / sum w_k 9 k^2 (w_k = |X_w(3k)|^2, outliers |d_k - 3k eps| > 0.75
         rejected), F0 <- F0 (1 + eps), repeated while |eps| > 0.2 % (at most 3 passes, |eps| <= 3 %).
         This keeps the model exact when the F0 track is a few cents off (analyser bias, vibrato lag).
      3. Harmonics (channels, packed two per complex FFT): C_k = (4 / N_w) (-1)^k X(3k) gives the
         amplitude A_k = |C_k| and the phase phi_k at the frame centre, for f_k = k F0 < F_max
         (F_max = 8 kHz, at most 0.4 fs_i). The relative phase psi_k = phi_k - k Theta_m refers to
         the accumulated fundamental phase Theta (Theta_{m+1} = Theta_m + (w_m + w_{m+1}) H_i / 2,
         w = 2 pi F0 / fs_i), so frame-to-frame changes of psi_k are tiny and interpolate linearly.
         Harmonicity: the share of the in-band energy on the harmonic bins (a harmonic puts
         |X(3k)|^2 (1 + 2/4) into bins 3k-1..3k+1, noise ~0.5) must reach 0.6, otherwise the frame
         stays dry (noise, or an F0 interpolated across a voicing boundary of the track).
      4. Deterministic part (breath stays noise): with the periodic Hann window a stationary
         harmonic gives X(3k +- 1) = -X(3k) / 2, so the misfit e_k = |X(3k-1) + X(3k)/2|^2 +
         |X(3k+1) + X(3k)/2|^2 estimates the noise (E[e_k] = 7/6 of the per-bin noise power P).
         With P averaged over +-2 harmonics, snr_k = (|X(3k)|^2 - P) / P and the Wiener weight
         G_k = snr_k / (1 + snr_k) (smoothed over two frames, 0 more than 110 dB below the
         strongest harmonic) scales the modelled amplitude: only G_k A_k is moved, the rest of the
         harmonic band (aspiration, breath, room) stays in the residual at its place.
      5. Spectral envelope: log-amplitude Catmull-Rom interpolation of log G_k A_k across the
         harmonic frequencies, L(f), exact at f_k, bounded to 1 neper around the two neighbours
         (no bulges next to deep notches), held below f_1, -12 dB/octave above f_K, floored
         20 nepers below the strongest harmonic (both sums use the floored values).
      6. System phase (PhaseModel::SourceFilter): Phi(f), the minimum phase of the unweighted
         envelope exp L_raw(f) (real cepstrum on an N_c-point grid, causal folding, FFT back: Im
         of the result). The measured phase splits into excitation and vocal tract:
         eps_k = psi_k - Phi(f_k).

    Transformation (per frame, r = 2^(cents / 1200), formant ratio beta):
         F0^ = r F0,  g_j = j F0^,  A^_j = sqrt(r) c(g_j) exp L(g_j / beta)
         psi^_j = eps_j + Phi(g_j / beta)                      (SourceFilter, the default)
         psi^_j = psi_j                                        (ShapeInvariant)
      The excitation keeps its measured relative phases by harmonic index (shape invariance:
      the glottal pulse keeps its form within the period), the vocal-tract phase stays with the
      formants exactly like the amplitudes do. A source phase is only as trustworthy as its
      harmonic: eps_j enters with w_j = s_j + (1 - s_j) exp(-|cents| / 100), s_j =
      smoothstep(G_j; 0.5, 0.95), the rest continuing eps_{j-1} with the mean excitation group
      delay (also above f_K): a large downward shift maps high, noisy source indices onto strong
      low partials, which would otherwise come out phase-scrambled. sqrt(r) keeps the power of an
      envelope sampled more or less densely. With r = beta = 1 every term reduces to the input one
      (w_j = 1, Phi cancels), so the identity is exact.
      On a source-filter voice (glottal pulses through an all-pole tract) the SourceFilter model
      keeps the magnitude-weighted 1-5 kHz relative-phase error at 0.24-0.43 rad (+-500 cents)
      where the index-based model reaches 0.59-0.79 rad (unit tests; the prototype gave 0.05-0.3
      versus 0.6-1.0 rad unweighted over vowels /a/, /i/ at 120-330 Hz).

    Synthesis (segment between frames m and m+1, tau = 0..H_i-1, u = tau / H_i):
         Theta(tau) = Theta_m + w_m tau + (w_{m+1} - w_m) tau^2 / (2 H_i)     (linear frequency)
         Theta^(tau) = Theta(tau) + Delta(tau),  Delta' = (r - 1) w  accumulated (Delta = 0 at onsets)
         psi_k(tau) = psi_k(m) + u wrap(psi_k(m+1) - psi_k(m)),  A_k(tau) linear
         d(tau) = sum_j A^_j cos(j Theta^ + psi^_j) - sum_k c(f_k) G_k A_k cos(k Theta + psi_k)
      Each partial is a quadratic-phase oscillator run by two complex rotators (no trigonometry per
      sample). Harmonics present in one frame only fade in or out over the segment; at voicing
      boundaries and F0 jumps (> 60 cents per hop) the frames are faded out / in independently, so
      the output crossfades to the delayed input over one hop (~2.5 ms). The taper c(f) (1 below
      0.85 F_max, raised cosine to 0 at F_max) is shared by both sums.

    Latency: L = D (M_dec + M_int + H_i + ceil(1.5 * 1.11 fs_i / minHz) + 8 + 4) samples, i.e.
    1.5 periods of the lowest F0 (half the analysis window; 11 % margin for the chirp, the F0
    refinement and F0 down to 0.97 minHz), one hop, the warp kernel and both rate-conversion
    filters (M = 12 internal samples each): 27.8 ms at 48 kHz (1334 samples) and 27.9 ms at
    44.1 kHz for minHz = 70 Hz, the same in milliseconds at every rate. Frames are analysed just
    in time, so a larger latency (the orchestrator's lookahead) gives the F0 track more time.
    Real-time contract: all memory is sized in prepare(); process() never allocates, locks or does
    I/O; double precision state; NaN / infinite inputs and track values are sanitised. */
class HnmShifter
{
public:
    static constexpr int kMaxChannels = 2;

    enum class PhaseModel
    {
        SourceFilter,   // excitation phases by harmonic index + minimum-phase vocal tract (default)
        ShapeInvariant  // measured relative phases kept by harmonic index (no system-phase term)
    };

    void prepare (double sampleRate, int numChannels, double minHz, double maxHz, int latencySamples);
    void reset() noexcept;
    /** Sessions saved before 0.5.0: the transforms of 0.4.1 (identical output); otherwise the fast FFT path. */
    void setLegacy (bool on) noexcept
    {
        legacy = on;
        for (auto& f : ffts)
            f.setFast (! on);
    }

    /** Pushes input sample n (all channels plus the mono analysis value) and writes output sample
        n - latency. f0 gives the analysis F0 at input times; shift the planned transformation. */
    void process (const double* input, double mono, double* output, const F0Track& f0, const ShiftTrack& shift) noexcept;

    /** Input delayed by the latency (the dry path of the consonant-preservation crossfade). */
    [[nodiscard]] double delayedInput (int channel) const noexcept;

    [[nodiscard]] int getLatencySamples() const noexcept { return latency; }
    [[nodiscard]] static int minimumLatency (double sampleRate, double minHz) noexcept;

    /** Phase model of the transformation (identity is exact with both). Call outside process(). */
    void setPhaseModel (PhaseModel m) noexcept { phaseModel = m; }
    [[nodiscard]] PhaseModel getPhaseModel() const noexcept { return phaseModel; }

    /** Diagnostics for tests and tools: internal rate, hop, decimation factor, highest modelled
        frequency and the refined F0 of the most recently analysed voiced frame. */
    [[nodiscard]] double getInternalRate() const noexcept { return fsi; }
    [[nodiscard]] int getDecimation() const noexcept { return dec; }
    [[nodiscard]] int getHopSamples() const noexcept { return hop * dec; }
    [[nodiscard]] double getMaxVoicedHz() const noexcept { return fMax; }
    [[nodiscard]] double getLastRefinedF0() const noexcept { return lastRefinedF0; }
    [[nodiscard]] double getLastHarmonicity() const noexcept { return lastHarmonicity; }
    /** Deterministic-part (Wiener) weight of harmonic k >= 1 in the last analysed voiced frame. */
    [[nodiscard]] double getHarmonicWeight (int channel, int k) const noexcept
    {
        const auto& g = gainState[(std::size_t) std::clamp (channel, 0, kMaxChannels - 1)];
        return k >= 1 && k <= (int) g.size() ? g[(std::size_t) k - 1] : 0.0;
    }

private:
    struct ChannelFrame
    {
        int k = 0, j = 0;                         // input / output harmonic counts
        std::vector<double> amp, logAmp;          // G_k A_k (tapered), log G_k A_k (untapered), k = 1..K
        std::vector<double> logRaw;               // log A_k (unweighted): the system-phase envelope
        std::vector<double> psiRe, psiIm;         // e^{i psi_k}
        std::vector<double> ampOut;               // A^_j
        std::vector<double> psiOutRe, psiOutIm;   // e^{i psi^_j}
    };

    struct Frame
    {
        long long index = -1;
        bool voiced = false, continuous = false;  // continuous: voiced and F0-continuous with frame index - 1
        bool identity = true;                     // r == 1 and beta == 1
        double f0 = 0.0, w = 0.0, wOut = 0.0;     // refined F0 (Hz), rad per internal sample
        double theta = 0.0, delta = 0.0;          // Theta_m, Delta_m (wrapped)
        double ratio = 1.0, beta = 1.0;
        std::array<ChannelFrame, kMaxChannels> ch;
    };

    // rate conversion
    void pushDecimators() noexcept;
    [[nodiscard]] double interpolateOutput (int channel, long long outputTime) const noexcept;

    // analysis
    [[nodiscard]] Frame& frameAt (long long m) noexcept { return frames[(std::size_t) (m & (kFrames - 1))]; }
    void analyseFrame (long long m, const F0Track& f0, const ShiftTrack& shift) noexcept;
    void warp (const std::vector<double>* rings, int count, double centre, double f0Hz, double kappa, int nw,
               double* const* out) const noexcept;
    [[nodiscard]] double refineF0 (double centre, double f0Hz, double kappa) noexcept;
    double measureHarmonics (Frame& fr, double centre, double kappa) noexcept; // returns the harmonicity
    void computeSystemPhase (Frame& fr) noexcept;
    void computeOutput (Frame& fr) noexcept;
    [[nodiscard]] static double logEnvelope (const std::vector<double>& logA, int k, double f0Hz, double f) noexcept;
    [[nodiscard]] double systemPhase (int channel, double f) const noexcept;
    [[nodiscard]] double taper (double f) const noexcept;
    [[nodiscard]] int fftOrder (int n) const noexcept;

    // synthesis
    void synthesiseSegment (long long m) noexcept;

    static constexpr int kFrames = 4;
    static constexpr int kKernelHalf = 8;
    static constexpr int kKernelOversampling = 512;
    static constexpr int kRateTaps = 12;

    double fs = 48000.0, fsi = 24000.0, fMax = 8000.0, taperLo = 6800.0, minF0 = 56.0, maxF0 = 6000.0;
    int channels = 1, dec = 2, hop = 60, latency = 0, nwMax = 1024, ncep = 512, halfWindow = 600;
    PhaseModel phaseModel = PhaseModel::SourceFilter;
    int kCap = 0, jCap = 0;

    // full-rate rings (channels + mono), internal-rate rings, synthesis rings
    std::array<std::vector<double>, kMaxChannels + 1> in, low;
    std::array<std::vector<double>, kMaxChannels> diff;
    long long inMask = 0, lowMask = 0, diffMask = 0;
    long long now = -1;
    std::vector<double> decTaps, intTaps, kernel;

    // frames and scheduling
    std::array<Frame, kFrames> frames;
    long long analysed = -1, synthesised = -1;    // last analysed frame, last synthesised segment
    double lastRefinedF0 = 0.0, lastHarmonicity = 0.0;

    // work buffers (sized in prepare)
    std::array<Fft, 16> ffts;
    bool legacy = false;
    std::vector<std::complex<double>> work, cep;
    std::vector<double> warped, warped2, hann, hannD, segment, phiGrid0, phiGrid1, logGrid0, logGrid1;
    std::vector<double> exRe, exIm, powK, noiseK;
    std::array<std::vector<double>, kMaxChannels> gainState;  // time-smoothed Wiener weights per harmonic
};

} // namespace zygote::tune
