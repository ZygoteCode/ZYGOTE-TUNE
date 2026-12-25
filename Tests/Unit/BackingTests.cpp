// A backing track in the side-chain (0.8.0): what sounds, in which key, how it is tuned, and what that makes of the notes sung over it.
#include "DSP/ZviaProcessor.h"
#include "Support/AllocationCounter.h"
#include "Support/TestSignals.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace zygote::tune;
using namespace zygote::test;

namespace
{
constexpr double kFs = 48000.0;
using Chords = std::vector<std::vector<int>>; // MIDI notes

/** Chords of `seconds` each, with overtones, a decay and drums; the right channel is the left one upside down. */
std::vector<std::vector<float>> band (const Chords& chords, double seconds, double cents, double drums = 0.03)
{
    const auto each = (std::size_t) (seconds * kFs);
    std::vector<std::vector<float>> out (2, std::vector<float> (each * chords.size(), 0.0f));
    Noise noise;
    for (std::size_t c = 0; c < chords.size(); ++c)
        for (std::size_t n = 0; n < each; ++n)
        {
            const double t = (double) n / kFs, edge = std::min ({ 1.0, t / 0.01, (seconds - t) / 0.01 });
            double x = 0.0;
            for (int note : chords[c])
                for (int h = 1; h <= 6; ++h)
                    x += 0.04 / h * std::sin (kTwoPi * h * 440.0 * std::exp2 ((note - 69 + 0.01 * cents) / 12.0) * t + h * h * note) * std::exp (-0.7 * h * t);
            const double beat = std::fmod (t, 0.25);
            x = x * edge + drums * noise.next() * std::exp (-60.0 * beat);
            out[0][c * each + n] = (float) x;
            out[1][c * each + n] = (float) -x;
        }
    return out;
}

/** I IV V I vi IV V I in E flat major, with the bass. */
Chords song (int tonic = 63)
{
    const auto triad = [tonic] (int root, bool minor) { return std::vector<int> { tonic + root - 24, tonic + root - 12, tonic + root + (minor ? 3 : 4) - 12, tonic + root + 7 - 12 }; };
    return { triad (0, false), triad (5, false), triad (7, false), triad (0, false), triad (9, true), triad (5, false), triad (7, false), triad (0, false) };
}

int scaleOf (int key) { return key < 12 ? key : (key + 3) % 12; } // the major key with the same notes
} // namespace

TEST_CASE ("The notes and the tuning of an accompaniment are heard", "[backing]")
{
    for (double cents : { 0.0, 31.0, -44.0 })
    {
        const auto chords = song();
        const auto x = band (chords, 1.0, cents);
        BackingListener listener;
        listener.prepare (kFs);
        BackingFrame f;
        int right = 0, all = 0;
        for (std::size_t n = 0; n < x[0].size(); ++n)
        {
            listener.push (x[0][n], x[1][n]);
            if (! listener.pop (f))
                continue;
            const double at = f.time / kFs, inside = at - std::floor (at);
            if (at < 0.0 || at >= 8.0 || inside < 0.15 || inside > 0.9)
                continue;
            REQUIRE (f.sounding);
            // The three strongest pitch classes are those of the chord.
            std::array<int, 12> order {};
            for (int k = 0; k < 12; ++k)
                order[(std::size_t) k] = k;
            std::sort (order.begin(), order.end(), [&f] (int a, int b) { return f.chroma[(std::size_t) a] > f.chroma[(std::size_t) b]; });
            for (int k = 0; k < 3; ++k, ++all)
                for (int note : chords[(std::size_t) at])
                    if (note % 12 == order[(std::size_t) k])
                    {
                        ++right;
                        break;
                    }
        }
        INFO (cents << " cents: " << right << " of " << all << ", tuning " << f.tuningCents << " sure " << f.tuningSure);
        CHECK (all > 200);
        CHECK ((double) right / all > 0.95);
        CHECK (std::abs (f.tuningCents - cents) < 3.0);
        CHECK (f.tuningSure > 0.95);
    }
}

TEST_CASE ("The key of an accompaniment is found, and nothing is made of silence", "[backing]")
{
    BackingListener listener;
    BackingHarmony harmony;
    listener.prepare (kFs);
    harmony.prepare (listener.hopSeconds());
    BackingFrame f;
    BackingHarmony::Chroma ln {};
    for (int n = 0; n < (int) (3 * kFs); ++n)
    {
        listener.push (0.0, 0.0);
        if (listener.pop (f))
            harmony.push (f);
    }
    CHECK_FALSE (harmony.heard());
    CHECK_FALSE (harmony.agree (kFs, 2 * kFs, 1.0, nullptr, ln));
    for (int tonic : { 63, 57, 66 })
    {
        listener.reset();
        harmony.reset();
        const auto x = band (song (tonic), 1.5, 8.0);
        for (std::size_t n = 0; n < x[0].size(); ++n)
        {
            listener.push (x[0][n], x[1][n]);
            if (listener.pop (f))
                harmony.push (f);
        }
        INFO ("tonic " << tonic % 12 << " found " << harmony.best() << " sure " << harmony.sure());
        CHECK (scaleOf (harmony.best()) == tonic % 12);
        CHECK (harmony.sure() > 0.75);
        CHECK (((BackingHarmony::scaleOf (harmony.best()) >> (tonic % 12)) & 1) != 0);
        // Under the last chord, the tonic, its own notes agree and those beside them do not.
        REQUIRE (harmony.agree (10.7 * kFs, 11.8 * kFs, 1.0, nullptr, ln));
        const auto at = [&ln, tonic] (int d) { return ln[(std::size_t) ((tonic + d) % 12)]; };
        CHECK ((at (0) + at (4) + at (7)) / 3.0f > (at (1) + at (2) + at (6) + at (10) + at (11)) / 5.0f + 0.7f);
        CHECK (std::min ({ at (0), at (4), at (7) }) > at (11));
    }
}

TEST_CASE ("With a backing track a flat singer gets the notes of the song without a key being set", "[backing]")
{
    // The melody goes with the chords; the singer is 65 cents flat, notes of 0.45 s with a short breath.
    static constexpr int kTune[32] { 0, 4, 7, 4, 5, 9, 5, 0, 7, 11, 7, 2, 0, 4, 0, -5, -3, 0, 4, 0, 5, 9, 12, 9, 7, 2, -1, 2, 0, 4, 7, 0 };
    const auto run = [] (bool listen, bool rescue, double offset, double cents) {
        constexpr double note = 0.5;
        const int tonic = 63;
        auto chords = song (tonic);
        const auto once = band (chords, 4 * note, cents);
        std::vector<float> voice;
        for (int k = 0; k < 64; ++k)
        {
            const double hz = 440.0 * std::exp2 ((tonic - 12 + kTune[k % 32] - 69 + 0.01 * (offset + cents)) / 12.0);
            auto v = vowel (kFs, 0.45, [hz] (double t) { return hz * std::exp2 (0.15 * std::sin (kTwoPi * 5.5 * t) * std::min (1.0, t / 0.3) / 12.0); });
            for (std::size_t n = 0; n < v.size(); ++n)
                v[n] *= (float) std::min ({ 1.0, (double) n / 480.0, (double) (v.size() - n) / 480.0 });
            v.resize ((std::size_t) (note * kFs), 0.0f);
            voice.insert (voice.end(), v.begin(), v.end());
        }
        auto z = std::make_unique<ZviaProcessor>();
        ZviaParameters p;
        p.correction.listenTrack = listen;
        p.correction.rescue = rescue;
        p.correction.rescueMemory = p.correction.smartNotes = true;
        z->setParameters (p);
        z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
        int right = 0, all = 0;
        double grid = 0.0;
        for (std::size_t pos = 0; pos + 512 <= voice.size(); pos += 512)
        {
            float* ch[1] { voice.data() + pos };
            std::vector<float> side[2] { std::vector<float> (512), std::vector<float> (512) };
            for (int c = 0; c < 2; ++c)
                for (std::size_t n = 0; n < 512; ++n)
                    side[c][n] = once[(std::size_t) c][(pos + n) % once[0].size()];
            const float* guide[2] { side[0].data(), side[1].data() };
            z->process (ch, 1, 512, guide, 2);
            CorrectionFrame c;
            while (z->popFrame (c))
            {
                const double at = (double) c.time / kFs / note, inside = (at - std::floor (at)) * note;
                if (! c.voiced || at < 32.0 || at >= 64.0 || inside < 0.1 || inside > 0.4) // the second time, once each note has begun
                    continue;
                ++all;
                const double wanted = 100.0 * (tonic - 12 + kTune[(std::size_t) at % 32]);
                right += std::abs (c.targetCents - wanted - (listen ? cents : 0.0)) < 6.0;
                grid = c.targetCents - wanted;
            }
        }
        REQUIRE (all > 1000);
        INFO ("grid " << grid);
        return (double) right / all;
    };
    CHECK (run (false, true, -65.0, 0.0) < 0.3); // one semitone lower is the same song to who does not hear the track
    CHECK (run (true, true, -65.0, 0.0) > 0.9);
    CHECK (run (true, true, 0.0, 0.0) > 0.97);
    CHECK (run (true, false, 0.0, 0.0) > 0.97);
    CHECK (run (true, true, 0.0, 28.0) > 0.95); // the track is 28 cents sharp of concert pitch, and so are the notes
}

TEST_CASE ("What was heard is kept in the session", "[backing]")
{
    const auto x = band (song (58), 1.0, 20.0);
    const auto listening = [] (std::unique_ptr<ZviaProcessor>& z) {
        z = std::make_unique<ZviaProcessor>();
        ZviaParameters p;
        p.correction.listenTrack = p.correction.rescue = p.correction.rescueMemory = true;
        z->setParameters (p);
        z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
    };
    const auto play = [&x] (ZviaProcessor& z, double from, double to) {
        for (auto pos = (std::size_t) (from * kFs); pos + 512 <= (std::size_t) (to * kFs); pos += 512)
        {
            std::vector<float> voice (512, 0.0f);
            float* ch[1] { voice.data() };
            const float* side[2] { x[0].data() + pos, x[1].data() + pos };
            z.process (ch, 1, 512, side, 2);
        }
    };
    std::unique_ptr<ZviaProcessor> z;
    listening (z);
    play (*z, 0.0, 8.0);
    ZviaStatus s;
    z->readStatus (s);
    CHECK (s.trackHeard);
    CHECK (scaleOf (s.trackKey) == 58 % 12);
    CHECK (std::abs (s.trackCents - 20.0) < 3.0);
    SongMemory m;
    z->readMemory (m);
    CHECK (m.track.seconds > 5.0f);

    listening (z); // the session is opened again: before anything sounds the key and the tuning are known
    z->recall (m);
    play (*z, 0.0, 1.2);
    z->readStatus (s);
    CHECK (s.trackHeard);
    CHECK (scaleOf (s.trackKey) == 58 % 12);
    CHECK (s.trackKeySure > 0.6);
    CHECK (std::abs (s.trackCents - 20.0) < 3.0);
    z->reset(); // playback from the beginning
    play (*z, 0.0, 0.2);
    z->readStatus (s);
    CHECK (s.trackHeard);
    z->forgetSinger();
    play (*z, 0.0, 0.2);
    z->readStatus (s);
    CHECK_FALSE (s.trackHeard);
}

TEST_CASE ("A track that changes key is followed, and back to its first key from the beginning", "[backing]")
{
    // I V vi IV, two seconds each; after 32 s a semitone, or a tone, higher.
    for (int up : { 1, 2 })
    {
        BackingHarmony h;
        h.prepare (0.05);
        const auto play = [&h] (double from, double to, int tonic) {
            static constexpr int kChords[4][3] { { 0, 4, 7 }, { 7, 11, 2 }, { 9, 0, 4 }, { 5, 9, 0 } };
            for (int k = (int) std::lround (from / 0.05); k < (int) std::lround (to / 0.05); ++k)
            {
                const auto& chord = kChords[(k / 40) % 4];
                BackingFrame f;
                f.time = 0.05 * k * 48000.0;
                f.sounding = true;
                for (int n = 0; n < 12; ++n)
                    f.chroma[(std::size_t) n] = f.bass[(std::size_t) n] = 0.05f;
                for (int n : chord)
                    f.chroma[(std::size_t) ((tonic + n) % 12)] = 1.0f;
                f.bass[(std::size_t) ((tonic + chord[0]) % 12)] = 1.0f;
                h.push (f);
            }
        };
        const auto major = [] (int k) { return k < 12 ? k : (k + 3) % 12; };
        play (0.0, 32.0, 10);
        CHECK (major (h.best()) == 10);
        CHECK (h.moved() == 0);
        play (32.0, 40.0, 10 + up);
        CHECK (major (h.best()) == (10 + up) % 12);
        play (40.0, 48.0, 10 + up);
        CHECK (h.moved() == up);
        CHECK (h.sure() > 0.8);

        // What is saved is the song as it begins.
        BackingHarmony again;
        again.prepare (0.05);
        again.recall (h.remember());
        CHECK (major (again.best()) == 10);

        h.restart(); // playback from the beginning ...
        play (0.0, 4.0, 10);
        CHECK (major (h.best()) == 10);
        CHECK (h.moved() == 0);
        play (4.0, 32.0, 10);
        play (32.0, 48.0, 10 + up);
        CHECK (h.moved() == up);
        h.restart(); // ... or from after the change
        play (32.0, 36.0, 10 + up);
        CHECK (major (h.best()) == (10 + up) % 12);
        CHECK (h.moved() == up);
    }
}

TEST_CASE ("Nothing in the side-chain, nothing changes", "[backing]")
{
    const auto render = [] (bool listen, bool rescue) {
        auto x = vowel (kFs, 2.0, [] (double t) { return 220.0 * std::exp2 ((std::floor (t * 2.5) - 0.3) / 12.0); });
        auto z = std::make_unique<ZviaProcessor>();
        ZviaParameters p;
        p.correction.listenTrack = listen;
        p.correction.rescue = rescue;
        z->setParameters (p);
        z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
        for (std::size_t pos = 0; pos + 512 <= x.size(); pos += 512)
        {
            float* ch[1] { x.data() + pos };
            z->process (ch, 1, 512);
        }
        return x;
    };
    CHECK (render (false, false) == render (true, false));
    CHECK (render (false, true) == render (true, true));
}

TEST_CASE ("Listening allocates nothing", "[backing]")
{
    const auto x = band (song(), 0.5, 12.0);
    std::vector<float> voice = vowel (kFs, 4.0, [] (double t) { return 311.0 * std::exp2 (std::floor (t * 2.0) / 6.0); });
    auto z = std::make_unique<ZviaProcessor>();
    ZviaParameters p;
    p.correction.listenTrack = p.correction.rescue = p.correction.rescueMemory = true;
    z->setParameters (p);
    z->prepare (kFs, 512, 1, { QualityMode::Standard, 65.0, 1200.0 });
    ScopedAllocationCounter counter;
    for (std::size_t pos = 0; pos + 512 <= voice.size(); pos += 512)
    {
        float* ch[1] { voice.data() + pos };
        const float* guide[2] { x[0].data() + pos, x[1].data() + pos };
        z->process (ch, 1, 512, guide, 2);
    }
    CHECK (counter.allocations() == 0);
}
