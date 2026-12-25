#include "DSP/Studio/StudioModel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace zygote::tune
{
namespace
{
    constexpr std::size_t kMaxUndo = 200;
    constexpr int kBridgeCells = 6;       // unvoiced gaps up to 30 ms stay inside a voiced run
    constexpr int kMedianHalf = 6;        // +-30 ms median (jitter, octave blips)
    constexpr int kMeanHalf = 18;         // +-90 ms mean (about one vibrato period: vibrato-free)
    constexpr double kSplitSemitones = 0.75; // centre farther than this from the note: candidate
    constexpr int kSplitCells = 12;       // ... for at least 60 ms: note change
    constexpr int kMinNoteCells = 8;      // 40 ms
    constexpr float kVoicedConfidence = 0.4f;
} // namespace

double StudioModel::snapCents (double cents, const Snap& snap) noexcept
{
    const double rel = (cents - snap.referenceOffset) / 100.0;
    const auto base = (long long) std::llround (rel);
    const std::uint16_t mask = (snap.mask & 0x0FFF) != 0 ? snap.mask : (std::uint16_t) 0x0FFF;
    long long best = base;
    double bestDist = std::numeric_limits<double>::max();
    for (long long n = base - 6; n <= base + 6; ++n)
    {
        if (((mask >> (int) (((n % 12) + 12) % 12)) & 1u) == 0)
            continue;
        const double d = std::abs ((double) n - rel);
        if (d < bestDist)
        {
            bestDist = d;
            best = n;
        }
    }
    return snap.referenceOffset + 100.0 * (double) best;
}

// Capture and segmentation ------------------------------------------------------------------------

void StudioModel::addCapture (const CaptureFrame* frames, int count)
{
    for (int k = 0; k < count; ++k)
    {
        const auto& f = frames[k];
        if (! (f.time >= 0.0) || f.time >= kMaxSeconds)
            continue;
        const auto idx = (std::size_t) std::llround (f.time / kGridSeconds);
        if (idx >= cells.size())
            cells.resize (idx + 1);
        cells[idx] = { f.cents, f.confidence, f.levelDb, f.voiced, true };
        const double t = (double) idx * kGridSeconds;
        if (! hasPendingCapture())
        {
            dirtyStart = t;
            dirtyEnd = t + kGridSeconds;
        }
        else
        {
            dirtyStart = std::min (dirtyStart, t);
            dirtyEnd = std::max (dirtyEnd, t + kGridSeconds);
        }
    }
    if (count > 0)
        touch();
}

void StudioModel::addTrack (const TrackFrame* frames, int count)
{
    for (int k = 0; k < count; ++k)
    {
        const auto& f = frames[k];
        if (! (f.time >= 0.0) || f.time >= kMaxSeconds)
            continue;
        const auto idx = (std::size_t) std::llround (f.time / kTrackSeconds);
        if (idx >= trackCells.size())
            trackCells.resize (idx + 1);
        trackCells[idx] = { f.chroma, f.bass, f.sounding, true };
    }
    if (count > 0)
        touch();
}

void StudioModel::segmentPending (const Snap& snap, double holdBackSeconds)
{
    if (! hasPendingCapture())
        return;
    const double end = dirtyEnd - std::max (0.0, holdBackSeconds);
    if (end <= dirtyStart)
        return;
    segment (dirtyStart, end, snap, false);
    dirtyStart = end;
    if (dirtyStart >= dirtyEnd)
        dirtyStart = dirtyEnd = 0.0;
}

void StudioModel::segment (double t0, double t1, const Snap& snap, bool undoable)
{
    if (undoable)
        pushUndo();
    const int n = (int) cells.size();
    auto voicedCell = [this] (int c) {
        const auto& x = cells[(std::size_t) c];
        return x.valid && x.voiced && x.confidence >= kVoicedConfidence;
    };
    int c0 = std::clamp ((int) std::floor (t0 / kGridSeconds), 0, n);
    int c1 = std::clamp ((int) std::ceil (t1 / kGridSeconds), 0, n);
    while (c0 > 0 && voicedCell (c0 - 1))
        --c0;
    while (c1 < n && voicedCell (c1))
        ++c1;
    const double r0 = c0 * kGridSeconds, r1 = c1 * kGridSeconds;
    std::erase_if (noteList, [r0, r1] (const StudioNoteModel& m) { return m.end > r0 && m.start < r1; });

    int c = c0;
    while (c < c1)
    {
        if (! voicedCell (c))
        {
            ++c;
            continue;
        }
        int last = c, gap = 0;
        for (int k = c + 1; k < n; ++k)
        {
            if (voicedCell (k))
            {
                last = k;
                gap = 0;
            }
            else if (++gap > kBridgeCells)
            {
                break;
            }
        }
        segmentRun (c, last + 1, snap);
        c = last + 1;
    }
    sortNotes();
    touch();
}

void StudioModel::segmentRun (int a, int b, const Snap& snap)
{
    const int len = b - a;
    if (len < kMinNoteCells)
        return;
    // Raw pitch with bridged gaps held, then a vibrato-free centre (median, then +-90 ms mean).
    std::vector<double> p ((std::size_t) len), med ((std::size_t) len), centre ((std::size_t) len), prefix ((std::size_t) len + 1, 0.0);
    double held = 0.0;
    for (int k = 0; k < len; ++k)
    {
        const auto& x = cells[(std::size_t) (a + k)];
        if (x.valid && x.voiced && x.confidence >= kVoicedConfidence)
        {
            held = x.cents;
            break;
        }
    }
    for (int k = 0; k < len; ++k)
    {
        const auto& x = cells[(std::size_t) (a + k)];
        if (x.valid && x.voiced && x.confidence >= kVoicedConfidence)
            held = x.cents;
        p[(std::size_t) k] = held;
    }
    std::vector<double> window;
    window.reserve (2 * kMedianHalf + 1);
    for (int k = 0; k < len; ++k)
    {
        window.clear();
        for (int j = std::max (0, k - kMedianHalf); j <= std::min (len - 1, k + kMedianHalf); ++j)
            window.push_back (p[(std::size_t) j]);
        std::nth_element (window.begin(), window.begin() + (std::ptrdiff_t) (window.size() / 2), window.end());
        med[(std::size_t) k] = window[window.size() / 2];
        prefix[(std::size_t) k + 1] = prefix[(std::size_t) k] + med[(std::size_t) k];
    }
    for (int k = 0; k < len; ++k)
    {
        const int lo = std::max (0, k - kMeanHalf), hi = std::min (len, k + kMeanHalf + 1);
        centre[(std::size_t) k] = (prefix[(std::size_t) hi] - prefix[(std::size_t) lo]) / (hi - lo);
    }

    // Note changes: the centre stays more than 0.75 semitone from the current note for 60 ms; the
    // cut goes back to where it left the half-semitone band.
    auto semi = [&] (int k) { return (centre[(std::size_t) k] - snap.referenceOffset) / 100.0; };
    std::vector<int> cuts { 0 };
    double ref = std::round (semi (0));
    int away = 0;
    for (int k = 1; k < len; ++k)
    {
        if (std::abs (semi (k) - ref) > kSplitSemitones)
        {
            if (++away >= kSplitCells)
            {
                int cut = k - away + 1;
                while (cut > cuts.back() + 1 && std::abs (semi (cut - 1) - ref) > 0.5)
                    --cut;
                cuts.push_back (cut);
                // The new note's semitone from the settled centre: median over the next 200 ms
                // (at the decision point the centre is still moving through the transition).
                window.clear();
                for (int j = k; j < std::min (len, k + 40); ++j)
                    window.push_back (semi (j));
                std::nth_element (window.begin(), window.begin() + (std::ptrdiff_t) (window.size() / 2), window.end());
                ref = std::round (window[window.size() / 2]);
                away = 0;
            }
        }
        else
        {
            away = 0;
        }
    }
    cuts.push_back (len);

    // Fragments shorter than 40 ms join their left neighbour (the first one joins the right).
    std::vector<std::pair<int, int>> parts;
    for (std::size_t q = 0; q + 1 < cuts.size(); ++q)
    {
        const int s0 = cuts[q], s1 = cuts[q + 1];
        if (s1 - s0 < kMinNoteCells && ! parts.empty())
            parts.back().second = s1;
        else
            parts.emplace_back (s0, s1);
    }
    if (parts.size() > 1 && parts.front().second - parts.front().first < kMinNoteCells)
    {
        parts[1].first = parts.front().first;
        parts.erase (parts.begin());
    }
    // Neighbours whose bodies sit on the same semitone are one note (vibrato or a slow scoop can
    // trigger a split without a real note change).
    for (std::size_t q = 1; q < parts.size();)
    {
        const double m0 = medianCents ((a + parts[q - 1].first) * kGridSeconds, (a + parts[q - 1].second) * kGridSeconds);
        const double m1 = medianCents ((a + parts[q].first) * kGridSeconds, (a + parts[q].second) * kGridSeconds);
        if (std::abs (m0 - m1) < 50.0)
        {
            parts[q - 1].second = parts[q].second;
            parts.erase (parts.begin() + (std::ptrdiff_t) q);
        }
        else
        {
            ++q;
        }
    }
    for (const auto& [s0, s1] : parts)
    {
        StudioNoteModel m;
        m.id = nextId++;
        m.start = (a + s0) * kGridSeconds;
        m.end = (a + s1) * kGridSeconds;
        m.originalCents = medianCents (m.start, m.end);
        m.targetCents = snapCents (m.originalCents, snap);
        noteList.push_back (m);
    }
}

double StudioModel::medianCents (double t0, double t1) const
{
    // Median of the note body (15 % trimmed at both ends: onsets and releases are not the note).
    const int c0 = std::clamp ((int) std::floor (t0 / kGridSeconds), 0, (int) cells.size());
    const int c1 = std::clamp ((int) std::ceil (t1 / kGridSeconds), c0, (int) cells.size());
    const int trim = (c1 - c0) * 15 / 100;
    std::vector<double> v;
    for (int pass = 0; pass < 2 && v.empty(); ++pass)
        for (int c = c0 + (pass == 0 ? trim : 0); c < c1 - (pass == 0 ? trim : 0); ++c)
        {
            const auto& x = cells[(std::size_t) c];
            if (x.valid && x.voiced && x.confidence >= kVoicedConfidence)
                v.push_back (x.cents);
        }
    if (v.empty())
        return 6000.0;
    std::nth_element (v.begin(), v.begin() + (std::ptrdiff_t) (v.size() / 2), v.end());
    return v[v.size() / 2];
}

void StudioModel::sortNotes()
{
    std::sort (noteList.begin(), noteList.end(), [] (const auto& x, const auto& y) { return x.start < y.start; });
}

// Edits -------------------------------------------------------------------------------------------

void StudioModel::pushUndo()
{
    undoStack.push_back (snapshot());
    if (undoStack.size() > kMaxUndo)
        undoStack.erase (undoStack.begin());
    redoStack.clear();
}

void StudioModel::restore (const Snapshot& s)
{
    noteList = s.notes;
    strokeList = s.strokes;
    nextId = s.nextId;
    nextStroke = s.nextStroke;
    touch();
}

bool StudioModel::undo()
{
    if (undoStack.empty())
        return false;
    redoStack.push_back (snapshot());
    restore (undoStack.back());
    undoStack.pop_back();
    return true;
}

bool StudioModel::redo()
{
    if (redoStack.empty())
        return false;
    undoStack.push_back (snapshot());
    restore (redoStack.back());
    redoStack.pop_back();
    return true;
}

StudioNoteModel* StudioModel::findMutable (std::int32_t id) noexcept
{
    for (auto& m : noteList)
        if (m.id == id)
            return &m;
    return nullptr;
}

const StudioNoteModel* StudioModel::find (std::int32_t id) const noexcept
{
    for (const auto& m : noteList)
        if (m.id == id)
            return &m;
    return nullptr;
}

const StudioNoteModel* StudioModel::noteAt (double t) const noexcept
{
    auto it = std::upper_bound (noteList.begin(), noteList.end(), t, [] (double v, const auto& m) { return v < m.start; });
    if (it == noteList.begin())
        return nullptr;
    --it;
    return t < it->end ? &*it : nullptr;
}

int StudioModel::editedCount() const noexcept
{
    return (int) std::count_if (noteList.begin(), noteList.end(), [] (const auto& m) { return m.edited; });
}

int StudioModel::readCount() const noexcept
{
    return (int) std::count_if (noteList.begin(), noteList.end(), [] (const auto& m) { return ! m.edited && m.meant >= 0; });
}

void StudioModel::setTargets (const std::vector<std::pair<std::int32_t, double>>& targets, bool newUndoStep)
{
    if (targets.empty())
        return;
    if (newUndoStep)
        pushUndo();
    for (const auto& [id, cents] : targets)
        if (auto* m = findMutable (id))
        {
            m->targetCents = std::clamp (cents, 1200.0, 12000.0);
            m->edited = true;
        }
    touch();
}

void StudioModel::setParam (const std::vector<std::int32_t>& ids, Param p, float value)
{
    if (ids.empty())
        return;
    pushUndo();
    for (const auto id : ids)
        if (auto* m = findMutable (id))
        {
            switch (p)
            {
                case Param::Strength:     m->strength = std::clamp (value, 0.0f, 1.0f); break;
                case Param::Drift:        m->drift = std::clamp (value, 0.0f, 1.0f); break;
                case Param::Vibrato:      m->vibrato = std::clamp (value, -1.0f, 2.0f); break;
                case Param::TransitionMs: m->transitionMs = value < 0.0f ? -1.0f : std::min (value, 2000.0f); break;
                case Param::OnsetKeep:    m->onsetKeep = value < 0.0f ? -1.0f : std::min (value, 1.0f); break;
                case Param::Bypass:       m->bypass = value > 0.5f; break;
            }
            m->edited = true;
        }
    touch();
}

void StudioModel::quantize (const std::vector<std::int32_t>& ids, const Snap& snap, float strength, float transitionMs)
{
    if (ids.empty())
        return;
    pushUndo();
    for (const auto id : ids)
        if (auto* m = findMutable (id))
        {
            m->targetCents = snapCents (m->originalCents, snap);
            m->strength = std::clamp (strength, 0.0f, 1.0f);
            m->transitionMs = transitionMs < 0.0f ? -1.0f : transitionMs;
            m->bypass = false;
            m->edited = true;
        }
    touch();
}

void StudioModel::applyReading (const std::vector<StudioReading>& reading, double referenceOffset)
{
    pushUndo();
    for (const auto& r : reading)
    {
        auto* m = findMutable (r.id);
        if (m == nullptr || m->edited || r.parts.empty() || m->start != r.start || m->end != r.end)
            continue;
        const StudioNoteModel whole = *m;
        for (std::size_t k = 0; k < r.parts.size(); ++k)
        {
            StudioNoteModel n = whole;
            n.start = k == 0 ? whole.start : r.parts[k].from;
            n.end = k + 1 < r.parts.size() ? r.parts[k + 1].from : whole.end;
            n.meant = r.parts[k].note;
            n.sure = r.parts[k].sure;
            n.targetCents = 100.0 * n.meant + referenceOffset;
            if (r.parts.size() > 1)
                n.originalCents = medianCents (n.start, n.end);
            if (k == 0)
            {
                *m = n;
                continue;
            }
            n.id = nextId++;
            noteList.push_back (n); // m is not used after this
        }
    }
    sortNotes();
    touch();
}

void StudioModel::resetNotes (const std::vector<std::int32_t>& ids, const Snap& snap)
{
    if (ids.empty())
        return;
    pushUndo();
    for (const auto id : ids)
        if (auto* m = findMutable (id))
        {
            StudioNoteModel fresh;
            fresh.id = m->id;
            fresh.start = m->start;
            fresh.end = m->end;
            fresh.originalCents = m->originalCents;
            fresh.targetCents = snapCents (m->originalCents, snap);
            *m = fresh;
        }
    touch();
}

std::int32_t StudioModel::split (std::int32_t id, double t, const Snap& snap)
{
    auto* m = findMutable (id);
    if (m == nullptr || t <= m->start + 0.02 || t >= m->end - 0.02)
        return -1;
    pushUndo();
    m = findMutable (id);
    StudioNoteModel right = *m;
    right.id = nextId++;
    right.start = t;
    m->end = t;
    m->originalCents = medianCents (m->start, m->end);
    right.originalCents = medianCents (right.start, right.end);
    if (! m->edited && m->meant < 0) // a note that was read means the same in both halves
        m->targetCents = snapCents (m->originalCents, snap);
    if (! right.edited && right.meant < 0)
        right.targetCents = snapCents (right.originalCents, snap);
    const auto newId = right.id;
    noteList.push_back (right);
    sortNotes();
    touch();
    return newId;
}

bool StudioModel::merge (const std::vector<std::int32_t>& ids, const Snap& snap)
{
    std::vector<StudioNoteModel> sel;
    for (const auto id : ids)
        if (const auto* m = find (id))
            sel.push_back (*m);
    if (sel.size() < 2)
        return false;
    pushUndo();
    std::sort (sel.begin(), sel.end(), [] (const auto& x, const auto& y) { return x.start < y.start; });
    const double end = sel.back().end;
    std::erase_if (noteList, [&] (const auto& m) {
        return m.id != sel.front().id && std::any_of (sel.begin(), sel.end(), [&] (const auto& s) { return s.id == m.id; });
    });
    if (auto* first = findMutable (sel.front().id))
    {
        first->end = end;
        first->originalCents = medianCents (first->start, first->end);
        if (! first->edited && first->meant < 0)
            first->targetCents = snapCents (first->originalCents, snap);
    }
    // Notes that were between the merged ones are absorbed too.
    std::erase_if (noteList, [&] (const auto& m) { return m.id != sel.front().id && m.start >= sel.front().start && m.end <= end; });
    touch();
    return true;
}

void StudioModel::removeNotes (const std::vector<std::int32_t>& ids)
{
    if (ids.empty())
        return;
    pushUndo();
    std::erase_if (noteList, [&] (const auto& m) { return std::find (ids.begin(), ids.end(), m.id) != ids.end(); });
    touch();
}

void StudioModel::trimStrokes (double t0, double t1)
{
    std::vector<Stroke> out;
    for (auto& s : strokeList)
    {
        Stroke left { s.id, {} }, right { 0, {} };
        for (const auto& pt : s.points)
        {
            if (pt.time < t0)
                left.points.push_back (pt);
            else if (pt.time > t1)
                right.points.push_back (pt);
        }
        if (left.points.size() >= 2)
            out.push_back (std::move (left));
        if (right.points.size() >= 2)
        {
            right.id = nextStroke++;
            for (auto& pt : right.points)
                pt.stroke = right.id;
            out.push_back (std::move (right));
        }
    }
    strokeList = std::move (out);
}

void StudioModel::addStroke (std::vector<StudioCurvePoint> points)
{
    std::sort (points.begin(), points.end(), [] (const auto& x, const auto& y) { return x.time < y.time; });
    std::erase_if (points, [] (const auto& pt) { return ! (pt.time >= 0.0) || ! std::isfinite (pt.cents); });
    if (points.size() < 2 || points.back().time - points.front().time < 0.01)
        return;
    pushUndo();
    // Light smoothing of the mouse path (3-point mean), then the stroke replaces its time range.
    std::vector<StudioCurvePoint> smooth = points;
    for (std::size_t k = 1; k + 1 < points.size(); ++k)
        smooth[k].cents = (points[k - 1].cents + points[k].cents + points[k + 1].cents) / 3.0f;
    trimStrokes (smooth.front().time, smooth.back().time);
    Stroke s { nextStroke++, std::move (smooth) };
    for (auto& pt : s.points)
        pt.stroke = s.id;
    strokeList.push_back (std::move (s));
    std::sort (strokeList.begin(), strokeList.end(), [] (const auto& x, const auto& y) { return x.points.front().time < y.points.front().time; });
    touch();
}

void StudioModel::eraseCurves (double t0, double t1)
{
    if (strokeList.empty())
        return;
    pushUndo();
    trimStrokes (std::min (t0, t1), std::max (t0, t1));
    touch();
}

void StudioModel::clearEdits()
{
    pushUndo();
    for (auto& m : noteList)
    {
        StudioNoteModel fresh;
        fresh.id = m.id;
        fresh.start = m.start;
        fresh.end = m.end;
        fresh.originalCents = m.originalCents;
        fresh.targetCents = m.targetCents;
        m = fresh;
    }
    strokeList.clear();
    touch();
}

void StudioModel::clearAll()
{
    cells.clear();
    trackCells.clear();
    noteList.clear();
    strokeList.clear();
    undoStack.clear();
    redoStack.clear();
    dirtyStart = dirtyEnd = 0.0;
    touch();
}

std::vector<StudioModel::KeySegment> StudioModel::keyTimeline (double windowSeconds, double hopSeconds, double referenceOffset) const
{
    std::vector<KeySegment> out;
    if (noteList.empty())
        return out;
    const double end = noteList.back().end;
    const double half = 0.5 * windowSeconds;
    KeyDetector detector;
    for (double c = noteList.front().start; c <= end; c += hopSeconds)
    {
        detector.reset();
        for (const auto& n : noteList)
        {
            const double a = std::max (n.start, c - half), b = std::min (n.end, c + half);
            if (b - a < 0.05)
                continue;
            const int note = (int) std::lround ((n.originalCents - referenceOffset) / 100.0);
            detector.addEvidence (((note % 12) + 12) % 12, b - a, 1.0, true);
        }
        const auto r = detector.evaluate();
        if (! r.confident)
            continue;
        const double s0 = c - 0.5 * hopSeconds, s1 = c + 0.5 * hopSeconds;
        const auto& k = r.top[0];
        if (! out.empty() && out.back().root == k.root && out.back().minor == k.minor && s0 - out.back().end < 1.5 * hopSeconds)
        {
            out.back().end = s1;
            out.back().probability = std::max (out.back().probability, k.probability);
        }
        else
        {
            out.push_back ({ std::max (0.0, s0), s1, k.root, k.minor, k.probability });
        }
    }
    return out;
}

// Plan and serialisation --------------------------------------------------------------------------

void StudioModel::buildPlan (StudioPlan& plan, bool enabled) const noexcept
{
    plan.numNotes = 0;
    plan.numCurve = 0;
    for (const auto& m : noteList)
    {
        if ((! m.edited && m.meant < 0) || plan.numNotes >= StudioPlan::kMaxNotes)
            continue;
        auto& n = plan.notes[(std::size_t) plan.numNotes++];
        n.start = m.start;
        n.end = m.end;
        n.targetCents = m.targetCents;
        n.strength = m.strength;
        n.drift = m.drift;
        n.vibrato = m.vibrato;
        n.transitionMs = m.transitionMs;
        n.onsetKeep = m.onsetKeep;
        n.id = m.id;
        n.bypass = m.bypass;
        n.meant = m.edited ? -1 : m.meant;
        n.sungCents = m.originalCents;
    }
    for (const auto& s : strokeList)
        for (const auto& pt : s.points)
            if (plan.numCurve < StudioPlan::kMaxCurvePoints)
                plan.curve[(std::size_t) plan.numCurve++] = pt;
    plan.enabled = enabled && (plan.numNotes > 0 || plan.numCurve > 1);
}

namespace
{
    template <typename T>
    void put (std::vector<std::uint8_t>& out, T v)
    {
        const auto at = out.size();
        out.resize (at + sizeof (T));
        std::memcpy (out.data() + at, &v, sizeof (T));
    }

    struct Reader
    {
        const std::uint8_t* p;
        std::size_t left;
        bool ok = true;
        template <typename T>
        T get()
        {
            T v {};
            if (left < sizeof (T))
            {
                ok = false;
                return v;
            }
            std::memcpy (&v, p, sizeof (T));
            p += sizeof (T);
            left -= sizeof (T);
            return v;
        }
    };

    constexpr std::uint32_t kMagic = 0x3153545Au; // "ZTS1"
    constexpr std::uint32_t kMore = 0x2B53545Au;  // "ZTS+": what came with 0.8.0, after the end of what 0.7.0 reads
} // namespace

std::vector<std::uint8_t> StudioModel::serialise() const
{
    std::vector<std::uint8_t> out;
    out.reserve (16 + cells.size() * 5 + noteList.size() * 56);
    put (out, kMagic);
    put (out, (std::uint32_t) 1);
    put (out, (std::uint32_t) cells.size());
    for (const auto& c : cells)
    {
        put (out, (std::uint16_t) std::clamp (std::lround (c.cents * 4.0f), 0L, 65535L));
        put (out, (std::uint8_t) std::clamp (std::lround (c.confidence * 255.0f), 0L, 255L));
        put (out, (std::uint8_t) std::clamp (std::lround ((c.levelDb + 120.0f) * 2.0f), 0L, 255L));
        put (out, (std::uint8_t) ((c.voiced ? 1 : 0) | (c.valid ? 2 : 0)));
    }
    put (out, nextId);
    put (out, nextStroke);
    put (out, (std::uint32_t) noteList.size());
    for (const auto& m : noteList)
    {
        put (out, m.id);
        put (out, m.start);
        put (out, m.end);
        put (out, m.originalCents);
        put (out, m.targetCents);
        put (out, m.strength);
        put (out, m.drift);
        put (out, m.vibrato);
        put (out, m.transitionMs);
        put (out, m.onsetKeep);
        put (out, (std::uint8_t) ((m.bypass ? 1 : 0) | (m.edited ? 2 : 0)));
    }
    put (out, (std::uint32_t) strokeList.size());
    for (const auto& s : strokeList)
    {
        put (out, s.id);
        put (out, (std::uint32_t) s.points.size());
        for (const auto& pt : s.points)
        {
            put (out, pt.time);
            put (out, pt.cents);
        }
    }
    if (trackCells.empty() && std::none_of (noteList.begin(), noteList.end(), [] (const auto& m) { return m.meant >= 0; }))
        return out;
    put (out, kMore);
    put (out, (std::uint32_t) 1);
    for (const auto& m : noteList)
    {
        put (out, (std::int8_t) m.meant);
        put (out, (std::uint8_t) std::clamp (std::lround (m.sure * 255.0f), 0L, 255L));
    }
    put (out, (std::uint32_t) trackCells.size());
    for (const auto& c : trackCells)
    {
        put (out, (std::uint8_t) ((c.sounding ? 1 : 0) | (c.valid ? 2 : 0)));
        out.insert (out.end(), c.chroma.begin(), c.chroma.end());
        out.insert (out.end(), c.bass.begin(), c.bass.end());
    }
    return out;
}

bool StudioModel::deserialise (const std::uint8_t* data, std::size_t size)
{
    Reader r { data, size };
    if (r.get<std::uint32_t>() != kMagic || r.get<std::uint32_t>() != 1 || ! r.ok)
        return false;
    const auto numCells = r.get<std::uint32_t>();
    if (numCells > (std::uint32_t) (kMaxSeconds / kGridSeconds) + 1 || (std::size_t) numCells * 5 > r.left)
        return false;
    std::vector<Cell> newCells (numCells);
    for (auto& c : newCells)
    {
        c.cents = r.get<std::uint16_t>() / 4.0f;
        c.confidence = r.get<std::uint8_t>() / 255.0f;
        c.levelDb = r.get<std::uint8_t>() / 2.0f - 120.0f;
        const auto flags = r.get<std::uint8_t>();
        c.voiced = (flags & 1) != 0;
        c.valid = (flags & 2) != 0;
    }
    const auto newNextId = r.get<std::int32_t>();
    const auto newNextStroke = r.get<std::int32_t>();
    const auto numNotes = r.get<std::uint32_t>();
    if (! r.ok || (std::size_t) numNotes * 57 > r.left)
        return false;
    std::vector<StudioNoteModel> newNotes (numNotes);
    for (auto& m : newNotes)
    {
        m.id = r.get<std::int32_t>();
        m.start = r.get<double>();
        m.end = r.get<double>();
        m.originalCents = r.get<double>();
        m.targetCents = r.get<double>();
        m.strength = r.get<float>();
        m.drift = r.get<float>();
        m.vibrato = r.get<float>();
        m.transitionMs = r.get<float>();
        m.onsetKeep = r.get<float>();
        const auto flags = r.get<std::uint8_t>();
        m.bypass = (flags & 1) != 0;
        m.edited = (flags & 2) != 0;
        if (! (m.end > m.start) || ! std::isfinite (m.targetCents))
            return false;
    }
    const auto numStrokes = r.get<std::uint32_t>();
    std::vector<Stroke> newStrokes;
    for (std::uint32_t k = 0; k < numStrokes && r.ok; ++k)
    {
        Stroke s;
        s.id = r.get<std::int32_t>();
        const auto numPoints = r.get<std::uint32_t>();
        if (! r.ok || (std::size_t) numPoints * 12 > r.left)
            return false;
        s.points.resize (numPoints);
        for (auto& pt : s.points)
        {
            pt.time = r.get<double>();
            pt.cents = r.get<float>();
            pt.stroke = s.id;
        }
        newStrokes.push_back (std::move (s));
    }
    if (! r.ok)
        return false;
    std::vector<TrackCell> newTrack;
    if (r.left >= 8 && r.get<std::uint32_t>() == kMore && r.get<std::uint32_t>() == 1)
    {
        for (auto& m : newNotes)
        {
            m.meant = std::clamp ((int) r.get<std::int8_t>(), -1, 127);
            m.sure = r.get<std::uint8_t>() / 255.0f;
        }
        const auto numTrack = r.get<std::uint32_t>();
        if (! r.ok || numTrack > (std::uint32_t) (kMaxSeconds / kTrackSeconds) + 1 || (std::size_t) numTrack * 25 > r.left)
            return false;
        newTrack.resize (numTrack);
        for (auto& c : newTrack)
        {
            const auto flags = r.get<std::uint8_t>();
            c.sounding = (flags & 1) != 0;
            c.valid = (flags & 2) != 0;
            for (auto* row : { &c.chroma, &c.bass })
                for (auto& v : *row)
                    v = r.get<std::uint8_t>();
        }
    }
    trackCells = std::move (newTrack);
    cells = std::move (newCells);
    noteList = std::move (newNotes);
    strokeList = std::move (newStrokes);
    nextId = std::max (newNextId, 1);
    nextStroke = std::max (newNextStroke, 1);
    for (const auto& m : noteList)
        nextId = std::max (nextId, m.id + 1);
    for (const auto& st : strokeList)
        nextStroke = std::max (nextStroke, st.id + 1);
    sortNotes();
    undoStack.clear();
    redoStack.clear();
    dirtyStart = dirtyEnd = 0.0;
    touch();
    return true;
}

} // namespace zygote::tune
