#include "PluginEditor/PluginEditor.h"

namespace zygote
{
ZygoteTuneEditor::ZygoteTuneEditor (ZygoteTuneProcessor& p) : AudioProcessorEditor (p)
{
    setLookAndFeel (&lookAndFeel);
    setSize (980, 560);
}

ZygoteTuneEditor::~ZygoteTuneEditor()
{
    setLookAndFeel (nullptr);
}

void ZygoteTuneEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours::background);
    auto r = getLocalBounds().toFloat().reduced (12.0f);
    ui::drawPanel (g, r);
    g.setColour (ui::colours::textPrimary);
    g.setFont (ui::displayFont (28.0f));
    g.drawText ("ZYGOTE TUNE", r.removeFromTop (70.0f), juce::Justification::centred);
    g.setColour (ui::colours::textSecondary);
    g.setFont (ui::font (15.0f));
    g.drawText ("Vocal Pitch Intelligence & Correction Engine  -  v" ZYGOTE_VERSION_STRING " (in development)",
                r.removeFromTop (24.0f), juce::Justification::centred);
}

} // namespace zygote
