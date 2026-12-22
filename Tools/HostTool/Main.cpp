// zygote_tune_host - research host: renders WAV files through any VST3 plug-in, offline, block by block, the way a DAW
// does. Used to test ZYGOTE TUNE in a host and to measure other pitch correctors on the same recordings with the same
// meters (Research/Python/run_host_comparison.py). Nothing here is part of the plug-in.
//
//   zygote_tune_host list   <plugin.vst3>                                     the plug-ins in the file (a shell has many)
//   zygote_tune_host params <plugin.vst3> [--name N]                          index, name, value as text, steps
//   zygote_tune_host render <plugin.vst3> <in.wav> <out.wav> [--name N [--cid 32 hex digits]] [--block 512] [--rate 48000]
//                           [--set "Name=text"]... [--norm "Name=0.25"]...  [--show]
//
// --set gives a value as the plug-in writes it (its own text-to-value conversion, e.g. "C", "Major", "20"); --norm a
// normalised 0..1 value. --show prints every parameter after the settings, so a run documents what it measured. The
// output is aligned with the input: the plug-in's reported latency is taken off its start.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>

#include <cstdio>
#include <cstdlib>
#include <memory>

#if defined(_WIN32)
extern "C" __declspec (dllimport) void* __stdcall GetCurrentProcess();
extern "C" __declspec (dllimport) int __stdcall TerminateProcess (void* process, unsigned int exitCode);
#endif

namespace
{
/** Ends the process at once, without unloading anything: some plug-ins hang in their unload (Windows runs every DLL's
    detach code even on _Exit), and once the output file is written there is nothing left to wait for. */
[[noreturn]] void quitNow (int code)
{
    std::fflush (stdout);
    std::fflush (stderr);
#if defined(_WIN32)
    TerminateProcess (GetCurrentProcess(), (unsigned int) code);
#endif
    std::_Exit (code);
}

juce::String argValue (const juce::StringArray& args, const juce::String& key, const juce::String& fallback = {})
{
    const int i = args.indexOf (key);
    return i >= 0 && i + 1 < args.size() ? args[i + 1] : fallback;
}

juce::StringArray argValues (const juce::StringArray& args, const juce::String& key)
{
    juce::StringArray out;
    for (int i = 0; i + 1 < args.size(); ++i)
        if (args[i] == key)
            out.add (args[i + 1]);
    return out;
}

std::unique_ptr<juce::AudioPluginInstance> load (juce::AudioPluginFormatManager& formats, const juce::String& file, const juce::String& name,
                                                 double rate, int block, const juce::String& classId = {})
{
    if (classId.length() == 32 && name.isNotEmpty())
    {
        // One class of a shell (Waves) by its VST3 class id, without asking the shell for all of its plug-ins: the
        // same hash JUCE keeps as deprecatedUid (the 16 bytes of the id, 31 * h + byte).
        juce::PluginDescription d;
        d.pluginFormatName = "VST3";
        d.fileOrIdentifier = file;
        d.name = name;
        juce::uint32 h = 0;
        for (int i = 0; i < 16; ++i)
            h = h * 31 + (juce::uint32) (char) classId.substring (2 * i, 2 * i + 2).getHexValue32();
        d.deprecatedUid = d.uniqueId = (int) h;
        juce::String error;
        auto instance = formats.createPluginInstance (d, rate, block, error);
        if (instance == nullptr)
            std::fprintf (stderr, "could not open %s: %s\n", name.toRawUTF8(), error.toRawUTF8());
        return instance;
    }
    juce::OwnedArray<juce::PluginDescription> types;
    for (auto* format : formats.getFormats())
        format->findAllTypesForFile (types, file);
    if (types.isEmpty())
    {
        std::fprintf (stderr, "no plug-in found in %s\n", file.toRawUTF8());
        return nullptr;
    }
    const juce::PluginDescription* chosen = types[0];
    if (name.isNotEmpty())
    {
        chosen = nullptr;
        for (auto* t : types)
            if (t->name.equalsIgnoreCase (name))
                chosen = t;
        if (chosen == nullptr)
        {
            std::fprintf (stderr, "no plug-in named '%s' in %s\n", name.toRawUTF8(), file.toRawUTF8());
            return nullptr;
        }
    }
    juce::String error;
    auto instance = formats.createPluginInstance (*chosen, rate, block, error);
    if (instance == nullptr)
        std::fprintf (stderr, "could not open %s: %s\n", chosen->name.toRawUTF8(), error.toRawUTF8());
    return instance;
}

juce::AudioProcessorParameter* findParameter (juce::AudioPluginInstance& p, const juce::String& name)
{
    for (auto* q : p.getParameters())
        if (q->getName (256).trim().equalsIgnoreCase (name.trim()))
            return q;
    return nullptr;
}

void printParameters (juce::AudioPluginInstance& p)
{
    for (auto* q : p.getParameters())
        std::printf ("%d\t%s\t%s\t%.6f\t%d\n", q->getParameterIndex(), q->getName (256).toRawUTF8(), q->getCurrentValueAsText().toRawUTF8(),
                     (double) q->getValue(), q->getNumSteps());
}

int render (juce::AudioPluginFormatManager& formats, const juce::StringArray& args)
{
    const juce::File in (args[3]), out (args[4]);
    juce::AudioFormatManager audio;
    audio.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (audio.createReaderFor (in));
    if (reader == nullptr)
    {
        std::fprintf (stderr, "cannot read %s\n", in.getFullPathName().toRawUTF8());
        return 2;
    }
    const double rate = argValue (args, "--rate", juce::String (reader->sampleRate)).getDoubleValue();
    const int block = juce::jmax (16, argValue (args, "--block", "512").getIntValue());
    auto plugin = load (formats, args[2], argValue (args, "--name"), rate, block, argValue (args, "--cid"));
    if (plugin == nullptr)
        return 3;

    // Stereo in and out where the plug-in allows it; a mono file feeds both channels.
    auto layout = plugin->getBusesLayout();
    if (! layout.inputBuses.isEmpty())
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    if (! plugin->setBusesLayout (layout))
    {
        layout = plugin->getBusesLayout();
        if (! layout.inputBuses.isEmpty())
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
        if (! layout.outputBuses.isEmpty())
            layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
        plugin->setBusesLayout (layout);
    }
    plugin->setNonRealtime (true);
    plugin->prepareToPlay (rate, block);

    for (const auto& kv : argValues (args, "--set"))
        if (auto* q = findParameter (*plugin, kv.upToFirstOccurrenceOf ("=", false, false)))
            q->setValueNotifyingHost (q->getValueForText (kv.fromFirstOccurrenceOf ("=", false, false)));
        else
            std::fprintf (stderr, "no parameter '%s'\n", kv.toRawUTF8());
    for (const auto& kv : argValues (args, "--norm"))
        if (auto* q = findParameter (*plugin, kv.upToFirstOccurrenceOf ("=", false, false)))
            q->setValueNotifyingHost (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        else
            std::fprintf (stderr, "no parameter '%s'\n", kv.toRawUTF8());

    const int inChannels = plugin->getTotalNumInputChannels(), outChannels = plugin->getTotalNumOutputChannels();
    const int channels = juce::jmax (inChannels, outChannels, 1);
    const auto length = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> source ((int) reader->numChannels, length);
    reader->read (&source, 0, length, 0, true, true);

    // A few silent blocks first: some plug-ins settle their parameters on the first calls.
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (channels, block);
    for (int warm = 0; warm < 4; ++warm)
    {
        buffer.clear();
        plugin->processBlock (buffer, midi);
    }
    plugin->reset();
    const int latency = plugin->getLatencySamples();
    const int total = length + latency;
    juce::AudioBuffer<float> result (juce::jmax (1, outChannels), total);
    result.clear();
    for (int start = 0; start < total; start += block)
    {
        const int n = juce::jmin (block, total - start);
        buffer.setSize (channels, n, false, false, true);
        buffer.clear();
        for (int c = 0; c < inChannels; ++c)
        {
            const int from = juce::jmin (c, source.getNumChannels() - 1);
            const int avail = juce::jlimit (0, n, length - start);
            if (avail > 0)
                buffer.copyFrom (c, 0, source, from, start, avail);
        }
        midi.clear();
        plugin->processBlock (buffer, midi);
        for (int c = 0; c < result.getNumChannels(); ++c)
            result.copyFrom (c, start, buffer, juce::jmin (c, channels - 1), 0, n);
    }
    plugin->releaseResources();

    out.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (out.createOutputStream());
    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate (rate)
                             .withNumChannels (result.getNumChannels())
                             .withBitsPerSample (32)
                             .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto writer = stream != nullptr ? wav.createWriterFor (stream, options) : nullptr;
    if (writer == nullptr)
    {
        std::fprintf (stderr, "cannot write %s\n", out.getFullPathName().toRawUTF8());
        return 4;
    }
    writer->writeFromAudioSampleBuffer (result, latency, length);
    std::printf ("rendered %d samples through %s, latency %d samples, %d in / %d out\n", length, plugin->getName().toRawUTF8(), latency, inChannels, outChannels);
    if (args.contains ("--show"))
        printParameters (*plugin);
    writer.reset();
    quitNow (0);
}
} // namespace

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;
    juce::StringArray args;
    for (int i = 0; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    if (args.size() < 3)
    {
        std::printf ("usage: zygote_tune_host list|params|render <plugin.vst3> ...\n");
        return 1;
    }
    juce::AudioPluginFormatManager formats;
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
    if (args[1] == "list")
    {
        juce::OwnedArray<juce::PluginDescription> types;
        for (auto* format : formats.getFormats())
            format->findAllTypesForFile (types, args[2]);
        for (auto* t : types)
            std::printf ("%s\t%s\t%d in / %d out\n", t->name.toRawUTF8(), t->manufacturerName.toRawUTF8(), t->numInputChannels, t->numOutputChannels);
        return types.isEmpty() ? 3 : 0;
    }
    if (args[1] == "params")
    {
        auto plugin = load (formats, args[2], argValue (args, "--name"), 48000.0, 512, argValue (args, "--cid"));
        if (plugin == nullptr)
            return 3;
        printParameters (*plugin);
        return 0;
    }
    if (args[1] == "render" && args.size() >= 5)
        return render (formats, args);
    std::printf ("usage: zygote_tune_host list|params|render <plugin.vst3> ...\n");
    return 1;
}
