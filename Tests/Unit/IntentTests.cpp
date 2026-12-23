#include "DSP/PitchCorrection/CorrectionPlanner.h"
#include "DSP/PitchCorrection/IntentDecoder.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

using namespace zygote::tune;

namespace
{
constexpr int kC4 = 60;
constexpr std::uint16_t kMajorScale = 0xAB5; // 0 2 4 5 7 9 11

NoteTracker::NoteSet major()
{
    NoteTracker::NoteSet s;
    for (int n = 0; n < NoteTracker::kNotes; ++n)
        s.set ((std::size_t) n, ((kMajorScale >> (n % 12)) & 1) != 0);
    return s;
}

/** A network file whose weights are all zero but a few biases: the exact experts with the given trust. */
std::vector<unsigned char> plainModel (float singer, float key, float phrases)
{
    constexpr int d = 16, layers = 1, heads = 2, inputs = IntentModel::kInputs;
    std::vector<float> w;
    auto zeros = [&w] (int n) { w.insert (w.end(), (std::size_t) n, 0.0f); };
    auto norm = [&w] { w.insert (w.end(), d, 1.0f); w.insert (w.end(), d, 0.0f); };
    zeros (d * inputs + d + d * 13 + d + d * 4);
    norm();
    norm();
    zeros (3 * d * d + d * d + 2 * d * d + 2 * d + 2 * d * d + d);
    norm();
    zeros ((33 + 12) * d + 33 + 12);
    zeros (13 * d + 12);
    w.push_back (-30.0f); // the network's own singer does not count
    zeros (3 * d);
    for (float x : { singer, key, phrases })
        w.push_back (x);
    const std::int32_t head[8] { 1, d, layers, heads, 3, 2, (std::int32_t) w.size(), 0 };
    std::vector<unsigned char> f { 'Z', 'T', 'N', '1' };
    auto put = [&f] (const void* p, std::size_t n) { const auto* b = static_cast<const unsigned char*> (p); f.insert (f.end(), b, b + n); };
    put (head, sizeof (head));
    put ("{}", 2);
    put (w.data(), 4 * w.size());
    std::uint64_t h = 14695981039346656037ull;
    for (unsigned char b : f)
        h = (h ^ b) * 1099511628211ull;
    put (&h, 8);
    return f;
}

struct Voice
{
    MelodyDecoder singer;
    IntentDecoder decoder;
    explicit Voice (std::shared_ptr<const IntentModel> model = nullptr)
    {
        singer.reset();
        singer.setSettings ({ 0.6, true, 1.0, true });
        singer.setContext (major(), 0, false, 0);
        decoder.prepare (std::move (model));
        decoder.setContext (singer, 0, kMajorScale, true);
    }
    int note (double cents, double seconds = 0.4)
    {
        double ratio = 1.0;
        const int n = decoder.decode (singer, cents, seconds, -1, ratio);
        decoder.learn (singer, cents, seconds, 0.0);
        return n;
    }
};
} // namespace

TEST_CASE ("A phrase sung before says which note comes next", "[intent]")
{
    // The phrase twice, in tune; the third time its last note is sung 70 cents flat, nearer to another note of the key.
    const int phrase[] { 60, 64, 67, 69, 67, 65, 64, 62 }, other[] { 72, 71, 69, 71 };
    Voice voice;
    MelodyDecoder alone;
    alone.reset();
    alone.setSettings ({ 0.6, true, 1.0, true });
    alone.setContext (major(), 0, false, 0);
    auto sing = [&] (int n, double off) {
        alone.learn (100.0 * n + off, 0.4);
        return voice.note (100.0 * n + off);
    };
    for (int time = 0; time < 2; ++time)
    {
        for (int n : phrase)
            CHECK (sing (n, 0.0) == n);
        for (int n : other)
            CHECK (sing (n, 0.0) == n);
    }
    for (int k = 0; k < 6; ++k)
        CHECK (sing (phrase[k], 0.0) == phrase[k]);
    double ratio = 1.0;
    CHECK (alone.decode (100.0 * 64 + 65.0, -1, ratio) == 65); // the pitch alone says F
    CHECK (voice.note (100.0 * 64 + 65.0) == 64);              // the phrase says E
}

TEST_CASE ("A song without repeats is read as before", "[intent]")
{
    Voice voice;
    for (int n : { 60, 62, 64, 65, 67, 69, 71, 72, 69, 65, 62, 67 })
        CHECK (voice.note (100.0 * n + 8.0) == n);
}

TEST_CASE ("The network file is checked before it is believed", "[intent]")
{
    std::string error;
    const auto good = plainModel (1.0f, 1.0f, 0.0f);
    const auto model = IntentModel::load (good.data(), good.size(), error);
    REQUIRE (model != nullptr);
    CHECK (model->d == 16);

    for (std::size_t cut : { std::size_t { 0 }, std::size_t { 3 }, std::size_t { 20 }, good.size() / 2, good.size() - 1 })
        CHECK (IntentModel::load (good.data(), cut, error) == nullptr);
    for (std::size_t at = 0; at < good.size(); at += 97)
    {
        auto bad = good;
        bad[at] ^= 0x10;
        CHECK (IntentModel::load (bad.data(), bad.size(), error) == nullptr);
        CHECK (! error.empty());
    }
    CHECK (IntentModel::load (nullptr, 100, error) == nullptr);
}

TEST_CASE ("A network that trusts only singer and key is the decoder of Rescue", "[intent]")
{
    std::string error;
    const auto file = plainModel (1.0f, 1.0f, 0.0f);
    Voice voice (IntentModel::load (file.data(), file.size(), error));
    MelodyDecoder rescue;
    rescue.reset();
    rescue.setSettings ({ 0.6, true, 1.0, true });
    rescue.setContext (major(), 0, false, 0);
    std::uint32_t seed = 7;
    int last = kC4;
    for (int k = 0; k < 200; ++k)
    {
        seed = seed * 1664525u + 1013904223u;
        const double cents = 100.0 * last + 60.0 + (double) (seed >> 24) - 128.0;
        double ratio = 1.0;
        const int expected = rescue.decode (cents, -1, ratio);
        rescue.learn (cents, 0.3);
        CHECK (voice.note (cents, 0.3) == expected);
        last = std::clamp (kC4 + (int) ((seed >> 16) % 13) - 6, 48, 72);
    }
}

TEST_CASE ("The phrase memory forgets the oldest and stays a probability", "[intent]")
{
    PhraseMemory memory;
    memory.prepare();
    std::array<float, PhraseMemory::kRows> key {}, own {};
    key.fill (1.0f / PhraseMemory::kRows);
    memory.setKey (key);
    memory.reset();
    std::uint32_t seed = 3;
    for (int j = 0; j < 3 * PhraseMemory::kPast; ++j)
    {
        seed = seed * 1664525u + 1013904223u;
        const int n = 20 + (int) ((seed >> 20) % 24);
        for (int r = 0; r < PhraseMemory::kRows; ++r)
            own[(std::size_t) r] = -0.5f * (float) ((r - n) * (r - n)) / 0.4f;
        memory.learn (own, 0.1 + 0.001 * (double) (seed >> 24));
        float sum = 0.0f;
        for (float p : memory.expected())
        {
            REQUIRE (std::isfinite (p));
            REQUIRE (p >= 0.0f);
            sum += p;
        }
        REQUIRE (std::abs (sum - 1.0f) < 0.01f);
        REQUIRE (memory.novelty() >= 0.0f);
        REQUIRE (memory.novelty() <= 1.0f);
    }
    CHECK (memory.size() == PhraseMemory::kPast);
}
