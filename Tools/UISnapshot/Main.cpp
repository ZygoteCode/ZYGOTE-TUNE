// zygote_tune_ui_snapshot - renders the plugin editor off-screen to a PNG after processing a
// synthetic sung melody (detuned notes, vibrato on long notes, consonant gaps), so the interface
// can be reviewed without a host.
//
//   zygote_tune_ui_snapshot <out.png> [width height [mode-index [view [parameter=value ...]]]]
//   view: -1 Simple, 0.. a page of the Advanced view, 99 the note editor

#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"

#include <cmath>
#include <memory>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: zygote_tune_ui_snapshot <out.png> [width height [mode [view [parameter=value ...]]]]\n");
        return 2;
    }
    const juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
    const int width = argc >= 4 ? std::atoi (argv[2]) : zygote::ZygoteTuneEditor::kBaseWidth;
    const int height = argc >= 4 ? std::atoi (argv[3]) : zygote::ZygoteTuneEditor::kBaseHeight;
    const int mode = argc >= 5 ? std::atoi (argv[4]) : 1;
    const int tab = argc >= 6 ? std::atoi (argv[5]) : -1;

    juce::ScopedJuceInitialiser_GUI juceInit;
    auto processorOwner = std::make_unique<zygote::ZygoteTuneProcessor>(); // large: never on the stack
    auto& processor = *processorOwner;
    zygote::params::applyModeDefaults (processor.getState(), (zygote::params::Mode) mode);
    if (auto* p = processor.getState().getParameter (zygote::params::id::mode))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) mode));
    for (int i = 6; i < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (auto* p = processor.getState().getParameter (a.upToFirstOccurrenceOf ("=", false, false)))
            p->setValueNotifyingHost (p->convertTo0to1 (a.fromFirstOccurrenceOf ("=", false, false).getFloatValue()));
    }
    const double fs = 48000.0;
    const int block = 480;
    processor.setPlayConfigDetails (2, 2, fs, block);
    processor.prepareToPlay (fs, block);

    std::unique_ptr<juce::AudioProcessorEditor> editorBase (processor.createEditorAndMakeActive());
    auto* editor = dynamic_cast<zygote::ZygoteTuneEditor*> (editorBase.get());
    if (editor == nullptr)
        return 1;
    editor->setSize (width, height);
    const bool studio = tab == 99; // Pitch Editing Studio demo
    if (tab < 0)
        editor->setAdvanced (false);
    else if (! studio)
        editor->showAdvancedTab (tab);

    // A host transport that plays from 0 s, so the Studio can capture on the timeline.
    struct Transport final : juce::AudioPlayHead
    {
        long long samples = 0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setTimeInSamples (samples);
            p.setBpm (120.0);
            return p;
        }
    } transport;
    if (studio)
    {
        processor.setPlayHead (&transport);
        processor.setCaptureArmed (true);
    }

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
        transport.samples += block;
        if (studio && b % 10 == 0)
            processor.pollStudio();
        editor->refreshFromProcessor();
    }
    if (studio)
    {
        processor.setCaptureArmed (false);
        for (int k = 0; k < 4; ++k)
            processor.pollStudio();
        auto& model = processor.getStudio();
        const auto snap = processor.studioSnap();
        const auto& notes = model.notes();
        processor.readTake();
        for (int k = 0; k < 400 && processor.isReadingTake(); ++k)
            juce::Thread::sleep (25);
        processor.pollStudio();
        if (notes.size() >= 6)
        {
            model.setTarget (notes[3].id, notes[3].targetCents + 200.0);                      // moved up a tone
            model.quantize ({ notes[1].id, notes[2].id }, snap, 1.0f, 0.0f);                  // selective quantisation
            model.setParam ({ notes[5].id }, zygote::tune::StudioModel::Param::Vibrato, 0.0f); // vibrato removed
            const double a = notes[4].start, b2 = notes[4].end;
            std::vector<zygote::tune::StudioCurvePoint> curve;
            for (int k = 0; k <= 20; ++k)
            {
                const double u = k / 20.0;
                curve.push_back ({ a + u * (b2 - a), (float) (notes[4].targetCents + 150.0 * std::sin (3.14159 * u)), 0 });
            }
            model.addStroke (curve);
        }
        processor.studioChanged();
        editor->showStudioView (true);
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
