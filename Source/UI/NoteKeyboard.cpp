#include "UI/NoteKeyboard.h"

#include "DSP/HarmonicContext/Scales.h"
#include "Parameters/ParameterLayout.h"

namespace zygote::ui
{
namespace
{
    constexpr int kWhiteIndex[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };

    int paramInt (juce::AudioProcessorValueTreeState& s, const char* id)
    {
        return juce::roundToInt (s.getRawParameterValue (id)->load());
    }

    void setParam (juce::AudioProcessorValueTreeState& s, const char* id, float value)
    {
        if (auto* p = s.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    }
} // namespace

NoteKeyboard::NoteKeyboard (juce::AudioProcessorValueTreeState& s) : state (s)
{
    setTitle ("Allowed notes");
    setDescription ("Click a key to allow or exclude that pitch class (switches the scale to Custom)");
    setWantsKeyboardFocus (false);
}

std::uint16_t NoteKeyboard::effectiveMask() const
{
    const int scale = paramInt (state, params::id::scale);
    const int key = paramInt (state, params::id::key);
    if (scale != tune::kCustomScale && scale >= 0 && scale < (int) tune::kScales.size())
        return tune::absoluteMask (tune::kScales[(std::size_t) scale].mask, key);
    std::uint16_t m = 0;
    for (int n = 0; n < 12; ++n)
        if (state.getRawParameterValue (params::id::notes[(std::size_t) n])->load() > 0.5f)
            m = (std::uint16_t) (m | (1u << n));
    return m;
}

void NoteKeyboard::setLive (int inputPitchClass, int targetPitchClass, const std::bitset<128>& held)
{
    std::bitset<12> h;
    for (int n = 0; n < 128; ++n)
        if (held.test ((std::size_t) n))
            h.set ((std::size_t) (n % 12));
    if (inputPitchClass != inputPc || targetPitchClass != targetPc || h != heldPc)
    {
        inputPc = inputPitchClass;
        targetPc = targetPitchClass;
        heldPc = h;
        repaint();
    }
}

juce::Rectangle<float> NoteKeyboard::keyBounds (int pc) const
{
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    const float w = r.getWidth() / 7.0f;
    if (! isBlack (pc))
        return { r.getX() + kWhiteIndex[pc] * w, r.getY(), w, r.getHeight() };
    const float bw = w * 0.62f;
    return { r.getX() + (kWhiteIndex[pc] + 1) * w - bw * 0.5f, r.getY(), bw, r.getHeight() * 0.6f };
}

void NoteKeyboard::paint (juce::Graphics& g)
{
    const auto mask = effectiveMask();
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int pc = 0; pc < 12; ++pc)
        {
            if (isBlack (pc) != (pass == 1))
                continue;
            auto k = keyBounds (pc).reduced (1.0f);
            const bool on = (mask >> pc) & 1u;
            const auto base = isBlack (pc) ? juce::Colour (0xff23272e) : juce::Colour (0xffd4d8de);
            g.setColour (on ? base : base.interpolatedWith (colours::background, 0.65f));
            g.fillRoundedRectangle (k, 3.0f);
            if (pc == targetPc)
            {
                g.setColour (colours::targetNote.withAlpha (0.85f));
                g.fillRoundedRectangle (k.withTrimmedTop (k.getHeight() * 0.78f).reduced (2.0f), 2.0f);
            }
            g.setColour (on ? colours::accent.withAlpha (0.9f) : colours::panelEdge);
            g.drawRoundedRectangle (k, 3.0f, on ? 1.4f : 1.0f);
            if (pc == inputPc)
            {
                g.setColour (colours::outputPitch);
                g.drawRoundedRectangle (k.reduced (2.0f), 3.0f, 2.0f);
            }
            if (heldPc.test ((std::size_t) pc))
            {
                g.setColour (colours::formant);
                g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ k.getCentreX(), k.getY() + 9.0f }));
            }
            g.setColour (isBlack (pc) ? colours::textSecondary : juce::Colour (0xff30343b));
            g.setFont (font (11.0f, true));
            g.drawText (tune::kNoteNames[(std::size_t) pc], k.withTrimmedBottom (k.getHeight() * 0.25f).removeFromBottom (16.0f),
                        juce::Justification::centred);
        }
    }
}

void NoteKeyboard::mouseDown (const juce::MouseEvent& e)
{
    int hit = -1;
    for (int pc = 0; pc < 12 && hit < 0; ++pc)
        if (isBlack (pc) && keyBounds (pc).contains (e.position))
            hit = pc;
    for (int pc = 0; pc < 12 && hit < 0; ++pc)
        if (! isBlack (pc) && keyBounds (pc).contains (e.position))
            hit = pc;
    if (hit < 0)
        return;
    if (e.mods.isPopupMenu())
    {
        if (onTargetClick)
            onTargetClick (hit);
        return;
    }
    const auto mask = effectiveMask();
    for (int n = 0; n < 12; ++n)
        setParam (state, params::id::notes[(std::size_t) n], ((mask >> n) & 1u) ? 1.0f : 0.0f);
    setParam (state, params::id::scale, (float) tune::kCustomScale);
    setParam (state, params::id::notes[(std::size_t) hit], ((mask >> hit) & 1u) ? 0.0f : 1.0f);
    repaint();
}

} // namespace zygote::ui
