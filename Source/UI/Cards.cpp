#include "UI/Cards.h"

#include "DSP/HarmonicContext/Scales.h"
#include "Parameters/ParameterLayout.h"

namespace zygote::ui
{
namespace
{
    bool isOn (juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load() > 0.5f; }
}

juce::String noteName (double cents)
{
    const int n = (int) std::lround (cents / 100.0);
    return juce::String (tune::kNoteNames[(std::size_t) (((n % 12) + 12) % 12)]) + juce::String (n / 12 - 1);
}

RescueCard::RescueCard (juce::AudioProcessorValueTreeState& s)
    : state (s),
      power (s, params::id::rescue, "RESCUE", "Rescue, for singers who are far off key: every syllable goes to the note that was meant, not to the nearest one. It learns how sharp or flat the singer is, how squeezed the intervals and how large the errors are. Set the key first."),
      guide (s, params::id::rescueGuide, "FOLLOW GUIDE", "Follow the melody of the Guide input: route a voice or an instrument that plays the melody to the plug-in's second input (side-chain). It is never heard. The octave is found by itself."),
      autoMode (s, params::id::rescueAuto, "AUTO", "Rescue Auto: Rescue waits while the singer shows to be in tune (within about 20 cents, true intervals) and steps in as soon as they are not. For takes where you do not know the singer yet."),
      amount (s, params::id::rescueAmount, "Amount", colours::plosive, "How far off key the singer is: low trusts the pitch, high trusts the key, the chords and what was learned")
{
    addAndMakeVisible (power);
    addAndMakeVisible (guide);
    addAndMakeVisible (autoMode);
    addAndMakeVisible (amount);
    setTitle ("Rescue");
}

void RescueCard::setCompact (bool compact)
{
    small = compact;
    guide.setVisible (! small);
    autoMode.setVisible (! small);
    resized();
    repaint();
}

juce::String RescueCard::singer (const tune::CorrectionFrame& f)
{
    const int offset = juce::roundToInt (f.singerOffsetCents);
    return (std::abs (offset) < 8 ? juce::String ("on pitch") : juce::String (std::abs (offset)) + (offset > 0 ? " ct sharp" : " ct flat"))
           + ", intervals " + juce::String (juce::roundToInt (100.0 * f.singerIntervals)) + " %, error " + juce::String (juce::roundToInt (f.singerErrorCents)) + " ct";
}

juce::String RescueCard::describe (const tune::CorrectionFrame& f, bool on, bool autoOn, bool guideOn, bool guideConnected, bool keyIsSet, bool& warning)
{
    warning = false;
    if (on && f.wild)
    {
        warning = true;
        return "Rescue rests while Out Of Control is on.";
    }
    if (! on)
        return f.singerErrorCents > 0.0 ? "Rescue is off. The singer so far: " + singer (f) : juce::String ("For singers who are far off key: finds the note they meant.");
    if (guideOn && ! guideConnected)
    {
        warning = true;
        return "No Guide yet: send the melody to the plug-in's side-chain input.";
    }
    if (guideOn)
        return f.guideNote >= 0 ? "Following the guide: " + noteName (100.0 * f.guideNote) : juce::String ("Listening to the guide...");
    if (! keyIsSet)
    {
        warning = true;
        return "Set KEY and SCALE: without them Rescue cannot tell which notes are likely.";
    }
    if (f.singerErrorCents <= 0.0)
        return "Learning the singer...";
    if (autoOn && f.rescueNeed < 0.5)
        return "In tune so far: Rescue waits. This singer: " + singer (f);
    return "This singer: " + singer (f);
}

void RescueCard::update (const tune::CorrectionFrame& f, bool guideConnected, bool keyIsSet)
{
    const bool on = isOn (state, params::id::rescue);
    amount.setAlpha (on ? 1.0f : 0.45f);
    guide.setAlpha (on ? 1.0f : 0.45f);
    autoMode.setAlpha (on ? 1.0f : 0.45f);
    bool w = false;
    const auto text = describe (f, on, isOn (state, params::id::rescueAuto), isOn (state, params::id::rescueGuide), guideConnected, keyIsSet, w);
    if (text != status || w != warning)
    {
        status = text;
        warning = w;
        repaint();
    }
}

void RescueCard::resized()
{
    auto r = getLocalBounds().reduced (12, 8);
    if (small)
    {
        power.setBounds (r.removeFromTop (22));
        amount.setBounds (r.withSizeKeepingCentre (juce::jmin (120, r.getWidth()), r.getHeight()));
        return;
    }
    power.setBounds (r.removeFromTop (26).withWidth (150));
    amount.setBounds (r.removeFromLeft (126));
    r.removeFromLeft (10);
    auto bottom = r.removeFromBottom (30).withHeight (24);
    guide.setBounds (bottom.removeFromLeft (juce::jmin (150, bottom.getWidth() / 2)));
    bottom.removeFromLeft (8);
    autoMode.setBounds (bottom.withWidth (juce::jmin (80, bottom.getWidth())));
}

void RescueCard::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat());
    if (small)
        return;
    auto r = getLocalBounds().reduced (12, 8);
    r.removeFromTop (30);
    r.removeFromLeft (136);
    r.removeFromBottom (34);
    g.setFont (font (14.0f));
    g.setColour (warning ? colours::confidence : isOn (state, params::id::rescue) ? colours::textPrimary : colours::textSecondary);
    g.drawFittedText (status, r, juce::Justification::centredLeft, 4, 1.0f);
}

//==================================================================================================
WildCard::WildCard (juce::AudioProcessorValueTreeState& s)
    : state (s),
      power (s, params::id::outOfControl, "OUT OF CONTROL", "Out Of Control: the untamed note logic of versions up to 0.4. Targets wander inside a wide vibrato, a Vibrato below 0 % turns it upside down, slurs slip through. As an effect.")
{
    addAndMakeVisible (power);
    setTitle ("Out Of Control");
}

void WildCard::resized()
{
    power.setBounds (getLocalBounds().reduced (12, 6).removeFromTop (24));
}

void WildCard::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds().toFloat());
    auto r = getLocalBounds().reduced (12, 6);
    r.removeFromTop (26);
    if (r.getHeight() < 16)
        return;
    g.setFont (font (13.0f));
    g.setColour (isOn (state, params::id::outOfControl) ? colours::confidence : colours::textSecondary);
    g.drawFittedText ("The untamed engine of 0.4: wandering targets, flipped vibratos. For effects.", r, juce::Justification::centredLeft, 3, 1.0f);
}

//==================================================================================================
NoteReadout::NoteReadout()
{
    setInterceptsMouseClicks (false, false);
    setTitle ("Current note");
}

void NoteReadout::setFrame (const tune::CorrectionFrame& f)
{
    frame = f;
    if (f.voiced)
        shown += 0.25 * (f.inputCents - f.targetCents - shown);
    repaint();
}

void NoteReadout::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::background.withAlpha (0.72f));
    g.fillRoundedRectangle (r, 7.0f);
    r.reduce (12.0f, 6.0f);
    g.setFont (displayFont (34.0f));
    g.setColour (frame.voiced ? colours::textPrimary : colours::textMuted);
    g.drawText (frame.voiced ? noteName (frame.targetCents) : juce::String::fromUTF8 ("\xe2\x80\x94"), r.removeFromLeft (84.0f), juce::Justification::centredLeft);
    if (! frame.voiced)
        return;
    const double off = std::abs (shown);
    g.setFont (font (13.0f));
    g.setColour (colours::textSecondary);
    g.drawText ("you sing", r.removeFromTop (17.0f), juce::Justification::centredLeft);
    g.setFont (font (16.0f, true));
    g.setColour (off < 10.0 ? colours::targetNote : off < 30.0 ? colours::confidence : colours::warning);
    g.drawText (off < 5.0 ? juce::String ("in tune") : juce::String (juce::roundToInt (off)) + (shown > 0.0 ? " ct sharp" : " ct flat"), r, juce::Justification::centredLeft);
}
} // namespace zygote::ui
