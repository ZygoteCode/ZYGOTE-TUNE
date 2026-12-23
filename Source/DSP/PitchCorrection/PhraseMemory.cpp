#include "DSP/PitchCorrection/PhraseMemory.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zygote::tune
{
namespace
{
    // The same constants as ML/zt_ml/motif.py.
    constexpr float kLeave = 0.2f;  // a phrase that comes back goes on otherwise
    constexpr float kAgain = 0.35f; // ... and the pointer jumps to another place instead of to something new
    constexpr float kVary = 0.08f;  // one note of it is sung differently
    constexpr float kSlip = 0.06f;  // one stretch more, or one less
    constexpr float kKey = 0.15f;   // share of a new note that owes nothing to the one before
    // How often a melody moves by 0, 1, 2 ... semitones, up and down together.
    constexpr std::array<float, 14> kStep { 0.23f, 0.13f, 0.27f, 0.11f, 0.075f, 0.07f, 0.012f, 0.045f, 0.012f, 0.015f, 0.006f, 0.002f, 0.018f, 0.0015f };

    /** p(length | the same note of the same phrase) / p(length | another note). */
    float lengthRatio (float difference) noexcept
    {
        const float a = difference / 0.24f, b = difference / 0.9f, t = 1.0f + 0.25f * a * a;
        const float near = 1.5637962f / (t * t * std::sqrt (t)); // exp (-0.98) / 0.24
        return std::clamp ((0.92f * near + 0.04f) / (0.35f * near + 0.65f * 0.4427989f * std::exp (-0.5f * b * b)), 0.02f, 20.0f); // exp (-0.92) / 0.9
    }
}

void PhraseMemory::prepare()
{
    belief.assign ((std::size_t) (kPast * kRows), 0.0f);
    step.assign ((std::size_t) (kRows * kRows), 0.0f);
    key.fill (1.0f / kRows);
    setKey (key);
    reset();
}

void PhraseMemory::reset() noexcept
{
    pointer.fill (0.0f);
    length.fill (0.0f);
    count = 0;
    heard = 0;
    fresh = 1.0f;
    next = key;
}

void PhraseMemory::setKey (const std::array<float, kRows>& prior) noexcept
{
    key = prior;
    for (int from = 0; from < kRows; ++from)
    {
        float* row = step.data() + from * kRows;
        float sum = 0.0f;
        for (int to = 0; to < kRows; ++to)
        {
            const int far = std::abs (to - from);
            const float p = kStep[(std::size_t) std::min (far, (int) kStep.size() - 1)];
            sum += row[to] = (far == 0 ? p : 0.5f * p) * key[(std::size_t) to];
        }
        for (int to = 0; to < kRows; ++to)
            row[to] /= std::max (sum, 1.0e-12f);
    }
    look();
}

void PhraseMemory::look() noexcept
{
    if (count == 0)
    {
        next = key;
        fresh = 1.0f;
        return;
    }
    // Something new: a step from the note before, inside the key.
    const float* last = belief.data() + (count - 1) * kRows;
    std::array<float, kRows> unseen {};
    for (int from = 0; from < kRows; ++from)
        if (const float w = last[from]; w > 1.0e-7f)
            for (int to = 0; to < kRows; ++to)
                unseen[(std::size_t) to] += w * step[(std::size_t) (from * kRows + to)];
    for (int n = 0; n < kRows; ++n)
        unseen[(std::size_t) n] = kKey * key[(std::size_t) n] + (1.0f - kKey) * unseen[(std::size_t) n];

    // The phrase goes on, or the pointer leaves.
    float copies = 0.0f;
    const float jump = kLeave * kAgain / (float) heard;
    for (int i = 0; i < count; ++i)
    {
        const float stay = pointer[(std::size_t) i], one = i > 0 ? pointer[(std::size_t) (i - 1)] : 0.0f, two = i > 1 ? pointer[(std::size_t) (i - 2)] : 0.0f;
        copies += moved[(std::size_t) i] = (1.0f - kLeave) * ((1.0f - 2.0f * kSlip) * one + kSlip * (stay + two)) + jump;
    }
    fresh = 1.0f - copies;
    const float own = fresh + kVary * copies;
    for (int n = 0; n < kRows; ++n)
        next[(std::size_t) n] = own * unseen[(std::size_t) n];
    for (int i = 0; i < count; ++i)
        if (const float w = (1.0f - kVary) * moved[(std::size_t) i]; w > 1.0e-7f)
        {
            const float* b = belief.data() + i * kRows;
            for (int n = 0; n < kRows; ++n)
                next[(std::size_t) n] += w * b[n];
        }
    fromHere = unseen;
}

void PhraseMemory::learn (const std::array<float, kRows>& own, double seconds) noexcept
{
    if (belief.empty())
        return;
    const float top = *std::max_element (own.begin(), own.end());
    std::array<float, kRows> here {}, post {};
    float sum = 0.0f;
    for (int n = 0; n < kRows; ++n)
    {
        here[(std::size_t) n] = std::exp (own[(std::size_t) n] - top);
        sum += post[(std::size_t) n] = next[(std::size_t) n] * here[(std::size_t) n];
    }
    const float now = (float) std::log (std::max (seconds, 0.02));
    if (count > 0)
    {
        // Which of the earlier times explains this pitch and this length?
        float isNew = 0.0f;
        for (int n = 0; n < kRows; ++n)
            isNew += fromHere[(std::size_t) n] * here[(std::size_t) n];
        float total = fresh * isNew;
        for (int i = 0; i < count; ++i)
        {
            const float* b = belief.data() + i * kRows;
            float fit = 0.0f;
            for (int n = 0; n < kRows; ++n)
                fit += b[n] * here[(std::size_t) n];
            total += pointer[(std::size_t) i] = moved[(std::size_t) i] * ((1.0f - kVary) * fit + kVary * isNew) * lengthRatio (now - length[(std::size_t) i]);
        }
        for (int i = 0; i < count; ++i)
            pointer[(std::size_t) i] /= std::max (total, 1.0e-20f);
    }
    if (count == kPast) // the oldest is forgotten
    {
        std::memmove (belief.data(), belief.data() + kRows, sizeof (float) * (std::size_t) ((kPast - 1) * kRows));
        std::copy (length.begin() + 1, length.end(), length.begin());
        std::copy (pointer.begin() + 1, pointer.begin() + kPast, pointer.begin());
        --count;
    }
    for (int n = 0; n < kRows; ++n)
        belief[(std::size_t) (count * kRows + n)] = post[(std::size_t) n] / std::max (sum, 1.0e-20f);
    length[(std::size_t) count] = now;
    pointer[(std::size_t) count] = 0.0f;
    ++count;
    ++heard;
    look();
}
} // namespace zygote::tune
