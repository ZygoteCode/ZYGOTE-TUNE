#include "DSP/PitchCorrection/IntentDecoder.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
void IntentDecoder::prepare (std::shared_ptr<const IntentModel> model)
{
    phrases.prepare();
    net.prepare (std::move (model));
    key.fill (0.0f);
    prepared = fresh = true;
}

IntentNet::Belief IntentDecoder::beliefOf (const MelodyDecoder& singer) const noexcept
{
    IntentNet::Belief b;
    b.offset = (float) (singer.getOffset() * 0.01);
    b.stretch = (float) (1.0 / singer.getSqueeze());
    b.error = (float) (singer.getError() * 0.01);
    b.pivot = (float) (singer.getPivot() * 0.01 - tonic);
    b.novelty = phrases.novelty();
    return b;
}

void IntentDecoder::setContext (const MelodyDecoder& singer, int root, std::uint16_t mask, bool tonal) noexcept
{
    if (! prepared)
        return;
    // P(n | key) on the rows of the memory.
    std::array<float, PhraseMemory::kRows> prior {};
    float sum = 0.0f;
    for (int r = 0; r < PhraseMemory::kRows; ++r)
        sum += prior[(std::size_t) r] = (float) singer.priorOf (kLowest + r);
    if (sum <= 0.0f)
        return;
    for (auto& p : prior)
        p /= sum;
    const bool moved = root != tonic || mask != allowed || tonal != known;
    if (fresh)
        phrases.reset();
    if (fresh || prior != key)
    {
        key = prior;
        phrases.setKey (prior);
        if (fresh)
            phrases.reset();
    }
    if (fresh || moved) // another key is another song for the network; the phrases stay where they were sung
    {
        tonic = root;
        allowed = mask;
        known = tonal;
        net.begin (mask, tonal, beliefOf (singer));
    }
    fresh = false;
}

void IntentDecoder::weigh (const MelodyDecoder& singer, double cents, double seconds, std::array<float, kAround>& logp) const noexcept
{
    std::array<float, PhraseMemory::kRows> here {};
    double missed = 0.0;
    singer.likelihood (cents, kLowest, here, missed);
    const int first = (int) std::nearbyint (cents * 0.01) - kAround / 2;
    const auto& expected = phrases.expected();
    float top = -1.0e30f, sum = 0.0f;
    for (int k = 0; k < kAround; ++k)
    {
        const int n = first + k, r = n - kLowest;
        auto& s = logp[(std::size_t) k];
        s = -1.0e4f;
        if (n < 0 || n >= NoteTracker::kNotes || ! singer.isAllowed (n))
            continue;
        const bool inside = r >= 0 && r < PhraseMemory::kRows;
        const float experts[IntentModel::kExperts] { inside ? here[(std::size_t) r] : -12.0f, inside ? std::log (key[(std::size_t) r] + 1.0e-6f) : -12.0f,
                                                     inside ? std::log (expected[(std::size_t) r] + 1.0e-6f) : -12.0f };
        s = net.ready() ? net.score (n - tonic, (float) (cents * 0.01 - tonic), (float) seconds, experts) : experts[0] + experts[2];
        top = std::max (top, s);
    }
    for (float s : logp)
        sum += std::exp (std::max (s - top, -80.0f));
    for (float& s : logp)
        if (s > -1.0e4f)
            s -= top + std::log (sum);
}

int IntentDecoder::decode (const MelodyDecoder& singer, double cents, double seconds, int current, double& ratio) const noexcept
{
    std::array<float, kAround> logp {};
    weigh (singer, cents, seconds, logp);
    const int k = (int) (std::max_element (logp.begin(), logp.end()) - logp.begin()), first = (int) std::nearbyint (cents * 0.01) - kAround / 2;
    if (logp[(std::size_t) k] <= -1.0e4f) // nothing within reach
        return singer.decode (cents, current, ratio);
    const int was = current - first;
    ratio = first + k == current ? 1.0 : std::exp (std::min (20.0f, logp[(std::size_t) k] - (was >= 0 && was < kAround ? logp[(std::size_t) was] : -20.0f)));
    return first + k;
}

void IntentDecoder::learn (MelodyDecoder& singer, double cents, double seconds, double gap) noexcept
{
    std::array<float, PhraseMemory::kRows> here {};
    double missed = 0.0;
    singer.likelihood (cents, kLowest, here, missed);
    const auto before = beliefOf (singer);
    const bool first = ! singer.hasLearned();
    phrases.learn (here, seconds);
    singer.learn (cents, seconds);
    if (net.ready())
    {
        auto then = before;
        if (first)
            then.pivot = (float) (cents * 0.01 - tonic); // nothing was sung before: the stretch is its own reference
        net.push ((float) (cents * 0.01 - tonic), (float) seconds, (float) gap, then, (float) (missed * 0.01), beliefOf (singer));
    }
}
} // namespace zygote::tune
