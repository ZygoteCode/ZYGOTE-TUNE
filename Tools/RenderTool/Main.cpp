// zygote_tune_render - offline renderer and analyser for the benchmark harness.
//
//   zygote_tune_render <in.wav> <out.wav> [options]      process with the ZVIA engine
//   zygote_tune_render --analyze <in.wav> <frames.csv>   pitch analysis only (MEPC frames)
//
// Options:
//   --quality live|standard|high|ultra   --min <Hz> --max <Hz>
//   --frames <file.csv>                  planned correction frames (one row per analysis hop)
//   --engine auto|voice|spectral|hnm     resynthesis engine (default auto)
//   --set key=value                      any ZAPTE setting, mix, limiter, ceiling, contrast, freeze
//   --midi 64,67                         held MIDI notes (for the MIDI modes)

#include "DSP/Core/MathUtils.h"
#include "DSP/HarmonicContext/Scales.h"
#include "DSP/ZviaProcessor.h"
#include "RenderTool/WavFile.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

using namespace zygote::tune;

namespace
{
bool applySetting (ZviaParameters& p, const std::string& key, double v)
{
    auto& c = p.correction;
    if (key == "retune") c.retuneMs = v;
    else if (key == "curve") c.retuneCurve = (RetuneCurve) (int) v;
    else if (key == "strength") c.strength = v;
    else if (key == "flex") c.flexCents = v;
    else if (key == "knee") c.flexKneeCents = v;
    else if (key == "gate") c.confidenceGate = v;
    else if (key == "transition") c.transition = (TransitionStyle) (int) v;
    else if (key == "ttime") c.transitionMs = v;
    else if (key == "stabilizer") c.stabilizer = v;
    else if (key == "vibrato") c.vibratoAmount = v;
    else if (key == "micro") c.microAmount = v;
    else if (key == "sustainThr") c.sustainThresholdMs = v;
    else if (key == "shortResp") c.shortNoteResponse = v;
    else if (key == "natSustain") c.naturalSustain = v;
    else if (key == "pitchSustain") c.sustainLock = v;
    else if (key == "humanize") c.humanize = v;
    else if (key == "release") c.releasePreservation = v;
    else if (key == "vibDepth") c.vibratoDepthCents = v;
    else if (key == "vibRate") c.vibratoRateHz = v;
    else if (key == "vibShape") c.vibratoShape = (VibratoShape) (int) v;
    else if (key == "vibDelay") c.vibratoDelayMs = v;
    else if (key == "vibAttack") c.vibratoAttackMs = v;
    else if (key == "vibVar") c.vibratoVariation = v;
    else if (key == "formant") c.formantShiftCents = v;
    else if (key == "preserve") c.formantPreserve = v;
    else if (key == "key") c.keyRoot = (int) v;
    else if (key == "scale") c.scaleMask = kScales[(std::size_t) std::clamp ((int) v, 0, (int) kScales.size() - 1)].mask;
    else if (key == "ref") c.referenceHz = v;
    else if (key == "transpose") c.transposeCents = v;
    else if (key == "midiMode") c.midiMode = (MidiMode) (int) v;
    else if (key == "mix") p.mix = v;
    else if (key == "limiter") p.limiter = v != 0.0;
    else if (key == "ceiling") p.limiterCeilingDb = v;
    else if (key == "contrast") p.formantContrast = v;
    else if (key == "freeze") p.formantFreeze = v != 0.0;
    else return false;
    return true;
}

int analyse (const std::string& inPath, const std::string& csvPath, double minHz, double maxHz, int lag, int checks, double debugFrom, double debugTo)
{
    zygote::tools::AudioData in;
    std::string err;
    if (! zygote::tools::readWav (inPath, in, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    PitchAnalyzer a;
    PitchAnalyzerSettings s;
    s.minHz = minHz;
    s.maxHz = maxHz;
    s.lookaheadFrames = lag;
    s.checks = checks;
    a.prepare (in.sampleRate, s);
    std::ofstream csv (csvPath);
    // the columns after `candidates` are research diagnostics (rule inputs and flags)
    csv << "time_s,voiced,f0_hz,cents,confidence,voicing,periodicity,harmonicity,level_db,yin_hz,nccf_hz,spectral_hz,candidates,"
           "ihr,notes,polyphonic,out_of_range,ensemble,poly_main_hz,ihr_low,half_peak,zcr,level_to_voice_db,off_register,octave_corrected,octave_held,octave_corr,odd_even\n";
    PitchFrame f;
    const int n = in.numSamples();
    for (int i = 0; i < n; ++i)
    {
        double mono = 0.0;
        for (int c = 0; c < in.numChannels(); ++c)
            mono += in.channels[(std::size_t) c][(std::size_t) i];
        a.pushSample (mono / std::max (1, in.numChannels()));
        while (a.popFrame (f))
        {
            const double t = (double) f.centreSample / in.sampleRate;
            if (debugFrom < debugTo && t >= debugFrom && t <= debugTo)
            {
                const auto& p = a.getPolyphony();
                std::printf ("%.3f voiced %d f0 %.1f voicing %.2f ihr %.2f polyFlag %d | notes %d raw %d expl %.2f main %.1f second %.1f poly %d ens %d\n", t,
                             f.voiced ? 1 : 0, f.f0Hz, f.voicing, f.interHarmonic, f.polyphonic ? 1 : 0, p.notes, p.rawNotes, p.explained, p.mainHz,
                             p.secondHz, p.polyphonic ? 1 : 0, p.ensemble ? 1 : 0);
            }
            csv << (double) f.centreSample / in.sampleRate << ',' << (f.voiced ? 1 : 0) << ',' << f.f0Hz << ',' << f.cents << ','
                << f.confidence << ',' << f.voicing << ',' << f.periodicity << ',' << f.harmonicity << ',' << f.levelDb << ','
                << f.yinHz << ',' << f.nccfHz << ',' << f.spectralHz << ',' << f.candidates << ',' << f.interHarmonic << ','
                << f.notes << ',' << (f.polyphonic ? 1 : 0) << ',' << (f.outOfRange ? 1 : 0) << ',' << (f.ensemble ? 1 : 0) << ','
                << a.getPolyphony().mainHz << ',' << f.ihrLow << ',' << f.halfPeak << ',' << f.zcr << ',' << f.levelToVoiceDb << ',' << f.offRegister << ','
                << (f.octaveCorrected ? 1 : 0) << ',' << (f.octaveHeld ? 1 : 0) << ',' << f.octaveCorr << ',' << f.oddEven << '\n';
        }
    }
    std::printf ("analysed %d samples, delay %d samples\n", n, a.getAnalysisDelaySamples());
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3)
    {
        std::printf ("usage: zygote_tune_render <in.wav> <out.wav> [--quality q] [--min Hz] [--max Hz] [--frames f.csv] [--set k=v] [--midi n,n]\n"
                     "       zygote_tune_render --analyze <in.wav> <frames.csv> [--min Hz] [--max Hz] [--lag frames]\n");
        return 2;
    }
    double minHz = 70.0, maxHz = 1100.0;
    int lag = 0, checks = PitchAnalyzerSettings {}.checks;
    double debugFrom = 0.0, debugTo = 0.0;
    if (std::string (argv[1]) == "--analyze")
    {
        for (int i = 4; i + 1 < argc; i += 2)
        {
            const std::string k = argv[i];
            if (k == "--min") minHz = std::atof (argv[i + 1]);
            else if (k == "--max") maxHz = std::atof (argv[i + 1]);
            else if (k == "--lag") lag = std::atoi (argv[i + 1]);
            else if (k == "--checks") checks = std::atoi (argv[i + 1]);

            else if (k == "--debug-from") debugFrom = std::atof (argv[i + 1]);
            else if (k == "--debug-to") debugTo = std::atof (argv[i + 1]);
        }
        return analyse (argv[2], argv[3], minHz, maxHz, lag, checks, debugFrom, debugTo);
    }

    ZviaParameters params;
    ZviaConfiguration config;
    std::string framesPath;
    std::bitset<128> held;
    for (int i = 3; i + 1 < argc; i += 2)
    {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--quality")
            config.quality = v == "live" ? QualityMode::Live : v == "high" ? QualityMode::High : v == "ultra" ? QualityMode::Ultra : QualityMode::Standard;
        else if (k == "--min") config.minHz = std::atof (v.c_str());
        else if (k == "--max") config.maxHz = std::atof (v.c_str());
        else if (k == "--frames") framesPath = v;
        else if (k == "--live-formants") // research: off, or hop,smoothMs,dipDb,fromCents,fullCents,trim
        {
            config.liveFormants.enabled = v != "off";
            std::stringstream ss (v);
            std::string tok;
            double p[6] { (double) config.liveFormants.hop, config.liveFormants.smoothSeconds * 1000.0, config.liveFormants.dipDb,
                          config.liveFormants.fromCents, config.liveFormants.fullCents, config.liveFormants.trim };
            for (int j = 0; config.liveFormants.enabled && j < 6 && std::getline (ss, tok, ','); ++j)
                p[j] = std::atof (tok.c_str());
            config.liveFormants.hop = (int) p[0];
            config.liveFormants.smoothSeconds = p[1] * 0.001;
            config.liveFormants.dipDb = p[2];
            config.liveFormants.fromCents = p[3];
            config.liveFormants.fullCents = p[4];
            config.liveFormants.trim = p[5];
        }
        else if (k == "--live") // research: off, or periods,minMs,slopeFrames,damping,maxLeadCents
        {
            config.liveTracking = v != "off";
            std::stringstream ss (v);
            std::string tok;
            double p[5] { config.live.periods, config.live.minSeconds * 1000.0, (double) config.live.slopeFrames, config.live.damping, config.live.maxLeadCents };
            for (int j = 0; config.liveTracking && j < 5 && std::getline (ss, tok, ','); ++j)
                p[j] = std::atof (tok.c_str());
            config.live.periods = p[0];
            config.live.minSeconds = p[1] * 0.001;
            config.live.slopeFrames = (int) p[2];
            config.live.damping = p[3];
            config.live.maxLeadCents = p[4];
        }
        else if (k == "--engine")
            config.engine = v == "voice" ? ResynthesisEngine::Voice : v == "spectral" ? ResynthesisEngine::Spectral
                          : v == "hnm" ? ResynthesisEngine::Hnm : ResynthesisEngine::Auto;
        else if (k == "--midi")
        {
            std::stringstream ss (v);
            std::string tok;
            while (std::getline (ss, tok, ','))
                held.set ((std::size_t) std::clamp (std::atoi (tok.c_str()), 0, 127));
        }
        else if (k == "--set")
        {
            const auto eq = v.find ('=');
            if (eq == std::string::npos || ! applySetting (params, v.substr (0, eq), std::atof (v.substr (eq + 1).c_str())))
            {
                std::fprintf (stderr, "unknown setting %s\n", v.c_str());
                return 2;
            }
        }
    }

    zygote::tools::AudioData in;
    std::string err;
    if (! zygote::tools::readWav (argv[1], in, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    const int channels = std::min (2, in.numChannels());
    ZviaProcessor zvia;
    zvia.setParameters (params);
    zvia.prepare (in.sampleRate, 512, channels, config);
    zvia.setHeldNotes (held);
    const int latency = zvia.getLatencySamples();

    // Process the input plus a tail of `latency` samples, then remove the latency so the output
    // is time-aligned with the input.
    const int n = in.numSamples();
    std::vector<std::vector<float>> io ((std::size_t) channels, std::vector<float> ((std::size_t) (n + latency), 0.0f));
    for (int c = 0; c < channels; ++c)
        std::copy (in.channels[(std::size_t) c].begin(), in.channels[(std::size_t) c].end(), io[(std::size_t) c].begin());
    std::ofstream frames;
    if (! framesPath.empty())
    {
        frames.open (framesPath);
        frames << "time_s,voiced,input_cents,centre_cents,target_cents,output_cents,shift_cents,formant_ratio,wet,confidence,phase,vibrato,vibrato_rate,vibrato_depth\n";
    }
    CorrectionFrame f;
    for (int pos = 0; pos < n + latency; pos += 512)
    {
        const int len = std::min (512, n + latency - pos);
        float* ch[2] { io[0].data() + pos, io[(std::size_t) (channels - 1)].data() + pos };
        zvia.process (ch, channels, len);
        while (zvia.popFrame (f))
            if (frames.is_open())
                frames << (double) f.time / in.sampleRate << ',' << (f.voiced ? 1 : 0) << ',' << f.inputCents << ',' << f.centreCents << ','
                       << f.targetCents << ',' << f.outputCents << ',' << f.shiftCents << ',' << f.formantRatio << ',' << f.wet << ','
                       << f.confidence << ',' << (int) f.phase << ',' << (f.vibrato ? 1 : 0) << ',' << f.vibratoRateHz << ','
                       << f.vibratoDepthCents << '\n';
    }
    zygote::tools::AudioData out;
    out.sampleRate = in.sampleRate;
    out.channels.resize ((std::size_t) channels);
    for (int c = 0; c < channels; ++c)
        out.channels[(std::size_t) c].assign (io[(std::size_t) c].begin() + latency, io[(std::size_t) c].end());
    if (! zygote::tools::writeWavFloat32 (argv[2], out, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    std::printf ("rendered %d samples, latency %d samples (%.2f ms, %s)\n", n, latency, 1000.0 * latency / in.sampleRate, qualityName (config.quality));
    return 0;
}
