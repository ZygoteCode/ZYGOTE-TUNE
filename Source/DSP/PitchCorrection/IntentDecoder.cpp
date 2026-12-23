#include "DSP/PitchCorrection/IntentDecoder.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace zygote::tune
{
void IntentDecoder::prepare (std::shared_ptr<const IntentModel> model)
{
    filter.prepare();
    guard = model != nullptr && ! model->studio ? model->guard : kGuard;
    net.prepare (std::move (model));
    prepared = true;
    const Context c = context;
    context.root = -1;
    setContext (c);
}

void IntentDecoder::reset() noexcept
{
    if (! prepared)
        return;
    filter.reset();
    net.begin (context.mask, context.minor);
    arrived = false;
}

void IntentDecoder::arrive (double gap) noexcept
{
    if (! net.ready() || (arrived && gap == arrivedAfter))
        return;
    net.arrive ((float) gap, filter);
    arrived = true;
    arrivedAfter = gap;
}

void IntentDecoder::setContext (const Context& c) noexcept
{
    if (! prepared || c == context)
        return;
    const bool none = (c.mask & 0x0FFF) == 0x0FFF;
    const int from = none ? 24 : 24 + c.root;
    if (from != origin || c.mask != context.mask || c.minor != context.minor || context.root < 0)
    {
        filter.move ((float) (origin - from));
        filter.setKey (c.mask, c.minor);
        net.begin (c.mask, c.minor);
        arrived = false;
    }
    origin = from;
    context = c;
}

void IntentDecoder::weigh (const Stretch& now, std::array<float, kAround>& logp) noexcept
{
    const float pitch = above (now.cents);
    std::array<float, kAround> likelihood {};
    filter.look (pitch, (float) now.seconds, false, likelihood, logp);
    if (net.ready())
    {
        arrive (now.gap);
        net.look (pitch, (float) now.seconds, (float) now.steady, likelihood, logp);
    }
    // Rescue Amount: 0.6 is what the song says, 0 the nearest note, above it the song counts more than the voice.
    const float amount = (float) std::clamp (context.amount, 0.0, 1.0), song = std::min (1.0f, amount / 0.6f), more = std::max (0.0f, amount - 0.6f);
    float top = -1.0e30f, sum = 0.0f, closest = 1.0e9f;
    int nearest = -1;
    for (int k = 0; k < kAround; ++k)
    {
        auto& s = logp[(std::size_t) k];
        const float n = std::nearbyint (pitch) + (float) (k - kAround / 2), apart = pitch - n;
        const int absolute = (int) n + origin, chroma = (((int) n % 12) + 12) % 12;
        if (absolute < 0 || absolute > 127 || ((context.mask >> chroma) & 1) == 0)
        {
            s = -1.0e4f;
            continue;
        }
        if (std::abs (apart) < closest) // of two as near the lower, as in intent.nearest
        {
            closest = std::abs (apart);
            nearest = k;
        }
        s = song * s - (1.0f - song) * 20.0f * apart * apart + more * (s - likelihood[(std::size_t) k]);
        if (context.chord != 0 && ((context.chord >> (absolute % 12)) & 1) != 0)
            s += std::log (1.0f + 4.0f * amount);
    }
    // Who sings in tune wants the nearest note, and gets it unless the song says something else loudly.
    if (nearest >= 0)
        logp[(std::size_t) nearest] += guard * filter.calm();
    for (float s : logp)
        top = std::max (top, s);
    for (float s : logp)
        sum += std::exp (std::max (s - top, -80.0f));
    for (float& s : logp)
        if (s > -1.0e4f)
            s -= top + std::log (sum);
}

int IntentDecoder::decode (const Stretch& now, int current, double& ratio) noexcept
{
    const long long asked = look.count + 1;
    look = now;
    look.count = asked;
    std::array<float, kAround> logp {};
    weigh (now, logp);
    const int k = (int) (std::max_element (logp.begin(), logp.end()) - logp.begin()), first = (int) std::nearbyint (above (now.cents)) + origin - kAround / 2;
    if (logp[(std::size_t) k] <= -1.0e4f) // nothing allowed within reach
    {
        ratio = 1.0;
        return current >= 0 ? current : (int) std::lround (now.cents * 0.01);
    }
    const int was = current - first;
    ratio = first + k == current ? 1.0 : std::exp (std::min (20.0f, logp[(std::size_t) k] - (was >= 0 && was < kAround ? logp[(std::size_t) was] : -20.0f)));
    return first + k;
}

void IntentDecoder::learn (const Stretch& s) noexcept
{
    const long long told = last.count + 1;
    last = s;
    last.count = told;
    const float pitch = above (s.cents);
    if (net.ready())
    {
        arrive (s.gap);
        std::array<float, kAround> likelihood {}, belief {};
        filter.look (pitch, (float) s.seconds, true, likelihood, belief);
        net.depart (pitch, (float) s.seconds, (float) s.steady, likelihood, belief);
        arrived = false;
    }
    filter.learn (pitch, (float) s.seconds, (float) s.steady);
}
} // namespace zygote::tune
