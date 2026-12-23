#pragma once

#include <array>
#include <vector>

namespace zygote::tune
{
/** A song teaches itself: when a phrase comes back, the times it was sung before say which note comes next
    (docs/NEURAL_DESIGN.md section 3.2).

    A pointer walks on the stretches already sung. At every stretch it is either at "something new" or at an earlier
    stretch ("this is that note again"), and from one stretch to the next it moves on with the phrase, now and then by
    none or two because a note may be cut in two or lost, or it leaves. This is a hidden Markov model and its filter is
    exact. What is finally believed of a stretch is kept, so what is learned travels from one time to the next and is
    counted once. No machine learning; prepare() allocates, nothing else does. One learn() costs about 40 thousand
    multiplications, a few times a second. */
class PhraseMemory
{
public:
    static constexpr int kRows = 72;    // notes told apart: six octaves
    static constexpr int kPast = 192;   // stretches remembered: a few minutes of singing

    void prepare();
    void reset() noexcept;

    /** P(n | key) for the kRows notes, summing to 1. Changes what is new, not what is remembered. */
    void setKey (const std::array<float, kRows>& prior) noexcept;

    /** P(n | everything sung before) for the stretch that begins now. */
    [[nodiscard]] const std::array<float, kRows>& expected() const noexcept { return next; }
    /** Probability that this stretch is something new and not a phrase that comes back. */
    [[nodiscard]] float novelty() const noexcept { return fresh; }

    /** The stretch is over. own: log p (its pitch | n) for the kRows notes (any constant may be added). */
    void learn (const std::array<float, kRows>& own, double seconds) noexcept;

    [[nodiscard]] int size() const noexcept { return count; }

private:
    void look() noexcept; // expected() and novelty() for the next stretch

    std::vector<float> belief;                 // kPast x kRows: what was finally believed of every stretch
    std::array<float, kPast + 1> pointer {}, moved {};
    std::array<float, kPast> length {};        // log seconds
    std::array<float, kRows> key {}, next {}, fromHere {};
    std::vector<float> step;                   // kRows x kRows: P(to | from) of a melody that is new
    float fresh = 1.0f;
    int count = 0;
    long long heard = 0;                       // stretches since the last reset, also those forgotten
};
} // namespace zygote::tune
