#include "PluginEditor/PluginEditor.h"
#include "PluginProcessor/PluginProcessor.h"
#include "Presets/PresetManager.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>

using namespace zygote;

namespace
{
void setParam (ZygoteTuneProcessor& p, const char* id, float v)
{
    auto* param = p.getState().getParameter (id);
    REQUIRE (param != nullptr);
    param->setValueNotifyingHost (param->convertTo0to1 (v));
}

/** One second of a detuned sung vowel (A3 + 30 cents, vibrato), stereo blocks of 512. */
double renderVowel (ZygoteTuneProcessor& p, double seconds = 1.0, double* inRms = nullptr)
{
    const double fs = 48000.0;
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    double phase = 0.0, sumIn = 0.0, sumOut = 0.0;
    long long n = 0;
    const int blocks = (int) (seconds * fs / 512);
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < 512; ++i, ++n)
        {
            const double t = n / fs;
            const double cents = 5730.0 + 50.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * t);
            const double f0 = 8.17579891564370697665 * std::exp2 (cents / 1200.0);
            phase += 2.0 * juce::MathConstants<double>::pi * f0 / fs;
            double v = 0.0;
            for (int k = 1; k < 20; ++k)
                v += std::sin (k * phase) / k;
            v *= 0.15;
            buf.setSample (0, i, (float) v);
            buf.setSample (1, i, (float) v);
            sumIn += v * v;
        }
        p.processBlock (buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            const float y = buf.getSample (0, i);
            if (! std::isfinite (y))
                return std::nan ("");
            if (b > blocks / 2)
                sumOut += (double) y * y;
        }
    }
    if (inRms)
        *inRms = std::sqrt (sumIn / (double) n);
    return std::sqrt (sumOut / ((blocks - blocks / 2 - 1) * 512.0));
}
} // namespace

TEST_CASE ("The plug-in exposes 83 parameters with stable identifiers", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ZygoteTuneProcessor p;
    CHECK (p.getParameters().size() == 83);
    for (const char* id : { params::id::mode, params::id::quality, params::id::voice, params::id::retune, params::id::flex,
                            params::id::stabilizer, params::id::vibrato, params::id::formantShift, params::id::midiMode, params::id::bypass,
                            params::id::vibratoOn, params::id::outOfControl, params::id::rescue, params::id::rescueAmount, params::id::rescueHold,
                            params::id::rescueLearn, params::id::rescueGuide })
        CHECK (p.getState().getParameter (id) != nullptr);
    CHECK (p.getBypassParameter() == p.getState().getParameter (params::id::bypass));
}

TEST_CASE ("Latency is reported to the host and follows the quality mode", "[plugin][latency]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ZygoteTuneProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    setParam (p, params::id::quality, 0.0f); // Live
    p.prepareToPlay (48000.0, 512);
    const int live = p.getLatencySamples();
    CHECK (live == p.getEngine().getLatencySamples());
    CHECK (live < 48000 * 6 / 1000);
    setParam (p, params::id::quality, 2.0f); // High
    p.prepareToPlay (48000.0, 512);
    CHECK (p.getLatencySamples() > live);
}

TEST_CASE ("State round-trips through the host chunk", "[plugin][state]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto aOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& a = *aOwner;
    setParam (a, params::id::retune, -12.5f);
    setParam (a, params::id::vibrato, 35.0f);
    setParam (a, params::id::scale, 3.0f);
    setParam (a, params::id::notes[3], 0.0f);
    juce::MemoryBlock chunk;
    a.getStateInformation (chunk);
    auto bOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& b = *bOwner;
    b.setStateInformation (chunk.getData(), (int) chunk.getSize());
    CHECK (std::abs (b.getState().getRawParameterValue (params::id::retune)->load() + 12.5f) < 0.01f);
    CHECK (std::abs (b.getState().getRawParameterValue (params::id::vibrato)->load() - 35.0f) < 0.01f);
    CHECK (juce::roundToInt (b.getState().getRawParameterValue (params::id::scale)->load()) == 3);
    CHECK (b.getState().getRawParameterValue (params::id::notes[3])->load() < 0.5f);
}

TEST_CASE ("MIDI notes are tracked as held notes", "[plugin][midi]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ZygoteTuneProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 256);
    p.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buf (2, 256);
    buf.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 10);
    midi.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 20);
    p.processBlock (buf, midi);
    CHECK (p.getHeldNotes().test (64));
    CHECK (p.getHeldNotes().test (67));
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (1, 64), 5);
    p.processBlock (buf, midi);
    CHECK_FALSE (p.getHeldNotes().test (64));
    CHECK (p.getHeldNotes().test (67));
}

TEST_CASE ("Every mode's recommended settings render cleanly", "[plugin][modes]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    for (int m = 0; m < (int) params::Mode::Count; ++m)
    {
        INFO ("mode " << params::modeNames()[m]);
        auto owner = std::make_unique<ZygoteTuneProcessor>();
        auto& p = *owner;
        params::applyModeDefaults (p.getState(), (params::Mode) m);
        p.setPlayConfigDetails (2, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        double in = 0.0;
        const double out = renderVowel (p, 1.0, &in);
        REQUIRE (std::isfinite (out));
        CHECK (out > 0.3 * in);
        CHECK (out < 2.0 * in);
    }
}

TEST_CASE ("Every factory preset loads and renders cleanly", "[plugin][presets]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto probeOwner = std::make_unique<ZygoteTuneProcessor>(); // processors are large: keep them off the stack
    auto& probe = *probeOwner;
    const auto& list = probe.getPresetManager().getPresets();
    int factory = 0;
    std::set<juce::String> categories;
    for (const auto& info : list)
        if (info.factory)
        {
            ++factory;
            categories.insert (info.category);
        }
    INFO (factory << " factory presets in " << categories.size() << " categories");
    CHECK (factory >= 180);
    CHECK (categories.size() >= 13);

    for (int i = 0; i < (int) list.size(); ++i)
    {
        if (! list[(std::size_t) i].factory)
            continue;
        INFO ("preset " << list[(std::size_t) i].category << " / " << list[(std::size_t) i].name);
        auto owner = std::make_unique<ZygoteTuneProcessor>();
        auto& p = *owner;
        REQUIRE (p.getPresetManager().load (i));
        p.setPlayConfigDetails (2, 2, 48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        double in = 0.0;
        const double out = renderVowel (p, 0.75, &in);
        REQUIRE (std::isfinite (out));
        CHECK (out > 0.1 * in);   // never silences the voice
        CHECK (out < 4.0 * in);   // never blows it up (output gain stays within reason)
    }
}

TEST_CASE ("The editor opens and closes without a host", "[plugin][editor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ZygoteTuneProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditorAndMakeActive());
    REQUIRE (editor != nullptr);
    renderVowel (p, 0.3);
    if (auto* e = dynamic_cast<ZygoteTuneEditor*> (editor.get()))
        e->refreshFromProcessor();
    CHECK (editor->getWidth() == ZygoteTuneEditor::kBaseWidth);
    editor.reset();
}

TEST_CASE ("Pitch Editing Studio edits survive a state round trip and drive the engine", "[plugin][studio]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto a = std::make_unique<zygote::ZygoteTuneProcessor>();
    auto& model = a->getStudio();
    std::vector<zygote::tune::CaptureFrame> cap;
    for (int k = 0; k < 800; ++k)
    {
        const double t = 0.5 + k * 0.0025;
        cap.push_back ({ t, (float) (t < 1.5 ? 5715.0 : 6020.0), 0.9f, -20.0f, true });
    }
    model.addCapture (cap.data(), (int) cap.size());
    model.segmentPending (a->studioSnap());
    REQUIRE (model.notes().size() == 2);
    model.setTarget (model.notes()[1].id, 6200.0);
    model.addStroke ({ { 0.6, 5700.0f, 0 }, { 0.8, 5750.0f, 0 } });
    a->setStudioEnabled (false);
    a->studioChanged();

    juce::MemoryBlock state;
    a->getStateInformation (state);
    auto b = std::make_unique<zygote::ZygoteTuneProcessor>();
    b->setStateInformation (state.getData(), (int) state.getSize());
    const auto& m2 = b->getStudio();
    REQUIRE (m2.notes().size() == 2);
    CHECK (m2.notes()[1].targetCents == 6200.0);
    CHECK (m2.notes()[1].edited);
    CHECK (m2.strokes().size() == 1);
    CHECK (m2.grid().size() == model.grid().size());
    CHECK_FALSE (b->isStudioEnabled());

    // A state without Studio data clears the Studio.
    auto c = std::make_unique<zygote::ZygoteTuneProcessor>();
    juce::MemoryBlock plain;
    c->getStateInformation (plain);
    b->setStateInformation (plain.getData(), (int) plain.getSize());
    CHECK (b->getStudio().notes().empty());
}
