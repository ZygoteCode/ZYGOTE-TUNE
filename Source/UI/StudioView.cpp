#include "UI/StudioView.h"

#include "DSP/HarmonicContext/Scales.h"

#include <cmath>

namespace zygote::ui
{
namespace
{
    constexpr float kToolbar = 28.0f, kPiano = 40.0f, kRuler = 16.0f;
    constexpr float kSure = 0.6f; // a note read with less probability is marked

    juce::String noteName (double cents, double referenceOffset)
    {
        const int n = (int) std::lround ((cents - referenceOffset) / 100.0);
        return juce::String (tune::kNoteNames[(std::size_t) (((n % 12) + 12) % 12)]) + juce::String (n / 12 - 1);
    }

    /** Preview of the corrected pitch at one captured cell inside an edited note. */
    double preview (const tune::StudioNoteModel& n, double cents)
    {
        if (n.bypass)
            return cents;
        const double expressive = cents - n.originalCents;
        const double goal = n.targetCents + expressive * n.vibrato;
        return cents + n.strength * (goal - cents);
    }
} // namespace

StudioView::StudioView (StudioHost h) : host (std::move (h))
{
    for (auto* b : { &captureButton, &editsButton, &followButton, &selectTool, &drawTool, &splitTool, &readButton, &quantizeButton, &resetButton,
                     &undoButton, &redoButton, &clearButton })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);
    }
    captureButton.setClickingTogglesState (true);
    editsButton.setClickingTogglesState (true);
    followButton.setClickingTogglesState (true);
    for (auto* b : { &selectTool, &drawTool, &splitTool })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4711);
    }
    captureButton.setColour (juce::TextButton::buttonOnColourId, colours::warning);
    editsButton.setColour (juce::TextButton::buttonOnColourId, colours::targetNote.darker (0.3f));
    followButton.setColour (juce::TextButton::buttonOnColourId, colours::accent.darker (0.4f));
    selectTool.setToggleState (true, juce::dontSendNotification);
    followButton.setToggleState (true, juce::dontSendNotification);

    captureButton.setTooltip ("Record the pitch of the track while the host plays (the timeline position is used). Recording a passage again replaces it.");
    editsButton.setTooltip ("A/B: apply or ignore every Studio edit (the real-time engine still runs)");
    followButton.setTooltip ("Scroll with the host playhead");
    selectTool.setTooltip ("Select notes (click, Shift-click, drag a box); drag up/down to set the target (snapped to semitones, Alt: cents); double-click resets; right-click for options");
    drawTool.setTooltip ("Draw a target pitch curve; the output follows it exactly. Alt-drag erases curves.");
    splitTool.setTooltip ("Click a note to split it at that point");
    quantizeButton.setTooltip ("Selective quantisation: selected notes go exactly to the nearest scale note (Q)");
    resetButton.setTooltip ("Give the selected notes back to the real-time engine (Delete)");
    readButton.setTooltip ("Finds the note every captured note was meant to be, reading the whole take at once: the singer, the key, the melody and the backing track (R). A note that was two is divided; notes you edited stay as they are. It looks for the notes of KEY and SCALE; AMOUNT of Rescue says how far off key the singer is.");
    undoButton.setTooltip ("Undo a Studio edit (Ctrl+Z)");
    redoButton.setTooltip ("Redo a Studio edit (Ctrl+Y)");
    clearButton.setTooltip ("Clear the edits, or everything including the captured pitch");

    captureButton.onClick = [this] { if (host.setCaptureArmed) host.setCaptureArmed (captureButton.getToggleState()); };
    editsButton.onClick = [this] { if (host.setEditsEnabled) host.setEditsEnabled (editsButton.getToggleState()); repaint(); };
    followButton.onClick = [this] { follow = followButton.getToggleState(); };
    selectTool.onClick = [this] { setTool (Tool::Select); };
    drawTool.onClick = [this] { setTool (Tool::Draw); };
    splitTool.onClick = [this] { setTool (Tool::Split); };
    quantizeButton.onClick = [this] { quantizeSelection (1.0f, 0.0f); };
    resetButton.onClick = [this] { resetSelection(); };
    readButton.onClick = [this] { readTake(); };
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    clearButton.onClick = [this] {
        juce::PopupMenu m;
        m.addItem (1, "Clear all edits (keep the captured pitch)");
        m.addItem (2, "Clear everything (captured pitch too)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clearButton), [this] (int r) {
            if (r == 1)
                host.model->clearEdits();
            else if (r == 2)
            {
                host.model->clearAll();
                selected.clear();
            }
            if (r != 0)
                changed();
        });
    };
    setWantsKeyboardFocus (true);
    setTitle ("Pitch Editing Studio");
}

void StudioView::setTool (Tool t)
{
    tool = t;
    setMouseCursor (t == Tool::Draw ? juce::MouseCursor::CrosshairCursor : t == Tool::Split ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
}

void StudioView::resized()
{
    auto r = getLocalBounds().removeFromTop ((int) kToolbar).reduced (4, 3);
    auto place = [&r] (juce::Component& c, int w) {
        c.setBounds (r.removeFromLeft (w));
        r.removeFromLeft (3);
    };
    place (captureButton, 70);
    place (editsButton, 68);
    place (followButton, 58);
    r.removeFromLeft (6);
    place (selectTool, 54);
    place (drawTool, 46);
    place (splitTool, 46);
    r.removeFromLeft (6);
    place (readButton, 80);
    place (quantizeButton, 72);
    place (resetButton, 52);
    place (undoButton, 46);
    place (redoButton, 46);
    place (clearButton, 52);
    const double width = std::max (100.0, (double) canvas().getWidth());
    secondsPerPixel = std::clamp (secondsPerPixel, 0.5 / width, 600.0 / width);
}

juce::Rectangle<float> StudioView::canvas() const
{
    return getLocalBounds().toFloat().withTrimmedTop (kToolbar).withTrimmedLeft (kPiano).withTrimmedBottom (kRuler).reduced (0.0f, 1.0f);
}

float StudioView::xOf (double t) const { return canvas().getX() + (float) ((t - t0) / secondsPerPixel); }
double StudioView::tOf (float x) const { return t0 + (x - canvas().getX()) * secondsPerPixel; }
float StudioView::yOf (double cents) const { return canvas().getCentreY() - (float) ((cents - centreCents) / centsPerPixel); }
double StudioView::cOf (float y) const { return centreCents + (canvas().getCentreY() - y) * centsPerPixel; }

void StudioView::refresh()
{
    const bool armed = host.captureArmed && host.captureArmed();
    if (captureButton.getToggleState() != armed)
        captureButton.setToggleState (armed, juce::dontSendNotification);
    const bool reading = host.readingTake && host.readingTake();
    readButton.setButtonText (reading ? "READING..." : "READ TAKE");
    readButton.setEnabled (! reading && ! host.model->notes().empty() && (! host.canReadTake || host.canReadTake()));
    const bool edits = ! host.editsEnabled || host.editsEnabled();
    if (editsButton.getToggleState() != edits)
        editsButton.setToggleState (edits, juce::dontSendNotification);
    undoButton.setEnabled (host.model->canUndo());
    redoButton.setEnabled (host.model->canRedo());

    const bool playing = host.hostPlaying && host.hostPlaying();
    const double playhead = host.hostSeconds ? host.hostSeconds() : 0.0;
    if (follow && playing && ! movingNotes && ! drawing)
    {
        const double span = canvas().getWidth() * secondsPerPixel;
        if (playhead < t0 || playhead > t0 + 0.85 * span)
            t0 = std::max (0.0, playhead - 0.15 * span);
    }
    // While capturing, centre the pitch range on the newest voiced pitch once it leaves the view.
    if (armed && playing && ! host.model->grid().empty())
    {
        const auto& g = host.model->grid();
        const auto idx = (std::size_t) std::clamp ((long long) std::llround (playhead / tune::StudioModel::kGridSeconds) - 20, 0LL, (long long) g.size() - 1);
        const auto& c = g[idx];
        if (c.valid && c.voiced && (c.cents > cOf (canvas().getY() + 20.0f) || c.cents < cOf (canvas().getBottom() - 20.0f)))
            centreCents = c.cents;
    }
    if (host.model->revision() != paintedRevision && autoPitch)
        fitPitch();
    if (host.model->revision() != keysRevision && ! (armed && playing)) // not while notes are still arriving
    {
        keysRevision = host.model->revision();
        keys = host.model->keyTimeline (8.0, 1.0, host.snap ? host.snap().referenceOffset : 0.0);
    }
    if (host.model->revision() != paintedRevision || std::abs (playhead - paintedPlayhead) > 1.0e-4)
    {
        paintedRevision = host.model->revision();
        paintedPlayhead = playhead;
        repaint();
    }
}

void StudioView::fitPitch()
{
    const auto& notes = host.model->notes();
    if (notes.empty())
        return;
    double lo = 1.0e9, hi = -1.0e9;
    for (const auto& n : notes)
    {
        lo = std::min ({ lo, n.originalCents, n.edited ? n.targetCents : n.originalCents });
        hi = std::max ({ hi, n.originalCents, n.edited ? n.targetCents : n.originalCents });
    }
    lo -= 350.0;
    hi += 350.0;
    centreCents = 0.5 * (lo + hi);
    centsPerPixel = std::clamp ((hi - lo) / std::max (60.0f, canvas().getHeight()), 3.0, 30.0);
}

void StudioView::changed()
{
    if (host.edited)
        host.edited();
    std::erase_if (selected, [this] (std::int32_t id) { return host.model->find (id) == nullptr; });
    if (onSelectionChanged)
        onSelectionChanged();
    repaint();
}

void StudioView::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    auto area = canvas();
    g.setColour (colours::background);
    g.fillRect (area);
    paintGrid (g, area);
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (area.toNearestInt());
        paintPitch (g, area);
        paintNotes (g, area);
        if (! stroke.empty())
        {
            juce::Path p;
            p.startNewSubPath (xOf (stroke.front().time), yOf (stroke.front().cents));
            for (const auto& pt : stroke)
                p.lineTo (xOf (pt.time), yOf (pt.cents));
            g.setColour (erasing ? colours::warning : colours::targetNote);
            g.strokePath (p, juce::PathStrokeType (2.0f));
        }
        if (rubberBand)
        {
            g.setColour (colours::accent.withAlpha (0.15f));
            g.fillRect (band);
            g.setColour (colours::accent.withAlpha (0.7f));
            g.drawRect (band, 1.0f);
        }
        // key-change timeline (detected keys of the captured notes)
        g.setFont (font (10.0f, true));
        for (const auto& k : keys)
        {
            const float x0 = std::max (area.getX(), xOf (k.start)), x1 = std::min (area.getRight(), xOf (k.end));
            if (x1 <= x0)
                continue;
            const juce::Rectangle<float> strip (x0, area.getY(), x1 - x0, 13.0f);
            g.setColour (colours::confidence.withAlpha (0.18f));
            g.fillRect (strip.reduced (1.0f, 0.0f));
            g.setColour (colours::confidence);
            g.drawText (juce::String (tune::kNoteNames[(std::size_t) k.root]) + (k.minor ? " minor" : " major"), strip.reduced (4.0f, 0.0f).toNearestInt(),
                        juce::Justification::centredLeft);
        }
        const double playhead = host.hostSeconds ? host.hostSeconds() : 0.0;
        const float px = xOf (playhead);
        if (px >= area.getX() && px <= area.getRight())
        {
            g.setColour (colours::textPrimary.withAlpha (0.85f));
            g.drawLine (px, area.getY(), px, area.getBottom(), 1.2f);
        }
    }
    if (host.model->grid().empty())
    {
        g.setColour (colours::textSecondary);
        g.setFont (font (14.0f, true));
        g.drawFittedText ("Press CAPTURE and play the host: the pitch of the track is recorded on its timeline.\n"
                          "Then edit notes (drag targets, quantise, vibrato, drift, transitions) or draw curves.",
                          area.reduced (20.0f).toNearestInt(), juce::Justification::centred, 3);
    }
}

void StudioView::paintGrid (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto snap = host.snap ? host.snap() : tune::StudioModel::Snap {};
    const double cTop = cOf (area.getY()), cBottom = cOf (area.getBottom());
    const int nLo = (int) std::floor ((cBottom - snap.referenceOffset) / 100.0) - 1;
    const int nHi = (int) std::ceil ((cTop - snap.referenceOffset) / 100.0) + 1;
    const float rowH = (float) (100.0 / centsPerPixel);
    g.setFont (font (10.0f));
    for (int n = nLo; n <= nHi; ++n)
    {
        const double c = snap.referenceOffset + 100.0 * n;
        const float y = yOf (c);
        const int pc = ((n % 12) + 12) % 12;
        const bool inScale = ((snap.mask >> pc) & 1u) != 0;
        if (inScale)
        {
            g.setColour (colours::panelRaised.withAlpha (0.55f));
            g.fillRect (area.getX(), y - 0.5f * rowH, area.getWidth(), rowH);
        }
        g.setColour (pc == 0 ? colours::panelEdge.brighter (0.4f) : colours::panelEdge.withAlpha (0.5f));
        g.drawHorizontalLine ((int) std::lround (y + 0.5f * rowH), area.getX(), area.getRight());
        // piano strip
        const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        juce::Rectangle<float> key (0.0f, y - 0.5f * rowH, kPiano - 2.0f, rowH);
        key = key.getIntersection ({ 0.0f, area.getY(), kPiano, area.getHeight() });
        g.setColour (black ? colours::panelEdge : colours::metalLight.withAlpha (inScale ? 0.9f : 0.55f));
        g.fillRect (key.reduced (0.0f, 0.5f));
        if (pc == 0 && rowH >= 6.0f)
        {
            g.setColour (colours::background);
            g.drawText (noteName (c, snap.referenceOffset), key.toNearestInt(), juce::Justification::centredRight);
        }
    }
    // time grid and ruler
    const double span = area.getWidth() * secondsPerPixel;
    double step = 0.1;
    for (double s : { 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 30.0, 60.0 })
        if (span / s <= 14.0)
        {
            step = s;
            break;
        }
    g.setFont (font (10.0f));
    for (double t = std::ceil (t0 / step) * step; t <= t0 + span; t += step)
    {
        const float x = xOf (t);
        g.setColour (colours::panelEdge.withAlpha (0.6f));
        g.drawVerticalLine ((int) std::lround (x), area.getY(), area.getBottom());
        g.setColour (colours::textMuted);
        const int mins = (int) (t / 60.0);
        const double secs = t - 60.0 * mins;
        g.drawText (mins > 0 ? juce::String (mins) + ":" + juce::String (secs, step < 1.0 ? 1 : 0).paddedLeft ('0', step < 1.0 ? 4 : 2)
                             : juce::String (secs, step < 1.0 ? 2 : 0) + " s",
                    juce::Rectangle<float> (x + 3.0f, area.getBottom() + 1.0f, 60.0f, kRuler - 2.0f).toNearestInt(), juce::Justification::centredLeft);
    }
}

void StudioView::paintPitch (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto& grid = host.model->grid();
    if (grid.empty())
        return;
    const double dt = tune::StudioModel::kGridSeconds;
    const auto first = (std::size_t) std::clamp ((long long) std::floor (t0 / dt), 0LL, (long long) grid.size());
    const auto last = (std::size_t) std::clamp ((long long) std::ceil ((t0 + area.getWidth() * secondsPerPixel) / dt) + 1, 0LL, (long long) grid.size());
    const auto stride = (std::size_t) std::max (1.0, std::floor (0.75 * secondsPerPixel / dt)); // ~1 point per pixel
    const bool edits = ! host.editsEnabled || host.editsEnabled();

    juce::Path in, out;
    bool inOpen = false, outOpen = false;
    const tune::StudioNoteModel* note = nullptr;
    for (std::size_t i = first; i < last; i += stride)
    {
        const auto& c = grid[i];
        const double t = (double) i * dt;
        const bool ok = c.valid && c.voiced && c.confidence >= 0.4f;
        if (! ok)
        {
            inOpen = outOpen = false;
            continue;
        }
        const float x = xOf (t);
        const float y = yOf (c.cents);
        if (! inOpen)
            in.startNewSubPath (x, y);
        else
            in.lineTo (x, y);
        inOpen = true;
        if (note == nullptr || t < note->start || t >= note->end)
            note = host.model->noteAt (t);
        if (edits && note != nullptr && note->edited)
        {
            const float yo = yOf (preview (*note, c.cents));
            if (! outOpen)
                out.startNewSubPath (x, yo);
            else
                out.lineTo (x, yo);
            outOpen = true;
        }
        else
        {
            outOpen = false;
        }
    }
    g.setColour (colours::inputPitch.withAlpha (0.8f));
    g.strokePath (in, juce::PathStrokeType (1.3f));
    g.setColour (colours::outputPitch);
    g.strokePath (out, juce::PathStrokeType (1.8f));

    // drawn curves
    g.setColour (edits ? colours::targetNote : colours::targetNote.withAlpha (0.35f));
    for (const auto& s : host.model->strokes())
    {
        if (s.points.empty() || s.points.back().time < t0 || s.points.front().time > t0 + area.getWidth() * secondsPerPixel)
            continue;
        juce::Path p;
        p.startNewSubPath (xOf (s.points.front().time), yOf (s.points.front().cents));
        for (const auto& pt : s.points)
            p.lineTo (xOf (pt.time), yOf (pt.cents));
        g.strokePath (p, juce::PathStrokeType (2.2f));
    }
}

void StudioView::paintNotes (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto snap = host.snap ? host.snap() : tune::StudioModel::Snap {};
    const bool edits = ! host.editsEnabled || host.editsEnabled();
    const float rowH = std::max (3.0f, (float) (80.0 / centsPerPixel));
    g.setFont (font (10.0f, true));
    for (const auto& n : host.model->notes())
    {
        const float x0 = xOf (n.start), x1 = xOf (n.end);
        if (x1 < area.getX() || x0 > area.getRight())
            continue;
        const bool sel = selected.count (n.id) > 0;
        const juce::Rectangle<float> orig (x0, yOf (n.originalCents) - 0.5f * rowH, std::max (2.0f, x1 - x0), rowH);
        g.setColour (colours::inputPitch.withAlpha (n.edited ? 0.10f : 0.18f));
        g.fillRoundedRectangle (orig, 3.0f);
        g.setColour (colours::inputPitch.withAlpha (0.55f));
        g.drawRoundedRectangle (orig, 3.0f, 1.0f);
        if (n.edited)
        {
            const juce::Colour c = n.bypass ? colours::warning : colours::targetNote;
            const juce::Rectangle<float> tgt (x0, yOf (n.targetCents) - 0.5f * rowH, std::max (2.0f, x1 - x0), rowH);
            if (std::abs (n.targetCents - n.originalCents) > 20.0 && ! n.bypass)
            {
                g.setColour (c.withAlpha (0.5f));
                g.drawArrow ({ orig.getCentreX(), orig.getCentreY(), tgt.getCentreX(), tgt.getCentreY() }, 1.0f, 5.0f, 5.0f);
            }
            g.setColour (c.withAlpha (edits ? 0.75f : 0.25f));
            g.fillRoundedRectangle (n.bypass ? orig : tgt, 3.0f);
            if (tgt.getWidth() > 34.0f && rowH >= 8.0f)
            {
                g.setColour (colours::background);
                g.drawText (n.bypass ? "BYP" : noteName (n.targetCents, snap.referenceOffset), (n.bypass ? orig : tgt).toNearestInt(), juce::Justification::centred);
            }
        }
        else if (n.meant >= 0)
        {
            // Only read: the engine corrects it as it corrects everything, to this note. The ones it is unsure of ask to be looked at.
            const juce::Colour c = n.sure < kSure ? colours::confidence : colours::accent;
            const juce::Rectangle<float> tgt (x0, yOf (n.targetCents) - 0.5f * rowH, std::max (2.0f, x1 - x0), rowH);
            if (std::abs (n.targetCents - n.originalCents) > 60.0)
            {
                g.setColour (c.withAlpha (0.5f));
                g.drawArrow ({ orig.getCentreX(), orig.getCentreY(), tgt.getCentreX(), tgt.getCentreY() }, 1.0f, 5.0f, 5.0f);
            }
            g.setColour (c.withAlpha (edits ? 0.35f : 0.12f));
            g.fillRoundedRectangle (tgt, 3.0f);
            g.setColour (c.withAlpha (edits ? 0.9f : 0.3f));
            g.drawRoundedRectangle (tgt, 3.0f, 1.0f);
            if (tgt.getWidth() > 34.0f && rowH >= 8.0f)
                g.drawText (noteName (n.targetCents, snap.referenceOffset), tgt.toNearestInt(), juce::Justification::centred);
        }
        if (sel)
        {
            g.setColour (colours::textPrimary);
            g.drawRoundedRectangle (((n.edited && ! n.bypass) || (! n.edited && n.meant >= 0) ? juce::Rectangle<float> (x0, yOf (n.targetCents) - 0.5f * rowH, std::max (2.0f, x1 - x0), rowH) : orig).expanded (1.0f), 3.0f, 1.6f);
        }
    }
}

// Interaction ---------------------------------------------------------------------------------------

const tune::StudioNoteModel* StudioView::hit (juce::Point<float> p) const
{
    const double t = tOf (p.x), c = cOf (p.y);
    const auto* n = host.model->noteAt (t);
    if (n == nullptr)
        return nullptr;
    const double tolerance = std::max (60.0, 6.0 * centsPerPixel);
    const bool onOriginal = std::abs (c - n->originalCents) < tolerance;
    const bool onTarget = (n->edited || n->meant >= 0) && std::abs (c - n->targetCents) < tolerance;
    return (onOriginal || onTarget) ? n : nullptr;
}

void StudioView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto p = e.position;
    if (! canvas().contains (p))
        return;
    const auto* n = hit (p);
    if (e.mods.isPopupMenu())
    {
        if (n != nullptr && selected.count (n->id) == 0)
        {
            selected = { n->id };
            if (onSelectionChanged)
                onSelectionChanged();
        }
        showMenu (n, tOf (p.x));
        return;
    }
    if (tool == Tool::Draw)
    {
        drawing = true;
        erasing = e.mods.isAltDown();
        stroke = { { tOf (p.x), (float) cOf (p.y), 0 } };
        return;
    }
    if (tool == Tool::Split)
    {
        if (n != nullptr && host.model->split (n->id, tOf (p.x), host.snap()) > 0)
            changed();
        return;
    }
    if (n != nullptr)
    {
        if (e.mods.isShiftDown())
        {
            if (! selected.erase (n->id))
                selected.insert (n->id);
        }
        else if (selected.count (n->id) == 0)
        {
            selected = { n->id };
        }
        movingNotes = true;
        moved = false;
        dragStartCents = cOf (p.y);
        dragOrigins.clear();
        for (const auto id : selected)
            if (const auto* s = host.model->find (id))
                dragOrigins.emplace_back (id, s->edited ? s->targetCents : s->targetCents);
    }
    else
    {
        if (! e.mods.isShiftDown())
            selected.clear();
        rubberBand = true;
        bandStart = p;
        band = { p, p };
    }
    if (onSelectionChanged)
        onSelectionChanged();
    repaint();
}

void StudioView::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = e.position;
    if (drawing)
    {
        stroke.push_back ({ tOf (p.x), (float) cOf (p.y), 0 });
        repaint();
        return;
    }
    if (movingNotes && ! dragOrigins.empty())
    {
        const auto snap = host.snap();
        double delta = cOf (p.y) - dragStartCents;
        if (std::abs (delta) < 8.0 && ! moved)
            return; // small jitter of a click is not a move
        std::vector<std::pair<std::int32_t, double>> targets;
        for (const auto& [id, origin] : dragOrigins)
        {
            double t = origin + delta;
            if (! e.mods.isAltDown()) // semitone grid of the reference
                t = snap.referenceOffset + 100.0 * std::round ((t - snap.referenceOffset) / 100.0);
            targets.emplace_back (id, t);
        }
        host.model->setTargets (targets, ! moved);
        moved = true;
        changed();
        return;
    }
    if (rubberBand)
    {
        band = juce::Rectangle<float> (bandStart, p);
        const double ta = tOf (band.getX()), tb = tOf (band.getRight());
        const double ca = cOf (band.getBottom()), cb = cOf (band.getY());
        if (! e.mods.isShiftDown())
            selected.clear();
        for (const auto& n : host.model->notes())
        {
            const double c = n.edited ? n.targetCents : n.originalCents;
            if (n.end > ta && n.start < tb && c >= ca - 50.0 && c <= cb + 50.0)
                selected.insert (n.id);
        }
        if (onSelectionChanged)
            onSelectionChanged();
        repaint();
    }
}

void StudioView::mouseUp (const juce::MouseEvent&)
{
    if (drawing)
    {
        if (stroke.size() >= 2)
        {
            double a = stroke.front().time, b = a;
            for (const auto& pt : stroke)
            {
                a = std::min (a, pt.time);
                b = std::max (b, pt.time);
            }
            if (erasing)
                host.model->eraseCurves (a, b);
            else
                host.model->addStroke (stroke);
            changed();
        }
        stroke.clear();
        drawing = erasing = false;
    }
    movingNotes = moved = false;
    rubberBand = false;
    repaint();
}

void StudioView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (tool != Tool::Select)
        return;
    if (const auto* n = hit (e.position))
    {
        host.model->resetNotes ({ n->id }, host.snap());
        changed();
    }
}

void StudioView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float dy = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        const double at = tOf (e.position.x);
        const double width = std::max (100.0, (double) canvas().getWidth());
        secondsPerPixel = std::clamp (secondsPerPixel * std::pow (1.25, -dy * 4.0), 0.5 / width, 600.0 / width);
        t0 = std::max (0.0, at - (e.position.x - canvas().getX()) * secondsPerPixel);
    }
    else if (e.mods.isAltDown())
    {
        autoPitch = false;
        const double at = cOf (e.position.y);
        centsPerPixel = std::clamp (centsPerPixel * std::pow (1.25, -dy * 4.0), 2.0, 40.0);
        centreCents = at - (canvas().getCentreY() - e.position.y) * centsPerPixel;
    }
    else if (e.mods.isShiftDown())
    {
        autoPitch = false;
        centreCents += dy * 60.0 * centsPerPixel;
    }
    else
    {
        follow = false;
        followButton.setToggleState (false, juce::dontSendNotification);
        t0 = std::max (0.0, t0 - dy * 0.2 * canvas().getWidth() * secondsPerPixel);
    }
    centreCents = std::clamp (centreCents, 1200.0, 10800.0);
    repaint();
}

bool StudioView::keyPressed (const juce::KeyPress& k)
{
    const auto mods = k.getModifiers();
    if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0))
    {
        selectAll();
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::deleteKey || k.getKeyCode() == juce::KeyPress::backspaceKey)
    {
        resetSelection();
        return true;
    }
    if (k.getKeyCode() == juce::KeyPress::upKey || k.getKeyCode() == juce::KeyPress::downKey)
    {
        nudgeSelection ((k.getKeyCode() == juce::KeyPress::upKey ? 1.0 : -1.0) * (mods.isShiftDown() ? 10.0 : 100.0));
        return true;
    }
    if (! mods.isAnyModifierKeyDown())
    {
        const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
        if (c == 'q')
        {
            quantizeSelection (1.0f, 0.0f);
            return true;
        }
        if (c == 'b')
        {
            toggleBypass();
            return true;
        }
        if (c == 'r')
        {
            readTake();
            return true;
        }
    }
    return false;
}

void StudioView::readTake()
{
    if (readButton.isEnabled() && host.readTake)
        host.readTake();
}

void StudioView::showMenu (const tune::StudioNoteModel* note, double t)
{
    juce::PopupMenu m;
    const bool any = ! selected.empty();
    m.addItem (1, "Quantize to scale (100 %)", any);
    m.addItem (2, "Quantize gently (50 %, 80 ms)", any);
    m.addItem (3, "Reset to the real-time engine", any);
    m.addItem (4, "Bypass / un-bypass correction", any);
    m.addSeparator();
    m.addItem (5, "Split here", note != nullptr);
    m.addItem (6, "Merge selected notes", selected.size() >= 2);
    m.addItem (7, "Remove from the Studio", any);
    juce::PopupMenu vib, tr, drift, onset;
    vib.addItem (20, "Remove (0 %)");
    vib.addItem (21, "Reduce (50 %)");
    vib.addItem (22, "Natural (100 %)");
    vib.addItem (23, "Deepen (150 %)");
    tr.addItem (30, "Instant");
    tr.addItem (31, "Fast (20 ms)");
    tr.addItem (32, "Medium (60 ms)");
    tr.addItem (33, "Slow (150 ms)");
    tr.addItem (34, "Global retune");
    drift.addItem (40, "Off");
    drift.addItem (41, "50 %");
    drift.addItem (42, "100 % (flat note centre)");
    onset.addItem (50, "Keep the singer's onset");
    onset.addItem (51, "Correct the onset");
    onset.addItem (52, "Global behaviour");
    m.addSubMenu ("Vibrato", vib, any);
    m.addSubMenu ("Transition into the note", tr, any);
    m.addSubMenu ("Drift correction", drift, any);
    m.addSubMenu ("Onset (transient)", onset, any);
    const std::int32_t noteId = note != nullptr ? note->id : -1;
    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [this, noteId, t] (int r) {
        const auto ids = selection();
        using P = tune::StudioModel::Param;
        switch (r)
        {
            case 1: quantizeSelection (1.0f, 0.0f); return;
            case 2: quantizeSelection (0.5f, 80.0f); return;
            case 3: resetSelection(); return;
            case 4: toggleBypass(); return;
            case 5: if (noteId >= 0) host.model->split (noteId, t, host.snap()); break;
            case 6: host.model->merge (ids, host.snap()); break;
            case 7: host.model->removeNotes (ids); break;
            case 20: case 21: case 22: case 23: host.model->setParam (ids, P::Vibrato, 0.5f * (float) (r - 20)); break;
            case 30: host.model->setParam (ids, P::TransitionMs, 0.0f); break;
            case 31: host.model->setParam (ids, P::TransitionMs, 20.0f); break;
            case 32: host.model->setParam (ids, P::TransitionMs, 60.0f); break;
            case 33: host.model->setParam (ids, P::TransitionMs, 150.0f); break;
            case 34: host.model->setParam (ids, P::TransitionMs, -1.0f); break;
            case 40: case 41: case 42: host.model->setParam (ids, P::Drift, 0.5f * (float) (r - 40)); break;
            case 50: host.model->setParam (ids, P::OnsetKeep, 1.0f); break;
            case 51: host.model->setParam (ids, P::OnsetKeep, 0.0f); break;
            case 52: host.model->setParam (ids, P::OnsetKeep, -1.0f); break;
            default: return;
        }
        changed();
    });
}

void StudioView::quantizeSelection (float strength, float transitionMs)
{
    if (selected.empty())
        return;
    host.model->quantize (selection(), host.snap(), strength, transitionMs);
    changed();
}

void StudioView::resetSelection()
{
    if (selected.empty())
        return;
    host.model->resetNotes (selection(), host.snap());
    changed();
}

void StudioView::toggleBypass()
{
    if (selected.empty())
        return;
    const auto* first = host.model->find (*selected.begin());
    const bool on = first != nullptr && ! (first->edited && first->bypass);
    host.model->setParam (selection(), tune::StudioModel::Param::Bypass, on ? 1.0f : 0.0f);
    changed();
}

void StudioView::nudgeSelection (double cents)
{
    std::vector<std::pair<std::int32_t, double>> targets;
    for (const auto id : selected)
        if (const auto* n = host.model->find (id))
            targets.emplace_back (id, n->targetCents + cents);
    host.model->setTargets (targets, true);
    changed();
}

void StudioView::selectAll()
{
    selected.clear();
    for (const auto& n : host.model->notes())
        selected.insert (n.id);
    if (onSelectionChanged)
        onSelectionChanged();
    repaint();
}

bool StudioView::undo()
{
    if (! host.model->undo())
        return false;
    changed();
    return true;
}

bool StudioView::redo()
{
    if (! host.model->redo())
        return false;
    changed();
    return true;
}

} // namespace zygote::ui
