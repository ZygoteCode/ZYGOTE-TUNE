#include "PluginProcessor/PluginProcessor.h"

#include "DSP/HarmonicContext/Tunings.h"
#include "PluginEditor/PluginEditor.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote
{
ZygoteTuneProcessor::ZygoteTuneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Guide", juce::AudioChannelSet::stereo(), false) // Rescue: the melody to follow
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, &undoManager, "ZYGOTE_TUNE", params::createLayout()),
      reader (state)
{
    activeConfig = reader.configuration();
    studioPlans = std::make_unique<tune::SnapshotBuffer<tune::StudioPlan>>();
    zvia.setStudioPlans (studioPlans.get());
    captureScratch.reserve (16384);
    startTimerHz (10);
}

ZygoteTuneProcessor::~ZygoteTuneProcessor()
{
    stopTimer();
}

presets::PresetManager& ZygoteTuneProcessor::getPresetManager()
{
    if (presetManager == nullptr)
        presetManager = std::make_unique<presets::PresetManager> (state);
    return *presetManager;
}

juce::AudioProcessorParameter* ZygoteTuneProcessor::getBypassParameter() const
{
    return state.getParameter (params::id::bypass);
}

bool ZygoteTuneProcessor::isBefore050 (const juce::String& version)
{
    const auto parts = juce::StringArray::fromTokens (version.trim(), ".", {});
    if (parts.size() < 2)
        return true;
    const int major = parts[0].getIntValue(), minor = parts[1].getIntValue();
    return major == 0 && minor < 5;
}

void ZygoteTuneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    currentBlock = samplesPerBlock;
    activeConfig = reader.configuration();
    activeConfig.legacy041 = legacyCore.load (std::memory_order_relaxed);
    zvia.setParameters (reader.read());
    zvia.prepare (sampleRate, samplesPerBlock, std::max (1, getMainBusNumInputChannels()), activeConfig);
    setLatencySamples (zvia.getLatencySamples());
    preparedOnce = true;
}

void ZygoteTuneProcessor::reconfigure (const tune::ZviaConfiguration& c)
{
    suspendProcessing (true);
    activeConfig = c;
    zvia.setParameters (reader.read());
    zvia.prepare (currentRate, currentBlock, std::max (1, getMainBusNumInputChannels()), c);
    setLatencySamples (zvia.getLatencySamples());
    suspendProcessing (false);
}

void ZygoteTuneProcessor::setKeySearch (bool on)
{
    keySearch = on;
    if (! on)
        return;
    // The plug-in has been listening all along: a key it is sure of is set at once. Asked again with that key
    // already set, it starts from nothing.
    tune::ZviaStatus s;
    zvia.readStatus (s);
    const auto current = reader.read().correction;
    const bool isNew = current.keyRoot != s.key.top[0].root || current.scaleMask != tune::kScales[s.key.top[0].minor ? 2 : 1].mask;
    if (! s.key.confident || ! isNew)
        zvia.resetKeyDetection();
}

void ZygoteTuneProcessor::pollKeySearch()
{
    if (keySearch && applyDetectedKey())
    {
        keySearch = false;
        keyFoundAt = juce::Time::getMillisecondCounterHiRes();
    }
}

void ZygoteTuneProcessor::timerCallback()
{
    pollStudio();
    pollKeySearch();
    if (! preparedOnce)
        return;
    auto c = reader.configuration();
    c.legacy041 = legacyCore.load (std::memory_order_relaxed);
    if (c.quality != activeConfig.quality || c.minHz != activeConfig.minHz || c.maxHz != activeConfig.maxHz || c.engine != activeConfig.engine
        || c.legacy041 != activeConfig.legacy041 || c.lowestLatency != activeConfig.lowestLatency)
        reconfigure (c);
}

bool ZygoteTuneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out)
        return false;
    if (layouts.inputBuses.size() > 1)
        if (const auto& guide = layouts.inputBuses.getReference (1); ! guide.isDisabled() && guide != juce::AudioChannelSet::mono() && guide != juce::AudioChannelSet::stereo())
            return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void ZygoteTuneProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int channel = reader.midiChannel();
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (channel != 0 && msg.getChannel() != channel)
            continue;
        if (msg.isNoteOn())
        {
            held.set ((std::size_t) msg.getNoteNumber());
            velocities[(std::size_t) msg.getNoteNumber()] = msg.getFloatVelocity();
        }
        else if (msg.isNoteOff())
            held.reset ((std::size_t) msg.getNoteNumber());
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
            held.reset();
    }
    std::uint64_t lo = 0, hi = 0;
    for (int n = 0; n < 64; ++n)
    {
        if (held.test ((std::size_t) n))
            lo |= (std::uint64_t) 1 << n;
        if (held.test ((std::size_t) n + 64))
            hi |= (std::uint64_t) 1 << n;
    }
    heldLo.store (lo, std::memory_order_relaxed);
    heldHi.store (hi, std::memory_order_relaxed);

    // Host MIDI plus the virtual keyboard targets; the highest held velocity for the velocity mode.
    std::bitset<128> targets = held | getVirtualNotes();
    double maxVelocity = 0.0;
    for (int n = 0; n < 128; ++n)
        if (held.test ((std::size_t) n))
            maxVelocity = std::max (maxVelocity, (double) velocities[(std::size_t) n]);
    if ((targets & ~held).any())
        maxVelocity = 1.0; // virtual notes play at full velocity
    double bpm = 0.0, seconds = 0.0;
    bool playing = false;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            if (const auto b = pos->getBpm())
                bpm = *b;
            playing = pos->getIsPlaying();
            if (const auto ts = pos->getTimeInSamples())
                seconds = (double) *ts / currentRate;
            else if (const auto tsec = pos->getTimeInSeconds())
                seconds = *tsec;
        }
    hostPlaying.store (playing, std::memory_order_relaxed);
    hostSeconds.store (seconds, std::memory_order_relaxed);
    zvia.setTimeline (playing, seconds);

    const int mainIn = getMainBusNumInputChannels();
    const int numCh = std::min (buffer.getNumChannels(), mainIn);
    for (int c = mainIn; c < std::min (getMainBusNumOutputChannels(), buffer.getNumChannels()); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());
    // The guide sits behind the main channels; the engine reads it and never writes to it.
    const int guideChannels = getBusCount (true) > 1 ? std::min (getChannelCountOfBus (true, 1), buffer.getNumChannels() - mainIn) : 0;
    guideConnected.store (guideChannels > 0, std::memory_order_relaxed);

    zvia.setHeldNotes (targets);
    zvia.setHeldVelocity (targets.any() ? maxVelocity : 1.0);
    auto engineParameters = reader.read (bpm);
    if (reader.tuningIndex() == tune::kCustomTuning)
        for (std::size_t k = 0; k < 12; ++k)
            engineParameters.tuning.cents[k] = customTuning[k].load (std::memory_order_relaxed);
    zvia.setParameters (engineParameters);
    const long long blockStart = zvia.getSampleIndex();
    zvia.process (buffer.getArrayOfWritePointers(), numCh, buffer.getNumSamples(),
                  guideChannels > 0 ? buffer.getArrayOfReadPointers() + mainIn : nullptr, guideChannels);

    // MIDI Out: the melody as notes, at the sample where it is heard. The MIDI that came in has been read above and does
    // not pass through.
    midi.clear();
    tune::MelodyEvent events[64];
    for (int n; (n = zvia.popMelodyEvents (blockStart + buffer.getNumSamples(), events, 64)) > 0;)
        for (int i = 0; i < n; ++i)
        {
            const auto& e = events[i];
            const int at = (int) juce::jlimit<long long> (0, buffer.getNumSamples() - 1, e.sample - blockStart);
            midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.note, (juce::uint8) e.velocity) : juce::MidiMessage::noteOff (1, e.note), at);
        }
}

std::bitset<128> ZygoteTuneProcessor::getHeldNotes() const noexcept
{
    std::bitset<128> b;
    const auto lo = heldLo.load (std::memory_order_relaxed), hi = heldHi.load (std::memory_order_relaxed);
    for (int n = 0; n < 64; ++n)
    {
        b[(std::size_t) n] = (lo >> n) & 1u;
        b[(std::size_t) n + 64] = (hi >> n) & 1u;
    }
    return b;
}

void ZygoteTuneProcessor::toggleVirtualNote (int note) noexcept
{
    if (note < 0 || note > 127)
        return;
    auto& word = note < 64 ? virtualLo : virtualHi;
    word.fetch_xor ((std::uint64_t) 1 << (note % 64), std::memory_order_relaxed);
}

std::bitset<128> ZygoteTuneProcessor::getVirtualNotes() const noexcept
{
    std::bitset<128> b;
    const auto lo = virtualLo.load (std::memory_order_relaxed), hi = virtualHi.load (std::memory_order_relaxed);
    for (int n = 0; n < 64; ++n)
    {
        b[(std::size_t) n] = (lo >> n) & 1u;
        b[(std::size_t) n + 64] = (hi >> n) & 1u;
    }
    return b;
}

bool ZygoteTuneProcessor::applyDetectedKey()
{
    tune::ZviaStatus s;
    zvia.readStatus (s);
    if (! s.key.confident)
        return false;
    const auto& k = s.key.top[0];
    const int scaleIndex = k.minor ? 2 : 1; // Natural Minor / Major
    for (auto [pidName, value] : { std::pair<const char*, float> { params::id::key, (float) k.root },
                                   std::pair<const char*, float> { params::id::scale, (float) scaleIndex } })
        if (auto* p = state.getParameter (pidName))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    params::applyScale (state, scaleIndex, k.root);
    return true;
}

void ZygoteTuneProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    copy.setProperty ("stateVersion", params::kStateVersion, nullptr);
    copy.setProperty ("pluginVersion", ZYGOTE_VERSION_STRING, nullptr);
    copy.setProperty ("legacyCore", legacyCore.load (std::memory_order_relaxed), nullptr);
    {
        juce::StringArray cents;
        for (const auto& c : customTuning)
            cents.add (juce::String (c.load (std::memory_order_relaxed), 4));
        copy.setProperty ("customTuning", cents.joinIntoString (","), nullptr);
        copy.setProperty ("customTuningName", customTuningName, nullptr);
    }
    if (legacyCore.load (std::memory_order_relaxed))
        copy.setProperty ("legacyVersion", legacyVersion, nullptr);
    if (juce::MessageManager::existsAndIsCurrentThread())
        refreshStudioCache (true);
    {
        const juce::ScopedLock sl (studioCacheLock);
        if (studioCache.getSize() > 0)
        {
            juce::ValueTree st ("STUDIO");
            st.setProperty ("enabled", studioEnabled, nullptr);
            st.setProperty ("data", studioCache.toBase64Encoding(), nullptr);
            copy.appendChild (st, nullptr);
        }
    }
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZygoteTuneProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            juce::MemoryBlock blob;
            bool enabled = true;
            if (const auto st = tree.getChildWithName ("STUDIO"); st.isValid())
            {
                enabled = (bool) st.getProperty ("enabled", true);
                blob.fromBase64Encoding (st.getProperty ("data").toString());
                tree.removeChild (st, nullptr);
            }
            // A session saved before 0.5.0 keeps the engine it was made with until the user moves it on; one saved
            // since then says which engine it uses.
            const auto version = tree.getProperty ("pluginVersion").toString();
            const bool legacy = tree.hasProperty ("legacyCore") ? (bool) tree.getProperty ("legacyCore") : isBefore050 (version);
            legacyVersion = legacy ? (tree.hasProperty ("legacyVersion") ? tree.getProperty ("legacyVersion").toString() : version) : juce::String();
            legacyCore.store (legacy, std::memory_order_relaxed);
            {
                const auto cents = juce::StringArray::fromTokens (tree.getProperty ("customTuning").toString(), ",", {});
                for (int k = 0; k < 12; ++k)
                    customTuning[(std::size_t) k].store (k < cents.size() ? cents[k].getFloatValue() : 0.0f, std::memory_order_relaxed);
                customTuningName = tree.getProperty ("customTuningName").toString();
            }
            for (const char* key : { "legacyCore", "legacyVersion", "pluginVersion", "stateVersion", "customTuning", "customTuningName" })
                tree.removeProperty (key, nullptr);
            state.replaceState (tree);
            if (juce::MessageManager::existsAndIsCurrentThread())
            {
                applyStudioBlob (blob, enabled);
            }
            else
            {
                const juce::ScopedLock sl (studioCacheLock);
                pendingStudio = blob;
                pendingStudioEnabled = enabled;
                pendingStudioValid = true;
            }
        }
}

// Pitch Editing Studio -------------------------------------------------------------------------------

tune::StudioModel::Snap ZygoteTuneProcessor::studioSnap() const
{
    const auto s = reader.read().correction;
    tune::StudioModel::Snap snap;
    snap.mask = tune::absoluteMask (s.scaleMask, s.keyRoot);
    snap.referenceOffset = 1200.0 * std::log2 (std::clamp (s.referenceHz, 380.0, 500.0) / 440.0);
    return snap;
}

void ZygoteTuneProcessor::setStudioEnabled (bool on)
{
    studioEnabled = on;
    publishStudio();
}

void ZygoteTuneProcessor::setCaptureArmed (bool on)
{
    captureArmed = on;
    zvia.setCaptureEnabled (on);
}

void ZygoteTuneProcessor::studioChanged()
{
    publishStudio();
}

void ZygoteTuneProcessor::publishStudio()
{
    if (studio.revision() == publishedRevision && studioEnabled == publishedEnabled)
        return;
    auto& plan = studioPlans->beginWrite();
    studio.buildPlan (plan, studioEnabled);
    studioPlans->endWrite();
    publishedRevision = studio.revision();
    publishedEnabled = studioEnabled;
}

void ZygoteTuneProcessor::refreshStudioCache (bool force)
{
    if (! force && studio.revision() == cachedRevision)
        return;
    juce::MemoryBlock compressed;
    if (! studio.grid().empty() || ! studio.notes().empty() || ! studio.strokes().empty())
    {
        const auto raw = studio.serialise();
        juce::MemoryOutputStream mos (compressed, false);
        juce::GZIPCompressorOutputStream gz (mos, 6);
        gz.write (raw.data(), raw.size());
        gz.flush();
    }
    const juce::ScopedLock sl (studioCacheLock);
    studioCache = std::move (compressed);
    cachedRevision = studio.revision();
}

void ZygoteTuneProcessor::applyStudioBlob (const juce::MemoryBlock& compressed, bool enabled)
{
    studioEnabled = enabled;
    bool ok = false;
    if (compressed.getSize() > 0)
    {
        juce::MemoryInputStream mis (compressed, false);
        juce::GZIPDecompressorInputStream gz (mis);
        juce::MemoryBlock raw;
        gz.readIntoMemoryBlock (raw);
        ok = studio.deserialise (static_cast<const std::uint8_t*> (raw.getData()), raw.getSize());
    }
    if (! ok)
        studio.clearAll();
    publishStudio();
    refreshStudioCache (true);
}

void ZygoteTuneProcessor::pollStudio()
{
    {
        juce::MemoryBlock blob;
        bool enabled = true, apply = false;
        {
            const juce::ScopedLock sl (studioCacheLock);
            if (pendingStudioValid)
            {
                blob = pendingStudio;
                enabled = pendingStudioEnabled;
                pendingStudioValid = false;
                apply = true;
            }
        }
        if (apply)
            applyStudioBlob (blob, enabled);
    }
    captureScratch.clear();
    tune::CaptureFrame f;
    while (captureScratch.size() < captureScratch.capacity() && zvia.popCapture (f))
        captureScratch.push_back (f);
    if (! captureScratch.empty())
    {
        studio.addCapture (captureScratch.data(), (int) captureScratch.size());
        studio.segmentPending (studioSnap(), 0.5); // the last half second may still be sung
    }
    else if (studio.hasPendingCapture())
    {
        studio.segmentPending (studioSnap(), 0.0);
    }
    publishStudio();
    // The host may ask for the state from another thread: keep a compressed copy at most every 2 s.
    if (--cacheCountdown <= 0)
    {
        cacheCountdown = 20;
        refreshStudioCache (false);
    }
}

juce::AudioProcessorEditor* ZygoteTuneProcessor::createEditor()
{
    return new ZygoteTuneEditor (*this);
}

bool ZygoteTuneProcessor::loadScala (const juce::File& file, juce::String& message)
{
    tune::TuningTable table;
    std::string name, error;
    if (! tune::parseScala (file.loadFileAsString().toStdString(), table, name, error))
    {
        message = error;
        return false;
    }
    for (std::size_t k = 0; k < 12; ++k)
        customTuning[k].store ((float) table.cents[k], std::memory_order_relaxed);
    customTuningName = name.empty() ? file.getFileNameWithoutExtension() : juce::String (name);
    if (auto* p = state.getParameter (params::id::tuning))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) tune::kCustomTuning));
    message = "Tuning: " + customTuningName;
    return true;
}

} // namespace zygote

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::ZygoteTuneProcessor();
}
