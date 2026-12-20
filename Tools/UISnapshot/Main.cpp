// zygote_tune_ui_snapshot - renders the plugin editor off-screen to a PNG after processing a
// synthetic sung melody (detuned notes, vibrato on long notes, consonant gaps), so the interface
// can be reviewed without a host.
//
//   zygote_tune_ui_snapshot <out.png> [width height [mode-index [advanced-tab]]]

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <cmath>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: zygote_tune_ui_snapshot <out.png> [width height [mode]]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : zygote::ZygoteTuneEditor::kBaseWidth;
    const int height = argc >= 4 ? std::atoi (argv[3]) : zygote::ZygoteTuneEditor::kBaseHeight;
    const int mode = argc >= 5 ? std::atoi (argv[4]) : 1;
    const int tab = argc >= 6 ? std::atoi (argv[5]) : 0;

    juce::ScopedJuceInitialiser_GUI juceInit;
    zygote::ZygoteTuneProcessor processor;
    zygote::params::applyModeDefaults (processor.getState(), (zygote::params::Mode) mode);
    if (auto* p = processor.getState().getParameter (zygote::params::id::mode))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) mode));
    if (auto* p = processor.getState().getParameter (zygote::params::id::flex))
        p->setValueNotifyingHost (p->convertTo0to1 (8.0f));
    const double fs = 48000.0;
    const int block = 480;
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.prepareToPlay (fs, block);

    std::unique_ptr<juce::AudioProcessorEditor> editorBase (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<zygote::ZygoteTuneEditor*> (editorBase.get());
    if (editor == nullptr)
        return 1;
    editor->setSize (width, height);
    editor->showAdvancedTab (tab);

    // Melody (MIDI notes, durations in s), each sung with a fixed detune; vibrato after 0.3 s.
    struct Note { int midi; double dur, detune; };
    const Note melody[] = { { 57, 0.45, 28 }, { 59, 0.30, -22 }, { 60, 0.30, 15 }, { 62, 0.80, -30 }, { 64, 0.35, 20 },
                            { 62, 0.30, -12 }, { 60, 0.45, 25 }, { 59, 0.30, -18 }, { 57, 1.20, 10 }, { 60, 0.40, -25 } };
    juce::AudioBuffer<float> buffer (2, block);
    juce::MidiBuffer midi;
    juce::Random rng (7);
    double phase = 0.0, t = 0.0;
    std::size_t noteIndex = 0;
    double noteStart = 0.0;
    const double gap = 0.05;
    const int totalBlocks = (int) (6.2 * fs / block);
    for (int b = 0; b < totalBlocks; ++b)
    {
        for (int i = 0; i < block; ++i, t += 1.0 / fs)
        {
            const auto& nt = melody[noteIndex % std::size (melody)];
            double age = t - noteStart;
            if (age > nt.dur + gap)
            {
                ++noteIndex;
                noteStart = t;
                age = 0.0;
            }
            double v = 0.0;
            if (age < nt.dur)
            {
                const double vib = age > 0.3 ? 55.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.6 * (age - 0.3)) * std::min (1.0, (age - 0.3) / 0.2) : 0.0;
                const double scoop = age < 0.04 ? -60.0 * (1.0 - age / 0.04) : 0.0;
                const double cents = 100.0 * nt.midi + nt.detune + vib + scoop;
                const double f0 = 8.17579891564370697665 * std::exp2 (cents / 1200.0);
                phase += 2.0 * juce::MathConstants<double>::pi * f0 / fs;
                for (int k = 1; k < 24; ++k)
                {
                    const double f = k * f0;
                    const double env = 0.2 + 1.0 / (1.0 + std::pow ((f - 700.0) / 120.0, 2.0)) + 0.6 / (1.0 + std::pow ((f - 1150.0) / 150.0, 2.0));
                    v += env / k * std::sin (k * phase);
                }
                v *= 0.18 * std::min (1.0, age / 0.02) * std::min (1.0, (nt.dur - age) / 0.02);
            }
            else
            {
                v = 0.05 * (rng.nextFloat() * 2.0f - 1.0f); // consonant-like noise between notes
            }
            buffer.setSample (0, i, (float) v);
            buffer.setSample (1, i, (float) v);
        }
        processor.processBlock (buffer, midi);
        editor->refreshFromProcessor();
    }

    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.0f);
    out.deleteFile();
    juce::FileOutputStream stream (out);
    juce::PNGImageFormat png;
    if (! stream.openedOk() || ! png.writeImageToStream (image, stream))
        return 1;
    std::printf ("wrote %s (%dx%d)\n", out.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    editorBase.reset();
    return 0;
}
