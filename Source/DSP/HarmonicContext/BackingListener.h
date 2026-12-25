#pragma once

#include "DSP/Core/RealFft.h"
#include "DSP/Core/Svf.h"

#include <array>
#include <complex>
#include <vector>

namespace zygote::tune
{
/** What the backing track is playing, every 50 ms. */
struct BackingFrame
{
    double time = 0.0;                  // input sample the frame speaks of (where its window weighs most)
    std::array<float, 12> chroma {};    // how strongly every pitch class sounds, C first, 0..1 (the strongest is 1); all 0 in silence
    std::array<float, 12> bass {};      // the same below 260 Hz
    double tuningCents = 0.0;           // of the track against A = 440 Hz ...
    double tuningSure = 0.0;            // ... and how far that is to be believed, 0..1
    bool sounding = false;
};

/** Listens to an accompaniment through the side-chain (docs/MATHEMATICAL_MODEL.md 4.3): which pitch classes sound, and how the track is tuned.

    The two channels are analysed apart and their powers added (wide synthesisers do not cancel). An FFT of 0.34 s with a window that weighs the
    newest sound most; magnitudes on three bins a semitone, from 55 Hz to 2.1 kHz; the mean of the octave around every bin is taken away and what
    is left divided by its deviation, so neither drums nor the colour of the instruments count, only what stands out. Folded into pitch classes
    of the tuning found. Real time: no allocation after prepare(); the work of a frame is spread over its hop. */
class BackingListener
{
public:
    void prepare (double sampleRate);
    /** at: the input sample the next push() stands for. The tuning of the track stays known. */
    void reset (long long at = 0) noexcept;
    /** The tuning begins from what is known already (cents against A = 440 Hz), or from nothing: concert pitch, give or take. */
    void assumeTuning (double cents, bool known) noexcept;

    /** One sample of the side-chain (the same twice for mono). */
    void push (double left, double right) noexcept;
    /** The newest frame, once. */
    bool pop (BackingFrame& f) noexcept;

    [[nodiscard]] double hopSeconds() const noexcept { return kHop / rate; }

private:
    static constexpr int kSize = 4096, kHop = 600;      // at about 12 kHz
    static constexpr int kPer = 3, kNotes = 64;          // bins a semitone; semitones from MIDI 33 (55 Hz)
    static constexpr int kFirst = 33, kBins = kPer * kNotes;

    void transform (int channel) noexcept;
    void finish() noexcept;
    void tune() noexcept;

    double fs = 48000.0, rate = 12000.0;
    std::array<Decimator, 2> decimators;
    std::array<std::vector<double>, 2> ring;
    int writePos = 0, sinceHop = 0, stage = 0;
    long long inputCount = 0, hopEnd = 0;
    double centreDelay = 0.0;                            // samples (input) from the newest one to where the window weighs most
    std::vector<double> window, work;
    std::vector<std::complex<double>> spectrum;
    std::vector<double> power;
    RealFft fft;
    struct Pick { int bin = 0; float a = 0.0f, b = 0.0f; }; // interpolation between two FFT bins
    std::array<Pick, kBins> picks {};
    std::array<double, kBins> lines {}, standing {};
    std::array<double, 20> tunings {};                   // P (tuning), 5 cents apart, from -50
    int tunedFrames = 0;                                 // frames it was heard in: what one begins with is no evidence
    BackingFrame newest;
    bool ready = false;
};
} // namespace zygote::tune
