#include "DSP/ZviaProcessor.h"

#include <algorithm>

namespace zygote::tune
{
namespace
{
    constexpr double kHopSeconds = 0.0025;
    constexpr double kGainTauS = 0.010;
    constexpr double kBypassFadeS = 0.020;
} // namespace

const char* qualityName (QualityMode q) noexcept
{
    switch (q)
    {
        case QualityMode::Live:     return "Live";
        case QualityMode::Standard: return "Standard";
        case QualityMode::High:     return "High";
        case QualityMode::Ultra:    return "Ultra";
        case QualityMode::Count:    break;
    }
    return "Standard";
}

const char* engineName (ResynthesisEngine e) noexcept
{
    switch (e)
    {
        case ResynthesisEngine::Auto:     return "Auto";
        case ResynthesisEngine::Voice:    return "Voice";
        case ResynthesisEngine::Spectral: return "Spectral";
        case ResynthesisEngine::Hnm:      return "HNM";
        case ResynthesisEngine::Count:    break;
    }
    return "Auto";
}

int ZviaProcessor::lookaheadFrames (QualityMode q) noexcept
{
    switch (q)
    {
        case QualityMode::Live:     return 0;
        case QualityMode::Standard: return 8;
        case QualityMode::High:     return 40;
        case QualityMode::Ultra:    return 80;
        case QualityMode::Count:    break;
    }
    return 8;
}

int ZviaProcessor::decodingLagFrames (QualityMode q) noexcept
{
    switch (q)
    {
        case QualityMode::Live:     return 0;
        case QualityMode::Standard: return 4;
        case QualityMode::High:     return 8;
        case QualityMode::Ultra:    return 16;
        case QualityMode::Count:    break;
    }
    return 4;
}

void ZviaProcessor::prepare (double sampleRate, int /*maxBlockSize*/, int numChannels, const ZviaConfiguration& configuration)
{
    fs = sampleRate > 0.0 ? sampleRate : 48000.0;
    channels = std::clamp (numChannels, 1, PsolaShifter::kMaxChannels);
    config = configuration;
    config.minHz = std::clamp (configuration.minHz, 40.0, 1000.0);
    config.maxHz = std::clamp (configuration.maxHz, config.minHz * 2.0, 2500.0);
    if ((int) config.quality >= (int) QualityMode::Count)
        config.quality = QualityMode::Standard;
    if ((int) config.engine >= (int) ResynthesisEngine::Count)
        config.engine = ResynthesisEngine::Auto;
    if (config.legacy041) // the engine of 0.4.1: no Live tracking, no Live formants, no octave hold, its grains and splices
    {
        config.liveTracking = false;
        config.liveFormants.enabled = false;
    }
    else if (config.sound070) // Live moved the formants with the corrections of up to 40 cents, and in part up to 100
    {
        config.liveFormants.fromCents = 40.0;
        config.liveFormants.fullCents = 100.0;
        config.liveFormants.wholeCents = 0.0;
    }

    PitchAnalyzerSettings a;
    a.minHz = config.minHz;
    a.maxHz = config.maxHz;
    a.lookaheadFrames = decodingLagFrames (config.quality);
    a.hopSeconds = kHopSeconds;
    a.live = config.live;
    a.live.enabled = config.quality == QualityMode::Live && config.liveTracking;
    if (config.legacy041)
    {
        a.checks &= ~1024;          // no octave hold
        a.legacyTransforms = true;  // and the transforms of 0.4.1: identical output
    }
    analyzer.prepare (fs, a);
    a.checks = PitchAnalyzerSettings {}.checks;
    a.legacyTransforms = false;

    a.minHz = 55.0; // the guide may be another voice or an instrument
    a.maxHz = 1400.0;
    a.live.enabled = false;
    if (guideAnalyzer == nullptr)
        guideAnalyzer = std::make_unique<PitchAnalyzer>();
    guideAnalyzer->prepare (fs, a);
    guideHp.setParameters (30.0, 0.7071, fs);
    listener.prepare (fs);
    const auto heardBefore = backing.remember();
    backing.prepare (listener.hopSeconds());
    backing.recall (heardBefore);
    listening = false;
    trackCents = trackGoal = 0.0;
    planner.setBacking (nullptr, fs);

    const int hopIn = analyzer.getHopInputSamples();
    const int plannerLookahead = lookaheadFrames (config.quality);
    planner.prepare (fs, hopIn / fs, plannerLookahead);
    for (std::size_t k = 0; k < thinkAt.size(); ++k)
        thinkAt[k] = (int) (k + 1) * hopIn / ((int) thinkAt.size() + 1);
    nextThought = 0;
    sinceFrame = 0;
    if (! config.legacy041)
    {
        const auto known = planner.rememberSong();
        planner.prepareIntent (config.intentModel);
        planner.beginSong (known);
    }

    const double t0Max = fs / config.minHz;
    const int psolaMin = PsolaShifter::minimumLatency (fs, config.minHz);
    int wanted = psolaMin;
    if (config.quality != QualityMode::Live)
        wanted = std::max (psolaMin, analyzer.getAnalysisDelaySamples() + plannerLookahead * hopIn + (int) std::ceil (1.1 * t0Max) + hopIn);
    useLive = config.quality == QualityMode::Live;
    useSpectral = ! useLive && (config.engine == ResynthesisEngine::Auto || config.engine == ResynthesisEngine::Spectral);
    useHnm = ! useLive && config.engine == ResynthesisEngine::Hnm;
    if (useSpectral)
        wanted = std::max (wanted, SpectralShifter::minimumLatency (fs, config.minHz));
    if (useHnm) // the F0 track must already cover the far edge of every HNM analysis window
        wanted = std::max (wanted, analyzer.getAnalysisDelaySamples() + plannerLookahead * hopIn + HnmShifter::minimumLatency (fs, config.minHz));
    psola.prepare (fs, channels, config.minHz, config.maxHz, wanted);
    int aligned = psola.getLatencySamples();
    if (useHnm)
    {
        hnm.prepare (fs, channels, config.minHz, config.maxHz, aligned);
        if (hnm.getLatencySamples() != aligned)
        {
            aligned = std::max (aligned, hnm.getLatencySamples());
            psola.prepare (fs, channels, config.minHz, config.maxHz, aligned);
            hnm.prepare (fs, channels, config.minHz, config.maxHz, aligned);
        }
    }
    if (useSpectral)
    {
        spectral.prepare (fs, channels, config.minHz, config.maxHz, aligned);
        if (spectral.getLatencySamples() != aligned) // both engines must share one latency
        {
            aligned = std::max (aligned, spectral.getLatencySamples());
            psola.prepare (fs, channels, config.minHz, config.maxHz, aligned);
            spectral.prepare (fs, channels, config.minHz, config.maxHz, aligned);
        }
    }
    const bool lowest = useLive && config.lowestLatency && ! config.legacy041;
    live.prepare (fs, channels, config.minHz, config.maxHz, lowest);
    outputDelay = lowest ? 0 : kOutputDelay;
    psola.setLegacy (config.legacy041);
    psola.setExact (config.sound070);
    live.setLegacy (config.legacy041);
    hnm.setLegacy (config.legacy041);
    spectral.setLegacy (config.legacy041);
    if (config.legacy041)
    {
        params.correction.outOfControl = true;
        planner.setSettings (params.correction);
    }
    latency = useLive ? live.getLatencySamples() : aligned;
    if (useLive)
        envFilter.prepareLive (fs, channels, config.liveFormants);
    else
        envFilter.prepare (fs, channels, latency);
    if (! useLive && ! useHnm && ! config.legacy041 && ! config.sound070)
        psola.setAhead (envFilter.prepareVoice (config.grains));
    legacyEnvFilter.prepare (fs, channels, latency);
    harmony.prepare (fs, channels, config.minHz, config.maxHz, latency, useLive, lowest, config.liveFormants);
    harmony.setExact (config.sound070 || config.legacy041);
    analysisHp.setParameters (30.0, 0.7071, fs);
    for (int c = 0; c < PsolaShifter::kMaxChannels; ++c)
    {
        dcLp1[(std::size_t) c].setParameters (3.0, 0.5412, fs);
        dcLp2[(std::size_t) c].setParameters (3.0, 1.3066, fs);
        dcDelay[(std::size_t) c].assign ((std::size_t) latency + 1, 0.0);
    }
    aLevel = onePoleCoefficient (0.2, fs);
    aLevelGain = onePoleCoefficient (0.05, fs);
    inputFade = std::pow (0.995, 48000.0 / fs);
    aLimiterRelease = onePoleCoefficient (0.05, fs);
    // 4x true-peak interpolators: windowed sinc (Blackman over +-8.5 samples), unity DC gain per phase.
    for (int p = 0; p < 3; ++p)
    {
        const double frac = 0.25 * (p + 1);
        double sum = 0.0;
        for (int k = 0; k < kTruePeakTaps; ++k)
        {
            const double x = frac - (double) (k - (kTruePeakTaps / 2 - 1));
            const double sinc = std::abs (x) < 1.0e-12 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double w = 0.42 + 0.5 * std::cos (kPi * x / 8.5) + 0.08 * std::cos (2.0 * kPi * x / 8.5);
            truePeakPhase[(std::size_t) p][(std::size_t) k] = sinc * w;
            sum += sinc * w;
        }
        for (auto& c : truePeakPhase[(std::size_t) p])
            c /= sum;
    }
    truePeakBound = 1.0;
    for (const auto& phase : truePeakPhase)
    {
        double s = 0.0;
        for (double c : phase)
            s += std::abs (c);
        truePeakBound = std::max (truePeakBound, s);
    }

    formants.prepare (fs);
    aGain = onePoleCoefficient (kGainTauS, fs);
    bypassStep = 1.0 / (kBypassFadeS * fs);
    statusInterval = std::max (1, (int) std::lround (0.1 * fs));
    prepared = true;
    reset();
}

void ZviaProcessor::reset() noexcept
{
    analyzer.reset();
    if (guideAnalyzer != nullptr)
        guideAnalyzer->reset();
    guideHp.reset();
    guideFrame = PitchFrame {};
    guideRunning = false;
    listener.reset();
    backing.restart(); // the key of the song stays known
    planner.reset();
    sinceFrame = 0;
    psola.reset();
    live.reset();
    formants.reset();
    f0Track.reset ({ 0.0, 0.0 });
    shiftTrack.reset ({ 0.0, 1.0, 0.0 });
    analysisHp.reset();
    for (int c = 0; c < PsolaShifter::kMaxChannels; ++c)
    {
        dcLp1[(std::size_t) c].reset();
        dcLp2[(std::size_t) c].reset();
        std::fill (dcDelay[(std::size_t) c].begin(), dcDelay[(std::size_t) c].end(), 0.0);
    }
    dcPos = 0;
    levelDry = levelWet = 0.0;
    levelGain = 1.0;
    lastInput.fill (0.0);
    envFilter.reset();
    legacyEnvFilter.reset();
    limiterGain = limiterMinGain = 1.0;
    lastCeiling = -1.0;
    hotSamples = 0;
    outCounter = 0;
    lastLimitedAt = -(1LL << 40);
    for (auto& r : processedRing)
        r.fill (0.0);
    for (auto& r : bypassRing)
        r.fill (0.0);
    gainRequired.fill (1.0);
    gainHeld.fill (1.0);
    outPos = 0;
    engineTrack.reset ({ config.engine == ResynthesisEngine::Spectral ? 1.0 : 0.0 });
    wetTrack.reset ({ 0.0 });
    wetNear.fill (0.0);
    wetTimes.fill (-1.0);
    if (useSpectral)
        spectral.reset();
    if (useHnm)
        hnm.reset();
    applyGrid();
    gIn = gInTarget;
    gOut = gOutTarget;
    mixNow = params.mix;
    bypassMix = params.bypass ? 1.0 : 0.0;
    sampleIndex = 0;
    melodyNote = -1;
    melodyGap = 0;
    melodyHead = melodyCount = 0;
    lastRealShift = 0.0;
    harmony.reset();
    timeline.reset();
    sumIn = sumOut = 0.0;
    levelCount = 0;
    statusCounter = 0;
    frames->clear();
}

void ZviaProcessor::applyGrid() noexcept
{
    auto c = params.correction;
    if (trackCents != 0.0)
        c.referenceHz *= std::exp2 (trackCents / 1200.0);
    planner.setSettings (c);
    gridOffset = 1200.0 * std::log2 (std::clamp (c.referenceHz, 380.0, 500.0) / 440.0);
    warp.set (config.legacy041 ? TuningTable {} : params.tuning, params.correction.keyRoot, gridOffset);
}

void ZviaProcessor::applyMemory() noexcept
{
    SongMemory m;
    memoryIn.read (m);
    planner.beginSong (m.singer);
    backing.recall (m.track);
    const bool known = m.track.seconds > 1.0f && std::abs (m.trackCents) <= 50.0f;
    trackGoal = known ? (double) m.trackCents : 0.0;
    listener.assumeTuning (trackGoal + 1200.0 * std::log2 (std::clamp (params.correction.referenceHz, 380.0, 500.0) / 440.0), known);
}

void ZviaProcessor::followTuning (const BackingFrame& f) noexcept
{
    // The nearest way from Reference to the tuning of the track, once that is sure; the grid goes there at 20 cents a second.
    if (! params.correction.trackTuning)
    {
        trackGoal = 0.0;
    }
    else if (f.sounding && f.tuningSure > 0.9)
    {
        double apart = f.tuningCents - 1200.0 * std::log2 (std::clamp (params.correction.referenceHz, 380.0, 500.0) / 440.0);
        apart -= 100.0 * std::nearbyint (apart / 100.0);
        if (std::abs (apart - trackGoal) > 2.0)
            trackGoal = std::abs (apart) < 2.0 ? 0.0 : apart;
    }
    if (trackCents == trackGoal || warp.isActive())
        return;
    const double step = 20.0 * listener.hopSeconds();
    trackCents = std::abs (trackGoal - trackCents) <= step ? trackGoal : trackCents + (trackGoal > trackCents ? step : -step);
    applyGrid();
}

void ZviaProcessor::setParameters (const ZviaParameters& p) noexcept
{
    params = p;
    if (config.legacy041)
        params.correction.outOfControl = true; // the note logic of 0.4.1, bit for bit
    params.mix = clamp01 (p.mix);
    gInTarget = dbToAmplitude (std::clamp (p.inputGainDb, -48.0, 48.0));
    gOutTarget = dbToAmplitude (std::clamp (p.outputGainDb, -48.0, 48.0));
    applyGrid();
    {
        auto h = config.legacy041 ? HarmonyVoices::Settings {} : params.harmony;
        h.formantPreserve = params.correction.formantPreserve;
        harmony.setSettings (h);
    }
    spectral.setEnvelopeProcessing (params.formantContrast, params.formantFreeze);
    envFilter.setProcessing (params.formantContrast, params.formantFreeze);
    legacyEnvFilter.setProcessing (params.formantContrast, params.formantFreeze);
    if (! prepared)
    {
        gIn = gInTarget;
        gOut = gOutTarget;
        mixNow = params.mix;
        bypassMix = params.bypass ? 1.0 : 0.0;
    }
}

void ZviaProcessor::process (float* const* io, int numChannels, int numSamples, const float* const* guide, int guideChannels) noexcept
{
    if (! prepared || numSamples <= 0)
        return;
    const int C = std::min ({ numChannels, channels, PsolaShifter::kMaxChannels });
    if (C <= 0)
        return;
    if (resetKeyRequested)
    {
        planner.resetKeyDetection();
        resetKeyRequested = false;
    }
    if (recallRequested.exchange (false, std::memory_order_acquire))
        applyMemory();
    if (forgetSingerRequested.exchange (false, std::memory_order_relaxed))
    {
        planner.forgetSinger();
        backing.reset();
        listener.assumeTuning (0.0, false);
        trackGoal = 0.0;
    }
    const bool guided = guide != nullptr && guideChannels > 0 && params.correction.rescue && params.correction.rescueGuide;
    if (guided && ! guideRunning)
    {
        guideAnalyzer->reset();
        guideHp.reset();
    }
    if (! guided)
        guideFrame = PitchFrame {};
    guideRunning = guided;
    const bool hearing = guide != nullptr && guideChannels > 0 && ! guided && params.correction.listenTrack;
    if (hearing != listening)
    {
        listening = hearing;
        planner.setBacking (listening ? &backing : nullptr, fs);
        if (listening)
        {
            listener.reset (sampleIndex);
            backing.restart();
        }
        else if (trackCents != 0.0)
        {
            trackCents = trackGoal = 0.0;
            applyGrid();
        }
    }
    if (const double req = calibrationRequest.exchange (0.0); req != 0.0)
    {
        if (req > 0.0)
            calibration.start (req);
        else
            calibration.stop();
        calibrationStatus.write (calibration.get());
    }
    if (formantsAsked.exchange (false, std::memory_order_relaxed) || calibration.get().running)
    {
        if (formantHold == 0)
            formants.reset(); // what it remembers is long ago
        formantHold = (int) fs;
    }
    const double hopSeconds = analyzer.getHopInputSamples() / fs;
    timeline.addBlock (sampleIndex, numSamples, transportPlaying, transportSeconds, fs);
    const StudioPlan* plan = studioPlans != nullptr ? &studioPlans->acquire() : nullptr;
    if (plan != nullptr && ! plan->enabled)
        plan = nullptr;
    const bool capturing = captureOn.load (std::memory_order_relaxed);

    const double bypassTarget = params.bypass ? 1.0 : 0.0;
    double in[PsolaShifter::kMaxChannels] {}, ac[PsolaShifter::kMaxChannels] {}, dcOut[PsolaShifter::kMaxChannels] {},
        wetOut[PsolaShifter::kMaxChannels] {};
    PitchFrame frame;
    CorrectionFrame planned;
    const double ceiling = dbToAmplitude (std::clamp (params.limiterCeilingDb, -24.0, 0.0));
    const double coldLevel = ceiling / truePeakBound;
    if (ceiling != lastCeiling)
    {
        lastCeiling = ceiling;
        hotSamples = kTruePeakTaps; // re-examine the samples already in the window
    }

    for (int n = 0; n < numSamples; ++n)
    {
        gIn = gInTarget + aGain * (gIn - gInTarget);
        gOut = gOutTarget + aGain * (gOut - gOutTarget);
        mixNow = params.mix + aGain * (mixNow - params.mix);
        if (bypassMix < bypassTarget)
            bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
        else if (bypassMix > bypassTarget)
            bypassMix = std::max (bypassTarget, bypassMix - bypassStep);

        double mono = 0.0, monoAc = 0.0;
        const int dcSize = (int) dcDelay[0].size();
        const int dcRead = (dcPos + 1) % dcSize;
        for (int c = 0; c < C; ++c)
        {
            // A sample that is not a number (a broken host or plug-in before this one) continues the last good one
            // and fades out (-40 dB in ~20 ms at 48 kHz): an isolated bad sample changes nothing audible, and a
            // stream of them ends in silence, not in a step.
            const double raw = (double) io[c][n];
            lastInput[(std::size_t) c] = std::isfinite (raw) ? raw : lastInput[(std::size_t) c] * inputFade;
            in[c] = lastInput[(std::size_t) c] * gIn;
            // The Live engine is a delay line, which passes DC by itself; the others window the signal.
            const double dc = useLive && ! config.legacy041 ? 0.0 : dcLp2[(std::size_t) c].process (dcLp1[(std::size_t) c].process (in[c]).lp).lp;
            auto& ring = dcDelay[(std::size_t) c];
            ring[(std::size_t) dcPos] = dc;
            dcOut[c] = ring[(std::size_t) dcRead]; // DC estimate of the sample now leaving the latency
            ac[c] = in[c] - dc;
            mono += in[c];
            monoAc += ac[c];
            sumIn += in[c] * in[c];
        }
        dcPos = dcRead;
        mono /= C;
        monoAc /= C;
        envFilter.pushInput (monoAc);
        if (config.legacy041 && ! useLive)
            legacyEnvFilter.pushInput (monoAc);

        // Analysis and planning (frame rate).
        const bool tracking = useLive && config.liveTracking;
        if (tracking) // the audio read during the next hop, on average
            analyzer.setLiveTarget (live.currentDelay() / fs - 0.5 * hopSeconds);
        if (guided) // read before the output overwrites a shared buffer
        {
            double g = 0.0;
            for (int c = 0; c < guideChannels; ++c)
                g += sanitise ((double) guide[c][n]);
            guideAnalyzer->pushSample (guideHp.process (g / guideChannels).hp);
            for (PitchFrame gf; guideAnalyzer->popFrame (gf);)
                guideFrame = gf;
        }
        if (listening) // read before the output overwrites a shared buffer
        {
            listener.push ((double) guide[0][n], (double) guide[guideChannels > 1 ? 1 : 0][n]);
            if (BackingFrame heard; listener.pop (heard))
            {
                backing.push (heard);
                planner.followTrack();
                followTuning (heard);
                if (TrackFrame f; capturing && timeline.hostTime ((long long) heard.time, fs, f.time))
                {
                    for (std::size_t p = 0; p < 12; ++p)
                    {
                        f.chroma[p] = (std::uint8_t) std::lround (255.0f * std::clamp (heard.chroma[p], 0.0f, 1.0f));
                        f.bass[p] = (std::uint8_t) std::lround (255.0f * std::clamp (heard.bass[p], 0.0f, 1.0f));
                    }
                    f.sounding = heard.sounding;
                    trackCapture->push (f);
                }
            }
        }
        if (++sinceFrame == thinkAt[nextThought])
        {
            planner.think();
            nextThought = std::min (nextThought + 1, thinkAt.size() - 1);
        }
        analyzer.pushSample (analysisHp.process (mono).hp);
        while (analyzer.popFrame (frame))
        {
            sinceFrame = 0;
            nextThought = 0;
            NoteOverride edit;
            double hostTime = 0.0;
            // The Studio capture keeps the analysis as measured, at the time it describes.
            if (capturing && timeline.hostTime (frame.centreSample, fs, hostTime))
                capture->push ({ hostTime, (float) frame.cents, (float) frame.confidence, (float) frame.levelDb, frame.voiced });
            if (tracking)
            {
                // Live corrects the audio it is about to play, not the audio its analysis window is
                // centred on: the pitch of the short window, as far as that window is periodic.
                frame.centreSample = sampleIndex - latency;
                if (frame.voiced && frame.nowHz > 0.0)
                {
                    frame.cents += smoothstep (frame.nowQuality, 0.5, 0.8) * (hzToCents (frame.nowHz) - frame.cents);
                    frame.f0Hz = centsToHz (frame.cents);
                }
            }
            f0Track.push ((double) frame.centreSample, { frame.voiced ? frame.f0Hz : 0.0, frame.voicing });
            if (plan != nullptr && timeline.hostTime (frame.centreSample, fs, hostTime))
                edit = plan->query (hostTime);
            planner.setGuide (warp.isActive() ? warp.toGrid (guideFrame.cents) : guideFrame.cents, guideFrame.confidence,
                              guideFrame.voiced && guideFrame.f0Hz > 0.0);
            if (warp.isActive())
                frame.cents = warp.toGrid (frame.cents); // the note logic works on equal-tempered pitches
            if (planner.push (frame, planned, edit))
            {
                if (const auto& s = planner.lastStretch(); s.count != sungCount)
                {
                    sungCount = s.count;
                    sung->push ({ (float) s.cents, (float) s.seconds, (float) s.steady });
                }
                if (params.melodyOut)
                {
                    // The note the voice is tuned to, heard at the output sample of this frame. A note ends when another
                    // begins or after three voiceless frames (7.5 ms).
                    const long long at = (long long) planned.time + latency + outputDelay;
                    const int note = planned.voiced && planned.wet > 0.5 ? (int) std::lround (planned.targetCents / 100.0) : -1;
                    if (note >= 0 && note <= 127)
                    {
                        melodyGap = 0;
                        if (note != melodyNote)
                        {
                            if (melodyNote >= 0)
                                pushMelody (at, melodyNote, 0, false);
                            pushMelody (at, note, std::clamp ((int) std::lround (1.0 + 126.0 * smoothstep (frame.levelDb, -60.0, -6.0)), 1, 127), true);
                            melodyNote = note;
                        }
                    }
                    else if (melodyNote >= 0 && ++melodyGap >= 3)
                    {
                        pushMelody (at, melodyNote, 0, false);
                        melodyNote = -1;
                    }
                }
                else if (melodyNote >= 0)
                {
                    pushMelody ((long long) planned.time + latency + outputDelay, melodyNote, 0, false);
                    melodyNote = -1;
                }
                const double gridTarget = planned.targetCents; // the lead's note on the planner's semitone grid
                if (warp.isActive())
                {
                    // Back to the tuning: the shift that takes the real input to the tuned output pitch.
                    if (planned.voiced)
                    {
                        planned.inputCents = warp.fromGrid (planned.inputCents);
                        planned.outputCents = warp.fromGrid (planned.outputCents);
                        planned.centreCents = warp.fromGrid (planned.centreCents);
                        planned.targetCents = warp.fromGrid (planned.targetCents);
                        planned.shiftCents = lastRealShift = planned.outputCents - planned.inputCents;
                    }
                    else
                    {
                        planned.shiftCents = lastRealShift;
                    }
                }
                else
                {
                    lastRealShift = planned.shiftCents;
                }
                harmony.plan (planned.time, planned.voiced, planned.shiftCents, gridTarget, gridOffset, planned.formantRatio, planned.wet,
                              params.correction.keyRoot, (std::uint16_t) params.correction.scaleMask, warp);
                shiftTrack.push ((double) planned.time, { planned.shiftCents, planned.formantRatio, planned.wet });
                std::rotate (wetNear.begin(), wetNear.begin() + 1, wetNear.end());
                std::rotate (wetTimes.begin(), wetTimes.begin() + 1, wetTimes.end());
                wetNear.back() = planned.wet;
                wetTimes.back() = (double) planned.time;
                if (wetTimes[kWetHold] >= 0.0)
                    wetTrack.push (wetTimes[kWetHold], { *std::max_element (wetNear.begin(), wetNear.end()) });
                engineTrack.push ((double) planned.time, { config.engine == ResynthesisEngine::Auto ? planned.engineWeight
                                                           : config.engine == ResynthesisEngine::Spectral ? 1.0 : 0.0 });
                frames->push (planned);
                calibration.addFrame (planned, hopSeconds);
            }
        }

        // Resynthesis and consonant-preservation crossfade. voiceNow: the voice engine since 0.8.0, whose grains are back on their
        // marks, and so equal to the input, a few milliseconds after the voice: it fades later (wetTrack).
        double wet = 1.0;
        bool voiceNow = false;
        const double tOut = (double) (sampleIndex - latency); // the sample leaving now, and what is known of it
        const auto f0Out = f0Track.at (tOut);
        const auto shiftOut = shiftTrack.at (tOut);
        if (useLive)
        {
            // Low-latency engine: the newest plan and analysis are applied at once (no lookahead).
            const auto& sh = shiftTrack.latest();
            const auto& f0 = f0Track.latest();
            const bool voiced = f0[0] > 0.0 && f0[1] >= 0.5;
            const double ratio = centsToRatio (std::clamp (sh[0], -2400.0, 2400.0));
            live.process (ac, wetOut, ratio * envFilter.pitchTrim(), voiced ? fs / f0[0] : 0.0, voiced);
            // Resampling moves the formants with the pitch: put them where the formant ratio asks. A shift of
            // up to 20 cents moves them by less than the ear resolves: that part is left as it is, and
            // a small correction stays a pure delay line.
            if (config.liveFormants.enabled)
            {
                const double kept = clamp01 (params.correction.formantPreserve) * std::clamp (sh[0], -2400.0, 2400.0);
                const double small = 1.0 - smoothstep (std::abs (kept), config.liveFormants.fromCents, config.liveFormants.fullCents);
                envFilter.processLive (wetOut, C, sh[1] * centsToRatio (small * kept), ratio, voiced ? f0[0] : 0.0);
            }
        }
        else
        {
            if (useHnm)
                hnm.process (ac, monoAc, wetOut, f0Track, shiftTrack);
            else if (config.engine != ResynthesisEngine::Spectral)
                psola.process (ac, monoAc, wetOut, f0Track, shiftTrack);
            if (config.engine != ResynthesisEngine::Spectral)
            {
                // Formant Contrast / Freeze on the period-based output (the spectral engine applies
                // them natively), aligned with the sample leaving the latency.
                const bool voicedOut = f0Out[0] > 0.0 && f0Out[1] >= 0.5;
                if (config.legacy041)
                    legacyEnvFilter.process (wetOut, C, shiftOut[1], voicedOut);
                else if (config.sound070 || useHnm)
                    envFilter.process (wetOut, C, shiftOut[1], voicedOut);
                else
                {
                    const auto sh = shiftTrack.at (tOut + envFilter.designAhead());
                    envFilter.processVoice (wetOut, C, psola, sh[1], centsToRatio (std::clamp (sh[0], -2400.0, 2400.0)), voicedOut);
                    voiceNow = true;
                }
            }
            if (useSpectral)
            {
                double specOut[PsolaShifter::kMaxChannels] {};
                spectral.process (ac, monoAc, specOut, f0Track, shiftTrack);
                const double w = config.engine == ResynthesisEngine::Spectral ? 1.0 : clamp01 (engineTrack.at (tOut)[0]);
                for (int c = 0; c < C; ++c)
                    wetOut[c] += w * (specOut[c] - wetOut[c]);
                if (voiceNow)
                    wet = w * clamp01 (shiftOut[2]) + (1.0 - w) * clamp01 (wetTrack.at (tOut)[0]);
            }
            else if (voiceNow)
            {
                wet = clamp01 (wetTrack.at (tOut)[0]);
            }
            if (! voiceNow)
                wet = clamp01 (shiftOut[2]);
        }
        // Harmony voices: the same input through their own engines, added after the level match of the lead.
        double harmonyOut[PsolaShifter::kMaxChannels] {};
        if (! config.legacy041)
            harmony.process (ac, monoAc, C, f0Track, sampleIndex, harmonyOut);
        // Output integrity: wet/dry energy match on the AC parts (voiced frames only), then the
        // delayed DC estimate goes back into both paths.
        double dryAc[PsolaShifter::kMaxChannels] {};
        double eDry = 0.0, eWet = 0.0;
        for (int c = 0; c < C; ++c)
        {
            dryAc[c] = useLive ? live.delayedInput (c)
                       : useHnm ? hnm.delayedInput (c)
                       : config.engine == ResynthesisEngine::Spectral ? spectral.delayedInput (c)
                                                                      : psola.delayedInput (c);
            eDry += dryAc[c] * dryAc[c];
            eWet += wetOut[c] * wetOut[c];
        }
        if (voiceNow ? shiftOut[2] > 0.5 : wet > 0.5) // voiced
        {
            levelDry = eDry + aLevel * (levelDry - eDry);
            levelWet = eWet + aLevel * (levelWet - eWet);
        }
        const double gainTarget = std::clamp (std::sqrt ((levelDry + 1.0e-12) / (levelWet + 1.0e-12)), 0.708, 1.413);
        levelGain = gainTarget + aLevelGain * (levelGain - gainTarget);

        double dryMono = 0.0, tunedMono = 0.0, dryOut[PsolaShifter::kMaxChannels] {}, yOut[PsolaShifter::kMaxChannels] {};
        double peak = 0.0;
        for (int c = 0; c < C; ++c)
        {
            const double dry = dryAc[c] + dcOut[c];
            // The level match leaves DC and the subsonic part of the Live path alone.
            const double low = useLive && config.liveFormants.enabled ? (1.0 - levelGain) * envFilter.subsonicPart (c) : 0.0;
            const double tuned = dry + wet * (wetOut[c] * levelGain + low + dcOut[c] - dry) + harmonyOut[c];
            dryMono += dry;
            tunedMono += tuned;
            dryOut[c] = dry;
            yOut[c] = gOut * (dry + mixNow * (tuned - dry));
        }
        // Output stage (docs/MATHEMATICAL_MODEL.md 9.1): every path is delayed by kOutputDelay. The
        // true peak of sample j = w - 8 (its value and the 4x-interpolated values towards j + 1) sets
        // the required gain; a kLimiterLookahead minimum hold followed by a box mean of the same
        // length gives a smooth attack ramp that reaches the requirement exactly at the peak; 50 ms
        // release. Bit-transparent while no true peak exceeds the ceiling.
        if (outputDelay == 0)
        {
            // Low Latency (Live): no lookahead. The safety limiter is an instantaneous soft clip that leaves every sample
            // below its knee (1 dB under the ceiling) as it is and never exceeds the ceiling; inter-sample peaks are not
            // checked.
            const double knee = ceiling * 0.8912509381337456, room = ceiling - knee;
            double worst = 1.0;
            for (int c = 0; c < C; ++c)
            {
                double y = yOut[c];
                if (params.limiter && std::abs (y) > knee)
                {
                    const double a = std::abs (y), clipped = knee + room * std::tanh ((a - knee) / room);
                    worst = std::min (worst, clipped / a);
                    y = std::copysign (clipped, y);
                }
                if (bypassMix > 0.0)
                    y += bypassMix * (dryOut[c] / std::max (gIn, 1.0e-9) - y);
                io[c][n] = (float) y;
                sumOut += y * y;
            }
            limiterMinGain = std::min (limiterMinGain, worst);
        }
        else
        {
            const int w = outPos;
            outPos = (outPos + 1) & (kOutRing - 1);
            bool loud = false;
            for (int c = 0; c < C; ++c)
            {
                processedRing[(std::size_t) c][(std::size_t) w] = yOut[c];
                bypassRing[(std::size_t) c][(std::size_t) w] = dryOut[c] / std::max (gIn, 1.0e-9);
                loud = loud || std::abs (yOut[c]) >= coldLevel;
            }
            hotSamples = loud ? kTruePeakTaps : std::max (hotSamples - 1, 0);
            const int j = (w - kTruePeakTaps / 2) & (kOutRing - 1);
            if (params.limiter && hotSamples > 0)
            {
                for (int c = 0; c < C; ++c)
                {
                    const auto& ring = processedRing[(std::size_t) c];
                    peak = std::max (peak, std::abs (ring[(std::size_t) j]));
                    for (int p = 0; p < 3; ++p)
                    {
                        double v = 0.0;
                        for (int k = 0; k < kTruePeakTaps; ++k)
                            v += truePeakPhase[(std::size_t) p][(std::size_t) k] * ring[(std::size_t) ((w - (kTruePeakTaps - 1) + k) & (kOutRing - 1))];
                        peak = std::max (peak, std::abs (v));
                    }
                }
                gainRequired[(std::size_t) j] = peak > ceiling ? ceiling / peak : 1.0;
            }
            else
            {
                gainRequired[(std::size_t) j] = 1.0; // limiter off, or no sample of the window near the ceiling
            }
            ++outCounter;
            if (gainRequired[(std::size_t) j] < 1.0)
                lastLimitedAt = outCounter;
            double attack = 1.0;
            if (outCounter - lastLimitedAt >= 2 * kLimiterLookahead)
            {
                gainHeld[(std::size_t) j] = 1.0; // every gain in both windows is 1: hold 1, mean 1
            }
            else
            {
                double held = 1.0;
                for (int i = 0; i < kLimiterLookahead; ++i)
                    held = std::min (held, gainRequired[(std::size_t) ((j - i) & (kOutRing - 1))]);
                gainHeld[(std::size_t) j] = held;
                double sumHeld = 0.0;
                for (int i = 0; i < kLimiterLookahead; ++i)
                    sumHeld += gainHeld[(std::size_t) ((j - i) & (kOutRing - 1))];
                attack = sumHeld / kLimiterLookahead;
            }
            limiterGain = attack <= limiterGain ? attack : limiterGain + (1.0 - aLimiterRelease) * (attack - limiterGain);
            if (limiterGain > 1.0 - 1.0e-12)
                limiterGain = 1.0;
            limiterMinGain = std::min (limiterMinGain, limiterGain);
            const int o = (w - kOutputDelay) & (kOutRing - 1);
            for (int c = 0; c < C; ++c)
            {
                const double proc = processedRing[(std::size_t) c][(std::size_t) o];
                double y = limiterGain < 1.0 ? proc * limiterGain : proc;
                if (bypassMix > 0.0)
                    y += bypassMix * (bypassRing[(std::size_t) c][(std::size_t) o] - y);
                io[c][n] = (float) y;
                sumOut += y * y;
            }
        }
        {
            if (formantHold > 0 && formants.push (dryMono / C, tunedMono / C, f0Out[0], f0Out[1]))
            {
                formantStatus.write (formants.snapshot());
                calibration.addFormants (formants.snapshot());
            }
            formantHold = std::max (0, formantHold - 1);
        }
        ++sampleIndex;
        ++levelCount;

        if (++statusCounter >= statusInterval)
        {
            statusCounter = 0;
            ZviaStatus s;
            s.key = planner.getKeyEstimate();
            s.latencySamples = latency + outputDelay;
            memoryOut.write ({ planner.rememberSong(), backing.remember(), (float) trackGoal });
            s.trackHeard = listening && backing.heard();
            s.trackKey = backing.best();
            s.trackKeySure = backing.sure();
            s.trackCents = trackCents;
            s.trackSeconds = (double) backing.remember().seconds;
            s.trackKeys = backing.keys();
            s.songRead = planner.readsSong();
            s.songKeyFree = (params.correction.scaleMask & 0xFFF) == 0xFFF;
            if (const auto& k = planner.getIntent().getFilter().keys(); s.songRead)
            {
                s.songKey = (int) std::distance (k.begin(), std::max_element (k.begin(), k.end()));
                s.songKeySure = k[(std::size_t) s.songKey] + k[(std::size_t) (s.songKey < 12 ? 12 + (s.songKey + 9) % 12 : (s.songKey + 3) % 12)];
                if (s.songKeyFree) // one voice about the key: that of who reads the notes
                {
                    auto left = k;
                    for (auto& c : s.key.top)
                    {
                        const auto at = std::max_element (left.begin(), left.end());
                        const int which = (int) (at - left.begin());
                        c = { which % 12, which >= 12, (double) *at };
                        *at = -1.0f;
                    }
                    s.key.confident = s.songKeySure > KeyFinder::kSure && s.key.notes >= KeyFinder::kNotes;
                }
            }
            s.inputLevelDb = powerToDb (sumIn / std::max (1, levelCount * C));
            s.outputLevelDb = powerToDb (sumOut / std::max (1, levelCount * C));
            s.limiterDb = 20.0 * std::log10 (std::max (limiterMinGain, 1.0e-6));
            limiterMinGain = 1.0;
            status.write (s);
            calibrationStatus.write (calibration.get());
            sumIn = sumOut = 0.0;
            levelCount = 0;
        }
    }
}

void ZviaProcessor::pushMelody (long long sample, int note, int velocity, bool on) noexcept
{
    if (melodyCount >= (int) melodyQueue.size()) // a stalled reader: drop the oldest
    {
        melodyHead = (melodyHead + 1) % (int) melodyQueue.size();
        --melodyCount;
    }
    melodyQueue[(std::size_t) ((melodyHead + melodyCount) % (int) melodyQueue.size())] = { sample, note, velocity, on };
    ++melodyCount;
}

int ZviaProcessor::popMelodyEvents (long long endSample, MelodyEvent* out, int capacity) noexcept
{
    int n = 0;
    while (n < capacity && melodyCount > 0 && melodyQueue[(std::size_t) melodyHead].sample < endSample)
    {
        out[n++] = melodyQueue[(std::size_t) melodyHead];
        melodyHead = (melodyHead + 1) % (int) melodyQueue.size();
        --melodyCount;
    }
    return n;
}

} // namespace zygote::tune
