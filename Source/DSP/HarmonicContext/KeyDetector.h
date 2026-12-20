#pragma once

#include <array>

namespace zygote::tune
{
/** ZYGOTE Harmonic Context Engine — automatic key detection (docs/MATHEMATICAL_MODEL.md 4.2).

    A duration- and confidence-weighted pitch-class histogram of stable sung notes (exponential
    memory, tau = 40 s, so modulations are followed) is correlated with three published key
    profiles — Krumhansl-Kessler (1982), Temperley-Kostka-Payne and Aarden-Essen, as implemented in
    music21 — for the 24 major/minor keys. The ensemble score (mean Pearson correlation) is mapped
    to a posterior by a softmax (temperature 0.04, an uncalibrated choice to be validated). A key is
    declared only when the top posterior is >= 0.6, it beats the best *unrelated* key (not the
    fifth, relative or parallel) by >= 0.15, and at least 16 notes were heard; otherwise the result
    is reported as ambiguous with its alternatives. Deterministic, no allocation. */
class KeyDetector
{
public:
    struct Candidate
    {
        int root = 0;        // 0 = C
        bool minor = false;
        double probability = 0.0;
    };

    struct Result
    {
        std::array<Candidate, 3> top {};
        double margin = 0.0;      // top probability minus the best unrelated key's
        int notes = 0;
        bool confident = false;
        std::array<double, 12> histogram {}; // normalised evidence per pitch class
    };

    void reset() noexcept;

    /** Adds evidence: pitch class (0..11) observed for `seconds` with weight 0..1. A new note
        (start of a stable segment) is signalled with newNote. */
    void addEvidence (int pitchClass, double seconds, double weight, bool newNote) noexcept;

    /** Applies the exponential memory for elapsed time (call regularly, e.g. every frame). */
    void decay (double seconds) noexcept;

    /** Recomputes the posterior (cheap; 24 x 3 correlations). */
    [[nodiscard]] Result evaluate() const noexcept;

    static constexpr double kMemorySeconds = 40.0;
    static constexpr double kTemperature = 0.04;
    static constexpr double kMinProbability = 0.6;
    static constexpr double kMinMargin = 0.15;
    static constexpr int kMinNotes = 16;

private:
    std::array<double, 12> histogram {};
    int notes = 0;
};

} // namespace zygote::tune
