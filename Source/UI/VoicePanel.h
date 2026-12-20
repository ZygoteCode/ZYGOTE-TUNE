#pragma once

#include "DSP/Analysis/VoiceCalibration.h"
#include "UI/Theme.h"

#include <functional>
#include <memory>

namespace zygote::ui
{
/** Voice calibration and profiles: analyses a few seconds of singing (range, typical pitch,
    intonation accuracy, vibrato, brightness, formants), applies the suggested search range and
    saves / loads voice profiles (JSON in Documents/ZYGOTE TUNE/Voices). Every result can be
    changed by the user afterwards. */
class VoicePanel final : public juce::Component
{
public:
    VoicePanel();
    ~VoicePanel() override;

    void setResult (const tune::CalibrationResult& r);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (double)> onCalibrate;
    std::function<void()> onCancel;
    std::function<void (double, double)> onApplyRange;

    static juce::File getVoiceDirectory();

private:
    void saveProfile();
    void loadProfile();

    tune::CalibrationResult result, loaded;
    bool showingLoaded = false;
    juce::String loadedName;
    juce::TextButton calibrate { "CALIBRATE (8 s)" }, cancel { "CANCEL" }, apply { "APPLY RANGE" },
        save { "SAVE PROFILE" }, load { "LOAD PROFILE" };
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace zygote::ui
