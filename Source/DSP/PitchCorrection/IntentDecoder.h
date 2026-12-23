#pragma once

#include "DSP/Neural/IntentNet.h"
#include "DSP/PitchCorrection/MelodyDecoder.h"
#include "DSP/PitchCorrection/PhraseMemory.h"

#include <memory>

namespace zygote::tune
{
/** The note that was meant, read by everything the plug-in knows at once (docs/NEURAL_DESIGN.md): this singer's habits and
    the key (MelodyDecoder), the phrases sung before (PhraseMemory) and, when there is a model, the network that says how
    far to trust each of them here (IntentNet). Without a model the exact parts are used as they are.

    Same use as MelodyDecoder: decode() at any frame, learn() when a stretch is over. */
class IntentDecoder
{
public:
    /** Allocates. model may be null. */
    void prepare (std::shared_ptr<const IntentModel> model);
    void reset() noexcept { fresh = true; }
    [[nodiscard]] bool ready() const noexcept { return prepared; }

    /** Call when the singer's context may have changed (MelodyDecoder::setContext first). mask: allowed pitch classes from
        the root; tonal: the key was set, false when every semitone is allowed because nobody knows. */
    void setContext (const MelodyDecoder& singer, int root, std::uint16_t mask, bool tonal) noexcept;

    /** Most likely note for a stretch whose pitch is `cents` (note grid) after `seconds`. ratio: how much more likely it
        is than `current` (1 for the same note). */
    [[nodiscard]] int decode (const MelodyDecoder& singer, double cents, double seconds, int current, double& ratio) const noexcept;

    /** Log probabilities of the kAround notes from round (cents / 100) - kAround / 2 on, -1e4 for notes not allowed. */
    static constexpr int kAround = 17;
    void weigh (const MelodyDecoder& singer, double cents, double seconds, std::array<float, kAround>& logp) const noexcept;

    /** The stretch is over; `gap` seconds of silence came before it. Also teaches the singer's habits. */
    void learn (MelodyDecoder& singer, double cents, double seconds, double gap) noexcept;

private:
    static constexpr int kLowest = 24; // the note of row 0 (C1)
    [[nodiscard]] IntentNet::Belief beliefOf (const MelodyDecoder& singer) const noexcept;

    PhraseMemory phrases;
    IntentNet net;
    std::array<float, PhraseMemory::kRows> key {};
    int tonic = 0;
    std::uint16_t allowed = 0;
    bool known = false, fresh = true, prepared = false;
};
} // namespace zygote::tune
