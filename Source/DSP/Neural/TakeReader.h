#pragma once

#include "DSP/Neural/IntentNet.h"

#include <array>
#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** Which notes were meant in a take that is over, every one read from all the others, before and after it (docs/NEURAL_DESIGN.md): for the
    Pitch Editing Studio. The exact filter (SongFilter::readTake) and, when there is a model, the network trained to read both
    ways. The same numbers as ML/zt_ml/intent.py with causal=False. Allocates; not for the audio thread. */
class TakeReader
{
public:
    struct Stretch
    {
        float pitch = 0.0f;   // semitones above a tonic (above any C when no key is set)
        float seconds = 0.0f; // length
        float steady = 0.0f;  // how much of it rested
        float gap = 1.0f;     // pause before it
        bool chorded = false; // a backing track sounded under it, and what that says (SongFilter::Heard)
        std::array<float, 12> chord {};
    };

    /** What is shorter is hardly ever a note of its own: the exact filter reads it, a network does no better (docs/NEURAL_DESIGN.md 7.3). */
    static constexpr float kShort = 0.1f;

    /** For every stretch, log probabilities of the notes from round (pitch) - 8 on; notes not allowed, or beyond any voice: -1e4. mask: allowed pitch classes
        from the tonic, all twelve when nobody set a key. bold: Rescue Amount (SongFilter::setBoldness). model: may be null, and a
        network made for live use is not used, nor any where a backing track was heard. track: log P (key | track) (BackingHarmony::keys), or nullptr. */
    [[nodiscard]] static std::vector<IntentModel::Window> read (const std::vector<Stretch>& take, std::uint16_t mask, bool minor, float bold, const IntentModel* model,
                                                                const std::array<float, 24>* track = nullptr);
};
} // namespace zygote::tune
