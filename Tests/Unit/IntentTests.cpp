// Which note was meant (docs/NEURAL_DESIGN.md): the exact filter over singer and key, the network file, the network, a whole take.
#include "DSP/Neural/TakeReader.h"
#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "DSP/PitchCorrection/IntentDecoder.h"
#include "Support/AllocationCounter.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <vector>

using namespace zygote::tune;

namespace
{
constexpr std::uint16_t kMajorScale = 0x0AB5, kEverything = 0x0FFF;
// Two phrases, twice: 1 2 3 5 | 6 5 3 2 | 1 3 5 8 | 7 6 5 1, in semitones above the tonic.
const std::vector<int> kSong { 0, 2, 4, 7, 9, 7, 4, 2, 0, 4, 7, 12, 11, 9, 7, 0 };

/** A network file with the shapes load() wants. noise 0: the weights before any training, which add nothing to the filter. */
std::vector<unsigned char> modelFile (int d, int rounds, float noise, bool studio = false, float keyed = 1.0f)
{
    using M = IntentModel;
    std::vector<float> w;
    std::uint32_t seed = 11;
    auto put = [&] (int n, float value) {
        for (int i = 0; i < n; ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            w.push_back (value + noise * ((float) (seed >> 16) / 32768.0f - 1.0f));
        }
    };
    for (int state = 0; state < 3; ++state)
        for (int k = 0; k < M::kKeys; ++k)
            w.push_back (state == 2 ? 0.0f : (k == 12 * state ? 4.0f : (k == (state == 0 ? 21 : 3) ? 2.0f : -4.0f)));
    for (float v : { -0.4f, -0.4f, -1.5f, 0.0f, 2.0f, -1.5f, 1.0f, 0.0f })
        w.push_back (v);
    auto dense = [&] (int in, int out, bool bias) { put (in * out + (bias ? out : 0), 0.0f); };
    dense (M::kRead, d, true);
    dense (12, d, true);
    dense (2, d, true);
    dense (M::kExact, d, true);
    dense (d, M::kHead, true);
    dense (d, M::kPoint, false);
    dense (d, M::kPoint, false);
    dense (6 + M::kBelief, M::kSmall, true);
    dense (M::kSmall, 1, true);
    dense (4, M::kSmall, true);
    dense (M::kSmall, 2 * M::kMixture + 3, true);
    for (int l = 0; l < rounds; ++l)
    {
        for (int k = 0; k < 3; ++k)
        {
            put (d, 1.0f);
            put (d, 0.0f);
        }
        dense (d, 3 * d, false);
        dense (d, d, false);
        dense (d, 2 * d, true);
        dense (2 * d, d, true);
        dense (M::kHabits, d, true);
        if (l + 1 < rounds)
            dense (M::kWindow + 12 + M::kBelief, d, true);
    }
    const std::int32_t header[7] { d, rounds, 4, studio ? 1 : 0, 2, (std::int32_t) w.size(), 0 };
    const float safety[4] { 2.0f, 2.0f, keyed, 1.0f };
    std::vector<unsigned char> f { 'Z', 'T', 'N', '3' };
    auto add = [&f] (const void* p, std::size_t n) { f.insert (f.end(), static_cast<const unsigned char*> (p), static_cast<const unsigned char*> (p) + n); };
    add (header, sizeof (header));
    add (safety, sizeof (safety));
    add ("{}", 2);
    add (w.data(), 4 * w.size());
    std::uint64_t h = 14695981039346656037ull;
    for (unsigned char b : f)
        h = (h ^ b) * 1099511628211ull;
    add (&h, 8);
    return f;
}

std::shared_ptr<const IntentModel> model (float noise, int d = 32, int rounds = 2, bool studio = false, float keyed = 1.0f)
{
    std::string error;
    const auto file = modelFile (d, rounds, noise, studio, keyed);
    auto m = IntentModel::load (file.data(), file.size(), error);
    INFO (error);
    REQUIRE (m != nullptr);
    return m;
}

struct Voice
{
    IntentDecoder decoder;
    explicit Voice (std::uint16_t mask, std::shared_ptr<const IntentModel> m = nullptr)
    {
        decoder.prepare (std::move (m));
        decoder.setContext ({ 0, mask, false, 0, true, 0.6, 1.0 });
    }
    /** One note of 0.4 s; the note read at its end. */
    int sing (double cents, double seconds = 0.4)
    {
        double gain = 0.0;
        const int n = decoder.decode ({ cents, seconds, 0.0, 0.6 * seconds }, -1, gain);
        decoder.learn ({ cents, seconds, 0.0, 0.6 * seconds });
        return n;
    }
    /** The song once, from MIDI note `tonic`; how many of its notes were read `shift` away from the right one. */
    int song (int tonic, double offset, double stretch = 1.0, int shift = 0)
    {
        int right = 0;
        for (int n : kSong)
            right += sing (100.0 * (tonic + 7 + stretch * (n - 7)) + offset) == tonic + n + shift;
        return right;
    }
};
} // namespace

TEST_CASE ("A singer in tune is read as sung", "[intent]")
{
    Voice voice (kMajorScale);
    CHECK (voice.song (60, 0.0) == (int) kSong.size());
    CHECK (voice.song (60, 8.0) == (int) kSong.size());
}

TEST_CASE ("A singer always flat is understood after a few notes", "[intent]")
{
    // 65 cents flat, every note is nearer to another one, half the time to another note of the key.
    Voice voice (kMajorScale);
    voice.song (60, -65.0);
    CHECK (voice.song (60, -65.0) == (int) kSong.size());
    CHECK (std::abs (voice.decoder.getFilter().singer()[0] + 0.65f) < 0.15f);
}

TEST_CASE ("A singer who drifts away from the key is followed", "[intent]")
{
    // Four times the song, and at the end 110 cents flat: no note is nearest to its own name any more. A key that was found stays, too.
    for (const auto mask : { kMajorScale, kEverything })
    {
        Voice voice (mask);
        int right = 0, k = 0;
        for (int time = 0; time < 4; ++time)
            for (int n : kSong)
            {
                const double flat = 110.0 * k++ / (4.0 * (double) kSong.size());
                right += voice.sing (100.0 * (60 + n) - flat) == 60 + n && time > 0;
            }
        INFO ("mask " << mask << ": " << right << " of " << 3 * kSong.size());
        CHECK (right >= (int) (0.9 * 3.0 * (double) kSong.size()));
    }
}

TEST_CASE ("A singer who is remembered is read right from the first notes", "[intent]")
{
    // With no key set, and somebody 95 cents flat with one: nearly every note is nearest to another one: the first six notes, the first time and when the song begins again.
    const auto first = [] (Voice& v, double offset, int shift) {
        int right = 0;
        for (std::size_t k = 0; k < 6; ++k)
            right += v.sing (100.0 * (60 + kSong[k]) + offset) == 60 + kSong[k] + shift;
        return right;
    };
    Voice voice (kMajorScale);
    CHECK (first (voice, -95.0, 0) < 6);
    voice.decoder.reset();
    voice.song (60, -95.0);
    voice.song (60, -95.0);
    const auto known = voice.decoder.remember();
    CHECK (known.seconds > 10.0f);
    voice.decoder.begin (known);
    CHECK (first (voice, -95.0, 0) == 6);
    // Another plug-in, as when the session is opened again; and it can be forgotten.
    Voice other (kMajorScale);
    other.decoder.begin (known);
    CHECK (first (other, -95.0, 0) == 6);
    other.decoder.begin (other.decoder.remember()); // hardly anything was sung: still the one it began with
    CHECK (first (other, -95.0, 0) == 6);
    other.decoder.reset();
    CHECK (other.decoder.remember().seconds == 0.0f);

    Voice free (kEverything);
    free.song (63, 0.0);
    free.song (63, 0.0);
    const auto song = free.decoder.remember();
    CHECK (song.keyFound);
    Voice again (kEverything);
    again.decoder.begin (song);
    CHECK (again.sing (100.0 * (63 + 4) - 60.0) == 63 + 4); // nearer to a note outside the key
    // Somebody else after all: a memory gives way.
    Voice wrong (kMajorScale);
    wrong.decoder.begin (known);
    wrong.song (60, 0.0);
    CHECK (wrong.song (60, 0.0) == (int) kSong.size());
}

TEST_CASE ("Squeezed intervals are understood", "[intent]")
{
    Voice voice (kMajorScale);
    voice.song (60, 0.0, 0.80);
    CHECK (voice.song (60, 0.0, 0.80) >= (int) kSong.size() - 1);
    CHECK (voice.decoder.getFilter().singer()[1] < -0.08f);
}

TEST_CASE ("With no key set the key is found", "[intent]")
{
    for (int tonic : { 57, 60, 63, 66 })
    {
        Voice voice (kEverything);
        voice.song (tonic, 35.0);
        CHECK (voice.song (tonic, 35.0) == (int) kSong.size());
        const auto& keys = voice.decoder.getFilter().keys();
        CHECK ((int) (std::max_element (keys.begin(), keys.end()) - keys.begin()) == tonic % 12);
        CHECK (std::abs (std::accumulate (keys.begin(), keys.end(), 0.0f) - 1.0f) < 1.0e-3f);
        // 40 cents flat a note of the key is still nearer to itself than to a note outside it.
        CHECK (voice.sing (100.0 * (tonic + 4) + 35.0 - 60.0) == tonic + 4);
    }
}

TEST_CASE ("A song sung half-way between two keys stays in one", "[intent]")
{
    Voice voice (kEverything);
    voice.song (60, -52.0);
    const int below = voice.song (60, -52.0, 1.0, -1), above = voice.song (60, -52.0, 1.0, 0);
    CHECK (std::max (below, above) >= (int) kSong.size() - 1);
}

TEST_CASE ("Passing notes teach the filter next to nothing", "[intent]")
{
    Voice voice (kMajorScale);
    voice.song (60, 0.0);
    const auto before = voice.decoder.getFilter().singer();
    for (int k = 0; k < 10; ++k)
        voice.decoder.learn ({ 6050.0 + 170.0 * k, 0.05, 0.0, 0.008 });
    const auto after = voice.decoder.getFilter().singer();
    CHECK (std::abs (after[0] - before[0]) < 0.03f);
    CHECK (voice.sing (6408.0) == 64);
}

TEST_CASE ("With no key a singer between two semitones keeps one name for every note", "[intent]")
{
    // 55 cents flat is as well 45 sharp in the next key: whichever is chosen, it is the same for the whole song, also when the singer drifts.
    for (double drift : { 0.0, -0.4, 0.4 })
    {
        Voice voice (kEverything);
        int k = 0, name = 99;
        for (int time = 0; time < 6; ++time)
            for (int n : kSong)
            {
                const int said = voice.sing (100.0 * (60 + n) - 55.0 + 12.0 * ((n * 5 + time) % 3 - 1) + drift * k) - (60 + n);
                if (++k > 16)
                {
                    name = name == 99 ? said : name;
                    CHECK (said == name);
                }
            }
        CHECK ((name == 0 || name == -1));
    }
}

TEST_CASE ("A song that changes key is followed, and who sings it in tune keeps their notes", "[intent]")
{
    // The last chorus a semitone or a tone higher: the singer has not gone sharp. In the normal mode hardly a note is lost, in Rescue a few.
    for (int up : { 1, 2, -1 })
        for (bool rescue : { false, true })
        {
            Voice voice (kEverything);
            voice.decoder.setContext ({ 0, kEverything, false, 0, rescue, 0.6, 1.0 });
            int before = 0, after = 0, late = 0, notes = 0;
            const auto sing = [&voice, rescue] (int note, int k) {
                const double cents = 100.0 * note + 8.0 * ((k * 5) % 3 - 1);
                const IntentDecoder::Stretch now { cents, 0.4, 0.05, 0.25 };
                double gain = 0.0;
                const int said = rescue ? voice.decoder.decode (now, note, gain) : voice.decoder.overrule (now, note, -1);
                voice.decoder.learn (now);
                return said == note;
            };
            for (int time = 0; time < 4; ++time)
                for (int n : kSong)
                    before += sing (60 + n, notes++) ? 0 : 1;
            for (int time = 0; time < 3; ++time)
                for (int n : kSong)
                {
                    const bool right = sing (60 + n + up, notes++);
                    after += right ? 0 : 1;
                    late += right || time == 0 ? 0 : 1;
                }
            CAPTURE (up, rescue, before, after, late);
            CHECK (before <= 2);
            CHECK (after <= (rescue ? 8 : 1));
            CHECK (late == 0);
        }
}

TEST_CASE ("What comes next follows from the last note that rested", "[intent]")
{
    SongFilter filter;
    filter.prepare();
    filter.setKey (kMajorScale, false);
    const auto before = filter.expected();
    CHECK (std::abs (before[26] - before[38]) < 1.0e-6f); // nothing was sung: any octave
    filter.learn (24.0f, 0.4f, 0.25f);
    const auto after = filter.expected();
    CHECK (after[26] > 2.0f * after[38]);                 // a step from C to D, not to the D above
    CHECK (after[25] < 1.0e-6f);                          // outside the key
    filter.learn (24.9f, 0.05f, 0.005f);                  // a piece of the way is no note
    const auto later = filter.expected();
    CHECK (std::abs (later[26] - after[26]) < 1.0e-3f);
}

TEST_CASE ("An arpeggio is known for what it is", "[intent]")
{
    SongFilter filter;
    filter.prepare();
    filter.setKey (kMajorScale, false);
    CHECK (filter.kinds()[1] < 0.2f);
    for (int time = 0; time < 2; ++time)
        for (int n : { 24, 28, 31, 36, 31, 28 })
            filter.learn ((float) n, 0.4f, 0.25f);
    CHECK (filter.kinds()[1] > 0.6f);
    filter.reset();
    for (int n : kSong)
        filter.learn ((float) (24 + n), 0.4f, 0.25f);
    CHECK (filter.kinds()[1] < 0.2f);
}

TEST_CASE ("Who sings in tune keeps the nearest note, who does not is not protected", "[intent]")
{
    Voice good (kMajorScale), flat (kMajorScale);
    for (int time = 0; time < 2; ++time)
    {
        good.song (60, 5.0);
        flat.song (60, -65.0);
    }
    CHECK (good.decoder.getFilter().calm() > 0.9f);
    CHECK (flat.decoder.getFilter().calm() < 0.1f);
    CHECK (good.sing (6440.0) == 64); // 40 cents off once is a bend, not another note
    CHECK (flat.sing (6335.0) == 64);
}

TEST_CASE ("A take that is over is read from both ends", "[intent]")
{
    // The first notes are 60 cents flat and nothing before them says so; what follows does.
    for (const auto& m : { std::shared_ptr<const IntentModel> {}, model (0.0f, 32, 2, true) })
    {
        std::vector<TakeReader::Stretch> take;
        for (int time = 0; time < 2; ++time)
            for (int n : kSong)
                take.push_back ({ (float) (24 + n) - 0.6f, 0.4f, 0.25f, 0.05f });
        const auto read = TakeReader::read (take, kMajorScale, false, 0.6f, m.get());
        REQUIRE (read.size() == take.size());
        for (std::size_t j = 0; j < take.size(); ++j)
        {
            const int k = (int) (std::max_element (read[j].begin(), read[j].end()) - read[j].begin());
            CHECK ((int) std::nearbyint (take[j].pitch) - 8 + k == 24 + kSong[j % kSong.size()]);
        }
        CHECK (TakeReader::read ({}, kMajorScale, false, 0.6f, m.get()).empty());
        CHECK (TakeReader::read ({ { 24.2f, 0.4f, 0.2f, 1.0f } }, kEverything, false, 0.6f, m.get()).size() == 1);
    }
}

TEST_CASE ("In a whole take a network reads the notes, not the scraps between them", "[intent]")
{
    std::vector<TakeReader::Stretch> take;
    for (int n : kSong)
    {
        take.push_back ({ (float) (24 + n) - 0.8f, 0.06f, 0.01f, 0.05f });
        take.push_back ({ (float) (24 + n) + 0.1f, 0.4f, 0.25f, 0.0f });
    }
    const auto m = model (0.1f, 32, 2, true);
    const auto alone = TakeReader::read (take, kMajorScale, false, 0.6f, nullptr), both = TakeReader::read (take, kMajorScale, false, 0.6f, m.get());
    int other = 0;
    for (std::size_t j = 0; j < take.size(); ++j)
        if (take[j].seconds < TakeReader::kShort)
            CHECK (both[j] == alone[j]);
        else
            other += both[j] != alone[j];
    CHECK (other == (int) kSong.size());
}

TEST_CASE ("A sound beyond any voice has no note in a take and upsets nothing", "[intent]")
{
    std::vector<TakeReader::Stretch> take;
    for (int n : kSong)
        take.push_back ({ (float) (24 + n) + 0.1f, 0.4f, 0.25f, 0.1f });
    take[7].pitch = 85.7f;
    for (const auto& m : { std::shared_ptr<const IntentModel> {}, model (0.0f, 32, 2, true) })
    {
        const auto read = TakeReader::read (take, kMajorScale, false, 0.6f, m.get());
        CHECK (std::all_of (read[7].begin(), read[7].end(), [] (float v) { return v <= -1.0e4f; }));
        for (std::size_t j = 0; j < take.size(); ++j)
            if (j != 7)
                CHECK (std::max_element (read[j].begin(), read[j].end()) - read[j].begin() == 8);
    }
}

TEST_CASE ("In the normal mode no network is asked", "[intent]")
{
    Voice with (kEverything, model (0.1f)), without (kEverything);
    const auto look = [] (Voice& v) {
        std::array<float, IntentDecoder::kAround> logp {};
        v.decoder.weigh ({ 6430.0, 0.3, 0.05, 0.2 }, logp);
        return logp;
    };
    CHECK (look (with) != look (without)); // in Rescue it is
    for (auto* v : { &with, &without })
    {
        v->decoder.setContext ({ 0, kEverything, false, 0, false, 0.6, 1.0 });
        v->song (60, 20.0);
    }
    CHECK (look (with) == look (without));
    // Rescue again: the network goes on, with what the filter has learned meanwhile.
    for (auto* v : { &with, &without })
        v->decoder.setContext ({ 0, kEverything, false, 0, true, 0.6, 1.0 });
    const auto a = look (with), b = look (without);
    CHECK (a != b);
    CHECK (std::all_of (a.begin(), a.end(), [] (float v) { return std::isfinite (v) && v <= 0.0f; }));
    CHECK (with.song (60, 0.0) >= (int) kSong.size() - 2);
}

TEST_CASE ("Another key keeps the singer; a reset forgets", "[intent]")
{
    Voice voice (kMajorScale);
    voice.song (60, -65.0);
    voice.song (60, -65.0);
    voice.decoder.setContext ({ 2, kMajorScale, false, 0, true, 0.6, 1.0 }); // D major
    CHECK (std::abs (voice.decoder.getFilter().singer()[0] + 0.65f) < 0.15f);
    CHECK (voice.song (62, -65.0) == (int) kSong.size());
    voice.decoder.reset();
    CHECK (std::abs (voice.decoder.getFilter().singer()[0]) < 0.15f);
}

TEST_CASE ("Rescue Amount says how far off key the singer is", "[intent]")
{
    // Before a note is sung: anybody at 0, one of those who need Rescue at 1. Less surely in tune, larger errors, offsets anywhere.
    SongFilter filter;
    filter.prepare();
    filter.setKey (kMajorScale, false);
    filter.setBoldness (0.0f);
    const float calm = filter.calm();
    const auto anybody = filter.singer();
    filter.setBoldness (1.0f);
    CHECK (filter.calm() < calm - 0.05f);
    CHECK (filter.singer()[2] > anybody[2] + 0.2f);
    CHECK (filter.singer()[3] > anybody[3] + 0.05f);
    // What is heard counts more than what was said.
    for (int time = 0; time < 2; ++time)
        for (int n : kSong)
            filter.learn ((float) (24 + n), 0.4f, 0.25f);
    CHECK (filter.calm() > 0.9f);
}

TEST_CASE ("Rescue Learn 0 does not use what was learned", "[intent]")
{
    Voice voice (kMajorScale);
    voice.song (60, -65.0);
    voice.song (60, -65.0);
    CHECK (voice.sing (6335.0) == 64);
    voice.decoder.setContext ({ 0, kMajorScale, false, 0, true, 0.6, 0.0 });
    CHECK (voice.sing (6420.0) == 64); // as somebody nobody has heard: the nearest
    CHECK (voice.sing (6480.0) == 65);
    voice.decoder.setContext ({ 0, kMajorScale, false, 0, true, 0.6, 1.0 });
    CHECK (voice.sing (6435.0) == 65); // who sings 65 cents flat means F
}

TEST_CASE ("A note far from the voice is given up more easily than a neighbour", "[intent]")
{
    Voice voice (kMajorScale);
    voice.song (60, 0.0);
    const auto gain = [&voice] (double cents, int current) {
        double g = -1.0;
        const int n = voice.decoder.decode ({ cents, 0.3, 0.0, 0.18 }, current, g);
        CHECK (((n == current) == (g == 0.0)));
        CHECK ((g >= 0.0 && g <= 1.0));
        return g;
    };
    CHECK (gain (6400.0, 64) == 0.0);
    const double neighbour = gain (6400.0, 65), far = gain (6400.0, 72);
    CHECK (neighbour > 0.4);
    CHECK (far > neighbour + 0.2);
    CHECK (gain (6400.0, 100) >= far);                                      // out of reach
    CHECK (std::min (gain (6450.0, 64), gain (6450.0, 65)) == 0.0);
    CHECK (std::max (gain (6450.0, 64), gain (6450.0, 65)) < 0.25);         // between two notes there is little to choose
}

TEST_CASE ("In the normal mode the nearest note is overruled only when it is sure", "[intent]")
{
    for (const auto& m : { std::shared_ptr<const IntentModel> {}, model (0.0f) })
    {
        const IntentDecoder::Context normal { 0, kMajorScale, false, 0, false, 0.6, 1.0 };
        const auto sing = [] (IntentDecoder& d, double cents, int nearest) {
            const int n = d.overrule ({ cents, 0.4, 0.0, 0.24 }, nearest, -1);
            d.learn ({ cents, 0.4, 0.0, 0.24 });
            return n;
        };
        Voice good (kMajorScale, m), flat (kMajorScale, m);
        good.decoder.setContext (normal);
        flat.decoder.setContext (normal);
        for (int time = 0; time < 6; ++time)
            for (int n : kSong)
            {
                CHECK (sing (good.decoder, 100.0 * (60 + n) + (n % 3 - 1) * 20.0, 60 + n) == 60 + n);
                sing (flat.decoder, 100.0 * (60 + n) - 71.0, 60 + n);
            }
        CHECK (sing (good.decoder, 6440.0, 64) == 64);
        sing (flat.decoder, 6629.0, 66);
        CHECK (sing (flat.decoder, 6429.0, 64) == 65); // 71 cents flat for six verses: after G, F is meant; E is what everybody else plays
    }
}

TEST_CASE ("The planner plays the notes that were meant, in Rescue and in the normal mode", "[intent]")
{
    // The song three times, 70 cents flat, notes of 0.4 s with a short breath. The nearest note is wrong for every C.
    const auto right = [] (bool rescue, bool reading, double offset, int lookahead) {
        CorrectionPlanner planner;
        planner.prepare (48000.0, 0.0025, lookahead);
        CorrectionSettings s;
        s.scaleMask = kMajorScale;
        s.rescue = rescue;
        s.rescueMemory = s.smartNotes = reading;
        planner.setSettings (s);
        planner.prepareIntent();
        int good = 0, all = 0;
        for (int k = 0; k < 3 * 16 * 180; ++k)
        {
            const int place = k / 180, now = k % 180;
            PitchFrame f;
            f.centreSample = 120ll * k;
            f.voiced = now < 160;
            f.cents = 100.0 * (60 + kSong[(std::size_t) (place % 16)]) + offset;
            f.f0Hz = f.voiced ? centsToHz (f.cents) : 0.0;
            f.confidence = f.voicing = f.periodicity = f.voiced ? 0.95 : 0.0;
            f.levelDb = f.voiced ? -20.0 : -60.0;
            CorrectionFrame c;
            if (! planner.push (f, c) || ! c.voiced)
                continue;
            const int heard = (int) (c.time / 120), was = heard / 180;
            if (was < 32 || heard % 180 < 40 || heard % 180 > 150) // the third time, the middle of the notes
                continue;
            ++all;
            good += std::abs (c.targetCents - 100.0 * (60 + kSong[(std::size_t) (was % 16)])) < 1.0;
        }
        REQUIRE (all > 1000);
        return (double) good / all;
    };
    for (int lookahead : { 0, 8 })
    {
        CHECK (right (false, false, -70.0, lookahead) < 0.8);
        CHECK (right (false, true, -70.0, lookahead) > 0.9);
        CHECK (right (true, true, -70.0, lookahead) > 0.95);
        CHECK (right (false, true, 10.0, lookahead) > 0.99); // in tune: the nearest note, as ever
    }
}

TEST_CASE ("Learned in pieces, a note teaches exactly what it teaches at once", "[intent][realtime]")
{
    SongFilter atOnce, inPieces;
    std::array<float, SongFilter::kKeys> track {};
    for (std::size_t k = 0; k < track.size(); ++k)
        track[k] = k == 7 ? -0.2f : -4.5f; // G major
    for (auto* f : { &atOnce, &inPieces })
    {
        f->prepare();
        f->setKey (kEverything, false);
        f->reset();
    }
    inPieces.setPatient (true);
    const auto look = [] (const SongFilter& f, float pitch) {
        SongFilter::Window likelihood {}, belief {};
        f.look (pitch, 0.1f, false, likelihood, belief);
        return belief;
    };
    zygote::test::ScopedAllocationCounter counter;
    int most = 0;
    for (int j = 0; j < 96; ++j)
    {
        const float pitch = 36.0f + (float) kSong[(std::size_t) (j % 16)] - 0.4f + 0.003f * (float) j;
        if (j == 30) // somebody turns Rescue Amount
            for (auto* f : { &atOnce, &inPieces })
                f->setBoldness (0.9f);
        if (j == 48 || j == 80) // a backing track begins, and ends
            for (auto* f : { &atOnce, &inPieces })
                f->hear (j == 48 ? &track : nullptr);
        inPieces.finish();
        const auto before = look (inPieces, pitch + 1.0f);
        atOnce.learn (pitch, 0.4f, 0.3f);
        inPieces.learn (pitch, 0.4f, 0.3f);
        int pieces = 0;
        while (inPieces.busy())
        {
            if (j > 0) // the first note is where the offset is counted from, at once
                REQUIRE (look (inPieces, pitch + 1.0f) == before); // until the last piece everything answers as before
            inPieces.work();
            ++pieces;
        }
        most = std::max (most, pieces);
        REQUIRE (inPieces.keys() == atOnce.keys());
        REQUIRE (inPieces.singer() == atOnce.singer());
        REQUIRE (inPieces.expected() == atOnce.expected());
        REQUIRE (look (inPieces, pitch + 1.0f) == look (atOnce, pitch + 1.0f));
    }
    CHECK (most >= 4);
    CHECK (counter.allocations() == 0);
}

TEST_CASE ("It does not matter when the planner thinks", "[intent][realtime]")
{
    // The song twice, legato, 45 cents flat, no key set; the thoughts between two frames, or left to the next one.
    const auto play = [] (int thoughts) {
        CorrectionPlanner planner;
        planner.prepare (48000.0, 0.0025, 0);
        CorrectionSettings s;
        s.scaleMask = kEverything;
        s.rescue = s.rescueMemory = s.smartNotes = true;
        planner.setSettings (s);
        planner.prepareIntent (model (0.05f));
        std::vector<double> targets;
        for (int k = 0; k < 2 * 16 * 120; ++k)
        {
            PitchFrame f;
            f.centreSample = 120ll * k;
            f.voiced = k % 480 < 470;
            f.cents = 100.0 * (60 + kSong[(std::size_t) (k / 120 % 16)]) - 45.0;
            f.f0Hz = f.voiced ? centsToHz (f.cents) : 0.0;
            f.confidence = f.voicing = f.periodicity = f.voiced ? 0.95 : 0.0;
            f.levelDb = f.voiced ? -20.0 : -60.0;
            CorrectionFrame c;
            if (planner.push (f, c))
                targets.push_back (c.targetCents);
            for (int t = 0; t < (thoughts < 0 ? k % 6 : thoughts); ++t)
                planner.think();
        }
        return targets;
    };
    const auto left = play (0);
    CHECK (left == play (CorrectionPlanner::kThoughts));
    CHECK (left == play (-1));
}

TEST_CASE ("Deciding and learning allocate nothing", "[intent]")
{
    Voice voice (kEverything, model (0.1f));
    voice.song (60, 10.0);
    zygote::test::ScopedAllocationCounter counter;
    for (int n : kSong)
        voice.sing (100.0 * (60 + n) - 20.0);
    voice.decoder.setContext ({ 0, kEverything, false, 0, true, 0.8, 0.5 });
    voice.sing (6400.0);
    voice.decoder.setContext ({ 3, kMajorScale, false, 0, false, 0.6, 1.0 });
    voice.sing (6700.0);
    voice.decoder.reset();
    CHECK (counter.allocations() == 0);
}

TEST_CASE ("The network file is checked before it is believed", "[intent]")
{
    std::string error;
    const auto good = modelFile (32, 2, 0.05f);
    REQUIRE (IntentModel::load (good.data(), good.size(), error) != nullptr);
    for (std::size_t cut : { std::size_t { 0 }, std::size_t { 3 }, std::size_t { 20 }, good.size() / 2, good.size() - 1 })
        CHECK (IntentModel::load (good.data(), cut, error) == nullptr);
    for (std::size_t at = 0; at < good.size(); at += 997)
    {
        auto bad = good;
        bad[at] ^= 0x10;
        CHECK (IntentModel::load (bad.data(), bad.size(), error) == nullptr);
        CHECK (! error.empty());
    }
    CHECK (IntentModel::load (nullptr, 100, error) == nullptr);
}

TEST_CASE ("Before any training the network answers as the filter", "[intent]")
{
    // With a key the same notes. With none its rounds look for the key again from the notes they believe in, where the filter knows how the reference of the singer
    // went: before it has learned to weigh the two, it may be wrong a little more often.
    for (auto mask : { kMajorScale, kEverything })
    {
        Voice alone (mask), with (mask, model (0.0f));
        int same = 0, notes = 0, rightAlone = 0, rightWith = 0;
        for (int time = 0; time < 3; ++time)
            for (int n : kSong)
            {
                const double cents = 100.0 * (60 + n) - 30.0 + 17.0 * ((n * 7 + time) % 5 - 2);
                const int a = alone.sing (cents), b = with.sing (cents);
                same += a == b;
                rightAlone += a == 60 + n;
                rightWith += b == 60 + n;
                ++notes;
            }
        if (mask == kMajorScale)
            CHECK (same >= notes - 1);
        CHECK (rightWith >= (mask == kMajorScale ? rightAlone : rightAlone - notes / 10));
    }
}

TEST_CASE ("A network made for songs without a key is silent when one is set", "[intent]")
{
    for (auto mask : { kMajorScale, kEverything })
    {
        Voice alone (mask), with (mask, model (0.3f, 32, 2, false, 0.0f));
        double apart = 0.0;
        for (int n : kSong)
        {
            const double cents = 100.0 * (60 + n) + 20.0;
            std::array<float, IntentDecoder::kAround> a {}, b {};
            alone.decoder.weigh ({ cents, 0.2, 0.05, 0.1 }, a);
            with.decoder.weigh ({ cents, 0.2, 0.05, 0.1 }, b);
            for (std::size_t k = 0; k < a.size(); ++k)
                apart = std::max (apart, (double) std::abs (a[k] - b[k]));
            alone.decoder.learn ({ cents, 0.4, 0.05, 0.25 });
            with.decoder.learn ({ cents, 0.4, 0.05, 0.25 });
        }
        CHECK ((mask == kMajorScale ? apart == 0.0 : apart > 0.1));
    }
}

TEST_CASE ("The network stays finite and in the key for a song of any length", "[intent]")
{
    Voice voice (kMajorScale, model (0.3f));
    std::uint32_t seed = 5;
    for (int j = 0; j < 1300; ++j) // more than twice what it remembers
    {
        seed = seed * 1664525u + 1013904223u;
        const double cents = 5400.0 + (double) (seed >> 20), seconds = 0.03 + 0.001 * (double) ((seed >> 8) & 1023);
        std::array<float, IntentDecoder::kAround> logp {};
        voice.decoder.weigh ({ cents, 0.5 * seconds, 0.0, 0.2 * seconds }, logp);
        float sum = 0.0f;
        const int first = (int) std::nearbyint (cents * 0.01) - IntentDecoder::kAround / 2;
        for (int k = 0; k < IntentDecoder::kAround; ++k)
        {
            REQUIRE (std::isfinite (logp[(std::size_t) k]));
            if (((kMajorScale >> ((first + k) % 12)) & 1) == 0)
                REQUIRE (logp[(std::size_t) k] <= -1.0e4f);
            else
                sum += std::exp (logp[(std::size_t) k]);
        }
        REQUIRE (std::abs (sum - 1.0f) < 0.01f);
        voice.decoder.learn ({ cents, seconds, 0.01 * (double) (seed & 31), 0.4 * seconds });
    }
}

TEST_CASE ("Asking twice, or after a false start, changes nothing", "[intent]")
{
    Voice one (kMajorScale, model (0.2f)), two (kMajorScale, model (0.2f));
    for (int n : kSong)
    {
        const double cents = 100.0 * (60 + n) + 20.0;
        std::array<float, IntentDecoder::kAround> a {}, b {}, c {};
        two.decoder.weigh ({ cents - 300.0, 0.02, 0.5, 0.01 }, c); // a stretch that broke off at once
        one.decoder.weigh ({ cents, 0.2, 0.05, 0.1 }, a);
        two.decoder.weigh ({ cents, 0.2, 0.05, 0.1 }, c);
        two.decoder.weigh ({ cents, 0.2, 0.05, 0.1 }, b);
        for (int k = 0; k < IntentDecoder::kAround; ++k)
            REQUIRE (std::abs (a[(std::size_t) k] - b[(std::size_t) k]) < 1.0e-4f);
        one.decoder.learn ({ cents, 0.4, 0.05, 0.25 });
        two.decoder.learn ({ cents, 0.4, 0.05, 0.25 });
    }
}
