#pragma once

#include "PluginProcessor/PluginProcessor.h"
#include "UI/AnalysisPanel.h"
#include "UI/Controls.h"
#include "UI/FormantView.h"
#include "UI/NoteKeyboard.h"
#include "UI/PitchDisplay.h"
#include "UI/PresetBar.h"
#include "UI/VoicePanel.h"
#include "UI/StudioInspector.h"
#include "UI/StudioView.h"
#include "UI/ZygoteLookAndFeel.h"

#include <memory>
#include <vector>

namespace zygote
{
/** ZYGOTE TUNE editor (same visual identity as ZYGOTE COMP). The interface is laid out on a
    1180 x 860 canvas that is scaled as a whole, so it stays sharp at any window size.
    Keyboard: Tab moves between controls, arrows adjust, Ctrl+Z / Ctrl+Y undo and redo. */
class ZygoteTuneEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit ZygoteTuneEditor (ZygoteTuneProcessor&);
    ~ZygoteTuneEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Pulls the latest analysis from the engine (normally on the 30 Hz timer; public for tools). */
    void refreshFromProcessor() { timerCallback(); }
    void showAdvancedTab (int index) { tabs.setCurrentTabIndex (index); }
    void showStudioView (bool on) { showStudio (on); }

    static constexpr int kBaseWidth = 1180, kBaseHeight = 860;

private:
    class Canvas final : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
    };

    void timerCallback() override;
    void layoutCanvas();
    ui::Knob& addKnob (std::vector<std::unique_ptr<ui::Knob>>& into, juce::Component& parent, const char* id,
                       const juce::String& name, juce::Colour colour, const juce::String& tip);
    juce::ComboBox& addCombo (const char* id, const juce::String& tip, juce::Component* parent = nullptr);
    void showAbout();

    ZygoteTuneProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };
    Canvas canvas;

    ui::PresetBar presetBar;
    ui::ModeSelector modes;
    ui::Toggle bypass;
    juce::TextButton aboutButton { "ABOUT" };
    juce::TextButton studioButton { "STUDIO" };
    std::unique_ptr<ui::StudioView> studioView;
    std::unique_ptr<ui::StudioInspector> studioInspector;
    void showStudio (bool on);
    ui::PitchDisplay display;
    ui::AnalysisPanel analysis;
    ui::NoteKeyboard keyboard;

    std::vector<std::unique_ptr<juce::ComboBox>> combos;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::Label>> comboLabels;
    juce::ComboBox *quality = nullptr, *voice = nullptr, *key = nullptr, *scale = nullptr, *transition = nullptr,
                   *curve = nullptr, *midiMode = nullptr, *vibShape = nullptr, *vibSync = nullptr, *chordMode = nullptr,
                   *chordRoot = nullptr, *chordType = nullptr, *engineBox = nullptr;

    std::vector<std::unique_ptr<ui::Knob>> mainKnobs, expressionKnobs, humanizeKnobs, vibratoKnobs, midiKnobs, ioKnobs;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    juce::Component expressionPage, humanizePage, vibratoPage, midiPage, ioPage;
    std::unique_ptr<ui::Toggle> holdToggle, velocityToggle, freezeToggle, limiterToggle;
    ui::FormantView formantView;
    ui::VoicePanel voicePanel;

    tune::CorrectionFrame lastFrame;
};

} // namespace zygote
