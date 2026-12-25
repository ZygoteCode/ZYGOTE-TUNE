#pragma once

#include "DSP/HarmonicContext/KeyDetector.h"
#include "DSP/Studio/StudioPlan.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace zygote::tune
{
/** A note of the Pitch Editing Studio. Notes that were never edited stay with the real-time
    engine; an edited note overrides it (target, strength, drift, vibrato, transition, onset).
    One that was read (READ TAKE) tells the engine which note was meant, and nothing else. */
struct StudioNoteModel
{
    std::int32_t id = 0;
    double start = 0.0, end = 0.0;  // host timeline, seconds
    double originalCents = 0.0;     // median of the captured pitch (note body)
    double targetCents = 0.0;       // target (absolute cents)
    float strength = 1.0f;          // 0..1, selective quantisation amount
    float drift = 0.0f;             // 0..1, drift correction of the note centre
    float vibrato = 1.0f;           // -1..2, natural vibrato gain
    float transitionMs = -1.0f;     // < 0: global retune; >= 0: retune time into this note
    float onsetKeep = -1.0f;        // < 0: global; 0..1 share of the onset (scoop) kept
    bool bypass = false;            // no correction for this note
    bool edited = false;            // overrides the real-time engine
    int meant = -1;                 // the note (MIDI) READ TAKE read, -1: not read
    float sure = 0.0f;              // its probability

    bool operator== (const StudioNoteModel&) const = default;
};

/** What READ TAKE says of one note of the Studio (StudioReader): the note that was meant, from `from` (host seconds) on; more than one
    where what looked like one note was several. */
struct StudioReading
{
    struct Part
    {
        double from = 0.0;
        int note = 0; // MIDI
        float sure = 0.0f;
    };
    std::int32_t id = 0;
    double start = 0.0, end = 0.0; // of the note when it was read
    std::vector<Part> parts;
};

/** Message-thread model of the Pitch Editing Studio (docs/MATHEMATICAL_MODEL.md section 10):
    the pitch captured on the host timeline (5 ms grid), the note segmentation, per-note edits,
    drawn target curves, undo/redo and a compact binary serialisation. buildPlan() turns the edits
    into the immutable StudioPlan read by the audio thread. Plain C++, no audio-thread use. */
class StudioModel
{
public:
    static constexpr double kGridSeconds = 0.005;
    static constexpr double kMaxSeconds = 4.0 * 3600.0;

    struct Cell
    {
        float cents = 0.0f, confidence = 0.0f, levelDb = -120.0f;
        bool voiced = false, valid = false;
    };

    /** What the backing track was playing, every 50 ms: how strongly the pitch classes sound, C first, 0..255, and the same in the bass. */
    static constexpr double kTrackSeconds = 0.05;
    struct TrackCell
    {
        std::array<std::uint8_t, 12> chroma {}, bass {};
        bool sounding = false, valid = false;
    };

    struct Stroke
    {
        std::int32_t id = 0;
        std::vector<StudioCurvePoint> points; // sorted by time, stroke field = id
        bool operator== (const Stroke&) const = default;
    };

    /** Snapping context: allowed absolute pitch classes and the A4 reference offset in cents. */
    struct Snap
    {
        std::uint16_t mask = 0x0FFF;
        double referenceOffset = 0.0;
    };

    enum class Param
    {
        Strength,
        Drift,
        Vibrato,
        TransitionMs,
        OnsetKeep,
        Bypass
    };

    // Capture -----------------------------------------------------------------------------------
    /** Writes captured frames into the grid (a later capture replaces the same time range). */
    void addCapture (const CaptureFrame* frames, int count);
    void addTrack (const TrackFrame* frames, int count);
    /** True when captured data waits for segmentation. */
    [[nodiscard]] bool hasPendingCapture() const noexcept { return dirtyEnd > dirtyStart; }
    /** Segments the newly captured range except its last holdBackSeconds (still being sung):
        notes overlapping it are replaced. Not an undo step (a capture cannot be undone). */
    void segmentPending (const Snap& snap, double holdBackSeconds = 0.0);
    /** Segments [t0, t1) (extended to whole voiced runs), replacing the notes that overlap it. */
    void segment (double t0, double t1, const Snap& snap, bool undoable = true);

    // Edits (each one is a single undo step) ----------------------------------------------------
    /** Sets note targets (absolute cents); newUndoStep = false continues the current gesture. */
    void setTargets (const std::vector<std::pair<std::int32_t, double>>& targets, bool newUndoStep);
    void setTarget (std::int32_t id, double cents) { setTargets ({ { id, cents } }, true); }
    void setParam (const std::vector<std::int32_t>& ids, Param p, float value);
    /** Selective quantisation: target = nearest allowed note, strength, transition time. */
    void quantize (const std::vector<std::int32_t>& ids, const Snap& snap, float strength, float transitionMs);
    /** READ TAKE: the note that was meant, for every note that has not been edited nor changed since it was read. */
    void applyReading (const std::vector<StudioReading>& reading, double referenceOffset);
    /** Back to the real-time engine (edits removed, target re-snapped). */
    void resetNotes (const std::vector<std::int32_t>& ids, const Snap& snap);
    /** Splits a note at time t; returns the id of the new right-hand note or -1. */
    std::int32_t split (std::int32_t id, double t, const Snap& snap);
    /** Merges the given notes (and the gaps between them) into the first one. */
    bool merge (const std::vector<std::int32_t>& ids, const Snap& snap);
    void removeNotes (const std::vector<std::int32_t>& ids);
    /** Adds a drawn curve (sorted or not); it replaces curves and covers notes in its range. */
    void addStroke (std::vector<StudioCurvePoint> points);
    void eraseCurves (double t0, double t1);
    void clearEdits();
    void clearAll();

    bool undo();
    bool redo();
    [[nodiscard]] bool canUndo() const noexcept { return ! undoStack.empty(); }
    [[nodiscard]] bool canRedo() const noexcept { return ! redoStack.empty(); }

    // Queries -------------------------------------------------------------------------------------
    [[nodiscard]] const std::vector<Cell>& grid() const noexcept { return cells; }
    [[nodiscard]] const std::vector<TrackCell>& track() const noexcept { return trackCells; }
    [[nodiscard]] const std::vector<StudioNoteModel>& notes() const noexcept { return noteList; }
    [[nodiscard]] const std::vector<Stroke>& strokes() const noexcept { return strokeList; }
    [[nodiscard]] const StudioNoteModel* find (std::int32_t id) const noexcept;
    [[nodiscard]] const StudioNoteModel* noteAt (double t) const noexcept;
    [[nodiscard]] double capturedSeconds() const noexcept { return (double) cells.size() * kGridSeconds; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return rev; }
    [[nodiscard]] int editedCount() const noexcept;
    [[nodiscard]] int readCount() const noexcept; // read, and not edited

    /** A stretch of the timeline with one confidently detected key. */
    struct KeySegment
    {
        double start = 0.0, end = 0.0;
        int root = 0;
        bool minor = false;
        double probability = 0.0;
    };

    /** Key-change timeline from the captured notes: the key ensemble evaluated on windows of
        windowSeconds every hopSeconds (each note weighted by its overlap with the window, its
        stable middle only), confident windows merged into segments of one key. */
    [[nodiscard]] std::vector<KeySegment> keyTimeline (double windowSeconds = 8.0, double hopSeconds = 1.0, double referenceOffset = 0.0) const;

    /** Fills the audio-thread plan with the edited notes and the curves. */
    void buildPlan (StudioPlan& plan, bool enabled) const noexcept;

    /** Nearest allowed note to `cents` (semitone grid shifted by the reference). */
    [[nodiscard]] static double snapCents (double cents, const Snap& snap) noexcept;

    // Serialisation (compact binary; the plug-in compresses and stores it in its state) ----------
    [[nodiscard]] std::vector<std::uint8_t> serialise() const;
    bool deserialise (const std::uint8_t* data, std::size_t size);

private:
    struct Snapshot
    {
        std::vector<StudioNoteModel> notes;
        std::vector<Stroke> strokes;
        std::int32_t nextId = 1, nextStroke = 1;
    };

    void pushUndo();
    void restore (const Snapshot& s);
    [[nodiscard]] Snapshot snapshot() const { return { noteList, strokeList, nextId, nextStroke }; }
    [[nodiscard]] StudioNoteModel* findMutable (std::int32_t id) noexcept;
    [[nodiscard]] double medianCents (double t0, double t1) const;
    void segmentRun (int a, int b, const Snap& snap);
    void trimStrokes (double t0, double t1);
    void sortNotes();
    void touch() noexcept { ++rev; }

    std::vector<Cell> cells;
    std::vector<TrackCell> trackCells;
    std::vector<StudioNoteModel> noteList;
    std::vector<Stroke> strokeList;
    std::vector<Snapshot> undoStack, redoStack;
    std::int32_t nextId = 1, nextStroke = 1;
    double dirtyStart = 0.0, dirtyEnd = 0.0;
    std::uint64_t rev = 1;
};

} // namespace zygote::tune
