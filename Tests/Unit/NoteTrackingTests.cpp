// Notes tracked as notes, vibrato that is really off, a vibrato worth adding, and Rescue (0.5.0).
#include "DSP/HarmonicContext/Scales.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "DSP/ZviaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0, kHop = 0.0025;

struct Sung
{
    double cents = 6000.0;
    bool voiced = true;
};

std::unique_ptr<CorrectionPlanner> planner (const CorrectionSettings& s, int lookahead)
{
    auto p = std::make_unique<CorrectionPlanner>();
    p->prepare (kFs, kHop, lookahead);
    p->setSettings (s);
    return p;
}

std::vector<CorrectionFrame> sing (CorrectionPlanner& p, double seconds, const std::function<Sung (double)>& voice,
                                   const std::function<Sung (double)>& guide = {})
{
    std::vector<CorrectionFrame> out;
    for (int k = 0; k < (int) std::lround (seconds / kHop); ++k)
    {
        const double t = k * kHop;
        const auto v = voice (t);
        PitchFrame f;
        f.centreSample = (long long) std::llround (t * kFs);
        f.voiced = v.voiced;
        f.cents = v.cents;
        f.f0Hz = v.voiced ? centsToHz (v.cents) : 0.0;
        f.confidence = v.voiced ? 0.95 : 0.0;
        f.voicing = v.voiced ? 0.95 : 0.0;
        f.periodicity = f.confidence;
        f.levelDb = v.voiced ? -20.0 : -60.0;
        if (guide)
        {
            const auto g = guide (t);
            p.setGuide (g.cents, 0.95, g.voiced);
        }
        CorrectionFrame c;
        if (p.push (f, c))
            out.push_back (c);
    }
    return out;
}

double timeOf (const CorrectionFrame& f) { return (double) f.time / kFs; }

/** Half the peak-to-peak of the output between two times. */
double swing (const std::vector<CorrectionFrame>& v, double t0, double t1)
{
    double lo = 1.0e9, hi = -1.0e9;
    for (const auto& f : v)
        if (f.voiced && timeOf (f) >= t0 && timeOf (f) <= t1)
        {
            lo = std::min (lo, f.outputCents);
            hi = std::max (hi, f.outputCents);
        }
    return 0.5 * (hi - lo);
}

int changes (const std::vector<CorrectionFrame>& v, double t0, double t1)
{
    int n = 0;
    for (std::size_t i = 1; i < v.size(); ++i)
        n += timeOf (v[i]) > t0 && timeOf (v[i]) < t1 && v[i].voiced && v[i - 1].voiced && std::abs (v[i].targetCents - v[i - 1].targetCents) > 1.0;
    return n;
}

double largestStep (const std::vector<CorrectionFrame>& v, double t0, double t1)
{
    double m = 0.0;
    for (std::size_t i = 1; i < v.size(); ++i)
        if (timeOf (v[i]) > t0 && timeOf (v[i]) < t1 && v[i].voiced && v[i - 1].voiced)
            m = std::max (m, std::abs (v[i].outputCents - v[i - 1].outputCents));
    return m;
}

CorrectionSettings studio()
{
    CorrectionSettings s;
    s.retuneMs = 15.0;
    s.retuneCurve = RetuneCurve::Smooth;
    s.microAmount = 0.8;
    s.shortNoteResponse = 0.5;
    s.releasePreservation = 0.0;
    return s;
}

/** A wide vibrato around a note, as on the high notes that used to break up. */
std::function<Sung (double)> wideVibrato (double centre, double extent, double rate = 5.6)
{
    return [=] (double t) { return Sung { centre + extent * std::min (1.0, t / 0.35) * std::sin (kTwoPi * rate * t) + 3.0 * std::sin (kTwoPi * 31.0 * t), true }; };
}
} // namespace

TEST_CASE ("A wide vibrato on a high note never changes the note", "[notes]")
{
    for (int lookahead : { 0, 8, 40, 80 })
        for (double centre : { 6000.0, 8420.0, 8385.0 })
            for (double extent : { 60.0, 95.0, 130.0 })
            {
                CAPTURE (lookahead, centre, extent);
                auto p = planner (studio(), lookahead);
                const auto v = sing (*p, 2.5, wideVibrato (centre, extent));
                CHECK (changes (v, 0.0, 2.4) == 0);
                CHECK (std::abs (v[v.size() / 2].targetCents - 100.0 * std::round (centre / 100.0)) < 1.0);
            }
}

TEST_CASE ("A note held half-way between two semitones does not flutter", "[notes]")
{
    std::mt19937 rng (5);
    std::normal_distribution<double> jitter (0.0, 2.0);
    for (int lookahead : { 0, 8, 40 })
        for (double stabilizer : { 0.5, 1.0 })
        {
            CAPTURE (lookahead, stabilizer);
            auto s = studio();
            s.stabilizer = stabilizer;
            auto p = planner (s, lookahead);
            CHECK (changes (sing (*p, 4.0, [&] (double t) { return Sung { 5750.0 + 15.0 * std::sin (kTwoPi * 0.7 * t) + jitter (rng), true }; }), 0.1, 3.9) == 0);
        }
}

TEST_CASE ("Half the vibrato is half the vibrato", "[vibrato]")
{
    for (int lookahead : { 0, 8, 40 })
        for (double amount : { 0.25, 0.5, 0.75, 1.0, 1.5 })
            for (double rate : { 4.7, 5.25, 6.3 }) // between the rates of the observers
            {
                CAPTURE (lookahead, amount, rate);
                auto s = studio();
                s.vibratoAmount = amount;
                s.microAmount = 0.0;
                auto p = planner (s, lookahead);
                CHECK (std::abs (swing (sing (*p, 3.0, wideVibrato (6000.0, 60.0, rate)), 1.0, 2.9) - 60.0 * amount) < 7.0);
            }
}

TEST_CASE ("Notes that change are followed at once", "[notes]")
{
    // Semitone, tone, fifth: the target is on the new note within 60 ms of the step without lookahead, on time with it.
    for (int lookahead : { 0, 40 })
        for (double step : { 100.0, 200.0, 300.0, -200.0, -700.0 })
        {
            CAPTURE (lookahead, step);
            auto p = planner (studio(), lookahead);
            const auto v = sing (*p, 1.6, [=] (double t) { return Sung { 6010.0 + (t < 0.8 ? 0.0 : step), true }; });
            double at = -1.0;
            for (const auto& f : v)
                if (at < 0.0 && std::abs (f.targetCents - (6000.0 + step)) < 1.0)
                    at = timeOf (f);
            CHECK (at >= 0.795);
            CHECK (at < (lookahead > 0 ? 0.81 : 0.86));
            CHECK (changes (v, 0.0, 1.5) == 1);
        }
}

TEST_CASE ("A slow legato step is followed as soon as the voice rests on the new note", "[notes][legato]")
{
    // A semitone up over 160 ms, no vibrato: once the voice has been on the new note for 30 ms, the target moves.
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        auto p = planner (studio(), lookahead);
        const auto v = sing (*p, 1.6, [] (double t) {
            const double x = std::clamp ((t - 0.8) / 0.16, 0.0, 1.0);
            return Sung { 6005.0 + 100.0 * x * x * (3.0 - 2.0 * x), true };
        });
        double at = -1.0;
        for (const auto& f : v)
            if (at < 0.0 && std::abs (f.targetCents - 6100.0) < 1.0)
                at = timeOf (f);
        INFO ("target on the new note at " << at << " s; the voice rests there from 0.96 s");
        CHECK (at > 0.8);
        CHECK (at < (lookahead > 0 ? 0.99 : 1.0));
        CHECK (changes (v, 0.0, 1.5) == 1);
    }
}

TEST_CASE ("Vibrato at 0 %, at -100 % and switched off all mean no vibrato", "[vibrato]")
{
    for (int lookahead : { 0, 8, 40 })
        for (double extent : { 50.0, 95.0 })
            for (int how : { 0, 1, 2 })
            {
                CAPTURE (lookahead, extent, how);
                auto s = studio();
                s.naturalSustain = 1.0; // must not bring it back on held notes
                s.humanize = 0.0;
                if (how == 0)
                    s.vibratoAmount = 0.0;
                else if (how == 1)
                    s.vibratoAmount = -1.0;
                else
                {
                    s.vibratoEnabled = false;
                    s.vibratoDepthCents = 80.0; // nor may an added one stay
                }
                auto p = planner (s, lookahead);
                const auto v = sing (*p, 3.0, wideVibrato (8420.0, extent));
                CHECK (swing (v, 0.6, 2.9) < 7.0); // 0.4.1 left 60 to 110
                CHECK (std::abs (v[v.size() * 2 / 3].outputCents - 8400.0) < 7.0);
            }
}

TEST_CASE ("Vibrato at 100 % keeps the singer's own, on the right note", "[vibrato]")
{
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        auto p = planner (studio(), lookahead);
        const auto v = sing (*p, 3.0, wideVibrato (8420.0, 70.0));
        const double kept = swing (v, 1.0, 2.9);
        CHECK (kept > 58.0);
        CHECK (kept < 80.0);
        double sum = 0.0;
        int n = 0;
        for (const auto& f : v)
            if (timeOf (f) > 1.0 && timeOf (f) < 1.0 + 9.0 / 5.6) // whole swings
            {
                sum += f.outputCents;
                ++n;
            }
        CHECK (std::abs (sum / n - 8400.0) < 3.0);
    }
}

TEST_CASE ("Only Out Of Control turns a vibrato upside down", "[vibrato][wild]")
{
    auto s = studio();
    s.vibratoAmount = -1.0;
    s.outOfControl = true;
    auto p = planner (s, 40);
    const auto v = sing (*p, 3.0, wideVibrato (6000.0, 40.0));
    double in = 0.0, out = 0.0, both = 0.0;
    for (const auto& f : v)
        if (timeOf (f) > 1.0 && timeOf (f) < 2.9)
        {
            const double x = f.inputCents - 6000.0, y = f.outputCents - 6000.0;
            in += x * x;
            out += y * y;
            both += x * y;
        }
    CHECK (swing (v, 1.0, 2.9) > 10.0);
    CHECK (both / std::sqrt (in * out) < -0.9);
}

TEST_CASE ("An added vibrato opens up, reaches its depth, varies like a sung one and never jumps", "[vibrato]")
{
    auto s = studio();
    s.vibratoDepthCents = 60.0;
    s.vibratoDelayMs = 250.0;
    s.vibratoAttackMs = 400.0;
    auto two = [] (double t) { return Sung { t < 2.5 ? 6010.0 : 6210.0, true }; }; // a new note while it swings
    auto p = planner (s, 40);
    const auto v = sing (*p, 5.0, two);
    CHECK (swing (v, 0.05, 0.24) < 4.0);
    CHECK (swing (v, 0.30, 0.45) < 0.6 * swing (v, 1.5, 2.3));
    CHECK (swing (v, 1.2, 2.3) > 45.0);
    CHECK (swing (v, 1.2, 2.3) < 95.0);
    CHECK (largestStep (v, 0.2, 2.45) < 9.0);
    CHECK (largestStep (v, 2.6, 4.9) < 9.0);

    // Two renders are the same; another variation is not.
    auto q = planner (s, 40);
    const auto w = sing (*q, 5.0, two);
    bool same = v.size() == w.size();
    for (std::size_t i = 0; same && i < v.size(); ++i)
        same = v[i].outputCents == w[i].outputCents;
    CHECK (same);

    // Where the singer has a vibrato, that one is deepened: one rate, not two beating against each other.
    auto o = planner (s, 40);
    const auto own = sing (*o, 4.0, wideVibrato (6000.0, 35.0));
    CHECK (swing (own, 2.0, 3.9) > 48.0);
    CHECK (swing (own, 2.0, 3.9) < 75.0);
    CHECK (std::abs (swing (own, 2.0, 2.9) - swing (own, 2.9, 3.8)) < 8.0);

    // Turned down on purpose, the singer's vibrato is replaced: the output swings at the rate asked for.
    s.vibratoAmount = 0.0;
    s.vibratoRateHz = 4.2;
    s.vibratoVariation = 0.0;
    auto r = planner (s, 40);
    const auto replaced = sing (*r, 4.0, wideVibrato (6000.0, 60.0, 6.4));
    int crossings = 0;
    double last = 0.0;
    for (const auto& f : replaced)
        if (timeOf (f) > 1.0 && timeOf (f) < 3.5 && std::abs (f.outputCents - 6000.0) > 15.0) // away from the centre: jitter does not count
        {
            const double side = f.outputCents > 6000.0 ? 1.0 : -1.0;
            crossings += last != 0.0 && side != last;
            last = side;
        }
    CHECK (std::abs (crossings / (2.0 * 2.5) - 4.2) < 0.5);
}

TEST_CASE ("A slurred, wandering note is brought to its pitch", "[notes]")
{
    // 12 cents flat, sliding down almost to the half-way point and back within the note, over 0.8 s.
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        auto p = planner (studio(), lookahead);
        const auto v = sing (*p, 2.0, [] (double t) { return Sung { 6088.0 - 34.0 * std::sin (kPi * clamp01 ((t - 0.6) / 0.8)) * (t > 0.6 ? 1.0 : 0.0), true }; });
        std::map<int, int> targets;
        double worst = 0.0;
        for (const auto& f : v)
            if (timeOf (f) > 0.2 && timeOf (f) < 1.9)
            {
                ++targets[(int) std::lround (f.targetCents / 100.0)];
                worst = std::max (worst, std::abs (f.outputCents - f.targetCents));
            }
        CHECK (worst < 12.0);
    }
}

namespace
{
constexpr std::uint16_t kMajorScale = 0xAB5;
const std::vector<int> kTune { 60, 62, 64, 65, 64, 62, 60, 67, 65, 64, 62, 64, 60, 59, 60, 62, 64, 67, 64, 60, 62, 59, 60, 60 };

/** Sings kTune, half a second per note with a breath in between, with an error for every note. */
std::function<Sung (double)> tuneSinger (const std::function<double (int, double)>& pitchOf)
{
    return [=] (double t) {
        const int k = std::min ((int) (t / 0.5), (int) kTune.size() - 1);
        const double in = t - 0.5 * k;
        return Sung { pitchOf (k, 100.0 * kTune[(std::size_t) k]) + 6.0 * std::sin (kTwoPi * 1.7 * t), in < 0.42 };
    };
}

CorrectionFrame lastVoiced (const std::vector<CorrectionFrame>& v)
{
    CorrectionFrame last;
    for (const auto& f : v)
        if (f.voiced)
            last = f;
    return last;
}

/** Share of the voiced frames from note `from` on whose target is the note meant. */
double understood (const std::vector<CorrectionFrame>& v, int from, int octaves = 0)
{
    int good = 0, all = 0;
    for (const auto& f : v)
    {
        const int k = (int) (timeOf (f) / 0.5);
        const double in = timeOf (f) - 0.5 * k;
        if (! f.voiced || k < from || k >= (int) kTune.size() || in < 0.03)
            continue;
        ++all;
        good += std::abs (f.targetCents - 100.0 * (kTune[(std::size_t) k] + 12 * octaves)) < 1.0;
    }
    return (double) good / std::max (all, 1);
}
} // namespace

TEST_CASE ("Rescue understands a singer who is always flat, or who squeezes the intervals", "[rescue]")
{
    const double seconds = 0.5 * (double) kTune.size();
    auto s = studio();
    s.scaleMask = kMajorScale;
    const auto flat = tuneSinger ([] (int, double note) { return note - 68.0; });
    const auto squeezed = tuneSinger ([] (int, double note) { return 6250.0 + 0.78 * (note - 6250.0) - 15.0; });
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        s.rescue = false;
        auto plain = planner (s, lookahead);
        const double before = understood (sing (*plain, seconds, flat), 8);
        CHECK (before < 0.7); // the nearest note is the wrong one a good third of the time
        s.rescue = true;
        auto p = planner (s, lookahead);
        const auto v = sing (*p, seconds, flat);
        CHECK (understood (v, 8) > 0.9);
        CHECK (std::abs (lastVoiced (v).singerOffsetCents + 68.0) < 25.0);

        // It remembers the singer across a stop, and forgets on request.
        p->reset();
        CHECK (understood (sing (*p, seconds, flat), 0) > 0.9);
        p->forgetSinger();
        CHECK (std::abs (lastVoiced (sing (*p, 0.4, flat)).singerOffsetCents) < 20.0);

        s.rescue = false;
        auto plain2 = planner (s, lookahead);
        const double before2 = understood (sing (*plain2, seconds, squeezed), 8);
        s.rescue = true;
        auto q = planner (s, lookahead);
        CHECK (understood (sing (*q, seconds, squeezed), 8) >= before2 + 0.1);
    }
}

TEST_CASE ("Rescue leaves a singer in tune on their notes", "[rescue]")
{
    auto s = studio();
    s.scaleMask = kMajorScale;
    s.rescue = true;
    std::mt19937 rng (7);
    std::normal_distribution<double> error (0.0, 14.0);
    std::vector<double> e (kTune.size());
    for (auto& x : e)
        x = error (rng);
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        auto p = planner (s, lookahead);
        CHECK (understood (sing (*p, 0.5 * (double) kTune.size(), tuneSinger ([&] (int k, double note) { return note + e[(std::size_t) k]; })), 0) > 0.95);
    }
}

TEST_CASE ("Rescue Auto waits while the singer is in tune and steps in for one who is always flat", "[rescue][auto]")
{
    const double seconds = 0.5 * (double) kTune.size();
    auto s = studio();
    s.scaleMask = kMajorScale;
    std::mt19937 rng (7);
    std::normal_distribution<double> error (0.0, 14.0);
    std::vector<double> e (kTune.size());
    for (auto& x : e)
        x = error (rng);
    const auto inTune = tuneSinger ([&] (int k, double note) { return note + e[(std::size_t) k]; });
    const auto flat = tuneSinger ([] (int, double note) { return note - 68.0; });
    for (int lookahead : { 0, 8, 40 })
    {
        CAPTURE (lookahead);
        // The singer is learned with Rescue off too: the read-out says how flat they sing.
        s.rescue = false;
        auto off = planner (s, lookahead);
        CHECK (std::abs (lastVoiced (sing (*off, seconds, flat)).singerOffsetCents + 68.0) < 25.0);

        s.rescue = true;
        s.rescueAuto = true;
        auto a = planner (s, lookahead);
        const auto v = sing (*a, seconds, inTune);
        CHECK (understood (v, 0) > 0.95);
        CHECK (lastVoiced (v).rescueNeed < 0.5);
        auto b = planner (s, lookahead);
        const auto w = sing (*b, seconds, flat);
        CHECK (lastVoiced (w).rescueNeed >= 0.5);
        CHECK (understood (w, 8) > 0.9);
        s.rescueAuto = false;
    }
}

TEST_CASE ("Rescue with a guide: whatever is sung, the melody is the guide's, in the singer's octave", "[rescue][guide]")
{
    std::mt19937 rng (3);
    std::uniform_real_distribution<double> error (-330.0, 330.0);
    std::vector<double> e (kTune.size());
    for (auto& x : e)
        x = error (rng);
    const auto hopeless = tuneSinger ([&] (int k, double note) { return note + e[(std::size_t) k]; });
    auto s = studio();
    s.scaleMask = kMajorScale;
    s.rescue = s.rescueGuide = true;
    for (int lookahead : { 0, 8, 40 })
        for (int octaves : { 0, 1, -1 })
            for (double late : { 0.0, 0.05, -0.04 })
            {
                CAPTURE (lookahead, octaves, late);
                const auto guide = [&] (double t) {
                    auto g = tuneSinger ([] (int, double note) { return note; }) (std::max (0.0, t - late));
                    g.cents += 1200.0 * octaves;
                    return g;
                };
                auto p = planner (s, lookahead);
                const auto v = sing (*p, 0.5 * (double) kTune.size(), hopeless, guide);
                CHECK (understood (v, 2) > 0.88);
                double worst = 0.0; // and the output really is there
                for (const auto& f : v)
                    if (const double in = std::fmod (timeOf (f), 0.5); f.voiced && timeOf (f) > 1.0 && in > 0.2 && in < 0.4)
                        worst = std::max (worst, std::abs (f.outputCents - f.targetCents));
                CHECK (worst < 15.0);
            }
}

TEST_CASE ("The guide input of the engine is heard by Rescue only, never in the output", "[rescue][guide]")
{
    const double seconds = 3.0;
    auto tone = [&] (double f0) { return harmonicTone (kFs, seconds, [f0] (double) { return f0; }, { 1.0, 0.6, 0.45, 0.3, 0.2, 0.12, 0.08 }, 0.1); };
    const auto voice = tone (centsToHz (6140.0)), guide = tone (centsToHz (7600.0)); // sung C#4 +40, the guide plays E5
    for (auto quality : { QualityMode::Live, QualityMode::Standard, QualityMode::High })
    {
        CAPTURE ((int) quality);
        std::vector<std::vector<float>> outs;
        for (int run = 0; run < 3; ++run) // no guide; a guide but Rescue off; both
        {
            auto z = std::make_unique<ZviaProcessor>();
            ZviaParameters p;
            p.correction = studio();
            p.correction.rescue = p.correction.rescueGuide = run == 2;
            z->setParameters (p);
            z->prepare (kFs, 480, 1, { quality, 70.0, 1100.0 });
            auto x = voice;
            CorrectionFrame f, last;
            std::size_t allocations = 0;
            for (std::size_t pos = 0; pos + 480 <= x.size(); pos += 480)
            {
                float* ch[1] { x.data() + pos };
                const float* g[1] { guide.data() + pos };
                {
                    ScopedAllocationCounter counter;
                    z->process (ch, 1, 480, run > 0 ? g : nullptr, run > 0 ? 1 : 0);
                    allocations += counter.allocations();
                }
                while (z->popFrame (f))
                    if (f.voiced)
                        last = f;
            }
            CHECK (allocations == 0);
            CHECK (std::abs (last.targetCents - (run == 2 ? 6400.0 : 6100.0)) < 1.0); // E4: the guide's note in the singer's octave
            outs.push_back (std::move (x));
        }
        CHECK (outs[0] == outs[1]);
        CHECK (outs[0] != outs[2]);
    }
}
