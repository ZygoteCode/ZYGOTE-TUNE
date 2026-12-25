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

    File: "ZTN3", then 32-bit integers: width d, rounds, heads, 1 for the network that reads a whole take, length of the
    description, number of weights, number of check values; four floats (guard and use, below); the description (JSON: data and
    their licences, training); the weights as 32-bit floats in the order of load(); a check (stretches, looks and the answers of
    the training environment); an FNV-1a hash of all before it. */
struct IntentModel
{
    static constexpr int kReach = 8, kWindow = 2 * kReach + 1, kRows = 72, kKeys = 24, kLeap = 16, kMixture = 4, kPoint = 32, kSmall = 16, kKinds = 2;
    static constexpr int kRead = 12 + 2 + 5 + 25 + 12, kHabits = 12, kBelief = 4, kExact = 7 + kKinds;
    // The head: intervals, degrees, then weight, shift, bend and width of the ways to treat a note, how much of it is the filter's, sources, trust.
    static constexpr int kDegree = 2 * kLeap + 1, kWeight = kDegree + 12, kShift = kWeight + kMixture, kBend = kShift + kMixture, kWide = kBend + kMixture;
    static constexpr int kPart = kWide + kMixture, kSource = kPart + 1, kTrust = kSource + 5, kHead = kTrust + 2;
    using Window = std::array<float, kWindow>; // the notes around a pitch
    static constexpr float kAlways = 0.3f;     // how much of the answer is the exact filter's, whatever happens (ML/zt_ml/intent.py, together)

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
    bool studio = false; // reads a whole take (TakeReader), not live
    // Never hurting a singer in tune (ML/zt_ml/calibrate.py): in Rescue the nearest note is exp (guard x how surely the singer sings in
    // tune) times better. With a key set, with none. In the normal mode no network is asked.
    std::array<float, 2> guard { 0.0f, 0.0f };
    // Whether it was made for songs with a key set, and with none. Elsewhere the filter alone answers.
    std::array<bool, 2> use { true, true };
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

    arrive() when a stretch begins, until it says that it is done; look() at any moment of it; depart() when it is over. prepare() allocates, nothing
    else does. All of arrive() is one forward pass (some 10^5 to 10^6 multiplications, a few times a second), look() very little. */
class IntentNet
{
public:
    using Window = IntentModel::Window;

    IntentNet();
    ~IntentNet();
    IntentNet (const IntentNet&) = delete;
    IntentNet& operator= (const IntentNet&) = delete;

    /** A network for whole takes is refused. */
    void prepare (std::shared_ptr<const IntentModel> m);
    [[nodiscard]] bool ready() const noexcept { return model != nullptr; }

    /** Another song. mask: allowed pitch classes from the tonic, all twelve when nobody set a key. */
    void begin (std::uint16_t mask, bool minor) noexcept;

    /** A stretch begins `gap` seconds after the last one. filter: what it knows before it. One round for every call; true when it was the last one. */
    [[nodiscard]] bool arrive (float gap, const SongFilter& filter) noexcept;
    /** The next arrive() is the first one of a stretch again. */
    void restart() noexcept { next = 0; }

    /** Log probabilities of the notes from round (pitch) - kReach on, for the stretch going on: pitch (semitones above the tonic),
        seconds and rest heard so far, log p (pitch | note) by the filter. Notes not allowed: -1e4. */
    void look (float pitch, float seconds, float steady, const Window& exact, Window& logp) const noexcept;

    /** The stretch is over. exact as in look(), for the whole of it; belief: the filter's log p (note, pitch). */
    void depart (float pitch, float seconds, float steady, const Window& exact, const Window& belief) noexcept;

    /** P (key) after the last round, major on twelve roots, then minor. */
    [[nodiscard]] const std::array<float, IntentModel::kKeys>& keys() const noexcept;

private:
    static constexpr int kPast = 512;
    struct Memory; // of one round
    struct Song;   // of the song

    void enter (float gap, const SongFilter& filter) noexcept;         // the last stretch, the pause after it and the filter -> x
    void think (std::size_t round, const SongFilter& filter) noexcept; // one round

    std::shared_ptr<const IntentModel> model;
    std::size_t next = 0; // the round arrive() does next
    std::vector<Memory> memory;
    std::unique_ptr<Song> song;
    std::vector<float> x, a, b, c;
    std::array<float, IntentModel::kKeys> none {};
};
} // namespace zygote::tune
