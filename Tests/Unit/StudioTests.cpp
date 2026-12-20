#include "DSP/Studio/StudioModel.h"
#include "DSP/ZviaProcessor.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <vector>

using namespace zygote::tune;

namespace
{
constexpr double kFs = 48000.0;
constexpr double kHop = 0.0025;

/** Planner run where a studio plan (built from the model) supplies the per-frame overrides. */
std::vector<CorrectionFrame> runWithPlan (const CorrectionSettings& s, const StudioPlan* plan, double seconds,
                                          const std::function<double (double)>& centsAt)
{
    CorrectionPlanner p;
    p.prepare (kFs, kHop, 8);
    p.setSettings (s);
    std::vector<CorrectionFrame> out;
    for (int k = 0; k < (int) std::lround (seconds / kHop); ++k)
    {
        const double t = k * kHop;
        PitchFrame f;
        f.centreSample = (long long) std::llround (t * kFs);
        f.voiced = true;
        f.cents = centsAt (t);
        f.f0Hz = centsToHz (f.cents);
        f.confidence = 0.9;
        f.voicing = 0.95;
        CorrectionFrame c;
        if (p.push (f, c, plan != nullptr ? plan->query (t) : NoteOverride {}))
            out.push_back (c);
    }
    return out;
}

double outputAt (const std::vector<CorrectionFrame>& v, double t)
{
    const auto s = (long long) std::llround (t * kFs);
    for (const auto& f : v)
        if (f.time >= s)
            return f.outputCents;
    return v.back().outputCents;
}

/** Capture of three sung notes (A3, B3 with vibrato, C4), 0.5 s each, slightly out of tune. */
std::vector<CaptureFrame> threeNotes()
{
    std::vector<CaptureFrame> v;
    for (int k = 0; k < 600; ++k)
    {
        const double t = 1.0 + k * kHop;
        const double u = t - 1.0;
        double cents = u < 0.5 ? 5715.0 : u < 1.0 ? 5890.0 + 60.0 * std::sin (2.0 * 3.14159265 * 5.5 * u) : 6020.0;
        v.push_back ({ t, (float) cents, 0.9f, -20.0f, true });
    }
    return v;
}
} // namespace

TEST_CASE ("Studio plan queries find notes and curves on the host timeline", "[studio]")
{
    auto plan = std::make_unique<StudioPlan>();
    plan->enabled = true;
    plan->numNotes = 2;
    plan->notes[0] = { 1.0, 2.0, 6000.0, 1.0f, 0.0f, 1.0f, -1.0f, -1.0f, 7, false };
    plan->notes[1] = { 3.0, 3.5, 6200.0, 0.5f, 1.0f, 0.0f, 20.0f, 0.0f, 8, true };
    plan->numCurve = 3;
    plan->curve[0] = { 5.0, 6000.0f, 1 };
    plan->curve[1] = { 5.1, 6100.0f, 1 };
    plan->curve[2] = { 5.2, 6000.0f, 1 };

    CHECK_FALSE (plan->query (0.5).active);
    const auto a = plan->query (1.5);
    CHECK (a.active);
    CHECK (a.noteId == 7);
    CHECK (a.targetCents == 6000.0);
    CHECK_FALSE (plan->query (2.5).active);
    const auto b = plan->query (3.2);
    CHECK (b.bypass);
    CHECK (b.vibrato == 0.0);
    const auto c = plan->query (5.05);
    CHECK (c.curve);
    CHECK (std::abs (c.targetCents - 6050.0) < 1.0e-3);
    plan->enabled = false;
    CHECK_FALSE (plan->query (1.5).active);
}

TEST_CASE ("The timeline map follows host jumps and stops", "[studio]")
{
    TimelineMap map;
    double t = 0.0;
    map.addBlock (0, 512, true, 10.0, kFs);
    map.addBlock (512, 512, true, 10.0 + 512.0 / kFs, kFs); // continuous
    map.addBlock (1024, 512, true, 2.0, kFs);                // loop back to 2 s
    map.addBlock (1536, 512, false, 2.0, kFs);               // stopped
    REQUIRE (map.hostTime (700, kFs, t));
    CHECK (std::abs (t - (10.0 + 700.0 / kFs)) < 1.0e-9);
    REQUIRE (map.hostTime (1100, kFs, t));
    CHECK (std::abs (t - (2.0 + 76.0 / kFs)) < 1.0e-9);
    CHECK_FALSE (map.hostTime (1600, kFs, t));
}

TEST_CASE ("The studio model segments captured singing into notes", "[studio]")
{
    StudioModel m;
    const auto cap = threeNotes();
    m.addCapture (cap.data(), (int) cap.size());
    REQUIRE (m.hasPendingCapture());
    m.segmentPending ({});
    REQUIRE (m.notes().size() == 3);
    CHECK (std::abs (m.notes()[0].originalCents - 5715.0) < 3.0);
    CHECK (std::abs (m.notes()[1].originalCents - 5890.0) < 15.0); // vibrato note: median of the body
    CHECK (std::abs (m.notes()[2].originalCents - 6020.0) < 3.0);
    CHECK (m.notes()[0].targetCents == 5700.0);
    CHECK (m.notes()[1].targetCents == 5900.0);
    CHECK (m.notes()[2].targetCents == 6000.0);
    CHECK (std::abs (m.notes()[1].start - 1.5) < 0.05);
    CHECK (std::abs (m.notes()[2].start - 2.0) < 0.05);
    CHECK (m.editedCount() == 0);

    // C major snapping: B3 -> B3, A3 -> A3; with a pentatonic mask without B the vibrato note goes to A3 or C4
    StudioModel::Snap pent { (std::uint16_t) ((1 << 0) | (1 << 2) | (1 << 4) | (1 << 7) | (1 << 9)), 0.0 };
    const double snapped = StudioModel::snapCents (5890.0, pent);
    CHECK ((snapped == 5700.0 || snapped == 6000.0));
}

TEST_CASE ("Studio edits: targets, quantise, split, merge, undo and redo", "[studio]")
{
    StudioModel m;
    const auto cap = threeNotes();
    m.addCapture (cap.data(), (int) cap.size());
    m.segmentPending ({});
    REQUIRE (m.notes().size() == 3);
    const auto id0 = m.notes()[0].id, id1 = m.notes()[1].id, id2 = m.notes()[2].id;

    m.setTarget (id0, 5800.0);
    CHECK (m.find (id0)->targetCents == 5800.0);
    CHECK (m.find (id0)->edited);
    m.setParam ({ id1 }, StudioModel::Param::Vibrato, 0.0f);
    CHECK (m.find (id1)->vibrato == 0.0f);
    m.quantize ({ id2 }, {}, 1.0f, 0.0f);
    CHECK (m.find (id2)->targetCents == 6000.0);
    CHECK (m.editedCount() == 3);

    const auto right = m.split (id1, 1.75, {});
    REQUIRE (right > 0);
    CHECK (m.notes().size() == 4);
    CHECK (m.find (right)->vibrato == 0.0f); // the edit is kept by both halves
    REQUIRE (m.merge ({ id1, right }, {}));
    CHECK (m.notes().size() == 3);

    REQUIRE (m.undo()); // merge
    CHECK (m.notes().size() == 4);
    REQUIRE (m.undo()); // split
    REQUIRE (m.undo()); // quantise
    CHECK_FALSE (m.find (id2)->edited);
    REQUIRE (m.redo());
    CHECK (m.find (id2)->edited);

    m.resetNotes ({ id0 }, {});
    CHECK_FALSE (m.find (id0)->edited);
    CHECK (m.find (id0)->targetCents == 5700.0);
}

TEST_CASE ("Studio curves replace their range and the plan holds only edits", "[studio]")
{
    StudioModel m;
    const auto cap = threeNotes();
    m.addCapture (cap.data(), (int) cap.size());
    m.segmentPending ({});
    m.addStroke ({ { 1.1, 5800.0f, 0 }, { 1.2, 5850.0f, 0 }, { 1.3, 5900.0f, 0 }, { 1.4, 5900.0f, 0 } });
    m.addStroke ({ { 1.25, 6000.0f, 0 }, { 1.35, 6000.0f, 0 } }); // replaces the middle of the first
    REQUIRE (m.strokes().size() == 2);
    m.setTarget (m.notes()[2].id, 6100.0);

    auto plan = std::make_unique<StudioPlan>();
    m.buildPlan (*plan, true);
    CHECK (plan->enabled);
    CHECK (plan->numNotes == 1);
    CHECK (plan->query (1.15).curve);
    CHECK (std::abs (plan->query (1.3).targetCents - 6000.0) < 1.0e-3);
    CHECK (plan->query (2.2).targetCents == 6100.0);
    CHECK_FALSE (plan->query (1.7).active); // unedited note: the real-time engine decides

    m.eraseCurves (1.0, 1.5);
    m.buildPlan (*plan, true);
    CHECK_FALSE (plan->query (1.15).active);
}

TEST_CASE ("Studio serialisation round-trips capture, notes and curves", "[studio]")
{
    StudioModel m;
    const auto cap = threeNotes();
    m.addCapture (cap.data(), (int) cap.size());
    m.segmentPending ({});
    m.setTarget (m.notes()[1].id, 5950.0);
    m.addStroke ({ { 2.1, 6000.0f, 0 }, { 2.3, 6050.0f, 0 } });
    const auto blob = m.serialise();

    StudioModel n;
    REQUIRE (n.deserialise (blob.data(), blob.size()));
    CHECK (n.grid().size() == m.grid().size());
    REQUIRE (n.notes().size() == m.notes().size());
    for (std::size_t k = 0; k < n.notes().size(); ++k)
        CHECK (n.notes()[k] == m.notes()[k]);
    CHECK (n.strokes() == m.strokes());
    CHECK_FALSE (n.deserialise (blob.data(), blob.size() / 2)); // truncated data is rejected
    CHECK (n.notes().size() == m.notes().size());                // ... and leaves the model intact
}

TEST_CASE ("Studio overrides drive the planner: target, bypass, vibrato and curves", "[studio][zapte]")
{
    CorrectionSettings s;
    s.retuneMs = 0.0;
    s.vibratoAmount = 1.0;
    auto plan = std::make_unique<StudioPlan>();
    plan->enabled = true;
    plan->numNotes = 3;
    plan->notes[0] = { 0.0, 1.0, 6200.0, 1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 1, false };  // moved up 2 semitones
    plan->notes[1] = { 1.0, 2.0, 6000.0, 1.0f, 0.0f, 1.0f, -1.0f, -1.0f, 2, true };  // bypass
    plan->notes[2] = { 2.0, 3.0, 6000.0, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 3, false };  // vibrato removed
    plan->numCurve = 2;
    plan->curve[0] = { 3.0, 6300.0f, 1 };
    plan->curve[1] = { 3.5, 6400.0f, 1 };

    auto sung = [] (double t) {
        if (t < 2.0)
            return 6015.0;
        return 6015.0 + 50.0 * std::sin (2.0 * 3.14159265 * 5.5 * t);
    };
    const auto v = runWithPlan (s, plan.get(), 3.6, sung);
    CHECK (std::abs (outputAt (v, 0.5) - 6200.0) < 2.0);
    CHECK (std::abs (outputAt (v, 1.6) - 6015.0) < 2.0); // bypass: the sung pitch passes
    double lo = 1.0e9, hi = -1.0e9;
    for (const auto& f : v)
        if (f.time >= (long long) (2.5 * kFs) && f.time <= (long long) (2.9 * kFs)) // after the vibrato detection (~0.4 s)
        {
            lo = std::min (lo, f.outputCents);
            hi = std::max (hi, f.outputCents);
        }
    CHECK (hi - lo < 10.0); // vibrato removed (sung: 100 cents peak to peak)
    CHECK (std::abs (outputAt (v, 3.25) - 6350.0) < 3.0); // curve followed
    bool editedInCurve = false;
    for (const auto& f : v)
        if (f.time >= (long long) (3.25 * kFs))
        {
            editedInCurve = f.edited;
            break;
        }
    CHECK (editedInCurve);
}

TEST_CASE ("The engine captures on the host timeline and applies studio edits", "[studio][zvia]")
{
    auto zvia = std::make_unique<ZviaProcessor>();
    auto plans = std::make_unique<SnapshotBuffer<StudioPlan>>();
    zvia->setStudioPlans (plans.get());
    zvia->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
    ZviaParameters prm;
    prm.correction.retuneMs = 0.0;
    zvia->setParameters (prm);

    // Edit: everything between host 0.5 s and 1.5 s goes to 6100 cents (sung at 196 Hz = 5543 c).
    auto& w = plans->beginWrite();
    w.enabled = true;
    w.numNotes = 1;
    w.numCurve = 0;
    w.notes[0] = { 0.5, 1.5, 5700.0, 1.0f, 0.0f, 1.0f, 0.0f, -1.0f, 1, false };
    plans->endWrite();
    zvia->setCaptureEnabled (true);

    auto x = zygote::test::vowel (kFs, 2.0, [] (double) { return 196.0; });
    double host = 0.0;
    std::vector<CorrectionFrame> frames;
    int captured = 0;
    for (std::size_t pos = 0; pos < x.size(); pos += 512)
    {
        const int n = (int) std::min<std::size_t> (512, x.size() - pos);
        zvia->setTimeline (true, host);
        float* ch[1] { x.data() + pos };
        zvia->process (ch, 1, n);
        host += n / kFs;
        CorrectionFrame f;
        while (zvia->popFrame (f))
            frames.push_back (f);
        CaptureFrame c;
        while (zvia->popCapture (c))
            ++captured;
    }
    CHECK (captured > 500);
    int inside = 0, insideEdited = 0;
    for (const auto& f : frames)
    {
        const double t = (double) f.time / kFs;
        if (f.voiced && t > 0.7 && t < 1.3)
        {
            ++inside;
            if (f.edited && std::abs (f.outputCents - 5700.0) < 3.0)
                ++insideEdited;
        }
    }
    REQUIRE (inside > 100);
    CHECK (insideEdited > inside * 9 / 10);
}

TEST_CASE ("The key-change timeline follows a modulation", "[studio][key]")
{
    // 12 s of C major scale-wise melody, then 12 s of E major.
    StudioModel m;
    std::vector<CaptureFrame> cap;
    const int cMajor[] = { 60, 62, 64, 65, 67, 69, 71, 72, 67, 64, 60, 65 };
    const int eMajor[] = { 64, 66, 68, 69, 71, 73, 75, 76, 71, 68, 64, 69 };
    double t = 0.0;
    for (int rep = 0; rep < 4; ++rep)
        for (int k = 0; k < 12; ++k, t += 0.5)
            for (int j = 0; j < 180; ++j)
                cap.push_back ({ t + j * 0.0025, (float) (100.0 * (rep < 2 ? cMajor[k] : eMajor[k])), 0.9f, -20.0f, j < 170 });
    m.addCapture (cap.data(), (int) cap.size());
    m.segmentPending ({});
    const auto keys = m.keyTimeline();
    REQUIRE (keys.size() >= 2);
    CHECK (keys.front().root == 0);
    CHECK_FALSE (keys.front().minor);
    CHECK (keys.back().root == 4);
    CHECK_FALSE (keys.back().minor);
    CHECK (keys.front().end < 16.0);
    CHECK (keys.back().start > 8.0);
}
