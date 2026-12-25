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
}

KeyFinder::Answer KeyFinder::answer() const noexcept
{
    // Voice and track are two witnesses of the same key.
    std::array<double, SongFilter::kKeys> p {};
    double all = 0.0;
    for (std::size_t k = 0; k < p.size(); ++k)
    {
        const double usual = (k < 12 ? 0.65 : 0.35) / 12.0;
        p[k] = (prepared && told > 0 ? (double) filter.found()[k] : usual) * (trackSeconds > 0.0 ? std::exp ((double) track[k]) / usual : 1.0);
        all += p[k];
    }
    const auto at = (int) (std::max_element (p.begin(), p.end()) - p.begin());
    const int twin = at < 12 ? 12 + (at + 9) % 12 : (at + 3) % 12; // the minor or major key with the same notes
    Answer a { at, (p[(std::size_t) at] + p[(std::size_t) twin]) / std::max (all, 1.0e-30), told, false };
    a.found = (told >= kNotes && a.sure > kSure) || (trackSeconds >= kTrackSeconds && a.sure > kTrackSure);
    return a;
}
} // namespace zygote::tune
