#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace zygote::tune
{
/** Per-frame edit from the Pitch Editing Studio (docs/MATHEMATICAL_MODEL.md section 10). An
    inactive override leaves the frame to the real-time engine. */
struct NoteOverride
{
    bool active = false;        // a studio note or a drawn curve covers this frame
    bool curve = false;         // drawn curve: the output pitch follows targetCents
    bool bypass = false;        // no correction inside this note
    int noteId = -1;            // identifies the studio note (target switches, transitions)
    double noteStart = 0.0;     // host time of the note start, seconds
    double time = 0.0;          // host time of the frame, seconds
    double targetCents = 0.0;   // note target or curve value (absolute cents)
    double strength = 1.0;      // 0..1 amount of correction (selective quantisation)
    double drift = 0.0;         // 0..1 drift correction of the note centre
    double vibrato = 1.0;       // -1..2 natural vibrato gain inside the note
    double transitionMs = -1.0; // < 0: global retune behaviour; >= 0: retune time for this note
    double onsetKeep = -1.0;    // < 0: global behaviour; 0..1 share of the note onset kept

    /** READ TAKE: which note was meant by the notes sung around this frame. The real-time engine changes note a little before or after the
        Studio cut them, so it asks by what it hears. */
    struct Meant
    {
        double sungCents = 0.0, apart = 0.0; // pitch it was sung at; seconds from the frame, 0 inside
        int note = -1;                       // MIDI
    };
    static constexpr double kAround = 0.06;
    std::array<Meant, 3> meant {};
    int numMeant = 0;

    /** The note meant by what is being sung at `cents` here, -1: nobody read it. */
    [[nodiscard]] int meantBy (double cents) const noexcept
    {
        int best = -1;
        double least = 1.0e9;
        for (int k = 0; k < numMeant; ++k)
        {
            const auto& m = meant[(std::size_t) k];
            const double far = std::abs (cents - m.sungCents), cost = far + 2000.0 * m.apart;
            if (far < (m.apart > 0.0 ? 100.0 : 150.0) && cost < least)
            {
                least = cost;
                best = m.note;
            }
        }
        return best;
    }
};

/** One edited note on the host timeline, or one that was only read (meant >= 0). */
struct StudioNote
{
    double start = 0.0, end = 0.0; // seconds
    double targetCents = 0.0;
    float strength = 1.0f, drift = 0.0f, vibrato = 1.0f, transitionMs = -1.0f, onsetKeep = -1.0f;
    std::int32_t id = 0;
    bool bypass = false;
    int meant = -1;
    double sungCents = 0.0;
};

/** Point of a drawn target curve; consecutive points of the same stroke are joined linearly. */
struct StudioCurvePoint
{
    double time = 0.0;
    float cents = 0.0f;
    std::int32_t stroke = 0;
    bool operator== (const StudioCurvePoint&) const = default;
};

/** Raw analysis frame recorded on the host timeline while the Studio captures. */
struct CaptureFrame
{
    double time = 0.0;  // seconds
    float cents = 0.0f;
    float confidence = 0.0f;
    float levelDb = -120.0f;
    bool voiced = false;
};

/** What a backing track was playing while the Studio captured (BackingFrame, on the host timeline). */
struct TrackFrame
{
    double time = 0.0; // seconds
    std::array<std::uint8_t, 12> chroma {}, bass {};
    bool sounding = false;
};

/** Immutable edit plan read by the audio thread: edited notes sorted by start (non-overlapping)
    and drawn curves sorted by time (non-overlapping strokes). Curves win over notes. */
struct StudioPlan
{
    static constexpr int kMaxNotes = 8192;
    static constexpr int kMaxCurvePoints = 1 << 15;

    bool enabled = false;
    int numNotes = 0, numCurve = 0;
    std::array<StudioNote, kMaxNotes> notes {};
    std::array<StudioCurvePoint, kMaxCurvePoints> curve {};

    [[nodiscard]] NoteOverride query (double t) const noexcept
    {
        NoteOverride o;
        o.time = t;
        if (! enabled)
            return o;
        if (numCurve > 1 && t >= curve[0].time && t <= curve[(std::size_t) numCurve - 1].time)
        {
            int lo = 0, hi = numCurve - 1;
            while (hi - lo > 1)
            {
                const int mid = (lo + hi) / 2;
                (curve[(std::size_t) mid].time <= t ? lo : hi) = mid;
            }
            const auto& a = curve[(std::size_t) lo];
            const auto& b = curve[(std::size_t) hi];
            if (a.stroke == b.stroke && b.time > a.time)
            {
                const double u = (t - a.time) / (b.time - a.time);
                o.active = o.curve = true;
                o.noteId = -2 - a.stroke;
                o.targetCents = a.cents + u * (b.cents - a.cents);
                o.transitionMs = 0.0;
                return o;
            }
        }
        if (numNotes <= 0)
            return o;
        int lo = 0, hi = numNotes; // last note with start <= t
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) / 2;
            (notes[(std::size_t) mid].start <= t ? lo : hi) = mid;
        }
        const auto& n = notes[(std::size_t) lo];
        const bool inside = t >= n.start && t < n.end;
        if (! inside || n.meant >= 0)
        {
            for (int k = std::max (0, lo - 1); k <= std::min (lo + 1, numNotes - 1); ++k)
                if (const auto& m = notes[(std::size_t) k]; m.meant >= 0)
                    if (const double apart = std::max ({ m.start - t, t - m.end, 0.0 }); apart <= NoteOverride::kAround)
                        o.meant[(std::size_t) o.numMeant++] = { m.sungCents, apart, m.meant };
            return o;
        }
        o.active = true;
        o.bypass = n.bypass;
        o.noteId = n.id;
        o.noteStart = n.start;
        o.targetCents = n.targetCents;
        o.strength = std::clamp ((double) n.strength, 0.0, 1.0);
        o.drift = std::clamp ((double) n.drift, 0.0, 1.0);
        o.vibrato = std::clamp ((double) n.vibrato, -1.0, 2.0);
        o.transitionMs = n.transitionMs;
        o.onsetKeep = n.onsetKeep < 0.0f ? -1.0 : std::clamp ((double) n.onsetKeep, 0.0, 1.0);
        return o;
    }
};

/** Maps input-stream sample positions to host timeline seconds. One entry per continuous
    stretch of playback (a new entry on every jump, loop or transport change), so a short ring
    covers far more than the analysis delay plus the lookahead. Audio thread only. */
class TimelineMap
{
public:
    void reset() noexcept
    {
        count = 0;
        head = 0;
    }

    /** Called once per block before the block's samples enter the analysis. */
    void addBlock (long long streamStart, int numSamples, bool playing, double hostSeconds, double sampleRate) noexcept
    {
        if (count > 0)
        {
            const auto& last = entries[(std::size_t) head];
            const double predicted = last.hostSeconds + (double) (streamStart - last.streamStart) / sampleRate;
            if (last.playing == playing && (! playing || std::abs (predicted - hostSeconds) < 2.0 / sampleRate + 1.0e-9))
                return; // continuous with the current entry
        }
        head = (head + 1) % kEntries;
        entries[(std::size_t) head] = { streamStart, hostSeconds, playing };
        count = std::min (count + 1, kEntries);
        (void) numSamples;
    }

    /** Host time of an input-stream sample; false when the transport was stopped or unknown. */
    [[nodiscard]] bool hostTime (long long streamSample, double sampleRate, double& seconds) const noexcept
    {
        for (int k = 0; k < count; ++k)
        {
            const auto& e = entries[(std::size_t) ((head - k + kEntries) % kEntries)];
            if (e.streamStart <= streamSample)
            {
                if (! e.playing)
                    return false;
                seconds = e.hostSeconds + (double) (streamSample - e.streamStart) / sampleRate;
                return true;
            }
        }
        return false;
    }

private:
    struct Entry
    {
        long long streamStart = 0;
        double hostSeconds = 0.0;
        bool playing = false;
    };
    static constexpr int kEntries = 256;
    std::array<Entry, kEntries> entries {};
    int count = 0, head = 0;
};

} // namespace zygote::tune
