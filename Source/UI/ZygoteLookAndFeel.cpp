#include "UI/ZygoteLookAndFeel.h"

namespace zygote::ui
{
ZygoteLookAndFeel::ZygoteLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::Slider::textBoxTextColourId, colours::textPrimary);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::accent.withAlpha (0.35f));
    setColour (juce::Slider::rotarySliderFillColourId, colours::accent);
    setColour (juce::Label::textColourId, colours::textSecondary);
    setColour (juce::TextButton::buttonColourId, colours::panelRaised);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::textSecondary);
    setColour (juce::TextButton::textColourOnId, colours::background);
    setColour (juce::ToggleButton::textColourId, colours::textSecondary);
    setColour (juce::ToggleButton::tickColourId, colours::accent);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelRaised);
    setColour (juce::PopupMenu::textColourId, colours::textPrimary);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent.withAlpha (0.25f));
    setColour (juce::PopupMenu::highlightedTextColourId, colours::textPrimary);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panelRaised);
    setColour (juce::TooltipWindow::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::backgroundColourId, colours::panel);
    setColour (juce::TextEditor::textColourId, colours::textPrimary);
    setColour (juce::TextEditor::outlineColourId, colours::panelEdge);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour (juce::ComboBox::backgroundColourId, colours::panelRaised);
    setColour (juce::ComboBox::textColourId, colours::textPrimary);
    setColour (juce::ComboBox::outlineColourId, colours::panelEdge);
    setColour (juce::ComboBox::arrowColourId, colours::textSecondary);
    setColour (juce::ListBox::backgroundColourId, colours::panel);
    setColour (juce::ListBox::textColourId, colours::textPrimary);
    setColour (juce::ScrollBar::thumbColourId, colours::metalDark);
}

void ZygoteLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (2.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto centre = bounds.getCentre();
    const float radius = size * 0.5f;
    const float arcRadius = radius - 2.0f;
    const float knobRadius = radius * 0.72f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
    const bool enabled = slider.isEnabled();

    // Track and value arc.
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::panelEdge);
    g.strokePath (track, juce::PathStrokeType (size * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    const float zeroAngle = startAngle + zeroPos * (endAngle - startAngle);
    juce::Path value;
    value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (zeroAngle, angle), juce::jmax (zeroAngle, angle), true);
    g.setColour (enabled ? accent : colours::textMuted);
    g.strokePath (value, juce::PathStrokeType (size * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Drop shadow.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre.translated (0.0f, size * 0.03f)));

    // Machined body: radial gradient plus a faint rim.
    const auto body = juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre);
    juce::ColourGradient metal (colours::metalLight.withAlpha (0.95f), body.getX(), body.getY(),
                                colours::metalDark, body.getRight(), body.getBottom(), true);
    metal.addColour (0.55, juce::Colour (0xff7c838d));
    g.setGradientFill (metal);
    g.fillEllipse (body);
    const auto face = body.reduced (knobRadius * 0.12f);
    juce::ColourGradient faceGrad (juce::Colour (0xff3a3f47), face.getCentreX(), face.getY(),
                                   juce::Colour (0xff22262c), face.getCentreX(), face.getBottom(), false);
    g.setGradientFill (faceGrad);
    g.fillEllipse (face);
    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.drawEllipse (face, 1.0f);

    // Pointer.
    const float pr0 = knobRadius * 0.25f, pr1 = knobRadius * 0.78f;
    const juce::Point<float> p0 (centre.x + pr0 * std::sin (angle), centre.y - pr0 * std::cos (angle));
    const juce::Point<float> p1 (centre.x + pr1 * std::sin (angle), centre.y - pr1 * std::cos (angle));
    g.setColour (enabled ? colours::textPrimary : colours::textMuted);
    g.drawLine ({ p0, p1 }, juce::jmax (1.5f, size * 0.035f));

    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (accent.withAlpha (0.6f));
        g.drawEllipse (body.expanded (3.0f), 1.0f);
    }
}

void ZygoteLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto accent = b.findColour (juce::TextButton::buttonOnColourId);
    auto fill = on ? accent : colours::panelRaised;
    if (over && ! on)
        fill = fill.brighter (0.08f);
    if (down)
        fill = fill.darker (0.15f);
    g.setColour (fill);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? accent.brighter (0.3f) : colours::panelEdge);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    if (b.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (r.expanded (1.0f), 6.0f, 1.0f);
    }
}

void ZygoteLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1);
}

void ZygoteLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat();
    const float h = juce::jmin (r.getHeight(), 18.0f);
    const auto box = juce::Rectangle<float> (h * 1.8f, h).withCentre ({ r.getX() + h * 0.9f + 2.0f, r.getCentreY() });
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent.withAlpha (0.85f) : colours::panelRaised.brighter (over ? 0.08f : 0.0f));
    g.fillRoundedRectangle (box, h * 0.5f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (box, h * 0.5f, 1.0f);
    const float d = h - 4.0f;
    const float cx = on ? box.getRight() - d * 0.5f - 2.0f : box.getX() + d * 0.5f + 2.0f;
    g.setColour (colours::textPrimary);
    g.fillEllipse (juce::Rectangle<float> (d, d).withCentre ({ cx, box.getCentreY() }));
    g.setColour (colours::textSecondary);
    g.setFont (font (juce::jmin (14.0f, r.getHeight() * 0.8f)));
    g.drawFittedText (b.getButtonText(), r.withTrimmedLeft (box.getRight() + 6.0f - r.getX()).toNearestInt(),
                      juce::Justification::centredLeft, 1);
    if (b.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.7f));
        g.drawRoundedRectangle (box.expanded (2.0f), h * 0.5f + 2.0f, 1.0f);
    }
}

void ZygoteLookAndFeel::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
{
    auto r = b.getActiveArea().toFloat();
    const bool on = b.isFrontTab();
    if (on || over)
    {
        g.setColour (on ? colours::panel : colours::panel.withAlpha (0.6f));
        g.fillRoundedRectangle (r.withTrimmedTop (2.0f).withTrimmedRight (2.0f).expanded (0.0f, 4.0f), 5.0f);
    }
    g.setColour (on ? colours::textPrimary : colours::textSecondary);
    g.setFont (font (13.0f, true));
    g.drawFittedText (b.getButtonText(), r.toNearestInt(), juce::Justification::centred, 1);
    if (on)
    {
        g.setColour (colours::accent);
        g.fillRect (r.withTrimmedRight (2.0f).removeFromTop (4.0f).withTrimmedTop (2.0f).reduced (6.0f, 0.0f));
    }
}

int ZygoteLookAndFeel::getTabButtonBestWidth (juce::TabBarButton& b, int)
{
    return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (13.0f, true), b.getButtonText())) + 30;
}

juce::Font ZygoteLookAndFeel::getLabelFont (juce::Label& l)
{
    return font (juce::jlimit (10.0f, 16.0f, (float) l.getHeight() * 0.75f));
}

juce::Font ZygoteLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return font (juce::jlimit (10.0f, 15.0f, (float) h * 0.48f), true);
}

juce::Font ZygoteLookAndFeel::getPopupMenuFont()
{
    return font (15.0f);
}

juce::Slider::SliderLayout ZygoteLookAndFeel::getSliderLayout (juce::Slider& s)
{
    juce::Slider::SliderLayout layout;
    auto r = s.getLocalBounds();
    const int textH = juce::jlimit (14, 20, r.getHeight() / 6);
    layout.textBoxBounds = r.removeFromBottom (textH);
    layout.sliderBounds = r;
    return layout;
}

juce::Label* ZygoteLookAndFeel::createSliderTextBox (juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setJustificationType (juce::Justification::centred);
    l->setColour (juce::Label::textColourId, colours::textPrimary);
    l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    l->setFont (font (13.0f));
    return l;
}

void ZygoteLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    const auto r = juce::Rectangle<float> ((float) w, (float) h);
    g.setColour (colours::panelRaised);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (colours::textPrimary);
    g.setFont (font (14.0f));
    g.drawFittedText (text, r.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 6);
}

} // namespace zygote::ui
