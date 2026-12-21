#include "DSP/PitchCorrection/NoteTracker.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
namespace
{
    constexpr double kNever = 1.0e6; // cost of a note outside the set
    constexpr double kTone = 0.45, kWider = 0.33; // cost of two and of three or more semitones against one

    double reach (int semitones) noexcept { return semitones <= 1 ? 1.0 : semitones == 2 ? kTone : kWider; }

    constexpr double kLevelSeconds = 0.3, kHeldSeconds = 0.1; // memory of the pitch a note is sung at; when it counts as held
    double stayed (double moved) noexcept // 1: the voice is where it was, 0: it has gone somewhere else
    {
        const double x = std::clamp ((moved - 14.0) / 17.0, 0.0, 1.0);
        return 1.0 - x * x * (3.0 - 2.0 * x);
    }
}

void NoteTracker::prepare (double hopSeconds, int lagFrames) noexcept
{
    hop = std::clamp (hopSeconds, 0.0005, 0.02);
    lag = std::clamp (lagFrames, 0, kMaxLag);
    reset();
}

void NoteTracker::reset() noexcept
{
    cost.fill (0.0);
    level = 0.0;
    held = 0;
    path.fill (-1);
    head = stored = gap = 0;
    best = -1;
    known.reset();
}

void NoteTracker::restart() noexcept
{
    for (int n = 0; n < kNotes; ++n)
        cost[(std::size_t) n] = n == best ? 0.0 : 2.0;
}

void NoteTracker::pushVoiced (double cents, double weight, double switchCost, double hysteresis, const NoteSet& allowed, const double* attraction) noexcept
{
    if (best < 0)
        cost.fill (0.0);
    if (best < 0 || gap > 0)
        held = 0; // a new syllable: nothing is being held
    const int holding = best;
    const double grip = held * hop > kHeldSeconds ? hysteresis * stayed (std::abs (cents - level)) : 0.0;
    head = (head + 1) % (kMaxLag + 1);
    stored = std::min (stored + 1, kMaxLag + 1);
    auto& back = from[(std::size_t) head];

    // The cheapest note so far; a change starts from it. After a gap a change costs less: a new syllable is
    // often a new note.
    double low = 1.0e30;
    int lowest = 0;
    for (int n = 0; n < kNotes; ++n)
        if (cost[(std::size_t) n] < low)
        {
            low = cost[(std::size_t) n];
            lowest = n;
        }
    const double pause = std::min (1.0, gap * hop / 0.060);
    const double semitone = switchCost * (1.0 - 0.85 * pause);
    gap = 0;
    const auto before = cost;

    double nextLow = 1.0e30;
    const double w = std::max (weight, 0.0) / (2.0 * kSigma * kSigma);
    for (int n = 0; n < kNotes; ++n)
    {
        auto& c = cost[(std::size_t) n];
        back[(std::size_t) n] = (std::uint8_t) n;
        if (! allowed.test ((std::size_t) n))
        {
            c = kNever;
            continue;
        }
        // The cheapest way in: from the best note, or from a neighbour one or two semitones away. A wide interval
        // is cheap only if the voice has really gone that far: a tone is never taken for a third on its way.
        const auto price = [cents, semitone, n] (int m) {
            return semitone * std::max (reach (std::abs (n - m)), reach ((int) std::lround (std::abs (cents - 100.0 * m) / 100.0)));
        };
        double way = low + price (lowest);
        int origin = lowest;
        for (int step : { -2, -1, 1, 2 })
        {
            const int m = n + step;
            if (m < 0 || m >= kNotes)
                continue;
            const double x = before[(std::size_t) m] + price (m);
            if (x < way)
            {
                way = x;
                origin = m;
            }
        }
        if (way < c || (! known.test ((std::size_t) n) && best >= 0))
        {
            c = way;
            back[(std::size_t) n] = (std::uint8_t) origin;
        }
        double d = std::abs (cents - 100.0 * n);
        if (attraction != nullptr)
            d = std::max (0.0, d - attraction[n]);
        if (n == holding)
            d = std::max (0.0, d - grip);
        d = std::min (d, kFar);
        c += w * d * d;
        if (c < nextLow)
        {
            nextLow = c;
            best = n;
        }
    }
    known = allowed;
    if (best != holding)
        held = 0;
    level = held++ == 0 ? cents : level + std::min (1.0, hop / kLevelSeconds) * (cents - level);
    if (nextLow < 1.0e29)
        for (auto& c : cost)
            c = std::min (c - nextLow, kNever);
    backtrace();
}

void NoteTracker::pushUnvoiced() noexcept
{
    ++gap;
    if (best < 0)
        return;
    head = (head + 1) % (kMaxLag + 1);
    stored = std::min (stored + 1, kMaxLag + 1);
    auto& back = from[(std::size_t) head];
    for (int n = 0; n < kNotes; ++n)
        back[(std::size_t) n] = (std::uint8_t) n;
    backtrace();
}

void NoteTracker::backtrace() noexcept
{
    int n = best, h = head;
    const int depth = std::min (lag, stored - 1);
    path[0] = n;
    for (int k = 1; k <= depth; ++k)
    {
        n = from[(std::size_t) h][(std::size_t) n];
        h = (h + kMaxLag) % (kMaxLag + 1);
        path[(std::size_t) k] = n;
    }
    for (int k = depth + 1; k <= lag; ++k)
        path[(std::size_t) k] = path[(std::size_t) depth];
}

int NoteTracker::noteAt (int framesBack) const noexcept
{
    return best < 0 ? -1 : path[(std::size_t) std::clamp (framesBack, 0, lag)];
}

} // namespace zygote::tune
