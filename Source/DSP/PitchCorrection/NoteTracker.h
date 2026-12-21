#pragma once

#include <array>
#include <bitset>
#include <cstdint>

namespace zygote::tune
{
/** Which note is being sung (docs/MATHEMATICAL_MODEL.md section 5.10).

    A minimum-cost path over the allowed notes: every frame costs the squared distance between the pitch and
    the note, and changing note costs evidence: a lot to the next semitone, which a vibrato or an uncertain
    voice reaches without meaning it, little across a wider interval, which nobody crosses by accident. A
    vibrato that swings past the half-way point comes back before it has paid. A note held half-way between two
    semitones does not flutter: as long as the voice stays where it was, the note does. Frames where the pitch rests
    count more than frames where it moves. With a decoding lag the path also knows what comes next, so the
    change is placed where it happens. No allocation. */
class NoteTracker
{
public:
    static constexpr int kNotes = 128;
    static constexpr int kMaxLag = 160;
    using NoteSet = std::bitset<kNotes>;

    void prepare (double hopSeconds, int lagFrames) noexcept;
    void reset() noexcept;

    /** One voiced frame. cents: pitch on the note grid (note n = 100 n); weight: how much the frame counts
        (1 = a confident frame of a moving pitch); switchCost: evidence needed to move by a semitone; hysteresis:
        cents by which a note being held looks closer as long as the voice stays where it was singing it;
        attraction: per note, cents by which a preferred note (chord tone) looks closer, or nullptr. */
    void pushVoiced (double cents, double weight, double switchCost, double hysteresis, const NoteSet& allowed, const double* attraction = nullptr) noexcept;

    /** A frame without pitch: the note is kept, and a change becomes cheaper the longer the gap lasts. */
    void pushUnvoiced() noexcept;

    /** Note on the best path `framesBack` frames before the newest one (0..lag), -1 before any voice. */
    [[nodiscard]] int noteAt (int framesBack) const noexcept;

    /** Forgets the history but keeps the note as the most likely one (a new phrase, a new set of notes). */
    void restart() noexcept;

private:
    void backtrace() noexcept;

    static constexpr double kSigma = 50.0;   // cents: the distance that costs half a unit
    static constexpr double kFar = 300.0;    // cents: no note costs more than this distance (octave slips, spikes)
    double hop = 0.0025;
    int lag = 0;

    std::array<double, kNotes> cost {};
    double level = 0.0;  // pitch the best note is being sung at
    int held = 0;        // ... and for how many frames
    std::array<std::array<std::uint8_t, kNotes>, kMaxLag + 1> from {};
    std::array<int, kMaxLag + 1> path {};
    int head = 0, stored = 0, best = -1;
    int gap = 0;
    NoteSet known;
};

} // namespace zygote::tune
