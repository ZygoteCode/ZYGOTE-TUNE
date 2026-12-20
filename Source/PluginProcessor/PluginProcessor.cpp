#include "PluginProcessor/PluginProcessor.h"
#include "PluginEditor/PluginEditor.h"

#include "DSP/HarmonicContext/Scales.h"

namespace zygote
{
ZygoteTuneProcessor::ZygoteTuneProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, &undoManager, "ZYGOTE_TUNE", params::createLayout()),
      reader (state)
{
    activeConfig = reader.configuration();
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

void ZygoteTuneProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    currentBlock = samplesPerBlock;
    activeConfig = reader.configuration();
    zvia.setParameters (reader.read());
    zvia.prepare (sampleRate, samplesPerBlock, std::max (1, getTotalNumInputChannels()), activeConfig);
    setLatencySamples (zvia.getLatencySamples());
    preparedOnce = true;
}

void ZygoteTuneProcessor::reconfigure (const tune::ZviaConfiguration& c)
{
    suspendProcessing (true);
    activeConfig = c;
    zvia.setParameters (reader.read());
    zvia.prepare (currentRate, currentBlock, std::max (1, getTotalNumInputChannels()), c);
    setLatencySamples (zvia.getLatencySamples());
    suspendProcessing (false);
}

void ZygoteTuneProcessor::timerCallback()
{
    if (! preparedOnce)
        return;
    const auto c = reader.configuration();
    if (c.quality != activeConfig.quality || c.minHz != activeConfig.minHz || c.maxHz != activeConfig.maxHz || c.engine != activeConfig.engine)
        reconfigure (c);
}

bool ZygoteTuneProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out)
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
    double bpm = 0.0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
            if (const auto b = pos->getBpm())
                bpm = *b;

    const int numCh = std::min (buffer.getNumChannels(), getTotalNumInputChannels());
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    zvia.setHeldNotes (targets);
    zvia.setHeldVelocity (targets.any() ? maxVelocity : 1.0);
    zvia.setParameters (reader.read (bpm));
    zvia.process (buffer.getArrayOfWritePointers(), numCh, buffer.getNumSamples());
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
    if (auto xml = copy.createXml())
        copyXmlToBinary (*xml, destData);
}

void ZygoteTuneProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* ZygoteTuneProcessor::createEditor()
{
    return new ZygoteTuneEditor (*this);
}

} // namespace zygote

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new zygote::ZygoteTuneProcessor();
}
