#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace zygote::tune
{
/** Weights of the network that weighs the exact experts (docs/NEURAL_DESIGN.md section 3.3; training: ML/zt_ml/intent.py).
    Read once, never changed, shared by all instances.

    File: "ZTN1", then 32-bit integers: version, width d, layers, heads, experts, length of the description, number of
    weights, number of check values; the description (JSON: data and their licences, training); the weights as 32-bit
    floats in the order of load(); a check (stretches and the results of the training environment); an FNV-1a hash of all. */
struct IntentModel
{
    static constexpr int kInputs = 12 + 6 + 6 + 25 + 13, kLeap = 16, kMixture = 3, kExperts = 3;

    /** Null and a reason when the data is damaged or unknown. Not for the audio thread. */
    [[nodiscard]] static std::shared_ptr<const IntentModel> load (const void* data, std::size_t size, std::string& error);

    struct Layer
    {
        std::vector<float> norm1, norm2;            // scale, then offset: 2 x d
        std::vector<float> qkv, out;                // 3 d x d, d x d
        std::vector<float> up, upBias, down, downBias; // 2 d x d, d x 2 d
    };

    int d = 0, layers = 0, heads = 0;
    std::string description;
    std::vector<float> enter, enterBias;            // d x kInputs
    std::vector<float> start, startBias, state;     // d x 13, d x 4
    std::vector<Layer> core;
    std::vector<float> norm;                        // 2 x d
    std::vector<float> melody, melodyBias;          // (2 kLeap + 1 + 12) x d
    std::vector<float> singer, singerBias;          // (4 kMixture + 1) x d
    std::vector<float> trust, trustBias;            // kExperts x d
    std::vector<float> check;                       // for the tests
};

/** What the network says about the stretch being sung: how far to trust each expert, what else it knows of the melody
    and where this singer would put each note. One forward pass per stretch (about 0.1 to 1 million multiplications, a
    few times a second); score() is cheap and may be called at every frame. prepare() allocates, nothing else does. */
class IntentNet
{
public:
    /** What the plug-in's filter believed just before a stretch (semitones). */
    struct Belief
    {
        float offset = 0.0f, stretch = 1.0f, error = 0.3f, pivot = 0.0f, novelty = 1.0f;
    };

    void prepare (std::shared_ptr<const IntentModel> m);
    [[nodiscard]] bool ready() const noexcept { return model != nullptr; }

    /** Forgets the song. mask: allowed pitch classes from the tonic; known: the key was set by somebody. */
    void begin (std::uint16_t mask, bool known, const Belief& now) noexcept;

    /** A stretch is over: its mean pitch (semitones above a tonic), its length and the silence before it (seconds), what
        was believed before it, how far from its note it was, and what is believed now. */
    void push (float pitch, float seconds, float gap, const Belief& before, float missed, const Belief& now) noexcept;

    /** Log score of note n (semitones above the same tonic) for a pitch heard for `seconds`. experts: log scores of the note
        by this singer, by the key, by the phrases. */
    [[nodiscard]] float score (int n, float pitch, float seconds, const float* experts) const noexcept;

    /** Logarithms of how much each expert counts now (for the tests and the display). */
    [[nodiscard]] const std::array<float, IntentModel::kExperts>& trust() const noexcept { return weights; }

private:
    static constexpr int kPast = 192;
    void advance (const float* x) noexcept; // one position through the transformer

    std::shared_ptr<const IntentModel> model;
    std::vector<float> keys, values;  // layers x kPast x d, a ring
    std::vector<float> h, a, b, q;
    long long position = 0;
    std::uint16_t allowed = 0x0FFF;
    bool keyKnown = true;
    float lastPitch = 0.0f, centreSum = 0.0f, centreWeight = 0.0f;
    bool any = false;
    // Results for the stretch being sung
    std::array<float, IntentModel::kExperts> weights { 1.0f, 1.0f, 0.0f };
    std::array<float, 2 * IntentModel::kLeap + 1> leap {};
    std::array<float, 12> degree {};
    std::array<float, IntentModel::kMixture> share {}, shift {}, spread {}, stretch {};
    float own = 0.0f; // how much the singer as the network knows them counts
};
} // namespace zygote::tune
