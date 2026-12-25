#include "DSP/PitchCorrection/KeyFinder.h"

#include <algorithm>
#include <cmath>

namespace zygote::tune
{
void KeyFinder::begin()
{
    if (! prepared)
        filter.prepare();
    prepared = true;
    filter.reset();
    filter.setKey (0x0FFF, false);
    filter.setBoldness (0.6f);
    told = 0;
}

void KeyFinder::learn (const Sung& s) noexcept
{
    if (! prepared)
        return;
    filter.learn (s.cents * 0.01f - 24.0f, s.seconds, s.steady);
    ++told;
}

void KeyFinder::hear (const std::array<float, SongFilter::kKeys>* keys, double seconds) noexcept
{
    trackSeconds = keys != nullptr ? seconds : 0.0;
    if (keys != nullptr)
        track = *keys;
    if (prepared)
        filter.hear (keys);
}

KeyFinder::Answer KeyFinder::best (const std::array<float, SongFilter::kKeys>& p) noexcept
{
    const auto at = (int) (std::max_element (p.begin(), p.end()) - p.begin());
    const int twin = at < 12 ? 12 + (at + 9) % 12 : (at + 3) % 12; // the minor or major key with the same notes
    return { at, (double) (p[(std::size_t) at] + p[(std::size_t) twin]), 0, false };
}

KeyFinder::Answer KeyFinder::answer() const noexcept
{
    Answer a;
    if (prepared && told > 0)
        a = best (filter.keys());
    a.found = told >= kNotes && a.sure > kSure;
    if (! a.found && trackSeconds > 0.0)
    {
        std::array<float, SongFilter::kKeys> p {};
        for (std::size_t k = 0; k < p.size(); ++k)
            p[k] = std::exp (track[k]);
        if (auto t = best (p); t.sure > a.sure || told < kNotes)
        {
            t.found = trackSeconds >= kTrackSeconds && t.sure > kTrackSure;
            a = t;
        }
    }
    a.notes = told;
    return a;
}
} // namespace zygote::tune
