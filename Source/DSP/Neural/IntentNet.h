#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace zygote::tune
{
class SongFilter;

/** Weights of the network that reads which note was meant (docs/NEURAL_DESIGN.md section 3; training: ML/zt_ml/intent.py).
    Read once, never changed, shared by all instances.

    File: "ZTN2", then 32-bit integers: width d, rounds, heads, length of the description, number of weights, number of
    check values; the description (JSON: data and their licences, training); the weights as 32-bit floats in the order of
    load(); a check (stretches, looks and the answers of the training environment); an FNV-1a hash of all before it. */
struct IntentModel
{
    static constexpr int kReach = 8, kWindow = 2 * kReach + 1, kRows = 72, kKeys = 24, kLeap = 16, kMixture = 4, kPoint = 32, kSmall = 16;
    static constexpr int kRead = 12 + 2 + 5 + 25 + 12, kHabits = 12, kBelief = 4, kExact = 7;
    // The head: intervals, degrees, then weight, shift, bend and width of the ways to treat a note, how much of it is the filter's, sources, trust.
    static constexpr int kDegree = 2 * kLeap + 1, kWeight = kDegree + 12, kShift = kWeight + kMixture, kBend = kShift + kMixture, kWide = kBend + kMixture;
    static constexpr int kPart = kWide + kMixture, kSource = kPart + 1, kTrust = kSource + 5, kHead = kTrust + 2;

    /** Null and a reason when the data is damaged or unknown. Not for the audio thread. */
    [[nodiscard]] static std::shared_ptr<const IntentModel> load (const void* data, std::size_t size, std::string& error);

    struct Dense
    {
        std::vector<float> weights, bias; // out x in; bias may be empty
        int in = 0, out = 0;
        void operator() (const float* x, float* y) const noexcept;
    };
    struct Round
    {
        std::vector<float> norm1, norm2, norm; // scale, then offset: 2 x d
        Dense qkv, out, up, down, habits, told; // told is empty in the last round
    };

    int d = 0, rounds = 0, heads = 0;
    std::string description;
    Dense enter, start, pause, exact, head, ask, point, note1, note2, sure1, sure2;
    std::array<std::array<float, kKeys>, 3> set {}; // what a major key, a minor key and none say of the key of the song
    std::array<float, 3> tonal {};
    std::array<float, 5> prior {};
    std::vector<Round> core;
    std::vector<float> check; // for the tests
};

/** Belief propagation, a round for every layer: which stretches are notes, which key, what habits this singer has, what comes
    next, which note it is; then again with what was understood. The same numbers as ML/zt_ml/intent.py, one stretch at a time.

    arrive() when a stretch begins, look() at any moment of it, depart() when it is over. prepare() allocates, nothing else
    does. arrive() costs one forward pass (some 10^5 to 10^6 multiplications, a few times a second), look() very little. */
class IntentNet
{
public:
    using Window = std::array<float, IntentModel::kWindow>;

    void prepare (std::shared_ptr<const IntentModel> m);
    [[nodiscard]] bool ready() const noexcept { return model != nullptr; }

    /** Another song. mask: allowed pitch classes from the tonic, all twelve when nobody set a key. */
    void begin (std::uint16_t mask, bool minor) noexcept;

    /** A stretch begins `gap` seconds after the last one. filter: what it knows before it. */
    void arrive (float gap, const SongFilter& filter) noexcept;

    /** Log probabilities of the notes from round (pitch) - kReach on, for the stretch going on: pitch (semitones above the tonic),
        seconds and rest heard so far, log p (pitch | note) by the filter. Notes not allowed: -1e4. */
    void look (float pitch, float seconds, float steady, const Window& exact, Window& logp) const noexcept;

    /** The stretch is over. exact as in look(), for the whole of it; belief: the filter's log p (note, pitch). */
    void depart (float pitch, float seconds, float steady, const Window& exact, const Window& belief) noexcept;

    /** P (key) after the last round, major on twelve roots, then minor. */
    [[nodiscard]] const std::array<float, IntentModel::kKeys>& keys() const noexcept { return memory.empty() ? none : memory.back().key; }

private:
    static constexpr int kPast = 512, kEdge = 2 * IntentModel::kReach, kLine = IntentModel::kRows + 2 * kEdge;
    using Rows = std::array<float, IntentModel::kRows>;
    struct Habits
    {
        std::array<float, 2> centre {}, offset {}, factor {}, error {}, weight {}; // over the song, and lately
    };
    struct Memory // of one round
    {
        // of the stretches that are over
        std::array<std::array<float, 6>, 2> sums {};
        std::array<float, IntentModel::kKeys> evidence {};
        Rows last {};
        std::vector<float> keys, values, points, copies, logReal; // rings of kPast: attention, pointer, beliefs
        std::vector<int> base;
        std::vector<float> back;
        // for the stretch going on
        Habits habits;
        std::array<float, IntentModel::kKeys> key {};
        std::array<float, 12> root {};
        std::array<float, IntentModel::kHead> out {};
        std::array<float, IntentModel::kPoint> point {};
        std::array<float, kLine> known {};
    };
    void expect (Memory& m, const float* ask) noexcept;
    float weigh (const Memory& m, float pitch, float seconds, float steady, bool over, const Window& exact, Window& logp) const noexcept;

    std::shared_ptr<const IntentModel> model;
    std::vector<Memory> memory;
    std::vector<float> x, a, b, c;
    std::array<float, IntentModel::kKeys> none {};
    std::array<bool, 12> allowed {};
    std::array<float, 12> mask {};
    int state = 0; // 0 a major key is set, 1 a minor one, 2 none
    long long place = 0;
    float gapNow = 1.0f, pitchBefore = 0.0f, pitchTwo = 0.0f, secondsBefore = 0.0f, steadyBefore = 0.0f, runWeight = 0.0f, runPitch = 0.0f, register_ = 0.0f;
};
} // namespace zygote::tune
