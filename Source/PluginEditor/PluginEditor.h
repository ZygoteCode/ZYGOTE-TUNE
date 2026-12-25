#pragma once

#include "PluginProcessor/PluginProcessor.h"
#include "UI/AnalysisPanel.h"
#include "UI/Cards.h"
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

    Two views of the same controls. SIMPLE: how it should sound, the key, five knobs that say what they do,
    Rescue and Out Of Control. ADVANCED: the same row of knobs, the analysis, the note editor and one page of
    parameters per question (Correction, Vibrato, Rescue, Naturalness, Formant, MIDI & Chords, Output, Voice).
    The line at the bottom explains the control under the mouse.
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
    void setAdvanced (bool advanced);
    [[nodiscard]] bool isAdvanced() const noexcept { return advancedView; }
    void showAdvancedTab (int index);
    [[nodiscard]] int getNumAdvancedTabs() const { return tabs.getNumTabs(); }
    void showStudioView (bool on);

    static constexpr int kBaseWidth = 1180, kBaseHeight = 860;

private:
    class Canvas final : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        juce::Rectangle<int> knobPanel; // Simple view: the background of the main knobs
    };

    /** A page of the Advanced view: titles for groups of controls. */
    class Page final : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        struct Group
        {
            juce::String title;
            juce::Rectangle<int> area;
        };
        std::vector<Group> groups;
    };

    void timerCallback() override;
    void layoutCanvas();
    void layoutPages();
    ui::Knob& addKnob (std::vector<std::unique_ptr<ui::Knob>>& into, juce::Component& parent, const char* id,
                       const juce::String& name, juce::Colour colour, const juce::String& tip);
    juce::ComboBox& addCombo (const char* id, const juce::String& tip, juce::Component* parent = nullptr);
    void showAbout();
    void showStudio (bool on);
    void updateHint();
    void updateKeySearch (const tune::ZviaStatus& status);
    void updateSongPage (const tune::ZviaStatus& status);
    static bool loadViewPreference();
    static void saveViewPreference (bool advanced);

    ZygoteTuneProcessor& processor;
    ui::ZygoteLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 900 };
    Canvas canvas;
    bool advancedView = false;

    // Both views
    ui::PresetBar presetBar;
    ui::ModeSelector modes;
    ui::ViewSwitch viewSwitch;
    ui::Toggle bypass;
    juce::TextButton aboutButton { "ABOUT" };
    ui::PitchDisplay display;
    ui::NoteKeyboard keyboard;
    juce::TextButton findKey { "FIND KEY" };
    std::vector<std::unique_ptr<ui::Knob>> mainKnobs;
    ui::Toggle vibratoSwitch;
    ui::RescueCard rescueCard;
    ui::WildCard wildCard;
    juce::Label hint;

    /** A session saved before 0.5.0: it plays with the engine it was made with, until it is moved to the new core. */
    struct LegacyBanner final : public juce::Component
    {
        LegacyBanner();
        void paint (juce::Graphics&) override;
        void resized() override;
        juce::Label text;
        juce::TextButton button { "USE THE NEW CORE" };
    } legacyBanner;

    // Simple view
    ui::NoteReadout noteReadout;
    juce::Label keyHelp;

    // Advanced view
    juce::TextButton studioButton { "EDIT NOTES" };
    std::unique_ptr<ui::StudioView> studioView;
    std::unique_ptr<ui::StudioInspector> studioInspector;
    ui::AnalysisPanel analysis;
    std::unique_ptr<ui::Toggle> holdToggle;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    Page correctionPage, vibratoPage, rescuePage, songPage, naturalPage, formantPage, midiPage, harmonyPage, outputPage, voicePage;
    std::vector<std::unique_ptr<ui::Knob>> correctionKnobs, vibratoKnobs, rescueKnobs, naturalKnobs, formantKnobs, midiKnobs, harmonyKnobs, outputKnobs;
    juce::ComboBox *harmonyBox1 = nullptr, *harmonyBox2 = nullptr;
    std::unique_ptr<ui::Toggle> velocityToggle, freezeToggle, limiterToggle, lowLatencyToggle, midiOutToggle, rescueToggle, guideToggle, autoToggle, vibratoPageSwitch, smartToggle, trackToggle, tuningToggle;
    juce::TextButton forgetSinger { "FORGET SINGER" }, forgetSong { "START AFRESH" };
    juce::TextButton loadScala { "LOAD .SCL" };
    juce::ComboBox* tuningBox = nullptr;
    std::unique_ptr<juce::FileChooser> scalaChooser;
    juce::Label rescueStatus, trackStatus, songStatus;
    ui::FormantView formantView;
    ui::VoicePanel voicePanel;

    std::vector<std::unique_ptr<juce::ComboBox>> combos;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::Label>> comboLabels;
    juce::ComboBox *quality = nullptr, *voice = nullptr, *key = nullptr, *scale = nullptr, *transition = nullptr,
                   *curve = nullptr, *midiMode = nullptr, *vibShape = nullptr, *vibSync = nullptr, *chordMode = nullptr,
                   *chordRoot = nullptr, *chordType = nullptr, *engineBox = nullptr;

    tune::CorrectionFrame lastFrame;
};

} // namespace zygote
