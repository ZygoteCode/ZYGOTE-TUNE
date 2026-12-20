#pragma once

#include "Presets/PresetManager.h"
#include "UI/Theme.h"

namespace zygote::ui
{
/** Preset browser strip: previous / next, categorised menu with favourites, favourite toggle,
    save, and a menu with rename, duplicate, delete and "show folder". All file operations run
    on the message thread; dialogs are asynchronous (no modal loops). */
class PresetBar final : public juce::Component
{
public:
    PresetBar (presets::PresetManager& manager, juce::AudioProcessorValueTreeState& state);

    void resized() override;
    void paint (juce::Graphics&) override;

    /** Called periodically by the editor: refreshes the name and the "modified" marker. */
    void update();

private:
    void showPresetMenu();
    void showActionsMenu();
    void loadIndex (int index);
    void askForName (const juce::String& title, const juce::String& initial, std::function<void (juce::String)> onOk);
    void snapshotValues();
    bool valuesChanged() const;
    void showError (const juce::Result& r);

    presets::PresetManager& manager;
    juce::AudioProcessorValueTreeState& state;

    juce::TextButton prevButton { "<" }, nextButton { ">" }, nameButton, favButton, saveButton { "SAVE" }, moreButton { "..." };
    std::vector<float> loadedValues;
    juce::String shownName;
    bool modified = false;
};

} // namespace zygote::ui
