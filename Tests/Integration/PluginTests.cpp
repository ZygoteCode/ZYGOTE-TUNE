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

TEST_CASE ("The plug-in exposes 97 parameters with stable identifiers", "[plugin]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ZygoteTuneProcessor p;
    CHECK (p.getParameters().size() == 97);
    for (const char* id : { params::id::mode, params::id::quality, params::id::voice, params::id::retune, params::id::flex,
                            params::id::stabilizer, params::id::vibrato, params::id::formantShift, params::id::midiMode, params::id::bypass,
                            params::id::vibratoOn, params::id::outOfControl, params::id::rescue, params::id::rescueAmount, params::id::rescueHold,
                            params::id::rescueLearn, params::id::rescueGuide, params::id::rescueAuto, params::id::smartNotes, params::id::listenTrack,
                            params::id::trackTuning })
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

TEST_CASE ("A session saved before 0.5.0 keeps the engine of 0.4.1 until it is moved to the new core", "[plugin][state][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    // The chunk of a session as 0.4.1 saved it: its version, no word about the core.
    auto chunkFrom = [] (ZygoteTuneProcessor& p, const char* version, bool dropCore) {
        juce::MemoryBlock chunk;
        p.getStateInformation (chunk);
        auto xml = juce::AudioProcessor::getXmlFromBinary (chunk.getData(), (int) chunk.getSize());
        REQUIRE (xml != nullptr);
        xml->setAttribute ("pluginVersion", version);
        if (dropCore)
        {
            xml->removeAttribute ("legacyCore");
            xml->removeAttribute ("legacyVersion");
        }
        juce::MemoryBlock out;
        juce::AudioProcessor::copyXmlToBinary (*xml, out);
        return out;
    };
    // The processors live on the heap: several of them do not fit on the stack.
    auto freshOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& fresh = *freshOwner;
    CHECK (! fresh.isLegacyCore());

    const auto old = chunkFrom (fresh, "0.4.1", true);
    auto aOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& a = *aOwner;
    a.setStateInformation (old.getData(), (int) old.getSize());
    CHECK (a.isLegacyCore());
    CHECK (a.getLegacyVersion() == "0.4.1");
    a.setPlayConfigDetails (2, 2, 48000.0, 256);
    a.prepareToPlay (48000.0, 256);
    CHECK (a.getEngine().getConfiguration().legacy041);

    // Saved again by this version, it still opens with the old engine.
    juce::MemoryBlock again;
    a.getStateInformation (again);
    auto bOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& b = *bOwner;
    b.setStateInformation (again.getData(), (int) again.getSize());
    CHECK (b.isLegacyCore());
    CHECK (b.getLegacyVersion() == "0.4.1");

    // Moved to the new core and saved: it stays there.
    b.useNewCore();
    CHECK (! b.isLegacyCore());
    juce::MemoryBlock moved;
    b.getStateInformation (moved);
    auto cOwner = std::make_unique<ZygoteTuneProcessor>();
    cOwner->setStateInformation (moved.getData(), (int) moved.getSize());
    CHECK (! cOwner->isLegacyCore());

    // Sessions of 0.5.0 and later never get the old engine, nor do 1.x ones.
    for (const char* version : { "0.5.0", "0.6.0", "1.0.0" })
    {
        const auto chunk = chunkFrom (fresh, version, true);
        auto d = std::make_unique<ZygoteTuneProcessor>();
        d->setStateInformation (chunk.getData(), (int) chunk.getSize());
        INFO (version);
        CHECK (! d->isLegacyCore());
    }
    CHECK (ZygoteTuneProcessor::isBefore050 ("0.4.9"));
    CHECK (ZygoteTuneProcessor::isBefore050 (""));
    CHECK (! ZygoteTuneProcessor::isBefore050 ("0.10.0"));
}

TEST_CASE ("A session saved by 0.5.0 - 0.7.0 keeps its sound and gets nothing new by itself", "[plugin][state][legacy]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto freshOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& fresh = *freshOwner;
    const auto isOn = [] (ZygoteTuneProcessor& p, const char* id) { return p.getState().getRawParameterValue (id)->load() > 0.5f; };
    for (const char* id : params::kSince080)
        CHECK (isOn (fresh, id));
    CHECK (! fresh.isOlderSound());

    // The chunk as 0.7.0 wrote it: its version, the core it says, none of what came later.
    juce::MemoryBlock chunk, old;
    setParam (fresh, params::id::retune, 33.0f);
    fresh.getStateInformation (chunk);
    auto xml = juce::AudioProcessor::getXmlFromBinary (chunk.getData(), (int) chunk.getSize());
    REQUIRE (xml != nullptr);
    xml->setAttribute ("pluginVersion", "0.7.0");
    for (const char* a : { "olderSound", "songMemory", "legacyVersion" })
        xml->removeAttribute (a);
    for (const char* id : params::kSince080)
        xml->removeChildElement (xml->getChildByAttribute ("id", id), true);
    juce::AudioProcessor::copyXmlToBinary (*xml, old);

    auto aOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& a = *aOwner;
    a.setStateInformation (old.getData(), (int) old.getSize());
    CHECK (a.isOlderSound());
    CHECK (! a.isLegacyCore());
    CHECK (a.getLegacyVersion() == "0.7.0");
    CHECK (std::abs (a.getState().getRawParameterValue (params::id::retune)->load() - 33.0f) < 0.01f);
    for (const char* id : params::kSince080)
        CHECK (! isOn (a, id));
    a.setPlayConfigDetails (2, 2, 48000.0, 512);
    a.prepareToPlay (48000.0, 512);
    CHECK (a.getEngine().getConfiguration().sound070);
    CHECK (std::isfinite (renderVowel (a)));

    // Saved again by this version it is still the same; moved to the new sound it stays there.
    juce::MemoryBlock again;
    a.getStateInformation (again);
    auto bOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& b = *bOwner;
    b.setStateInformation (again.getData(), (int) again.getSize());
    CHECK (b.isOlderSound());
    CHECK (b.getLegacyVersion() == "0.7.0");
    b.useNewCore();
    CHECK (! b.isOlderSound());
    b.getStateInformation (again);
    a.setStateInformation (again.getData(), (int) again.getSize());
    CHECK (! a.isOlderSound());

    // A preset is a way to sound: how the song is read belongs to the session.
    REQUIRE (! b.getPresetManager().getPresets().empty());
    CHECK (b.getPresetManager().load (0));
    for (const char* id : params::kSince080)
        CHECK (! isOn (b, id));
}

TEST_CASE ("The backing track is heard through the side-chain, and what is known of the song is saved", "[plugin][state][track]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    // Chords of A minor, 14 cents sharp, in the second input; a voice in the first.
    const auto play = [] (ZygoteTuneProcessor& p, double seconds) {
        juce::AudioBuffer<float> buf (4, 512);
        juce::MidiBuffer midi;
        static constexpr int kChords[4][4] { { 45, 57, 60, 64 }, { 41, 53, 57, 60 }, { 40, 52, 56, 59 }, { 45, 57, 60, 64 } };
        double phase = 0.0;
        long long n = 0;
        for (int b = 0; b < (int) (seconds * 48000.0 / 512.0); ++b)
        {
            for (int i = 0; i < 512; ++i, ++n)
            {
                const double t = (double) n / 48000.0, inside = std::fmod (t, 1.0);
                double x = 0.0;
                for (int note : kChords[(int) t % 4])
                    for (int h = 1; h <= 5; ++h)
                        x += 0.05 / h * std::sin (2.0 * juce::MathConstants<double>::pi * h * 440.0 * std::exp2 ((note - 69 + 0.14) / 12.0) * inside) * std::min (1.0, 50.0 * inside) * std::min (1.0, 50.0 * (1.0 - inside));
                phase += 2.0 * juce::MathConstants<double>::pi * 220.0 * std::exp2 (((int) (2.0 * t) % 3 * 2 + 0.14) / 12.0) / 48000.0;
                double v = 0.0;
                for (int k = 1; k < 12; ++k)
                    v += std::sin (k * phase) / k;
                buf.setSample (0, i, (float) (0.1 * v));
                buf.setSample (1, i, (float) (0.1 * v));
                buf.setSample (2, i, (float) x);
                buf.setSample (3, i, (float) x);
            }
            p.processBlock (buf, midi);
        }
    };
    const auto connected = [] (ZygoteTuneProcessor& p) {
        auto layout = p.getBusesLayout();
        layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
        REQUIRE (p.setBusesLayout (layout));
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
    };
    auto aOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& a = *aOwner;
    connected (a);
    play (a, 12.0);
    tune::ZviaStatus s;
    a.getEngine().readStatus (s);
    CHECK (a.isGuideConnected());
    CHECK (s.trackHeard);
    CHECK ((s.trackKey == 12 + 9 || s.trackKey == 0)); // A minor, or C major with the same notes
    CHECK (std::abs (s.trackCents - 14.0) < 3.0);
    CHECK (s.songRead);

    juce::MemoryBlock chunk;
    a.getStateInformation (chunk);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (chunk.getData(), (int) chunk.getSize());
    REQUIRE (xml != nullptr);
    CHECK (xml->getStringAttribute ("songMemory").isNotEmpty());
    auto bOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& b = *bOwner;
    b.setStateInformation (chunk.getData(), (int) chunk.getSize());
    connected (b);
    play (b, 0.8);
    b.getEngine().readStatus (s);
    CHECK (s.trackHeard);
    CHECK (std::abs (s.trackCents - 14.0) < 3.0);

    // A memory that makes no sense is as good as none.
    for (const char* broken : { "xx", "4.AQAA", "" })
    {
        auto bad = std::make_unique<juce::XmlElement> (*xml);
        bad->setAttribute ("songMemory", broken);
        juce::MemoryBlock out;
        juce::AudioProcessor::copyXmlToBinary (*bad, out);
        auto cOwner = std::make_unique<ZygoteTuneProcessor>();
        cOwner->setStateInformation (out.getData(), (int) out.getSize());
        cOwner->setPlayConfigDetails (2, 2, 48000.0, 512);
        cOwner->prepareToPlay (48000.0, 512);
        CHECK (std::isfinite (renderVowel (*cOwner, 0.3)));
    }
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

namespace
{
/** Every component below c, c included. */
void collect (juce::Component& c, std::vector<juce::Component*>& into)
{
    into.push_back (&c);
    for (auto* child : c.getChildren())
        collect (*child, into);
}

juce::Slider* findSlider (juce::Component& root, const juce::String& title)
{
    std::vector<juce::Component*> all;
    collect (root, all);
    for (auto* c : all)
        if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->getTitle() == title && s->isShowing())
            return s;
    for (auto* c : all) // without a desktop window nothing "shows"
        if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->getTitle() == title)
            return s;
    return nullptr;
}

/** A real drag with the mouse, upwards by `pixels`. */
void drag (juce::Slider& s, float pixels)
{
    const auto at = [&s] (float dy, bool dragged) {
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> down ((float) s.getWidth() * 0.5f, (float) s.getHeight() * 0.4f);
        using M = juce::MouseInputSource;
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), down.translated (0.0f, -dy), juce::ModifierKeys::leftButtonModifier, M::defaultPressure,
                                 M::defaultOrientation, M::defaultRotation, M::defaultTiltX, M::defaultTiltY, &s, &s, now, down, now, 1, dragged);
    };
    s.mouseDown (at (0.0f, false));
    for (int k = 1; k <= 10; ++k)
        s.mouseDrag (at (pixels * (float) k / 10.0f, true));
    s.mouseUp (at (pixels, true));
}

float valueOf (ZygoteTuneProcessor& p, const char* id) { return p.getState().getRawParameterValue (id)->load(); }

void setValue (ZygoteTuneProcessor& p, const char* id, float v)
{
    auto* q = p.getState().getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

/** Adds a voice-like tone at f0 to some channels. */
void addTone (juce::AudioBuffer<float>& b, int firstChannel, int channels, double f0, double& phase, float gain)
{
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        phase += f0 / 48000.0;
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin (juce::MathConstants<double>::twoPi * h * phase) / h;
        for (int c = 0; c < channels; ++c)
            b.addSample (firstChannel + c, i, gain * (float) v);
    }
}
} // namespace

TEST_CASE ("READ TAKE: a captured take is read with its backing track, saved, and played as it was meant", "[plugin][studio][track]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    struct Transport final : juce::AudioPlayHead
    {
        long long samples = 0;
        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (true);
            p.setTimeInSamples (samples);
            return p;
        }
    };
    // Sung 65 cents flat over chords of E flat major. Nobody sets a key.
    static constexpr int kTune[] { 63, 65, 67, 68, 70, 68, 67, 65, 63, 67, 70, 75, 74, 72, 70, 68, 67, 65, 63, 63 };
    static constexpr int kChords[4][3] { { 51, 58, 67 }, { 44, 60, 63 }, { 46, 62, 65 }, { 51, 58, 67 } };
    const auto play = [] (ZygoteTuneProcessor& p, Transport& transport, bool withTrack, std::vector<double>* targets) {
        juce::AudioBuffer<float> buf (4, 480);
        juce::MidiBuffer midi;
        double phase = 0.0;
        std::vector<tune::CorrectionFrame> frames;
        for (int b = 0; b < 1000; ++b) // ten seconds, half a second each note
        {
            for (int i = 0; i < 480; ++i)
            {
                const double t = (double) (transport.samples + i) / 48000.0, inside = std::fmod (t, 0.5), bar = std::fmod (t, 1.0);
                phase += 2.0 * juce::MathConstants<double>::pi * 440.0 * std::exp2 ((kTune[std::min (19, (int) (2.0 * t))] - 69 - 0.65) / 12.0) / 48000.0;
                double v = 0.0, x = 0.0;
                for (int k = 1; k < 12; ++k)
                    v += std::sin (k * phase) / k;
                v *= 0.1 * std::clamp (50.0 * std::min (inside, 0.42 - inside), 0.0, 1.0);
                for (int note : kChords[(int) t % 4])
                    for (int h = 1; h <= 5; ++h)
                        x += 0.05 / h * std::sin (2.0 * juce::MathConstants<double>::pi * h * 440.0 * std::exp2 ((note - 69) / 12.0) * bar);
                buf.setSample (0, i, (float) v);
                buf.setSample (1, i, (float) v);
                buf.setSample (2, i, withTrack ? (float) x : 0.0f);
                buf.setSample (3, i, withTrack ? (float) x : 0.0f);
            }
            p.processBlock (buf, midi);
            transport.samples += 480;
            if (b % 10 == 9)
                p.pollStudio();
            for (tune::CorrectionFrame f; p.getEngine().popFrame (f);)
                if (targets != nullptr && f.voiced)
                    if (const double t = (double) f.time / 48000.0; std::abs (std::fmod (t, 0.5) - 0.2) < 0.05)
                        (*targets)[(std::size_t) std::min (19, (int) (2.0 * t))] = f.targetCents;
        }
    };
    const auto prepare = [] (ZygoteTuneProcessor& p, Transport& transport) {
        auto layout = p.getBusesLayout();
        layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
        REQUIRE (p.setBusesLayout (layout));
        p.setPlayHead (&transport);
        setParam (p, params::id::smartNotes, 0.0f); // the engine alone would take the nearest note
        p.setRateAndBufferSizeDetails (48000.0, 480);
        p.prepareToPlay (48000.0, 480);
    };
    auto aOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& a = *aOwner;
    Transport first;
    prepare (a, first);
    a.setCaptureArmed (true);
    play (a, first, true, nullptr);
    a.setCaptureArmed (false);
    for (int k = 0; k < 3; ++k)
        a.pollStudio();
    REQUIRE (a.getStudio().notes().size() == 20);
    CHECK (a.getStudio().track().size() > 190);
    CHECK (a.getStudio().readCount() == 0);

    {
        std::unique_ptr<juce::AudioProcessorEditor> base (a.createEditorAndMakeActive());
        auto* editor = dynamic_cast<ZygoteTuneEditor*> (base.get());
        REQUIRE (editor != nullptr);
        editor->setSize (1180, 860);
        editor->showStudioView (true);
        editor->refreshFromProcessor();
        std::vector<juce::Component*> all;
        collect (*editor, all);
        juce::TextButton* button = nullptr;
        for (auto* c : all)
            if (auto* t = dynamic_cast<juce::TextButton*> (c); t != nullptr && t->getButtonText() == "READ TAKE")
                button = t;
        REQUIRE (button != nullptr);
        CHECK (button->isVisible());
        CHECK (button->getWidth() > 60);
        REQUIRE (button->isEnabled());
        button->onClick();
    }
    for (int k = 0; k < 600 && a.isReadingTake(); ++k)
        juce::Thread::sleep (50);
    REQUIRE_FALSE (a.isReadingTake());
    a.pollStudio();
    CHECK (a.getStudio().readCount() == 20);
    for (std::size_t k = 0; k < a.getStudio().notes().size(); ++k)
        CHECK (a.getStudio().notes()[k].meant == kTune[k]);

    // Saved, opened again and played from the beginning: every note goes where it was meant to go.
    juce::MemoryBlock chunk;
    a.getStateInformation (chunk);
    auto bOwner = std::make_unique<ZygoteTuneProcessor>();
    auto& b = *bOwner;
    b.setStateInformation (chunk.getData(), (int) chunk.getSize());
    CHECK (b.getStudio().readCount() == 20);
    CHECK (b.getStudio().track().size() == a.getStudio().track().size());
    Transport second;
    prepare (b, second);
    std::vector<double> targets (20, 0.0);
    play (b, second, false, &targets);
    int right = 0;
    for (std::size_t k = 0; k < 19; ++k) // the last one is still inside the latency
        right += std::abs (targets[k] - 100.0 * kTune[k]) < 5.0 ? 1 : 0;
    CHECK (right == 19);

    // Closed in the middle of a reading: it waits for the answer and nothing breaks.
    b.readTake();
    bOwner.reset();
}

TEST_CASE ("The knobs move their parameters in both views, and a mode leaves Formant alone", "[plugin][editor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto p = std::make_unique<ZygoteTuneProcessor>();
    p->setPlayConfigDetails (2, 2, 48000.0, 512);
    p->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    auto* e = dynamic_cast<ZygoteTuneEditor*> (editor.get());
    REQUIRE (e != nullptr);
    for (bool advanced : { false, true, false })
    {
        CAPTURE (advanced);
        e->setAdvanced (advanced);
        CHECK (e->isAdvanced() == advanced);
        e->refreshFromProcessor();
        for (auto [title, id] : { std::pair<const char*, const char*> { "Formant", params::id::formantShift }, std::pair<const char*, const char*> { "Retune", params::id::retune },
                                  std::pair<const char*, const char*> { "Humanize", params::id::humanize } })
        {
            CAPTURE (title);
            auto* s = findSlider (*editor, title);
            REQUIRE (s != nullptr);
            REQUIRE (s->getWidth() > 60);
            s->setValue (0.0, juce::sendNotificationSync);
            drag (*s, 50.0f);
            const float up = valueOf (*p, id);
            CHECK (up > 0.0f);
            drag (*s, -90.0f);
            CHECK (valueOf (*p, id) < up);
        }
    }
    for (int t = 0; t < e->getNumAdvancedTabs(); ++t)
    {
        e->showAdvancedTab (t);
        e->refreshFromProcessor();
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 0.25f);
        CHECK (image.isValid());
    }

    setValue (*p, params::id::formantShift, 300.0f);
    setValue (*p, params::id::vibratoOn, 0.0f);
    for (int m = 0; m < (int) params::Mode::Count; ++m)
        params::applyModeDefaults (p->getState(), (params::Mode) m);
    CHECK (std::abs (valueOf (*p, params::id::formantShift) - 300.0f) < 0.2f);
    CHECK (valueOf (*p, params::id::vibratoOn) < 0.5f);
    editor.reset();
}

TEST_CASE ("The Guide input drives Rescue and is never heard", "[plugin][guide]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::vector<juce::AudioBuffer<float>> outs;
    std::vector<int> notes;
    for (int run = 0; run < 3; ++run) // no guide connected; connected but Rescue off; both
    {
        auto p = std::make_unique<ZygoteTuneProcessor>();
        auto layout = p->getBusesLayout();
        REQUIRE (layout.inputBuses.size() == 2);
        CHECK (layout.inputBuses[1].isDisabled()); // off until the host connects it
        if (run > 0)
        {
            layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
            REQUIRE (p->setBusesLayout (layout));
        }
        setValue (*p, params::id::rescue, run == 2 ? 1.0f : 0.0f);
        setValue (*p, params::id::rescueGuide, 1.0f);
        p->prepareToPlay (48000.0, 512);
        const int channels = run > 0 ? 4 : 2;
        juce::AudioBuffer<float> b (channels, 512), all (2, 512 * 220);
        juce::MidiBuffer midi;
        double phase = 0.0, guidePhase = 0.0;
        tune::CorrectionFrame f, last;
        for (int k = 0; k < 220; ++k)
        {
            b.clear();
            addTone (b, 0, 2, 277.18 * std::exp2 (0.4 / 12.0), phase, 0.08f); // C#4 + 40 cents
            if (run > 0)
                addTone (b, 2, 2, 659.26, guidePhase, 0.08f); // the guide plays E5
            p->processBlock (b, midi);
            for (int c = 0; c < 2; ++c)
                all.copyFrom (c, 512 * k, b, c, 0, 512);
            while (p->getEngine().popFrame (f))
                if (f.voiced)
                    last = f;
        }
        CHECK (p->isGuideConnected() == (run > 0));
        notes.push_back ((int) std::lround (last.targetCents / 100.0));
        outs.push_back (std::move (all));
    }
    CHECK (notes == std::vector<int> { 61, 61, 64 });
    double same = 0.0;
    for (int i = 0; i < outs[0].getNumSamples(); ++i)
        same = std::max (same, (double) std::abs (outs[0].getSample (0, i) - outs[1].getSample (0, i)));
    CHECK (same == 0.0);
}

TEST_CASE ("FIND KEY listens and sets the key once", "[plugin][key]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto p = std::make_unique<ZygoteTuneProcessor>();
    p->setPlayConfigDetails (2, 2, 48000.0, 480);
    p->prepareToPlay (48000.0, 480);
    p->setKeySearch (true);
    CHECK (p->isSearchingKey());
    // G major: a tune around G4 with its triad, F sharp included.
    const int tune[] { 67, 71, 74, 71, 67, 69, 71, 72, 74, 76, 74, 72, 71, 69, 67, 66, 67, 71, 69, 67, 74, 71, 67, 67, 66, 69, 67 };
    juce::AudioBuffer<float> b (2, 480);
    juce::MidiBuffer midi;
    double phase = 0.0;
    for (int n : tune)
        for (int k = 0; k < 36; ++k)
        {
            b.clear();
            if (k < 32)
                addTone (b, 0, 2, 440.0 * std::exp2 ((n - 69) / 12.0), phase, 0.08f);
            p->processBlock (b, midi);
            p->pollKeySearch();
        }
    CHECK_FALSE (p->isSearchingKey());
    CHECK (std::lround (valueOf (*p, params::id::key)) == 7);
    CHECK (std::lround (valueOf (*p, params::id::scale)) == 1);
    CHECK (p->secondsSinceKeyFound() < 60.0);

    // Another song, sung 40 cents sharp in F minor, with G major set: the key that is set does not decide which one is heard.
    p->forgetSong();
    p->setKeySearch (true);
    p->pollKeySearch();
    CHECK (p->isSearchingKey());
    const int other[] { 65, 68, 72, 73, 72, 70, 68, 67, 65, 60, 65, 67, 68, 70, 72, 73, 75, 73, 72, 70, 68, 67, 64, 65, 68, 67, 65, 60, 65 };
    for (int round = 0; round < 2 && p->isSearchingKey(); ++round)
        for (int n : other)
            for (int k = 0; k < 36; ++k)
            {
                b.clear();
                if (k < 32)
                    addTone (b, 0, 2, 440.0 * std::exp2 ((n + 0.4 - 69) / 12.0), phase, 0.08f);
                p->processBlock (b, midi);
                p->pollKeySearch();
            }
    CHECK_FALSE (p->isSearchingKey());
    const auto key = std::lround (valueOf (*p, params::id::key)), scale = std::lround (valueOf (*p, params::id::scale));
    CHECK (((key == 5 && scale == 2) || (key == 8 && scale == 1))); // F minor, or A flat major with the same notes

    // Asked again with that key set: what it knows already is not what is wanted.
    p->setKeySearch (true);
    for (int k = 0; k < 40; ++k)
        p->pollKeySearch();
    CHECK (p->isSearchingKey());
    CHECK (p->getKeyGuess().notes == 0);
    p->setKeySearch (false);
}
