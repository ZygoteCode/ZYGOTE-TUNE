#pragma once

#include "DSP/Studio/StudioModel.h"
#include "UI/Theme.h"

#include <functional>
#include <set>

namespace zygote::ui
{
/** What the Studio needs from the plug-in, as callbacks (keeps the UI free of the processor). */
struct StudioHost
{
    tune::StudioModel* model = nullptr;
    std::function<tune::StudioModel::Snap()> snap;
    std::function<void()> edited;          // publish the plan after an edit
    std::function<double()> hostSeconds;
    std::function<bool()> hostPlaying;
    std::function<bool()> captureArmed;
    std::function<void (bool)> setCaptureArmed;
    std::function<bool()> editsEnabled;
    std::function<void (bool)> setEditsEnabled;
    std::function<void()> readTake;        // READ TAKE: the answer comes later
    std::function<bool()> readingTake;
    std::function<bool()> canReadTake;     // not with the engine of 0.4
};

/** Pitch Editing Studio editor (spec section 11): the pitch captured on the host timeline, the
    note segmentation, edited targets and drawn curves, with a preview of the corrected pitch.
    Tools: Select (click, shift-click, rubber band; drag notes up/down, snapped to semitones, Alt
    for cents; double-click resets; right-click menu), Draw (target curves; Alt-drag erases) and
    Split. Wheel scrolls time, Ctrl+wheel zooms time, Shift+wheel scrolls pitch, Alt+wheel zooms
    pitch. Keys: Q quantise, B bypass, Delete reset, Up/Down move by a semitone (Shift: 10 cents),
    Ctrl+A select all. */
class StudioView final : public juce::Component
{
public:
    explicit StudioView (StudioHost host);

    /** Called by the editor's timer: follows the playhead and repaints on changes. */
    void refresh();
    bool undo();
    bool redo();
    [[nodiscard]] std::vector<std::int32_t> selection() const { return { selected.begin(), selected.end() }; }
    void selectAll();
    std::function<void()> onSelectionChanged;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    // Actions shared with the inspector
    void quantizeSelection (float strength, float transitionMs);
    void readTake();
    void resetSelection();
    void toggleBypass();
    void nudgeSelection (double cents);

private:
    enum class Tool
    {
        Select,
        Draw,
        Split
    };

    [[nodiscard]] juce::Rectangle<float> canvas() const;
    [[nodiscard]] float xOf (double t) const;
    [[nodiscard]] double tOf (float x) const;
    [[nodiscard]] float yOf (double cents) const;
    [[nodiscard]] double cOf (float y) const;
    [[nodiscard]] const tune::StudioNoteModel* hit (juce::Point<float> p) const;
    void showMenu (const tune::StudioNoteModel* note, double t);
    void changed();
    void setTool (Tool t);
    void paintGrid (juce::Graphics&, juce::Rectangle<float> area);
    void paintPitch (juce::Graphics&, juce::Rectangle<float> area);
    void paintNotes (juce::Graphics&, juce::Rectangle<float> area);

    StudioHost host;
    juce::TextButton captureButton { "CAPTURE" }, editsButton { "EDITS ON" }, followButton { "FOLLOW" },
        selectTool { "SELECT" }, drawTool { "DRAW" }, splitTool { "SPLIT" }, quantizeButton { "QUANTIZE" }, readButton { "READ TAKE" },
        resetButton { "RESET" }, undoButton { "UNDO" }, redoButton { "REDO" }, clearButton { "CLEAR" };
    Tool tool = Tool::Select;

    double t0 = 0.0, secondsPerPixel = 8.0 / 760.0;
    double centreCents = 6000.0, centsPerPixel = 14.0;
    bool follow = true;
    bool autoPitch = true; // fit the pitch range to the notes until the user scrolls or zooms pitch
    void fitPitch();
    std::set<std::int32_t> selected;

    // gesture state
    bool movingNotes = false, moved = false, rubberBand = false, drawing = false, erasing = false;
    double dragStartCents = 0.0;
    std::vector<std::pair<std::int32_t, double>> dragOrigins;
    juce::Rectangle<float> band;
    juce::Point<float> bandStart;
    std::vector<tune::StudioCurvePoint> stroke;

    std::vector<tune::StudioModel::KeySegment> keys;
    std::uint64_t keysRevision = 0;
    std::uint64_t paintedRevision = 0;
    double paintedPlayhead = -1.0;
};

} // namespace zygote::ui
