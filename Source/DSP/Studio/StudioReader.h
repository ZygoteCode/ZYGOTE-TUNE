#pragma once

#include "DSP/HarmonicContext/BackingHarmony.h"
#include "DSP/Neural/TakeReader.h"
#include "DSP/PitchCorrection/IntentDecoder.h"
#include "DSP/Studio/StudioModel.h"

#include <cstdint>
#include <vector>

namespace zygote::tune
{
/** READ TAKE: which note every note captured by the Studio was meant to be, all of them read together (TakeReader): the habits of the
    singer, the key of the song, how the melody moves, the phrases that come back and the backing track, heard before a note and after
    it. The take is cut into stretches by the live engine itself, as the networks learned them; a note of the Studio is only divided where
    its stretches were meant to be different notes. Allocates and takes its time (about a second for a song): not for the audio thread. */
class StudioReader
{
public:
    struct Settings
    {
        std::uint16_t mask = 0x0FFF;  // allowed pitch classes from the tonic; all twelve: nobody set a key
        int root = 0;                 // pitch class of the tonic
        double referenceHz = 440.0;   // where the note grid is
        double amount = 0.6;          // Rescue Amount: how far off key the singer is said to be
    };

    /** Everything it takes, copied: the model may be edited while the answer is on its way. */
    struct Question
    {
        std::vector<StudioModel::Cell> cells;
        std::vector<StudioModel::TrackCell> track;
        std::vector<StudioNoteModel> notes;
        Settings settings;
    };

    /** The take as the live engine cuts it. Pitches on the note grid, begin and end in samples at 48 kHz. */
    [[nodiscard]] static std::vector<IntentDecoder::Stretch> cut (const Question& question);
    /** For StudioModel::applyReading. network: see TakeReader::read. */
    [[nodiscard]] static std::vector<StudioReading> read (const Question& question, const IntentModel* network);
};
} // namespace zygote::tune
