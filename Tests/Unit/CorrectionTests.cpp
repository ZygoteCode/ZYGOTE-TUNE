#include "DSP/HarmonicContext/Scales.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "DSP/ZviaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#if defined(_MSC_VER)
 #include <malloc.h>
#endif

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;
constexpr double kHop = 0.0025;

/** Planner driven by synthetic analysis frames: cents(t), voiced(t). */
std::vector<CorrectionFrame> plan (const CorrectionSettings& s, int lookahead, double seconds,
                                   const std::function<double (double)>& centsAt,
                                   const std::function<bool (double)>& voicedAt = [] (double) { return true; },
                                   const std::bitset<128>& held = {})
{
    CorrectionPlanner p;
    p.prepare (kFs, kHop, lookahead);
    p.setSettings (s);
    p.setHeldNotes (held);
    std::vector<CorrectionFrame> out;
    const int frames = (int) std::lround (seconds / kHop);
    for (int k = 0; k < frames; ++k)
    {
        const double t = k * kHop;
        PitchFrame f;
        f.centreSample = (long long) std::llround (t * kFs);
        f.voiced = voicedAt (t);
        f.cents = centsAt (t);
        f.f0Hz = f.voiced ? centsToHz (f.cents) : 0.0;
        f.confidence = f.voiced ? 0.9 : 0.0;
        f.voicing = f.voiced ? 0.95 : 0.0;
        CorrectionFrame c;
        if (p.push (f, c))
            out.push_back (c);
    }
    return out;
}

double at (const std::vector<CorrectionFrame>& v, double t, double CorrectionFrame::*field)
{
    const long long s = (long long) std::llround (t * kFs);
    for (const auto& f : v)
        if (f.time >= s)
            return f.*field;
    return v.back().*field;
}

/** Statistics of output cents over [t0, t1]: mean and max deviation from the mean. */
std::pair<double, double> outputStats (const std::vector<CorrectionFrame>& v, double t0, double t1)
{
    double sum = 0.0;
    int n = 0;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        if (t >= t0 && t <= t1 && f.voiced)
        {
            sum += f.outputCents;
            ++n;
        }
    }
    const double mean = n ? sum / n : 0.0;
    double dev = 0.0;
    for (const auto& f : v)
    {
        const double t = (double) f.time / kFs;
        if (t >= t0 && t <= t1 && f.voiced)
            dev = std::max (dev, std::abs (f.outputCents - mean));
    }
    return { mean, dev };
}
} // namespace

TEST_CASE ("ZAPTE brings a detuned sustained note to the nearest note", "[zapte]")
{
    CorrectionSettings s; // chromatic, retune 20 ms
    const auto v = plan (s, 0, 1.0, [] (double) { return 5735.0; }); // A3 (5700) + 35 cents
    const auto [mean, dev] = outputStats (v, 0.3, 0.95);
    CHECK (std::abs (mean - 5700.0) < 1.0);
    CHECK (dev < 1.0);
}

TEST_CASE ("Retune Speed is the 90 % settling time of the centre correction", "[zapte][retune]")
{
    for (double ms : { 10.0, 50.0, 200.0 })
    {
        INFO ("retune " << ms << " ms");
        CorrectionSettings s;
        s.retuneMs = ms;
        s.stabilizer = 0.0;
        // Note starts 40 cents sharp: the correction must reach 90 % (36 cents) after ~ms.
        const auto v = plan (s, 0, 1.2, [] (double) { return 5740.0; });
        const double t0 = (double) v.front().time / kFs;
        double reached = -1.0;
        for (const auto& f : v)
            if (f.voiced && f.outputCents <= 5740.0 - 36.0)
            {
                reached = (double) f.time / kFs - t0;
                break;
            }
        REQUIRE (reached > 0.0);
        CHECK (std::abs (reached * 1000.0 - ms) < std::max (3.0, 0.08 * ms));
    }
}

TEST_CASE ("Vibrato is kept, removed or inverted independently of the retune speed", "[zapte][vibrato]")
{
    auto pitch = [] (double t) { return 5730.0 + 80.0 * std::sin (kTwoPi * 5.5 * t); }; // +30 cents, +-80 cents vibrato
    for (double amount : { 1.0, 0.0 })
    {
        INFO ("vibrato amount " << amount);
        CorrectionSettings s;
        s.retuneMs = 0.0; // fastest correction: classic tuners would flatten the vibrato here
        s.vibratoAmount = amount;
        s.microAmount = amount;
        const auto v = plan (s, 40, 2.0, pitch);
        const auto [mean, dev] = outputStats (v, 0.8, 1.9);
        CHECK (std::abs (mean - 5700.0) < 6.0); // centre corrected to A3
        if (amount == 1.0)
            CHECK (dev > 60.0);  // vibrato extent kept (80 cents nominal)
        else
            CHECK (dev < 20.0);  // flattened
    }
}

TEST_CASE ("Flex-Tune leaves deviations inside the tolerance untouched", "[zapte][flex]")
{
    CorrectionSettings s;
    s.flexCents = 20.0;
    s.flexKneeCents = 0.0;
    const auto inside = plan (s, 0, 0.8, [] (double) { return 5712.0; });
    CHECK (std::abs (outputStats (inside, 0.3, 0.75).first - 5712.0) < 0.5);
    const auto outside = plan (s, 0, 0.8, [] (double) { return 5740.0; });
    CHECK (std::abs (outputStats (outside, 0.3, 0.75).first - 5720.0) < 0.5); // corrected down to the zone edge
}

TEST_CASE ("Scale and key restrict the targets", "[zapte][scale]")
{
    CorrectionSettings s;
    s.keyRoot = 0;
    s.scaleMask = kScales[1].mask; // C major
    const auto v = plan (s, 0, 0.8, [] (double) { return 6320.0; }); // D#4 + 20 cents -> E4 (6400)
    CHECK (std::abs (outputStats (v, 0.3, 0.75).first - 6400.0) < 1.0);

    s.keyRoot = 2; // D major contains C# and F#: C#4 + 40 cents stays on C#4 (6100), not C4 or D4
    const auto w = plan (s, 0, 0.8, [] (double) { return 6140.0; });
    CHECK (std::abs (outputStats (w, 0.3, 0.75).first - 6100.0) < 1.0);
}

TEST_CASE ("Negative retune completes the correction before the note change", "[zapte][anticipation]")
{
    // A3 (5700) sung 30 cents flat, then B3 (5900) sung 30 cents flat, change at 0.6 s.
    auto pitch = [] (double t) { return t < 0.6 ? 5670.0 : 5870.0; };
    CorrectionSettings s;
    s.retuneMs = -40.0;
    s.stabilizer = 0.0;
    s.transition = TransitionStyle::Quantize;
    const auto v = plan (s, 40, 1.2, pitch);
    // 40 ms of anticipation: 20 ms before the change the output is half way, at the change it is there.
    const double half = at (v, 0.58, &CorrectionFrame::outputCents);
    CHECK (half > 5730.0);
    CHECK (half < 5870.0);
    CHECK (at (v, 0.3, &CorrectionFrame::outputCents) == 5700.0);
    CHECK (std::abs (at (v, 0.9, &CorrectionFrame::outputCents) - 5900.0) < 1.0);

    s.retuneMs = 40.0; // positive: lags behind the change instead
    const auto w = plan (s, 40, 1.2, pitch);
    CHECK (at (w, 0.58, &CorrectionFrame::outputCents) < 5710.0);
}

TEST_CASE ("MIDI target mode follows the held note", "[zapte][midi]")
{
    CorrectionSettings s;
    s.midiMode = MidiMode::TargetOctave;
    std::bitset<128> held;
    held.set (64); // E4
    const auto v = plan (s, 0, 0.8, [] (double) { return 6150.0; }, [] (double) { return true; }, held);
    CHECK (std::abs (outputStats (v, 0.3, 0.75).first - 6400.0) < 1.0);
}

TEST_CASE ("Unvoiced frames are not shifted and fade to the dry path", "[zapte][consonants]")
{
    CorrectionSettings s;
    const auto v = plan (s, 0, 1.0, [] (double) { return 5735.0; }, [] (double t) { return t < 0.4 || t > 0.6; });
    CHECK (std::abs (at (v, 0.55, &CorrectionFrame::shiftCents)) < 0.5);
    CHECK (at (v, 0.55, &CorrectionFrame::wet) < 0.05);
    CHECK (at (v, 0.3, &CorrectionFrame::wet) > 0.95);
}

TEST_CASE ("Key detection finds a major key from a scale-wise melody", "[zapte][key]")
{
    // G major melody, 24 notes of 250 ms.
    const int notes[] = { 67, 69, 71, 72, 74, 76, 78, 79, 78, 76, 74, 72, 71, 69, 67, 71, 74, 79, 74, 71, 67, 66, 67, 67 };
    CorrectionSettings s;
    CorrectionPlanner p;
    p.prepare (kFs, kHop, 0);
    p.setSettings (s);
    CorrectionFrame c;
    long long k = 0;
    for (int note : notes)
        for (int j = 0; j < 100; ++j, ++k)
        {
            PitchFrame f;
            f.centreSample = (long long) std::llround (k * kHop * kFs);
            f.voiced = j < 92; // short gaps between notes
            f.cents = 100.0 * note + 5.0;
            f.f0Hz = f.voiced ? centsToHz (f.cents) : 0.0;
            f.confidence = f.voiced ? 0.9 : 0.0;
            f.voicing = f.voiced ? 0.95 : 0.0;
            p.push (f, c);
        }
    const auto key = p.getKeyEstimate();
    INFO ("top " << kNoteNames[(std::size_t) key.top[0].root] << (key.top[0].minor ? "m" : "") << " p=" << key.top[0].probability << " margin " << key.margin << " notes " << key.notes);
    CHECK (key.top[0].root == 7);
    CHECK_FALSE (key.top[0].minor);
    CHECK (key.confident);
}

TEST_CASE ("The ZVIA processor tunes a detuned vowel end to end", "[zvia][integration]")
{
    for (auto q : { QualityMode::Live, QualityMode::Standard, QualityMode::High })
    {
        INFO ("quality " << qualityName (q));
        const auto owner = std::make_unique<ZviaProcessor>(); // large: never on the stack
        auto& zvia = *owner;
        zvia.prepare (kFs, 512, 1, { q, 70.0, 1100.0 });
        ZviaParameters p;
        zvia.setParameters (p);
        auto x = vowel (kFs, 1.5, [] (double) { return 220.0 * std::exp2 (35.0 / 1200.0); });
        for (std::size_t pos = 0; pos < x.size(); pos += 512)
        {
            float* ch[1] { x.data() + pos };
            zvia.process (ch, 1, (int) std::min<std::size_t> (512, x.size() - pos));
        }
        PitchAnalyzer a;
        a.prepare (kFs, {});
        std::vector<double> f;
        PitchFrame fr;
        for (float s : x)
        {
            a.pushSample (s);
            while (a.popFrame (fr))
                if (fr.voiced && (double) fr.centreSample / kFs > 0.5)
                    f.push_back (fr.f0Hz);
        }
        REQUIRE (f.size() > 100);
        std::nth_element (f.begin(), f.begin() + (long) f.size() / 2, f.end());
        INFO ("latency " << zvia.getLatencySamples() << " samples, output median " << f[f.size() / 2] << " Hz");
        CHECK (std::abs (centsBetween (f[f.size() / 2], 220.0)) < 6.0);
    }
}

TEST_CASE ("Latency grows with the quality mode and is fixed after prepare", "[zvia][latency]")
{
    int previous = 0;
    for (auto q : { QualityMode::Live, QualityMode::Standard, QualityMode::High, QualityMode::Ultra })
    {
        const auto owner = std::make_unique<ZviaProcessor>();
        auto& z = *owner;
        z.prepare (kFs, 256, 2, { q, 80.0, 1000.0 });
        INFO (qualityName (q) << ": " << z.getLatencySamples() / kFs * 1000.0 << " ms");
        CHECK (z.getLatencySamples() > previous);
        previous = z.getLatencySamples();
    }
}

#if defined(_MSC_VER)
namespace
{
/** Paints the free stack below the caller; what is no longer paint later has been used by what the caller called meanwhile. */
__declspec (noinline) const volatile unsigned char* paintStack (std::size_t bytes)
{
    auto* p = static_cast<volatile unsigned char*> (_alloca (bytes));
    for (std::size_t i = 0; i < bytes; ++i)
        p[i] = 0xA5;
    return p;
}

__declspec (noinline) void processAll (ZviaProcessor& z, std::vector<float>& x, std::vector<float>& y)
{
    for (std::size_t pos = 0; pos + 512 <= x.size(); pos += 512)
    {
        float* ch[2] { x.data() + pos, y.data() + pos };
        z.process (ch, 2, 512);
    }
}

__declspec (noinline) void prepareWith (ZviaProcessor& z, const ZviaConfiguration& c)
{
    z.prepare (kFs, 512, 2, c);
}
} // namespace

TEST_CASE ("The engine needs little stack, whatever is switched on", "[zvia][realtime]")
{
    // The stack of a thread belongs to the host: a megabyte as a rule, less in some.
    constexpr std::size_t kPaint = 512 * 1024;
    const auto used = [] (const volatile unsigned char* low) {
        std::size_t clean = 0;
        while (clean < kPaint && low[clean] == 0xA5)
            ++clean;
        return (int) ((kPaint - clean) / 1024);
    };
    for (auto q : { QualityMode::Live, QualityMode::Standard })
        for (auto engine : { ResynthesisEngine::Auto, ResynthesisEngine::Hnm })
        {
            const auto z = std::make_unique<ZviaProcessor>();
            ZviaConfiguration c { q, 70.0, 1100.0 };
            c.engine = engine;
            const auto* low = paintStack (kPaint);
            prepareWith (*z, c);
            const int toPrepare = used (low);
            ZviaParameters p;
            p.correction.rescue = p.correction.rescueMemory = p.correction.smartNotes = true;
            p.correction.transposeCents = 35.0;
            p.formantContrast = 0.3;
            for (auto& v : p.harmony.voices)
                v.interval = 3;
            z->setParameters (p);
            auto x = vowel (kFs, 1.2, [] (double t) { return 200.0 * std::exp2 ((40.0 * std::sin (kTwoPi * 5.0 * t) + 200.0 * std::floor (t / 0.3)) / 1200.0); });
            auto y = x;
            low = paintStack (kPaint);
            processAll (*z, x, y);
            const int toProcess = used (low);
            INFO (qualityName (q) << ", engine " << (int) engine << ": " << toPrepare << " KB of stack to prepare, " << toProcess << " to process");
            CHECK (toProcess < 64);
            CHECK (toPrepare < 128);
        }
}
#endif

TEST_CASE ("The ZVIA processor is block-size invariant and never allocates", "[zvia][realtime]")
{
    auto render = [] (int block, std::size_t* allocations) {
        const auto owner = std::make_unique<ZviaProcessor>();
        auto& z = *owner;
        z.prepare (kFs, 1024, 2, { QualityMode::Standard, 70.0, 1100.0 });
        ZviaParameters p;
        p.correction.vibratoDepthCents = 30.0;
        p.correction.humanize = 0.5;
        z.setParameters (p);
        auto x = vowel (kFs, 0.6, [] (double t) { return 200.0 * std::exp2 ((40.0 * std::sin (kTwoPi * 5.0 * t) + 20.0) / 1200.0); });
        auto y = x;
        ScopedAllocationCounter counter;
        for (std::size_t pos = 0; pos < x.size(); pos += (std::size_t) block)
        {
            const int n = (int) std::min<std::size_t> ((std::size_t) block, x.size() - pos);
            float* ch[2] { x.data() + pos, y.data() + pos };
            z.process (ch, 2, n);
        }
        if (allocations)
            *allocations = counter.allocations();
        return x;
    };
    std::size_t allocations = 0;
    const auto a = render (64, &allocations);
    const auto b = render (1000, nullptr);
    CHECK (allocations == 0);
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
        maxDiff = std::max (maxDiff, (double) std::abs (a[i] - b[i]));
    CHECK (maxDiff == 0.0);
}

TEST_CASE ("Reading the song gives the same output with any block size, and never allocates", "[zvia][realtime][intent]")
{
    // As the plug-in opens: no key set, smart notes, a backing track in the side-chain or none.
    for (const bool track : { false, true })
        for (const auto quality : { QualityMode::Live, QualityMode::Standard })
        {
            const auto render = [track, quality] (int block, std::size_t* allocations) {
                auto z = std::make_unique<ZviaProcessor>();
                ZviaParameters p;
                p.correction.scaleMask = 0xFFF;
                p.correction.rescue = p.correction.rescueMemory = p.correction.smartNotes = true;
                p.correction.listenTrack = track;
                z->setParameters (p);
                z->prepare (kFs, 1024, 2, { quality, 70.0, 1100.0 });
                const auto tune = [] (double t) { return 200.0 * std::exp2 ((double) (std::array<int, 6> { 0, 4, 7, 5, 2, 0 }[(std::size_t) (t / 0.35) % 6]) / 12.0 - 0.035); };
                auto x = vowel (kFs, 4.0, tune), side = vowel (kFs, 4.0, [] (double) { return 100.0; });
                auto y = x;
                ScopedAllocationCounter counter;
                for (std::size_t pos = 0; pos < x.size(); pos += (std::size_t) block)
                {
                    const int n = (int) std::min<std::size_t> ((std::size_t) block, x.size() - pos);
                    float* ch[2] { x.data() + pos, y.data() + pos };
                    const float* guide[2] { side.data() + pos, side.data() + pos };
                    z->process (ch, 2, n, track ? guide : nullptr, track ? 2 : 0);
                }
                if (allocations)
                    *allocations = counter.allocations();
                return x;
            };
            std::size_t allocations = 0;
            INFO (qualityName (quality) << (track ? ", a track" : ", no track"));
            const auto a = render (32, &allocations);
            CHECK (allocations == 0);
            CHECK (a == render (1000, nullptr));
        }
}
