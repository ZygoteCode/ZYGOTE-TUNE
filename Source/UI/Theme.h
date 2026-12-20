#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace zygote::ui
{
/** Visual identity: dark graphite, restrained metal, one accent colour per AVDA contribution.
    Text colours keep at least ~7:1 contrast against the panels (WCAG AAA for body text). */
namespace colours
{
    inline const juce::Colour background   { 0xff15171b };
    inline const juce::Colour panel        { 0xff1d2026 };
    inline const juce::Colour panelRaised  { 0xff252930 };
    inline const juce::Colour panelEdge    { 0xff32373f };
    inline const juce::Colour metalLight   { 0xffc9ced6 };
    inline const juce::Colour metalDark    { 0xff4a5059 };
    inline const juce::Colour textPrimary  { 0xffe8eaee };
    inline const juce::Colour textSecondary{ 0xffa3aab5 };
    inline const juce::Colour textMuted    { 0xff6f7782 };
    inline const juce::Colour accent       { 0xff62c6e4 }; // main accent (leveling)
    inline const juce::Colour leveler      { 0xff62c6e4 };
    inline const juce::Colour peak         { 0xfff0aa3c };
    inline const juce::Colour sibilance    { 0xffad86f5 };
    inline const juce::Colour plosive      { 0xffe8615a };
    inline const juce::Colour lift         { 0xff5fd394 };
    inline const juce::Colour articulation { 0xfff2d65e };
    inline const juce::Colour meterLow     { 0xff4fbf8a };
    inline const juce::Colour meterMid     { 0xffe2c24f };
    inline const juce::Colour meterHigh    { 0xffe8615a };

    // ZYGOTE TUNE roles (same palette)
    inline const juce::Colour inputPitch   { 0xff8d95a1 };
    inline const juce::Colour outputPitch  { 0xff62c6e4 };
    inline const juce::Colour targetNote   { 0xff5fd394 };
    inline const juce::Colour vibrato      { 0xffad86f5 };
    inline const juce::Colour formant      { 0xfff0aa3c };
    inline const juce::Colour confidence   { 0xfff2d65e };
    inline const juce::Colour warning      { 0xffe8615a };
} // namespace colours

inline juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions ("Segoe UI", height, bold ? juce::Font::bold : juce::Font::plain));
}

inline juce::Font displayFont (float height)
{
    return juce::Font (juce::FontOptions ("Segoe UI Semibold", height, juce::Font::plain)).withExtraKerningFactor (0.06f);
}

/** Draws a recessed panel with a soft top highlight. */
inline void drawPanel (juce::Graphics& g, juce::Rectangle<float> r, float corner = 8.0f)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, corner);
    juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.035f), r.getX(), r.getY(),
                                juce::Colours::transparentWhite, r.getX(), r.getY() + r.getHeight() * 0.35f, false);
    g.setGradientFill (sheen);
    g.fillRoundedRectangle (r, corner);
    g.setColour (colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

inline float gainToDb (float g) { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

} // namespace zygote::ui
