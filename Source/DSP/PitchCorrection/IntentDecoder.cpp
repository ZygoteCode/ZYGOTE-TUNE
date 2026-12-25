#include "DSP/PitchCorrection/IntentDecoder.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace zygote::tune
{
void IntentDecoder::prepare (std::shared_ptr<const IntentModel> model)
{
    filter.prepare();
    for (std::size_t none = 0; none < 2; ++none)
    {
        deep[none] = model != nullptr && ! model->studio && model->use[none];
        guard[none] = deep[none] ? model->guard[none] : kGuard[none];
    }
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
    arrived = began = understood = false;
}

void IntentDecoder::begin (const SongFilter::Memory& m) noexcept
{
    if (! prepared)
        return;
    filter.begin (m);
    net.begin (context.mask, context.minor);
    arrived = began = understood = false;
}

void IntentDecoder::arrive (double gap) noexcept
{
    if (! thinks() || (arrived && gap == arrivedAfter))
        return;
    if (gap != arrivedAfter)
        net.restart();
    arrivedAfter = gap;
    while (! net.arrive ((float) gap, filter)) {}
    arrived = true;
}

void IntentDecoder::setContext (const Context& c) noexcept
{
    if (! prepared || c == context)
        return;
    const bool none = (c.mask & 0x0FFF) == 0x0FFF;
    const int from = none ? 24 : 24 + c.root;
    if (from != origin || c.mask != context.mask || c.minor != context.minor || context.root < 0)
    {
        filter.move (origin - from);
        filter.setKey (c.mask, c.minor);
        net.begin (c.mask, c.minor);
        arrived = false;
    }
    filter.askFresh (c.rescue && c.learn < 1.0);
    if (const float bold = c.rescue ? (float) std::clamp (c.amount, 0.0, 1.0) : 0.0f; bold != filter.boldness())
    {
        filter.setBoldness (bold);
        net.restart(); // the network reads it too
        arrived = false;
    }
    origin = from;
    context = c;
}

void IntentDecoder::setBacking (const BackingHarmony* harmony, double rate) noexcept
{
    backing = harmony;
    inputRate = rate;
    if (backing == nullptr && prepared)
        filter.hear (nullptr);
}

void IntentDecoder::listen() noexcept
{
    if (backing != nullptr)
        filter.hear (backing->heard() ? &backing->keys() : nullptr);
}

bool IntentDecoder::chordOf (const Stretch& s, SongFilter::Chroma& ln) const noexcept
{
    return backing != nullptr && backing->under ((double) s.begin, (double) s.end, s.seconds, inputRate, (context.mask & 0x0FFF) != 0x0FFF, context.root, context.minor, ln);
}

void IntentDecoder::weigh (const Stretch& now, std::array<float, kAround>& logp) noexcept
{
    const float pitch = above (now.cents);
    std::array<float, kAround> likelihood {};
    SongFilter::Chroma chord {};
    listen();
    began = true;
    gapNow = now.gap;
    filter.look (pitch, (float) now.seconds, false, likelihood, logp, chordOf (now, chord) ? &chord : nullptr);
    std::array<float, kAround> exact {};
    const bool thinking = thinks() && (! patient || (arrived && gapNow == arrivedAfter)); // until the network has thought the filter answers alone
    if (thinking)
    {
        exact = logp;
        arrive (now.gap);
        net.look (pitch, (float) now.seconds, (float) now.steady, likelihood, logp);
    }
    // Rescue Learn: under 1, part of the answer is that of somebody nobody has heard yet.
    const float learn = context.rescue ? (float) std::clamp (context.learn, 0.0, 1.0) : 1.0f;
    std::array<float, kAround> fresh {};
    if (learn < 1.0f)
        filter.lookFresh (pitch, (float) now.seconds, fresh);
    std::array<bool, kAround> allowed {};
    int nearest = -1;
    for (int k = 0; k < kAround; ++k)
    {
        const int n = (int) std::nearbyint (pitch) + k - kAround / 2, absolute = n + origin;
        allowed[(std::size_t) k] = absolute >= 0 && absolute <= 127 && ((context.mask >> (((n % 12) + 12) % 12)) & 1) != 0;
        // The allowed note next to the pitch; of two as near the lower, as in intent.nearest.
        if (allowed[(std::size_t) k] && (nearest < 0 || std::abs (pitch - (float) n) < std::abs (pitch - (float) (n + nearest - k))))
            nearest = k;
    }
    const auto normalise = [&allowed] (std::array<float, kAround>& p) {
        float top = -1.0e30f, sum = 0.0f;
        for (std::size_t k = 0; k < p.size(); ++k)
            top = std::max (top, allowed[k] ? p[k] : -1.0e30f);
        for (std::size_t k = 0; k < p.size(); ++k)
            sum += allowed[k] ? std::exp (std::max (p[k] - top, -80.0f)) : 0.0f;
        for (std::size_t k = 0; k < p.size(); ++k)
            p[k] = allowed[k] ? p[k] - top - std::log (sum) : -1.0e4f;
    };
    if (nearest < 0)
    {
        logp.fill (-1.0e4f);
        return;
    }
    normalise (logp);
    if (thinking) // some of the filter always, all of it when it is sure that the singer is in tune (ML/zt_ml/intent.py, together)
    {
        normalise (exact);
        const float c = IntentModel::kAlways + (1.0f - IntentModel::kAlways) * std::clamp (filter.calm(), 0.0f, 1.0f);
        for (std::size_t k = 0; k < logp.size(); ++k)
            logp[k] = allowed[k] ? c * exact[k] + (1.0f - c) * logp[k] : logp[k];
        normalise (logp);
    }
    if (learn < 1.0f)
    {
        normalise (fresh);
        for (std::size_t k = 0; k < logp.size(); ++k)
            if (allowed[k])
                logp[k] = std::log (learn * std::exp (std::max (logp[k], -80.0f)) + (1.0f - learn) * std::exp (std::max (fresh[k], -80.0f)) + 1.0e-30f);
    }
    // The chord being played, as in Rescue since 0.5.0. And who sings in tune wants the nearest note: they get it unless the song says
    // something else loudly.
    if (context.chord != 0)
        for (int k = 0; k < kAround; ++k)
            if (const int absolute = (int) std::nearbyint (pitch) + k - kAround / 2 + origin; allowed[(std::size_t) k] && ((context.chord >> (absolute % 12)) & 1) != 0)
                logp[(std::size_t) k] += std::log (1.0f + 4.0f * (context.rescue ? (float) std::clamp (context.amount, 0.0, 1.0) : 0.6f));
    if (context.rescue)
        logp[(std::size_t) nearest] += guard[(context.mask & 0x0FFF) == 0x0FFF ? 1 : 0] * filter.calm();
    normalise (logp);
}

IntentDecoder::Reading IntentDecoder::read (const Stretch& now, int other) noexcept
{
    const long long asked = look.count + 1;
    look = now;
    look.count = asked;
    std::array<float, kAround> logp {};
    weigh (now, logp);
    // When it is unsure it stays where a mistake would be small: the note with the least expected cost, not the likeliest.
    std::array<float, kAround> p {};
    for (std::size_t n = 0; n < p.size(); ++n)
        p[n] = logp[n] > -1.0e3f ? std::exp (logp[n]) : 0.0f;
    const auto worth = [&] (int n) { // the largest cost less the expected one; -1: not allowed, or out of reach
        if (n < 0 || n >= kAround || logp[(std::size_t) n] <= -1.0e3f)
            return -1.0f;
        float beside = 0.0f; // P (at most two semitones from it)
        for (int m = std::max (0, n - 2); m <= std::min (kAround - 1, n + 2); ++m)
            beside += p[(std::size_t) m];
        return p[(std::size_t) n] + kGross * beside;
    };
    int k = 0;
    float best = -1.0f;
    for (int n = 0; n < kAround; ++n)
        if (const float w = worth (n); w > best)
        {
            best = w;
            k = n;
        }
    const int first = (int) std::nearbyint (above (now.cents)) + origin - kAround / 2;
    if (best < 0.0f) // nothing allowed within reach
        return { other >= 0 ? other : (int) std::lround (now.cents * 0.01), 0.0f, 0.0f };
    if (first + k == other)
        return { other, 0.0f, 0.0f };
    const int was = other - first;
    return { first + k, (best - std::max (worth (was), 0.0f)) / (1.0f + kGross),
             std::min (20.0f, logp[(std::size_t) k] - (was >= 0 && was < kAround ? logp[(std::size_t) was] : -20.0f)) };
}

int IntentDecoder::decode (const Stretch& now, int current, double& gain) noexcept
{
    const Reading r = read (now, current);
    gain = (double) r.gain;
    return r.note;
}

int IntentDecoder::overrule (const Stretch& now, int nearest, int holding) noexcept
{
    const Reading r = read (now, nearest);
    const float need = kMargin[(context.mask & 0x0FFF) == 0x0FFF ? 1 : 0] * (r.note == holding ? 0.5f : 1.0f);
    return r.note != nearest && r.odds > need ? r.note : nearest;
}

void IntentDecoder::setPatient (bool shouldWait) noexcept
{
    patient = shouldWait;
    filter.setPatient (shouldWait);
}

void IntentDecoder::work() noexcept
{
    if (filter.busy())
    {
        filter.work();
        understood = ! pondering();
        return;
    }
    if (! patient || ! began || ! thinks() || (arrived && gapNow == arrivedAfter))
        return;
    if (gapNow != arrivedAfter)
        net.restart();
    arrivedAfter = gapNow;
    arrived = understood = net.arrive ((float) gapNow, filter);
}

void IntentDecoder::learn (const Stretch& s) noexcept
{
    const long long told = last.count + 1;
    last = s;
    last.count = told;
    const float pitch = above (s.cents);
    SongFilter::Chroma chord {};
    filter.finish();
    began = false;
    listen();
    if (thinks())
    {
        arrive (s.gap);
        std::array<float, kAround> likelihood {}, belief {};
        filter.look (pitch, (float) s.seconds, true, likelihood, belief);
        net.depart (pitch, (float) s.seconds, (float) s.steady, likelihood, belief);
        arrived = false;
    }
    filter.learn (pitch, (float) s.seconds, (float) s.steady, chordOf (s, chord) ? &chord : nullptr);
}
} // namespace zygote::tune
