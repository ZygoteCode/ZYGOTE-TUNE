#include "PluginProcessor/PluginProcessor.h"

#include "DSP/HarmonicContext/Tunings.h"
#include "PluginEditor/PluginEditor.h"

#include "DSP/HarmonicContext/Scales.h"
#include "DSP/Studio/StudioReader.h"

#include <ZygoteTuneModels.h>

namespace zygote
{
namespace
{
    /** What is known of the song as text for the state, and back. The numbers in the order they are declared in; anything odd is left out whole. */
    template <typename Visit>
    void visitMemory (tune::SongMemory& m, Visit&& visit)
    {
        for (auto& v : m.singer.offset)
            visit (v);
        for (auto& v : m.singer.habit)
            visit (v);
        for (auto& v : m.singer.key)
            visit (v);
        visit (m.singer.seconds);
        for (auto& v : m.track.mean)
            visit (v);
        visit (m.track.seconds);
        visit (m.trackCents);
    }

    juce::String writeMemory (tune::SongMemory m)
    {
        juce::MemoryBlock block;
        juce::MemoryOutputStream out (block, false);
        out.writeByte (1); // the layout of what follows
        out.writeByte (m.singer.keyFound ? 1 : 0);
        visitMemory (m, [&out] (float v) { out.writeFloat (v); });
        out.flush();
        return block.toBase64Encoding();
    }

    bool readMemory (const juce::String& text, tune::SongMemory& m)
    {
        juce::MemoryBlock block;
        if (text.isEmpty() || ! block.fromBase64Encoding (text))
            return false;
        juce::MemoryInputStream in (block, false);
        if (in.readByte() != 1)
            return false;
        m.singer.keyFound = in.readByte() == 1;
        bool good = true;
        visitMemory (m, [&] (float& v) {
            good = good && in.getNumBytesRemaining() >= 4;
            v = good ? in.readFloat() : 0.0f;
            good = good && std::isfinite (v) && std::abs (v) < 1.0e6f;
        });
        const auto shares = [] (const auto& p) { return std::all_of (p.begin(), p.end(), [] (float v) { return v >= 0.0f && v <= 1.001f; }); };
        return good && in.getNumBytesRemaining() == 0 && shares (m.singer.offset) && shares (m.singer.habit) && shares (m.singer.key) && shares (m.track.mean)
               && m.singer.seconds >= 0.0f && m.track.seconds >= 0.0f && std::abs (m.trackCents) <= 50.0f;
    }

    /** The network for live singing or the one for whole takes, read from the plug-in's own data once for all instances. */
    std::shared_ptr<const tune::IntentModel> sharedModel (bool studio)
    {
        static std::array<std::weak_ptr<const tune::IntentModel>, 2> both;
        static juce::CriticalSection lock;
        const juce::ScopedLock sl (lock);
        auto& shared = both[studio ? 1 : 0];
        auto model = shared.lock();
        if (model == nullptr)
        {
            std::string error;
            model = tune::IntentModel::load (reinterpret_cast<const unsigned char*> (studio ? ZygoteTuneModels::intentstudio_ztn : ZygoteTuneModels::intentlive_ztn),
                                             (std::size_t) (studio ? ZygoteTuneModels::intentstudio_ztnSize : ZygoteTuneModels::intentlive_ztnSize), error);
            jassert (model != nullptr); // without it the exact filter reads alone
            shared = model;
        }
        return model;
    }
} // namespace

ZygoteTuneProcessor::ZygoteTuneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Guide / Track", juce::AudioChannelSet::stereo(), false) // the melody to follow in Rescue, or the backing track
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, &undoManager, "ZYGOTE_TUNE", params::createLayout()),
      reader (state)
{
    liveModel = sharedModel (false);
    activeConfig = wantedConfiguration();
    studioPlans = std::make_unique<tune::SnapshotBuffer<tune::StudioPlan>>();
    zvia.setStudioPlans (studioPlans.get());
    captureScratch.reserve (16384);
    sungNotes.reserve (512);
    startTimerHz (10);
}

ZygoteTuneProcessor::~ZygoteTuneProcessor()
{
    stopTimer();
    takeReader.removeAllJobs (true, 60000);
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

bool ZygoteTuneProcessor::isBefore (const juce::String& version, int minor)
{
    const auto parts = juce::StringArray::fromTokens (version.trim(), ".", {});
    return parts.size() < 2 || (parts[0].getIntValue() == 0 && parts[1].getIntValue() < minor);
}

tune::ZviaConfiguration ZygoteTuneProcessor::wantedConfiguration() const
{
    auto c = reader.configuration();
    c.legacy041 = legacyCore.load (std::memory_order_relaxed);
    c.sound070 = olderSound.load (std::memory_order_relaxed) && ! c.legacy041;
    c.intentModel = liveModel;
    return c;
}

void ZygoteTuneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    currentBlock = samplesPerBlock;
    activeConfig = wantedConfiguration();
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
    keyGuess = {};
    if (! on)
    {
        keyFinder.reset();
        return;
    }
    // The plug-in has been listening all along: it begins with what it heard.
    if (keyFinder == nullptr)
        keyFinder = std::make_unique<tune::KeyFinder>();
    keyFinder->begin();
    sungTold = 0;
    sungBefore = sungNotes.size();
}

void ZygoteTuneProcessor::pollKeySearch()
{
    constexpr std::size_t kMost = 240, kAtATime = 24; // a few minutes of singing; a few milliseconds of work
    for (tune::KeyFinder::Sung s; zvia.popSung (s);)
        sungNotes.push_back (s);
    if (sungNotes.size() > 2 * kMost)
    {
        const auto old = sungNotes.size() - kMost;
        sungNotes.erase (sungNotes.begin(), sungNotes.begin() + (std::ptrdiff_t) old);
        sungTold -= std::min (sungTold, old);
        sungBefore -= std::min (sungBefore, old);
    }
    if (! keySearch || keyFinder == nullptr)
        return;
    tune::ZviaStatus s;
    zvia.readStatus (s);
    const auto now = reader.read().correction;
    if (activeConfig.legacy041 || now.outOfControl) // the engine of 0.4 hears no stretches of singing: its own detector
    {
        if (! s.key.confident)
            return;
        applyKey (s.key.top[0].root + (s.key.top[0].minor ? 12 : 0));
    }
    else
    {
        keyFinder->hear (s.trackHeard ? &s.trackKeys : nullptr, s.trackSeconds);
        for (std::size_t k = 0; k < kAtATime && sungTold < sungNotes.size(); ++k)
            keyFinder->learn (sungNotes[sungTold++]);
        keyGuess = keyFinder->answer();
        if (! keyGuess.found)
            return;
        // Asked again with that key already set: what was heard until then is not what is wanted, it listens from there on.
        const bool same = now.keyRoot == keyGuess.key % 12 && now.scaleMask == tune::kScales[keyGuess.key < 12 ? 1 : 2].mask;
        if (same && sungTold <= sungBefore)
        {
            sungNotes.clear();
            sungTold = sungBefore = 0;
            keyFinder->begin();
            return;
        }
        applyKey (keyGuess.key);
    }
    keySearch = false;
    keyFinder.reset();
    keyFoundAt = juce::Time::getMillisecondCounterHiRes();
}

void ZygoteTuneProcessor::timerCallback()
{
    pollStudio();
    pollKeySearch();
    if (! preparedOnce)
        return;
    const auto c = wantedConfiguration();
    if (c.quality != activeConfig.quality || c.minHz != activeConfig.minHz || c.maxHz != activeConfig.maxHz || c.engine != activeConfig.engine
        || c.legacy041 != activeConfig.legacy041 || c.sound070 != activeConfig.sound070 || c.lowestLatency != activeConfig.lowestLatency)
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

void ZygoteTuneProcessor::forgetSong()
{
    zvia.forgetSinger();
    zvia.resetKeyDetection();
    sungNotes.clear();
    sungTold = sungBefore = 0;
    if (keyFinder != nullptr)
        keyFinder->begin();
}

void ZygoteTuneProcessor::applyKey (int key)
{
    const int scaleIndex = key < 12 ? 1 : 2, root = key % 12; // Major / Natural Minor
    for (auto [pidName, value] : { std::pair<const char*, float> { params::id::key, (float) root },
                                   std::pair<const char*, float> { params::id::scale, (float) scaleIndex } })
        if (auto* p = state.getParameter (pidName))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (value));
            p->endChangeGesture();
        }
    params::applyScale (state, scaleIndex, root);
}

void ZygoteTuneProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto copy = state.copyState();
    copy.setProperty ("stateVersion", params::kStateVersion, nullptr);
    copy.setProperty ("pluginVersion", ZYGOTE_VERSION_STRING, nullptr);
    copy.setProperty ("legacyCore", legacyCore.load (std::memory_order_relaxed), nullptr);
    copy.setProperty ("olderSound", olderSound.load (std::memory_order_relaxed), nullptr);
    {
        const juce::ScopedLock sl (memoryLock); // hosts ask from any thread
        tune::SongMemory m;
        zvia.readMemory (m);
        if (m.singer.seconds > 0.0f || m.track.seconds > 0.0f)
            copy.setProperty ("songMemory", writeMemory (m), nullptr);
    }
    {
        juce::StringArray cents;
        for (const auto& c : customTuning)
            cents.add (juce::String (c.load (std::memory_order_relaxed), 4));
        copy.setProperty ("customTuning", cents.joinIntoString (","), nullptr);
        copy.setProperty ("customTuningName", customTuningName, nullptr);
    }
    if (legacyCore.load (std::memory_order_relaxed) || olderSound.load (std::memory_order_relaxed))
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
            const bool older = ! legacy && (tree.hasProperty ("olderSound") ? (bool) tree.getProperty ("olderSound") : isBefore080 (version));
            legacyVersion = legacy || older ? (tree.hasProperty ("legacyVersion") ? tree.getProperty ("legacyVersion").toString() : version) : juce::String();
            legacyCore.store (legacy, std::memory_order_relaxed);
            olderSound.store (older, std::memory_order_relaxed);
            // What came with 0.8.0 and changes what is played was not there: off.
            if (isBefore080 (version))
                for (const char* id : params::kSince080)
                    if (! tree.getChildWithProperty ("id", id).isValid())
                        tree.appendChild (juce::ValueTree ("PARAM", { { "id", id }, { "value", 0.0f } }), nullptr);
            // Who sang, in which key and over which track: known before the first note.
            tune::SongMemory known;
            if (! readMemory (tree.getProperty ("songMemory").toString(), known))
                known = {};
            zvia.recall (known);
            {
                const auto cents = juce::StringArray::fromTokens (tree.getProperty ("customTuning").toString(), ",", {});
                for (int k = 0; k < 12; ++k)
                    customTuning[(std::size_t) k].store (k < cents.size() ? cents[k].getFloatValue() : 0.0f, std::memory_order_relaxed);
                customTuningName = tree.getProperty ("customTuningName").toString();
            }
            for (const char* key : { "legacyCore", "olderSound", "songMemory", "legacyVersion", "pluginVersion", "stateVersion", "customTuning", "customTuningName" })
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

tune::StudioModel::Snap ZygoteTuneProcessor::studioSnap()
{
    const auto s = reader.read().correction;
    tune::StudioModel::Snap snap;
    snap.mask = tune::absoluteMask (s.scaleMask, s.keyRoot);
    snap.referenceOffset = 1200.0 * std::log2 (std::clamp (s.referenceHz, 380.0, 500.0) / 440.0) + trackCents();
    return snap;
}

double ZygoteTuneProcessor::trackCents()
{
    // The notes are where the engine has them: in tune with the backing track, when it follows one.
    tune::ZviaStatus s;
    zvia.readStatus (s);
    return s.trackCents;
}

void ZygoteTuneProcessor::readTake()
{
    if (isReadingTake() || studio.notes().empty() || isLegacyCore())
        return;
    const auto c = reader.read().correction;
    auto question = std::make_shared<tune::StudioReader::Question>();
    question->cells = studio.grid();
    question->track = studio.track();
    question->notes = studio.notes();
    question->settings = { c.scaleMask, c.keyRoot, c.referenceHz * std::exp2 (trackCents() / 1200.0), c.rescueAmount };
    if (! c.listenTrack)
        question->track.clear();
    const double offset = studioSnap().referenceOffset;
    readingTake.store (true, std::memory_order_release);
    takeReader.addJob ([this, question, offset] {
        auto answer = tune::StudioReader::read (*question, sharedModel (true).get());
        {
            const juce::ScopedLock sl (takeLock);
            takeAnswer = std::move (answer);
            takeOffset = offset;
            takeAnswered = true;
        }
        readingTake.store (false, std::memory_order_release);
    });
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
    if (! studio.grid().empty() || ! studio.notes().empty() || ! studio.strokes().empty() || ! studio.track().empty())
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
    {
        std::vector<tune::StudioReading> answer;
        double offset = 0.0;
        {
            const juce::ScopedLock sl (takeLock);
            if (takeAnswered)
            {
                answer = std::move (takeAnswer);
                takeAnswer.clear();
                offset = takeOffset;
                takeAnswered = false;
            }
        }
        if (! answer.empty())
            studio.applyReading (answer, offset);
    }
    for (tune::TrackFrame t; zvia.popTrackCapture (t);)
        studio.addTrack (&t, 1);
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
