#include "DSP/Studio/StudioReader.h"

#include "DSP/Core/MathUtils.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace zygote::tune
{
namespace
{
    constexpr double kRate = 48000.0, kHop = 0.5 * StudioModel::kGridSeconds; // the frames of the live engine: two for each cell
    constexpr int kAhead = 8;
    constexpr double kShortest = 0.06; // seconds: a shorter part of a note is not worth a cut

    struct Part
    {
        double begin = 0.0, end = 0.0;
        int note = 0;
        double sure = 0.0;
        [[nodiscard]] double lasts() const noexcept { return end - begin; }
    };

    /** Neighbours that mean the same become one, and what is too short goes with the longer of its neighbours. */
    void tidy (std::vector<Part>& parts)
    {
        const auto join = [&parts] (std::size_t k, int note) { // k and the one after it
            auto& a = parts[k];
            const auto& b = parts[k + 1];
            a.sure = (a.sure * a.lasts() * (a.note == note ? 1.0 : 0.0) + b.sure * b.lasts() * (b.note == note ? 1.0 : 0.0))
                     / std::max (a.lasts() * (a.note == note ? 1.0 : 0.0) + b.lasts() * (b.note == note ? 1.0 : 0.0), 1.0e-9);
            a.end = b.end;
            a.note = note;
            parts.erase (parts.begin() + (std::ptrdiff_t) k + 1);
        };
        for (bool done = false; ! done;)
        {
            done = true;
            for (std::size_t k = 0; k + 1 < parts.size();)
                if (parts[k].note == parts[k + 1].note)
                    join (k, parts[k].note);
                else
                    ++k;
            const auto least = std::min_element (parts.begin(), parts.end(), [] (const Part& a, const Part& b) { return a.lasts() < b.lasts(); });
            if (parts.size() > 1 && least->lasts() < kShortest)
            {
                const auto k = (std::size_t) (least - parts.begin());
                const bool left = k + 1 == parts.size() || (k > 0 && parts[k - 1].lasts() >= parts[k + 1].lasts());
                join (left ? k - 1 : k, parts[left ? k - 1 : k + 1].note);
                done = false;
            }
        }
    }
} // namespace

std::vector<IntentDecoder::Stretch> StudioReader::cut (const Question& q)
{
    std::vector<IntentDecoder::Stretch> out;
    const auto planner = std::make_unique<CorrectionPlanner>();
    planner->prepare (kRate, kHop, kAhead);
    CorrectionSettings s;
    s.scaleMask = q.settings.mask;
    s.keyRoot = q.settings.root;
    s.referenceHz = q.settings.referenceHz;
    s.rescue = true;
    planner->setSettings (s);
    planner->setStretchLog (&out);

    PitchFrame f;
    CorrectionFrame ignored;
    const auto say = [&] (long long at, bool voiced, double cents, double confidence, double level) {
        f = PitchFrame {};
        f.centreSample = at;
        f.voiced = voiced;
        f.cents = cents;
        f.f0Hz = voiced ? centsToHz (cents) : 0.0;
        f.confidence = f.periodicity = confidence;
        f.voicing = voiced ? 1.0 : 0.0;
        f.levelDb = level;
        planner->push (f, ignored);
    };
    const auto size = q.cells.size();
    long long at = 0, silent = 1 << 20;
    double lastCents = 6000.0;
    for (std::size_t k = 0; k < size; ++k)
    {
        const auto& a = q.cells[k];
        const bool sounds = a.valid && a.voiced;
        silent = sounds ? 0 : silent + 1;
        at = (long long) (2 * k) * std::llround (kHop * kRate);
        if (silent * StudioModel::kGridSeconds > 11.0) // a longer pause says nothing more
            continue;
        const auto& b = k + 1 < size && q.cells[k + 1].valid && q.cells[k + 1].voiced == a.voiced ? q.cells[k + 1] : a;
        say (at, sounds, a.cents, a.confidence, a.levelDb);
        say (at + std::llround (kHop * kRate), sounds, 0.5 * (a.cents + b.cents), 0.5 * (a.confidence + b.confidence), 0.5 * (a.levelDb + b.levelDb));
        if (sounds)
            lastCents = a.cents;
    }
    // The last one is over when another begins.
    for (int k = 1; k <= 40 + 2 * kAhead; ++k)
        say (at + (k + 1) * std::llround (kHop * kRate), k > 40, lastCents, 1.0, -20.0);
    return out;
}

std::vector<StudioReading> StudioReader::read (const Question& q, const IntentModel* network)
{
    std::vector<StudioReading> out;
    const auto stretches = cut (q);
    const auto mask = (std::uint16_t) ((q.settings.mask & 0x0FFF) != 0 ? q.settings.mask & 0x0FFF : 0x0FFF);
    const bool keySet = mask != 0x0FFF, minor = ((mask >> 3) & 1) != 0 && ((mask >> 4) & 1) == 0;
    const int root = ((q.settings.root % 12) + 12) % 12, origin = keySet ? 24 + root : 24;

    std::vector<TakeReader::Stretch> take;
    for (const auto& s : stretches)
        take.push_back ({ (float) (s.cents * 0.01 - origin), (float) s.seconds, (float) s.steady, (float) s.gap });

    // The backing track: its key from all of it, then what sounded under every stretch.
    BackingHarmony harmony;
    std::array<float, 24> keys {};
    bool heard = false;
    if (! q.track.empty())
    {
        harmony.prepare (StudioModel::kTrackSeconds);
        const auto play = [&harmony, &q] (std::size_t& next, double until) {
            for (; next < q.track.size() && (double) next * StudioModel::kTrackSeconds <= until; ++next)
                if (const auto& c = q.track[next]; c.valid)
                {
                    BackingFrame b;
                    b.time = (double) next * StudioModel::kTrackSeconds * kRate;
                    b.sounding = c.sounding;
                    for (std::size_t p = 0; p < 12; ++p)
                    {
                        b.chroma[p] = (float) c.chroma[p] / 255.0f;
                        b.bass[p] = (float) c.bass[p] / 255.0f;
                    }
                    harmony.push (b);
                }
        };
        std::size_t next = 0;
        play (next, 1.0e9);
        heard = harmony.heard();
        if (heard)
        {
            keys = harmony.keys();
            const auto known = harmony.remember();
            harmony.reset();
            harmony.recall (known);
            next = 0;
            for (std::size_t j = 0; j < take.size(); ++j)
            {
                const auto& s = stretches[j];
                play (next, (double) s.end / kRate + StudioModel::kTrackSeconds);
                take[j].chorded = harmony.under ((double) s.begin, (double) s.end, s.seconds, kRate, keySet, root, minor, take[j].chord);
            }
        }
    }

    const auto logp = TakeReader::read (take, mask, minor, (float) std::clamp (q.settings.amount, 0.0, 1.0), network, heard ? &keys : nullptr);
    std::vector<Part> said (take.size());
    for (std::size_t j = 0; j < take.size(); ++j)
    {
        const auto best = std::max_element (logp[j].begin(), logp[j].end());
        double sum = 0.0;
        for (float v : logp[j])
            sum += v > -1.0e3f ? std::exp ((double) (v - *best)) : 0.0;
        const int from = *best > -1.0e3f ? (int) (best - logp[j].begin()) - (int) logp[j].size() / 2 : 0; // no note there at all: as sung
        said[j] = { (double) stretches[j].begin / kRate, (double) stretches[j].end / kRate + kHop, (int) std::nearbyint (take[j].pitch) + from + origin, 1.0 / std::max (sum, 1.0) };
    }

    std::size_t first = 0;
    for (const auto& n : q.notes) // sorted, like the stretches
    {
        while (first < said.size() && said[first].end <= n.start)
            ++first;
        if (n.edited)
            continue;
        std::vector<Part> parts;
        for (std::size_t j = first; j < said.size() && said[j].begin < n.end; ++j)
        {
            Part p = said[j];
            p.begin = std::max (p.begin, n.start);
            p.end = std::min (p.end, n.end);
            if (p.lasts() > 0.0 && p.note >= 0 && p.note <= 127)
                parts.push_back (p);
        }
        if (parts.empty())
            continue;
        tidy (parts);
        StudioReading r { n.id, n.start, n.end, {} };
        for (const auto& p : parts)
            r.parts.push_back ({ r.parts.empty() ? n.start : p.begin, p.note, (float) p.sure });
        out.push_back (std::move (r));
    }
    return out;
}
} // namespace zygote::tune
