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

    PitchAnalyzerSettings a;
    a.minHz = config.minHz;
    a.maxHz = config.maxHz;
    a.lookaheadFrames = decodingLagFrames (config.quality);
    a.hopSeconds = kHopSeconds;
    analyzer.prepare (fs, a);

    const int hopIn = analyzer.getHopInputSamples();
    const int plannerLookahead = lookaheadFrames (config.quality);
    planner.prepare (fs, hopIn / fs, plannerLookahead);

    const double t0Max = fs / config.minHz;
    const int psolaMin = PsolaShifter::minimumLatency (fs, config.minHz);
    int wanted = psolaMin;
    if (config.quality != QualityMode::Live)
        wanted = std::max (psolaMin, analyzer.getAnalysisDelaySamples() + plannerLookahead * hopIn + (int) std::ceil (1.1 * t0Max) + hopIn);
    useLive = config.quality == QualityMode::Live;
    useSpectral = ! useLive && config.engine != ResynthesisEngine::Voice;
    if (useSpectral)
        wanted = std::max (wanted, SpectralShifter::minimumLatency (fs, config.minHz));
    psola.prepare (fs, channels, config.minHz, config.maxHz, wanted);
    int aligned = psola.getLatencySamples();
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
    live.prepare (fs, channels, config.minHz, config.maxHz);
    latency = useLive ? live.getLatencySamples() : aligned;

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
    planner.reset();
    psola.reset();
    live.reset();
    formants.reset();
    f0Track.reset ({ 0.0, 0.0 });
    shiftTrack.reset ({ 0.0, 1.0, 0.0 });
    engineTrack.reset ({ config.engine == ResynthesisEngine::Spectral ? 1.0 : 0.0 });
    if (useSpectral)
        spectral.reset();
    planner.setSettings (params.correction);
    gIn = gInTarget;
    gOut = gOutTarget;
    mixNow = params.mix;
    bypassMix = params.bypass ? 1.0 : 0.0;
    sampleIndex = 0;
    timeline.reset();
    sumIn = sumOut = 0.0;
    levelCount = 0;
    statusCounter = 0;
    frames.clear();
}

void ZviaProcessor::setParameters (const ZviaParameters& p) noexcept
{
    params = p;
    params.mix = clamp01 (p.mix);
    gInTarget = dbToAmplitude (std::clamp (p.inputGainDb, -48.0, 48.0));
    gOutTarget = dbToAmplitude (std::clamp (p.outputGainDb, -48.0, 48.0));
    planner.setSettings (params.correction);
    if (! prepared)
    {
        gIn = gInTarget;
        gOut = gOutTarget;
        mixNow = params.mix;
        bypassMix = params.bypass ? 1.0 : 0.0;
    }
}

void ZviaProcessor::process (float* const* io, int numChannels, int numSamples) noexcept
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
    if (const double req = calibrationRequest.exchange (0.0); req != 0.0)
    {
        if (req > 0.0)
            calibration.start (req);
        else
            calibration.stop();
        calibrationStatus.write (calibration.get());
    }
    const double hopSeconds = analyzer.getHopInputSamples() / fs;
    timeline.addBlock (sampleIndex, numSamples, transportPlaying, transportSeconds, fs);
    const StudioPlan* plan = studioPlans != nullptr ? &studioPlans->acquire() : nullptr;
    if (plan != nullptr && ! plan->enabled)
        plan = nullptr;
    const bool capturing = captureOn.load (std::memory_order_relaxed);

    const double bypassTarget = params.bypass ? 1.0 : 0.0;
    double in[PsolaShifter::kMaxChannels] {}, wetOut[PsolaShifter::kMaxChannels] {};
    PitchFrame frame;
    CorrectionFrame planned;

    for (int n = 0; n < numSamples; ++n)
    {
        gIn = gInTarget + aGain * (gIn - gInTarget);
        gOut = gOutTarget + aGain * (gOut - gOutTarget);
        mixNow = params.mix + aGain * (mixNow - params.mix);
        if (bypassMix < bypassTarget)
            bypassMix = std::min (bypassTarget, bypassMix + bypassStep);
        else if (bypassMix > bypassTarget)
            bypassMix = std::max (bypassTarget, bypassMix - bypassStep);

        double mono = 0.0;
        for (int c = 0; c < C; ++c)
        {
            in[c] = sanitise ((double) io[c][n]) * gIn;
            mono += in[c];
            sumIn += in[c] * in[c];
        }
        mono /= C;

        // Analysis and planning (frame rate).
        analyzer.pushSample (mono);
        while (analyzer.popFrame (frame))
        {
            f0Track.push ((double) frame.centreSample, { frame.voiced ? frame.f0Hz : 0.0, frame.voicing });
            NoteOverride edit;
            double hostTime = 0.0;
            if ((plan != nullptr || capturing) && timeline.hostTime (frame.centreSample, fs, hostTime))
            {
                if (plan != nullptr)
                    edit = plan->query (hostTime);
                if (capturing)
                    capture.push ({ hostTime, (float) frame.cents, (float) frame.confidence, (float) frame.levelDb, frame.voiced });
            }
            if (planner.push (frame, planned, edit))
            {
                shiftTrack.push ((double) planned.time, { planned.shiftCents, planned.formantRatio, planned.wet });
                engineTrack.push ((double) planned.time, { config.engine == ResynthesisEngine::Auto ? planned.engineWeight
                                                           : config.engine == ResynthesisEngine::Spectral ? 1.0 : 0.0 });
                frames.push (planned);
                calibration.addFrame (planned, hopSeconds);
            }
        }

        // Resynthesis and consonant-preservation crossfade.
        double wet = 1.0;
        if (useLive)
        {
            // Low-latency engine: the newest plan and analysis are applied at once (no lookahead).
            const auto& sh = shiftTrack.latest();
            const auto& f0 = f0Track.latest();
            const bool voiced = f0[0] > 0.0 && f0[1] >= 0.5;
            live.process (in, wetOut, centsToRatio (std::clamp (sh[0], -2400.0, 2400.0)), voiced ? fs / f0[0] : 0.0, voiced);
        }
        else
        {
            const double tOut = (double) (sampleIndex - latency);
            if (config.engine != ResynthesisEngine::Spectral)
                psola.process (in, mono, wetOut, f0Track, shiftTrack);
            if (useSpectral)
            {
                double specOut[PsolaShifter::kMaxChannels] {};
                spectral.process (in, mono, specOut, f0Track, shiftTrack);
                const double w = config.engine == ResynthesisEngine::Spectral ? 1.0 : clamp01 (engineTrack.at (tOut)[0]);
                for (int c = 0; c < C; ++c)
                    wetOut[c] += w * (specOut[c] - wetOut[c]);
            }
            wet = clamp01 (shiftTrack.at (tOut)[2]);
        }
        double dryMono = 0.0, tunedMono = 0.0;
        for (int c = 0; c < C; ++c)
        {
            const double dry = useLive ? live.delayedInput (c)
                               : config.engine == ResynthesisEngine::Spectral ? spectral.delayedInput (c)
                                                                              : psola.delayedInput (c);
            const double tuned = dry + wet * (wetOut[c] - dry);
            dryMono += dry;
            tunedMono += tuned;
            double y = gOut * (dry + mixNow * (tuned - dry));
            if (bypassMix > 0.0)
                y += bypassMix * (dry / std::max (gIn, 1.0e-9) - y);
            io[c][n] = (float) y;
            sumOut += y * y;
        }
        {
            const auto& f0 = f0Track.at ((double) (sampleIndex - latency));
            if (formants.push (dryMono / C, tunedMono / C, f0[0], f0[1]))
            {
                formantStatus.write (formants.snapshot());
                calibration.addFormants (formants.snapshot());
            }
        }
        ++sampleIndex;
        ++levelCount;

        if (++statusCounter >= statusInterval)
        {
            statusCounter = 0;
            ZviaStatus s;
            s.key = planner.getKeyEstimate();
            s.latencySamples = latency;
            s.inputLevelDb = powerToDb (sumIn / std::max (1, levelCount * C));
            s.outputLevelDb = powerToDb (sumOut / std::max (1, levelCount * C));
            status.write (s);
            calibrationStatus.write (calibration.get());
            sumIn = sumOut = 0.0;
            levelCount = 0;
        }
    }
}

} // namespace zygote::tune
