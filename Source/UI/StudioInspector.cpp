#include "UI/StudioInspector.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote::ui
{
namespace
{
    juce::String noteName (double cents, double referenceOffset)
    {
        const int n = (int) std::lround ((cents - referenceOffset) / 100.0);
        return juce::String (tune::kNoteNames[(std::size_t) (((n % 12) + 12) % 12)]) + juce::String (n / 12 - 1);
    }

    void styleSlider (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
        s.setColour (juce::Slider::trackColourId, colours::targetNote.withAlpha (0.7f));
        s.setColour (juce::Slider::textBoxTextColourId, colours::textPrimary);
        s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    }
} // namespace

StudioInspector::StudioInspector (StudioHost h, StudioView& v) : host (std::move (h)), view (v)
{
    using P = tune::StudioModel::Param;
    const std::array<const char*, 5> names { "Strength", "Drift corr.", "Vibrato", "Transition", "Onset keep" };
    const std::array<P, 5> params { P::Strength, P::Drift, P::Vibrato, P::TransitionMs, P::OnsetKeep };
    const std::array<const char*, 5> tips {
        "Amount of correction towards the note's target (selective quantisation: 100 % = exactly on the note)",
        "Drift correction: flattens the slow wandering of the note centre while keeping vibrato",
        "Natural vibrato of this note: 100 % keeps it, 0 % removes it, 150 % deepens it, negative inverts it",
        "Time to move into the note (retune time for this note). Leftmost = Global (the main Retune knob)",
        "How much of the singer's onset (scoop, fall-in) is kept: 100 % keeps it, 0 % corrects it at once. Leftmost = Global"
    };
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        auto& r = rows[i];
        r.param = params[i];
        r.label.setText (names[i], juce::dontSendNotification);
        r.label.setFont (font (11.0f, true));
        r.label.setColour (juce::Label::textColourId, colours::textSecondary);
        styleSlider (r.slider);
        r.slider.setTooltip (tips[i]);
        addAndMakeVisible (r.label);
        addAndMakeVisible (r.slider);
    }
    rows[0].slider.setRange (0.0, 100.0, 1.0);
    rows[0].slider.setTextValueSuffix (" %");
    rows[1].slider.setRange (0.0, 100.0, 1.0);
    rows[1].slider.setTextValueSuffix (" %");
    rows[2].slider.setRange (-100.0, 200.0, 1.0);
    rows[2].slider.setTextValueSuffix (" %");
    rows[3].slider.setRange (-10.0, 500.0, 1.0);
    rows[3].slider.textFromValueFunction = [] (double v) { return v < 0.0 ? juce::String ("Global") : juce::String ((int) v) + " ms"; };
    rows[3].slider.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("g") ? -10.0 : t.getDoubleValue(); };
    rows[4].slider.setRange (-10.0, 100.0, 1.0);
    rows[4].slider.textFromValueFunction = [] (double v) { return v < 0.0 ? juce::String ("Global") : juce::String ((int) v) + " %"; };
    rows[4].slider.valueFromTextFunction = [] (const juce::String& t) { return t.trim().startsWithIgnoreCase ("g") ? -10.0 : t.getDoubleValue(); };
    for (auto& r : rows)
    {
        auto* row = &r;
        r.slider.onDragEnd = [this, row] { apply (*row); };
        r.slider.onValueChange = [this, row] {
            if (! row->slider.isMouseButtonDown())
                apply (*row);
        };
    }

    bypass.setTooltip ("No correction for the selected notes (B)");
    bypass.onClick = [this] {
        if (updating || ids().empty())
            return;
        host.model->setParam (ids(), tune::StudioModel::Param::Bypass, bypass.getToggleState() ? 1.0f : 0.0f);
        host.edited();
        view.repaint();
    };
    addAndMakeVisible (bypass);

    qLabel.setText ("Quantize amount / speed", juce::dontSendNotification);
    qLabel.setFont (font (11.0f, true));
    qLabel.setColour (juce::Label::textColourId, colours::textSecondary);
    addAndMakeVisible (qLabel);
    for (auto* s : { &qAmount, &qSpeed })
    {
        styleSlider (*s);
        addAndMakeVisible (*s);
    }
    qAmount.setRange (0.0, 100.0, 1.0);
    qAmount.setValue (100.0, juce::dontSendNotification);
    qAmount.setTextValueSuffix (" %");
    qAmount.setTooltip ("Strength given to the quantised notes");
    qSpeed.setRange (0.0, 300.0, 1.0);
    qSpeed.setValue (0.0, juce::dontSendNotification);
    qSpeed.setTextValueSuffix (" ms");
    qSpeed.setTooltip ("Transition time given to the quantised notes (0 = instant)");

    quantize.setTooltip ("Selected notes to the nearest scale note with the amount and speed above (Q)");
    reset.setTooltip ("Selected notes back to the real-time engine (Delete)");
    split.setTooltip ("Split the note under the host playhead");
    merge.setTooltip ("Merge the selected notes into one");
    quantize.onClick = [this] { view.quantizeSelection ((float) qAmount.getValue() / 100.0f, (float) qSpeed.getValue()); };
    reset.onClick = [this] { view.resetSelection(); };
    split.onClick = [this] {
        const double t = host.hostSeconds ? host.hostSeconds() : 0.0;
        if (const auto* n = host.model->noteAt (t); n != nullptr && host.model->split (n->id, t, host.snap()) > 0)
        {
            host.edited();
            view.repaint();
        }
    };
    merge.onClick = [this] {
        if (host.model->merge (ids(), host.snap()))
        {
            host.edited();
            view.repaint();
        }
    };
    for (auto* b : { &quantize, &reset, &split, &merge })
        addAndMakeVisible (b);
    update();
}

void StudioInspector::apply (Row& row)
{
    if (updating || ids().empty())
        return;
    float v = (float) row.slider.getValue();
    switch (row.param)
    {
        case tune::StudioModel::Param::Strength:
        case tune::StudioModel::Param::Drift:
        case tune::StudioModel::Param::Vibrato: v /= 100.0f; break;
        case tune::StudioModel::Param::OnsetKeep: v = v < 0.0f ? -1.0f : v / 100.0f; break;
        case tune::StudioModel::Param::TransitionMs: v = v < 0.0f ? -1.0f : v; break;
        case tune::StudioModel::Param::Bypass: break;
    }
    host.model->setParam (ids(), row.param, v);
    host.edited();
    view.repaint();
    repaint();
}

void StudioInspector::update()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    const auto sel = ids();
    const tune::StudioNoteModel* first = sel.empty() ? nullptr : host.model->find (sel.front());
    const bool any = first != nullptr;
    for (auto& r : rows)
        r.slider.setEnabled (any);
    bypass.setEnabled (any);
    quantize.setEnabled (any);
    reset.setEnabled (any);
    merge.setEnabled (sel.size() >= 2);
    if (any)
    {
        rows[0].slider.setValue (first->strength * 100.0, juce::dontSendNotification);
        rows[1].slider.setValue (first->drift * 100.0, juce::dontSendNotification);
        rows[2].slider.setValue (first->vibrato * 100.0, juce::dontSendNotification);
        rows[3].slider.setValue (first->transitionMs < 0.0f ? -10.0 : first->transitionMs, juce::dontSendNotification);
        rows[4].slider.setValue (first->onsetKeep < 0.0f ? -10.0 : first->onsetKeep * 100.0, juce::dontSendNotification);
        bypass.setToggleState (first->edited && first->bypass, juce::dontSendNotification);
    }
    repaint();
}

void StudioInspector::resized()
{
    auto r = getLocalBounds().reduced (10, 6);
    r.removeFromTop (76); // status text
    for (auto& row : rows)
    {
        auto line = r.removeFromTop (28);
        row.label.setBounds (line.removeFromLeft (78));
        row.slider.setBounds (line);
    }
    bypass.setBounds (r.removeFromTop (22));
    r.removeFromTop (4);
    qLabel.setBounds (r.removeFromTop (14));
    auto q = r.removeFromTop (28);
    qAmount.setBounds (q.removeFromLeft (q.getWidth() / 2).reduced (0, 0));
    qSpeed.setBounds (q);
    r.removeFromTop (4);
    auto b1 = r.removeFromTop (22);
    quantize.setBounds (b1.removeFromLeft (b1.getWidth() / 2 - 2));
    b1.removeFromLeft (4);
    reset.setBounds (b1);
    r.removeFromTop (4);
    auto b2 = r.removeFromTop (22);
    split.setBounds (b2.removeFromLeft (b2.getWidth() * 3 / 5 - 2));
    b2.removeFromLeft (4);
    merge.setBounds (b2);
}

void StudioInspector::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    auto r = getLocalBounds().reduced (10, 6);
    const auto& m = *host.model;
    const auto snap = host.snap ? host.snap() : tune::StudioModel::Snap {};
    g.setColour (colours::textPrimary);
    g.setFont (font (15.0f, true));
    g.drawText ("PITCH EDITING STUDIO", r.removeFromTop (20), juce::Justification::centredLeft);
    g.setFont (font (11.5f));
    g.setColour (colours::textSecondary);
    const bool armed = host.captureArmed && host.captureArmed();
    const bool playing = host.hostPlaying && host.hostPlaying();
    juce::String status = armed ? (playing ? "Capturing..." : "Capture armed: start the host") : "Capture off";
    g.setColour (armed ? colours::warning : colours::textSecondary);
    g.drawText (status, r.removeFromTop (16), juce::Justification::centredLeft);
    g.setColour (colours::textSecondary);
    g.drawText (juce::String (m.capturedSeconds(), 1) + " s captured, " + juce::String ((int) m.notes().size()) + " notes, "
                    + (m.readCount() > 0 ? juce::String (m.readCount()) + " read, " : juce::String()) + juce::String (m.editedCount()) + " edited, " + juce::String ((int) m.strokes().size()) + " curves",
                r.removeFromTop (16), juce::Justification::centredLeft);
    const auto sel = ids();
    juce::String line = "No note selected";
    if (sel.size() == 1)
    {
        if (const auto* n = m.find (sel.front()))
        {
            const double dev = n->originalCents - snap.referenceOffset - 100.0 * std::round ((n->originalCents - snap.referenceOffset) / 100.0);
            line = "Sung " + noteName (n->originalCents, snap.referenceOffset) + " (" + (dev >= 0 ? "+" : "") + juce::String ((int) std::lround (dev))
                   + " ct)  ->  " + noteName (n->targetCents, snap.referenceOffset) + (n->edited ? juce::String() : n->meant >= 0 ? "  [read, " + juce::String (juce::roundToInt (100.0f * n->sure)) + " % sure]" : juce::String ("  [auto]")) + ",  "
                   + juce::String ((n->end - n->start) * 1000.0, 0) + " ms";
        }
    }
    else if (sel.size() > 1)
    {
        line = juce::String ((int) sel.size()) + " notes selected";
    }
    g.setColour (colours::textPrimary);
    g.drawText (line, r.removeFromTop (18), juce::Justification::centredLeft);
}

} // namespace zygote::ui
