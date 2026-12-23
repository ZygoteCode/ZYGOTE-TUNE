// zygote_tune_render - offline renderer and analyser for the benchmark harness.
//
//   zygote_tune_render <in.wav> <out.wav> [options]      process with the ZVIA engine
//   zygote_tune_render --analyze <in.wav> <frames.csv>   pitch analysis only (MEPC frames)
//   zygote_tune_render --plan <dir> <out dir> [--lookahead frames] [--guide dir] [--set key=value]
//                                        correction planner alone on every track in <dir> (*.trk, float32 rows of the
//                                        kTrackColumns below): float32 rows time, voiced, input, centre, target, shift,
//                                        vibrato, phase
//   zygote_tune_render --check-model <file.ztn>   the network inside gives what the training environment gave
//
// Options:
//   --quality live|standard|high|ultra   --min <Hz> --max <Hz>
//   --frames <file.csv>                  planned correction frames (one row per analysis hop)
//   --engine auto|voice|spectral|hnm     resynthesis engine (default auto)
//   --set key=value                      any ZAPTE setting, mix, limiter, ceiling, contrast, freeze
//   --midi 64,67                         held MIDI notes (for the MIDI modes)

#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/HarmonicContext/Scales.h"
#include "DSP/ZviaProcessor.h"
#include "RenderTool/WavFile.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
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
    else if (key == "vibOn") c.vibratoEnabled = v != 0.0;
    else if (key == "wild") c.outOfControl = v != 0.0;
    else if (key == "rescue") c.rescue = v != 0.0;
    else if (key == "rescueAmount") c.rescueAmount = v;
    else if (key == "rescueLearn") c.rescueLearn = v;
    else if (key == "rescueHold") c.rescueHold = v;
    else if (key == "rescueGuide") c.rescueGuide = v != 0.0;
    else if (key == "rescueAuto") c.rescueAuto = v != 0.0;
    else if (key == "rescueMemory") c.rescueMemory = v != 0.0;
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
    else if (key == "tuning") p.tuning.cents = kTunings[(std::size_t) std::clamp ((int) v, 0, (int) kTunings.size() - 1)].cents;
    else if (key == "harmony1" || key == "harmony2") p.harmony.voices[key == "harmony1" ? 0u : 1u].interval = (int) v;
    else if (key == "harmonyGain1" || key == "harmonyGain2") p.harmony.voices[key == "harmonyGain1" ? 0u : 1u].gain = std::pow (10.0, v / 20.0);
    else if (key == "harmonyPan1" || key == "harmonyPan2") p.harmony.voices[key == "harmonyPan1" ? 0u : 1u].pan = v;
    else if (key == "harmonyHumanize") p.harmony.humanize = v;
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

// Columns of a .trk file (made from the CSV of --analyze): what the planner needs of a PitchFrame.
constexpr int kTrackColumns = 9; // time_s, voiced, f0_hz, cents, confidence, voicing, periodicity, level_db, voice_state

std::shared_ptr<const IntentModel> readModel (const std::string& path)
{
    std::ifstream in (path, std::ios::binary);
    const std::vector<char> data ((std::istreambuf_iterator<char> (in)), std::istreambuf_iterator<char>());
    std::string error;
    auto model = IntentModel::load (data.data(), data.size(), error);
    if (model == nullptr)
        std::fprintf (stderr, "%s: %s\n", path.c_str(), error.c_str());
    return model;
}

/** The stretches inside a network file, read again here: the largest difference from the training environment. */
int checkModel (const std::string& path)
{
    const auto model = readModel (path);
    if (model == nullptr || model->check.size() < 3)
        return 1;
    const float* c = model->check.data();
    const int stretches = (int) c[0], mask = (int) c[1];
    const bool known = c[2] > 0.5f, minor = ((mask >> 3) & 1) != 0 && ((mask >> 4) & 1) == 0;
    const float* in = c + 3;
    const float* expected = in + 3 * stretches;
    NoteTracker::NoteSet notes;
    for (int n = 0; n < NoteTracker::kNotes; ++n)
        notes.set ((std::size_t) n, ((mask >> (n % 12)) & 1) != 0);
    MelodyDecoder singer;
    singer.reset();
    singer.setSettings ({ 0.6, known, 1.0, true });
    singer.setContext (notes, 0, minor, 0);
    singer.reset();
    singer.setSettings ({ 0.6, known, 1.0, true });
    singer.setContext (notes, 0, minor, 0);
    IntentDecoder decoder;
    decoder.prepare (model);
    decoder.setContext (singer, 0, (std::uint16_t) mask, known);
    double worst = 0.0, sum = 0.0;
    int same = 0, compared = 0;
    for (int j = 0; j < stretches; ++j)
    {
        const double cents = 100.0 * (in[3 * j] + 24.0), seconds = in[3 * j + 1];
        std::array<float, IntentDecoder::kAround> logp {};
        decoder.weigh (singer, cents, seconds, logp);
        const float* e = expected + j * IntentDecoder::kAround;
        same += std::max_element (logp.begin(), logp.end()) - logp.begin() == std::max_element (e, e + IntentDecoder::kAround) - e;
        for (int k = 0; k < IntentDecoder::kAround; ++k)
            if (e[k] > -7.0f)
            {
                const double d = std::abs (e[k] - logp[(std::size_t) k]);
                worst = std::max (worst, d);
                sum += d;
                ++compared;
            }
        decoder.learn (singer, cents, seconds, in[3 * j + 2]);
    }
    std::printf ("%d stretches: same note %d, log p differs by %.5f on average, %.5f at most\n", stretches, same, sum / std::max (compared, 1), worst);
    using Clock = std::chrono::steady_clock; // the cost, with the memory full: the best of many
    double learning = 1.0e9, weighing = 1.0e9;
    std::array<float, IntentDecoder::kAround> logp {};
    for (int j = 0; j < 600; ++j)
    {
        const double cents = 100.0 * (in[3 * (j % stretches)] + 24.0);
        const auto a = Clock::now();
        decoder.weigh (singer, cents, 0.2, logp);
        const auto b = Clock::now();
        decoder.learn (singer, cents, 0.3, 0.0);
        const auto c2 = Clock::now();
        weighing = std::min (weighing, std::chrono::duration<double, std::micro> (b - a).count());
        if (j > 250)
            learning = std::min (learning, std::chrono::duration<double, std::micro> (c2 - b).count());
    }
    std::printf ("%.0f microseconds for every stretch, %.1f for every look at the note (one core)\n", learning, weighing);
    return same == stretches && worst < 0.05 ? 0 : 1;
}

/** The correction planner alone, on analyses written by --analyze: seconds for hours of singing. */
int planFolder (const std::string& inDir, const std::string& outDir, int lookahead, const ZviaParameters& params, const std::string& guideDir,
                const std::shared_ptr<const IntentModel>& model)
{
    namespace fs = std::filesystem;
    fs::create_directories (outDir);
    int files = 0;
    for (const auto& entry : fs::directory_iterator (inDir))
    {
        if (entry.path().extension() != ".trk")
            continue;
        std::ifstream in (entry.path(), std::ios::binary | std::ios::ate);
        std::vector<float> data ((std::size_t) in.tellg() / sizeof (float));
        in.seekg (0);
        in.read (reinterpret_cast<char*> (data.data()), (std::streamsize) (data.size() * sizeof (float)));
        std::vector<float> guide; // the melody to follow, analysed like the voice (Rescue with a guide)
        if (! guideDir.empty())
            if (std::ifstream g (fs::path (guideDir) / entry.path().filename(), std::ios::binary | std::ios::ate); g)
            {
                guide.resize ((std::size_t) g.tellg() / sizeof (float));
                g.seekg (0);
                g.read (reinterpret_cast<char*> (guide.data()), (std::streamsize) (guide.size() * sizeof (float)));
            }
        const auto owned = std::make_unique<CorrectionPlanner>();
        auto& planner = *owned;
        planner.prepare (48000.0, 0.0025, lookahead);
        planner.setSettings (params.correction);
        if (params.correction.rescueMemory)
            planner.prepareIntent (model);
        std::vector<float> rows;
        rows.reserve (data.size());
        CorrectionFrame f;
        const bool rescue = params.correction.rescue; // its last two columns: what was learned about the singer
        auto store = [&rows, rescue] (const CorrectionFrame& c) {
            for (double x : { (double) c.time / 48000.0, c.voiced ? 1.0 : 0.0, c.inputCents, c.centreCents, c.targetCents, c.shiftCents,
                              rescue ? c.singerOffsetCents : c.vibratoDepthCents, rescue ? c.singerErrorCents : (double) c.phase })
                rows.push_back ((float) x);
        };
        PitchFrame p;
        for (std::size_t i = 0; i + kTrackColumns <= data.size(); i += kTrackColumns)
        {
            const float* v = data.data() + i;
            p = PitchFrame {};
            p.centreSample = (long long) std::llround ((double) v[0] * 48000.0);
            p.voiced = v[1] > 0.5f;
            p.f0Hz = v[2];
            p.cents = v[3];
            p.confidence = v[4];
            p.voicing = v[5];
            p.periodicity = v[6];
            p.levelDb = v[7];
            p.voiceState = (VoiceState) (int) v[8];
            if (const float* g = guide.data() + i; i + kTrackColumns <= guide.size())
                planner.setGuide (g[3], g[4], g[1] > 0.5f);
            else
                planner.setGuide (0.0, 0.0, false);
            if (planner.push (p, f))
                store (f);
        }
        for (int i = 0; i < lookahead; ++i) // the frames still inside the lookahead
        {
            p.voiced = false;
            p.centreSample += 120;
            if (planner.push (p, f))
                store (f);
        }
        std::ofstream out (fs::path (outDir) / entry.path().stem().concat (".f32"), std::ios::binary);
        out.write (reinterpret_cast<const char*> (rows.data()), (std::streamsize) (rows.size() * sizeof (float)));
        ++files;
    }
    std::printf ("planned %d files\n", files);
    return 0;
}

int analyse (const std::string& inPath, const std::string& csvPath, double minHz, double maxHz, int lag, int checks, double debugFrom, double debugTo, bool liveTrack)
{
    zygote::tools::AudioData in;
    std::string err;
    if (! zygote::tools::readWav (inPath, in, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    const auto owned = std::make_unique<PitchAnalyzer>();
    auto& a = *owned;
    PitchAnalyzerSettings s;
    s.minHz = minHz;
    s.maxHz = maxHz;
    s.lookaheadFrames = lag;
    s.checks = checks;
    s.live.enabled = liveTrack; // the pitch the Live planner sees
    s.live.targetSeconds = 0.0025;
    a.prepare (in.sampleRate, s);
    std::ofstream csv (csvPath);
    // the columns after `candidates` are research diagnostics (rule inputs and flags)
    csv << "time_s,voiced,f0_hz,cents,confidence,voicing,periodicity,harmonicity,level_db,yin_hz,nccf_hz,spectral_hz,candidates,"
           "ihr,notes,polyphonic,out_of_range,ensemble,poly_main_hz,ihr_low,half_peak,zcr,level_to_voice_db,off_register,octave_corrected,octave_held,octave_corr,odd_even,voice_state\n";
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
            if (liveTrack && f.voiced && f.nowHz > 0.0) // as in ZviaProcessor
            {
                f.cents += smoothstep (f.nowQuality, 0.5, 0.8) * (hzToCents (f.nowHz) - f.cents);
                f.f0Hz = centsToHz (f.cents);
            }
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
                << (f.octaveCorrected ? 1 : 0) << ',' << (f.octaveHeld ? 1 : 0) << ',' << f.octaveCorr << ',' << f.oddEven << ',' << (int) f.voiceState << '\n';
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
    bool liveTrack = false;
    if (std::string (argv[1]) == "--check-model" && argc >= 3)
        return checkModel (argv[2]);
    if (std::string (argv[1]) == "--plan" && argc >= 4)
    {
        ZviaParameters p;
        int lookahead = 8;
        std::string guideDir;
        std::shared_ptr<const IntentModel> model;
        for (int i = 4; i + 1 < argc; i += 2)
        {
            const std::string k = argv[i], val = argv[i + 1];
            const auto eq = val.find ('=');
            if (k == "--lookahead") lookahead = std::atoi (val.c_str());
            else if (k == "--guide") guideDir = val;
            else if (k == "--model") model = readModel (val);
            else if (k != "--set" || eq == std::string::npos || ! applySetting (p, val.substr (0, eq), std::atof (val.substr (eq + 1).c_str())))
            {
                std::fprintf (stderr, "unknown option %s %s\n", k.c_str(), val.c_str());
                return 2;
            }
        }
        return planFolder (argv[2], argv[3], lookahead, p, guideDir, model);
    }
    if (std::string (argv[1]) == "--analyze")
    {
        for (int i = 4; i + 1 < argc; i += 2)
        {
            const std::string k = argv[i];
            if (k == "--min") minHz = std::atof (argv[i + 1]);
            else if (k == "--max") maxHz = std::atof (argv[i + 1]);
            else if (k == "--lag") lag = std::atoi (argv[i + 1]);
            else if (k == "--checks") checks = std::atoi (argv[i + 1]);

            else if (k == "--track") liveTrack = std::string (argv[i + 1]) == "live"; // research: the pitch of the Live tracker
            else if (k == "--debug-from") debugFrom = std::atof (argv[i + 1]);
            else if (k == "--debug-to") debugTo = std::atof (argv[i + 1]);
        }
        return analyse (argv[2], argv[3], minHz, maxHz, lag, checks, debugFrom, debugTo, liveTrack);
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
        else if (k == "--scala") // a twelve-note Scala file as the tuning
        {
            std::ifstream f (v);
            std::stringstream text;
            text << f.rdbuf();
            std::string name, error;
            if (! parseScala (text.str(), params.tuning, name, error))
            {
                std::fprintf (stderr, "%s: %s\n", v.c_str(), error.c_str());
                return 2;
            }
        }
        else if (k == "--lowlatency") // 1: Low Latency (Live: 0.5 ms splices, output stage without lookahead)
            config.lowestLatency = v != "0";
        else if (k == "--legacy") // 1: the engine of 0.4.1, as for a session saved before 0.5.0
            config.legacy041 = v != "0";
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
        else if (k == "--set" && v.rfind ("lowLatency=", 0) == 0) // configuration, as the plug-in's Low Latency switch
            config.lowestLatency = std::atof (v.substr (11).c_str()) != 0.0;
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
    const auto engine = std::make_unique<ZviaProcessor>(); // too large for the stack
    auto& zvia = *engine;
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
        frames << "time_s,voiced,input_cents,centre_cents,target_cents,output_cents,shift_cents,formant_ratio,wet,confidence,phase,vibrato,vibrato_rate,vibrato_depth,engine_weight\n";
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
                       << f.vibratoDepthCents << ',' << f.engineWeight << '\n';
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
