#include "UI/Controls.h"

namespace zygote::ui
{
Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& name,
            juce::Colour accent, const juce::String& tooltip)
{
    label.setText (name.toUpperCase(), juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (label);

    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setTooltip (tooltip);
    slider.setTitle (name);
    slider.setDescription (tooltip);
    slider.setWantsKeyboardFocus (true);
    slider.setMouseDragSensitivity (220);
    slider.setVelocityModeParameters (0.8, 1, 0.05, true, juce::ModifierKeys::shiftModifier);
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterId, slider);
    if (auto* p = state.getParameter (parameterId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::setCaption (const juce::String& text)
{
    if (! caption.isVisible())
    {
        caption.setJustificationType (juce::Justification::centredTop);
        caption.setColour (juce::Label::textColourId, colours::textMuted);
        caption.setInterceptsMouseClicks (false, false);
        caption.setMinimumHorizontalScale (0.9f);
        addAndMakeVisible (caption);
    }
    caption.setText (text, juce::dontSendNotification);
    caption.setVisible (text.isNotEmpty());
    resized();
}

void Knob::resized()
{
    auto r = getLocalBounds();
    if (caption.isVisible())
        caption.setBounds (r.removeFromBottom (18));
    label.setBounds (r.removeFromTop (juce::jlimit (14, 20, r.getHeight() / 7)));
    slider.setBounds (r);
}

//==================================================================================================
Toggle::Toggle (juce::AudioProcessorValueTreeState& state, const char* parameterId, const juce::String& text,
                const juce::String& tooltip)
{
    button.setButtonText (text);
    button.setTooltip (tooltip);
    button.setTitle (text);
    button.setDescription (tooltip);
    addAndMakeVisible (button);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, parameterId, button);
}

//==================================================================================================
namespace
{
    constexpr const char* kCaptions[] { "gentle, nobody notices", "in tune, still you", "for recording, ~3 ms", "tight pop vocal", "fast and flat",
                                        "the famous effect", "no expression left", "stepped, synthetic", "keeps every vibrato", "only your settings" };
}

void ModeSelector::ModeButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    if (getHeight() < 42)
    {
        juce::TextButton::paintButton (g, over, down);
        return;
    }
    auto& lf = getLookAndFeel();
    lf.drawButtonBackground (g, *this, findColour (buttonColourId), over, down);
    const auto label = findColour (getToggleState() ? textColourOnId : textColourOffId);
    auto r = getLocalBounds().reduced (6, 5);
    g.setColour (getToggleState() ? label : colours::textPrimary);
    g.setFont (font (15.5f, true));
    g.drawFittedText (getButtonText(), r.removeFromTop (r.getHeight() * 11 / 20), juce::Justification::centred, 1);
    g.setColour (getToggleState() ? label.withAlpha (0.85f) : colours::textSecondary);
    g.setFont (font (12.5f));
    g.drawFittedText (caption, r, juce::Justification::centred, 1);
}

ModeSelector::ModeSelector (juce::AudioProcessorValueTreeState& s, const char* parameterId,
                            std::function<void (int)> onLoadRecommended)
    : state (s), loadRecommended (std::move (onLoadRecommended))
{
    parameter = state.getParameter (parameterId);
    jassert (parameter != nullptr);
    setTitle ("Operating mode");

    const auto names = dynamic_cast<juce::AudioParameterChoice*> (parameter)->choices;
    for (int i = 0; i < names.size(); ++i)
    {
        auto* b = buttons.add (new ModeButton (names[i].toUpperCase(), i < (int) std::size (kCaptions) ? kCaptions[i] : ""));
        b->setClickingTogglesState (false);
        b->setTooltip ("Click: switch to " + names[i] + " and load its recommended settings.\n"
                       "Ctrl+click: switch the processing strategy only, keeping your settings.");
        b->setTitle (names[i] + " mode");
        b->setWantsKeyboardFocus (true);
        b->onClick = [this, i] {
            const auto mods = juce::ModifierKeys::getCurrentModifiers();
            select (i, ! (mods.isCommandDown() || mods.isCtrlDown()));
        };
        addAndMakeVisible (b);
    }

    attachment = std::make_unique<juce::ParameterAttachment> (*parameter, [this] (float v) { refresh (juce::roundToInt (v)); });
    attachment->sendInitialUpdate();
}

void ModeSelector::select (int index, bool load)
{
    attachment->setValueAsCompleteGesture ((float) index);
    if (load && loadRecommended)
        loadRecommended (index);
}

void ModeSelector::refresh (int index)
{
    for (int i = 0; i < buttons.size(); ++i)
        buttons[i]->setToggleState (i == index, juce::dontSendNotification);
}

void ModeSelector::setShown (std::vector<int> modes)
{
    shown = std::move (modes);
    resized();
}

void ModeSelector::resized()
{
    std::vector<int> order = shown;
    if (order.empty())
        for (int i = 0; i < buttons.size(); ++i)
            order.push_back (i);
    for (auto* b : buttons)
        b->setVisible (false);
    auto r = getLocalBounds();
    const int n = (int) order.size();
    const int gap = 6;
    const int w = (r.getWidth() - gap * (n - 1)) / juce::jmax (1, n);
    for (int i = 0; i < n; ++i)
    {
        auto* b = buttons[order[(std::size_t) i]];
        b->setVisible (true);
        b->setBounds (r.getX() + i * (w + gap), r.getY(), i == n - 1 ? r.getRight() - (r.getX() + i * (w + gap)) : w, r.getHeight());
    }
}

//==================================================================================================
ViewSwitch::ViewSwitch()
{
    simple.setTooltip ("Simple view: what you need for a take, in plain words");
    advanced.setTooltip ("Advanced view: every parameter, the analysis and the note editor");
    simple.onClick = [this] { if (onChange) onChange (false); };
    advanced.onClick = [this] { if (onChange) onChange (true); };
    for (auto* b : { &simple, &advanced })
    {
        b->setWantsKeyboardFocus (true);
        addAndMakeVisible (b);
    }
    simple.setConnectedEdges (juce::Button::ConnectedOnRight);
    advanced.setConnectedEdges (juce::Button::ConnectedOnLeft);
    setTitle ("View");
    setAdvanced (false);
}

void ViewSwitch::setAdvanced (bool on)
{
    simple.setToggleState (! on, juce::dontSendNotification);
    advanced.setToggleState (on, juce::dontSendNotification);
}

void ViewSwitch::resized()
{
    auto r = getLocalBounds();
    simple.setBounds (r.removeFromLeft (r.getWidth() * 9 / 20));
    advanced.setBounds (r);
}

} // namespace zygote::ui
