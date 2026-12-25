// zygote_tune_render - offline renderer and analyser for the benchmark harness.
//
//   zygote_tune_render <in.wav> <out.wav> [options]      process with the ZVIA engine
//   zygote_tune_render --analyze <in.wav> <frames.csv>   pitch analysis only (MEPC frames)
//   zygote_tune_render --plan <dir> <out dir> [--lookahead frames] [--guide dir] [--set key=value]
//                                        correction planner alone on every track in <dir> (*.trk, float32 rows of the
//                                        kTrackColumns below): float32 rows time, voiced, input, centre, target, shift,
//                                        vibrato, phase
//   zygote_tune_render --check-model <file.ztn>   the network inside gives what the training environment gave
//   zygote_tune_render --song-filter <in.f32> <out.f32>   research: the exact filter alone
//
// Options:
//   --quality live|standard|high|ultra   --min <Hz> --max <Hz>
//   --frames <file.csv>                  planned correction frames (one row per analysis hop)
//   --engine auto|voice|spectral|hnm     resynthesis engine (default auto)
//   --set key=value                      any ZAPTE setting, mix, limiter, ceiling, contrast, freeze
//   --midi 64,67                         held MIDI notes (for the MIDI modes)

#include "DSP/HarmonicContext/Tunings.h"
#include "DSP/Core/MathUtils.h"
#include "DSP/Neural/TakeReader.h"
#include "DSP/Studio/StudioReader.h"
#include "DSP/HarmonicContext/BackingListener.h"
#include "DSP/HarmonicContext/Scales.h"
#include "DSP/ZviaProcessor.h"
#include "RenderTool/WavFile.h"

#include <algorithm>
#include <array>
#include <bit>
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
    else if (key == "listenTrack") c.listenTrack = v != 0.0;
    else if (key == "smartNotes") c.smartNotes = v != 0.0;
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

/** The songs inside a network file, read again here: the largest difference from the training environment. */
int checkModel (const std::string& path)
{
    const auto model = readModel (path);
    if (model == nullptr || model->check.size() < 3)
        return 1;
    IntentDecoder decoder;
    decoder.prepare (model);
    std::vector<TakeReader::Stretch> take;
    double worst = 0.0, sum = 0.0, learning = 0.0, looking = 0.0;
    long long same = 0, looks = 0, compared = 0;
    using Clock = std::chrono::steady_clock;
    const auto since = [] (Clock::time_point a) { return std::chrono::duration<double, std::micro> (Clock::now() - a).count(); };
    for (std::size_t at = 0; at + 4 < model->check.size();)
    {
        const float* c = model->check.data() + at;
        const int stretches = (int) c[0];
        decoder.setContext ({ 0, (std::uint16_t) c[1], c[2] > 0.5f, 0, true, c[3], 1.0 });
        decoder.reset();
        at += 4 + (std::size_t) stretches * (7 + IntentDecoder::kAround);
        const auto row = [c] (int j) { return c + 4 + j * (7 + IntentDecoder::kAround); }; // pitch, length, rest, pause; pitch, seconds, rest of a look; answers
        std::vector<IntentModel::Window> read;
        if (model->studio)
        {
            take.clear();
            for (int j = 0; j < stretches; ++j)
                take.push_back ({ row (j)[0], row (j)[1], row (j)[2], row (j)[3] });
            const auto a = Clock::now();
            read = TakeReader::read (take, (std::uint16_t) c[1], c[2] > 0.5f, c[3], model.get());
            learning += since (a);
        }
        for (int j = 0; j < stretches; ++j)
        {
            const float* r = row (j);
            std::array<float, IntentDecoder::kAround> logp {};
            if (model->studio)
                logp = read[(std::size_t) j];
            else
            {
                const auto a = Clock::now();
                decoder.weigh ({ 100.0 * (r[4] + 24.0), r[5], r[3], r[6] }, logp); // the first look at a stretch: the whole network
                learning += since (a);
                const auto b = Clock::now();
                decoder.weigh ({ 100.0 * (r[4] + 24.0), r[5], r[3], r[6] }, logp);
                looking += since (b);
            }
            const float* e = r + 7;
            ++looks;
            same += std::max_element (logp.begin(), logp.end()) - logp.begin() == std::max_element (e, e + IntentDecoder::kAround) - e;
            for (int k = 0; k < IntentDecoder::kAround; ++k)
                if (e[k] > -7.0f)
                {
                    const double d = std::abs (e[k] - logp[(std::size_t) k]);
                    worst = std::max (worst, d);
                    sum += d;
                    ++compared;
                }
            if (model->studio)
                continue;
            const auto l = Clock::now();
            decoder.learn ({ 100.0 * (r[0] + 24.0), r[1], r[3], r[2] });
            learning += since (l);
        }
    }
    std::printf ("%lld stretches: same note %lld, log p differs by %.5f on average, %.5f at most; %.0f microseconds a stretch, %.1f a look\n", looks, same,
                 sum / (double) std::max<long long> (compared, 1), worst, learning / (double) std::max<long long> (looks, 1), looking / (double) std::max<long long> (looks, 1));
    return (double) same >= 0.995 * (double) looks && sum / (double) std::max<long long> (compared, 1) < 0.005 ? 0 : 1;
}

/** The exact filter alone, to compare with ML/zt_ml/filter.py. in: mask, minor, Rescue Amount, number of stretches, then pitch, seconds, steady of
    each and pitch and seconds of a look at it; out, for each: keys, facts, the kind of melody and the
    singer in tune, likelihood of the look, likelihood and belief of the stretch, what was expected of it. */
/** how: "" as it is sung, "track" with a backing track (48 more numbers a stretch: log P (key), what sounded under the stretch and under the part of it
    the question had heard), "take" the same read as a whole take, "alone" a whole take without a track,
    "again" by a singer who is known: 74 numbers before every song (SongFilter::Memory). */
int filterFile (const std::string& inPath, const std::string& outPath, const std::string& how)
{
    std::ifstream in (inPath, std::ios::binary | std::ios::ate);
    std::vector<float> x ((std::size_t) in.tellg() / sizeof (float)), rows;
    in.seekg (0);
    in.read (reinterpret_cast<char*> (x.data()), (std::streamsize) (x.size() * sizeof (float)));
    SongFilter filter;
    filter.prepare();
    using Clock = std::chrono::steady_clock;
    double cost = 0.0;
    int stretches = 0;
    // pieces: patient, every piece timed by itself after something else has been in the cache of the processor, as in the plug-in
    std::array<std::pair<int, double>, 8> pieces {};
    std::array<double, 8> longest {};
    const bool patient = how.rfind ("pieces", 0) == 0;
    std::vector<float> elsewhere (patient ? 2 << 20 : 0, 1.0f);
    filter.setPatient (patient);
    const auto inPieces = [&] {
        while (filter.busy())
        {
            for (std::size_t i = 0; i < elsewhere.size(); i += 16)
                elsewhere[i] += 1.0f;
            const auto b = Clock::now();
            const auto k = (std::size_t) std::countr_zero ((unsigned) filter.work());
            const double took = std::chrono::duration<double, std::micro> (Clock::now() - b).count();
            ++pieces[k].first;
            pieces[k].second += took;
            longest[k] = std::max (longest[k], took);
        }
    };
    for (std::size_t at = 0; at + 4 < x.size();)
    {
        filter.setKey ((std::uint16_t) x[at], x[at + 1] > 0.5f);
        filter.setBoldness (x[at + 2]);
        filter.reset();
        const auto n = (std::size_t) x[at + 3];
        at += 4;
        const std::size_t wide = how.empty() || how == "alone" || how == "again" || (patient && how != "pieces-track") ? 5 : 53;
        if (how == "again")
        {
            SongFilter::Memory m;
            const auto take = [&x, &at] (auto& to) {
                std::copy_n (x.begin() + (std::ptrdiff_t) at, to.size(), to.begin());
                at += to.size();
            };
            take (m.offset);
            take (m.habit);
            take (m.key);
            m.seconds = 100.0f;
            m.keyFound = true;
            filter.begin (m);
        }
        const auto chroma = [&x] (std::size_t from) {
            SongFilter::Chroma c {};
            std::copy_n (x.begin() + (std::ptrdiff_t) from, 12, c.begin());
            return c;
        };
        const auto keysAt = [&x] (std::size_t from) {
            std::array<float, SongFilter::kKeys> k {};
            std::copy_n (x.begin() + (std::ptrdiff_t) from, k.size(), k.begin());
            return k;
        };
        if (how == "take" || how == "alone")
        {
            const bool track = how == "take";
            std::vector<SongFilter::Heard> take;
            const auto keys = track ? keysAt (at + (n - 1) * wide + 5) : filter.keys();
            for (std::size_t j = 0; j < n; ++j, at += wide)
                take.push_back ({ x[at], x[at + 1], x[at + 2], track, track ? chroma (at + 29) : SongFilter::Chroma {} });
            filter.hear (track ? &keys : nullptr);
            for (const auto& r : filter.readTake (take))
            {
                rows.insert (rows.end(), r.keys.begin(), r.keys.end());
                rows.insert (rows.end(), r.singer.begin(), r.singer.end());
                rows.insert (rows.end(), { r.kinds[1], r.calm });
                for (const auto* v : { &r.likelihood, &r.likelihood, &r.belief })
                    rows.insert (rows.end(), v->begin(), v->end());
                rows.insert (rows.end(), r.expected.begin(), r.expected.end());
            }
            continue;
        }
        for (std::size_t j = 0; j < n; ++j, at += wide)
        {
            std::array<float, SongFilter::kWindow> look {}, whole {}, belief {};
            SongFilter::Chroma under {};
            if (wide > 5)
            {
                const auto keys = keysAt (at + 5);
                filter.hear (&keys);
                inPieces();
                under = chroma (at + 29);
            }
            const SongFilter::Chroma* chord = wide > 5 ? &under : nullptr;
            rows.insert (rows.end(), filter.keys().begin(), filter.keys().end());
            rows.insert (rows.end(), filter.singer().begin(), filter.singer().end());
            rows.insert (rows.end(), { filter.kinds()[1], filter.calm() });
            filter.look (x[at + 3], x[at + 4], false, look, belief);
            filter.look (x[at], x[at + 1], true, whole, belief, chord);
            for (const auto* v : { &look, &whole, &belief })
                rows.insert (rows.end(), v->begin(), v->end());
            rows.insert (rows.end(), filter.expected().begin(), filter.expected().end());
            const auto a = Clock::now();
            filter.learn (x[at], x[at + 1], x[at + 2], chord);
            inPieces();
            if (how == "pieces-amount") // somebody turns Rescue Amount
            {
                filter.setBoldness (0.5f + 0.01f * (float) (stretches % 20));
                inPieces();
            }
            cost += std::chrono::duration<double, std::micro> (Clock::now() - a).count();
            ++stretches;
        }
    }
    std::ofstream out (outPath, std::ios::binary);
    out.write (reinterpret_cast<const char*> (rows.data()), (std::streamsize) (rows.size() * sizeof (float)));
    if (patient)
        for (std::size_t k = 0; k < pieces.size(); ++k)
            if (pieces[k].first > 0)
                std::printf ("piece %d: %d times, %.0f microseconds on average, %.0f at most\n", (int) k + 1, pieces[k].first, pieces[k].second / pieces[k].first, longest[k]);
    std::printf ("%d stretches, %.0f microseconds each\n", stretches, cost / std::max (stretches, 1));
    return 0;
}

/** The key of an accompaniment from rows of 28 floats (--listen): for every one log P (key), 24 floats, and by how many semitones the song has gone up. */
int harmony (const std::string& inPath, const std::string& outPath)
{
    std::ifstream in (inPath, std::ios::binary | std::ios::ate);
    std::vector<float> x ((std::size_t) in.tellg() / sizeof (float)), rows;
    in.seekg (0);
    in.read (reinterpret_cast<char*> (x.data()), (std::streamsize) (x.size() * sizeof (float)));
    BackingHarmony h;
    h.prepare (0.05);
    for (std::size_t i = 0; i + 28 <= x.size(); i += 28)
    {
        BackingFrame f;
        f.time = (double) x[i] * 48000.0;
        std::copy_n (x.begin() + (std::ptrdiff_t) i + 1, 12, f.chroma.begin());
        std::copy_n (x.begin() + (std::ptrdiff_t) i + 13, 12, f.bass.begin());
        f.sounding = x[i + 27] > 0.5f;
        h.push (f);
        rows.insert (rows.end(), h.keys().begin(), h.keys().end());
        rows.push_back ((float) h.moved());
    }
    std::ofstream out (outPath, std::ios::binary);
    out.write (reinterpret_cast<const char*> (rows.data()), (std::streamsize) (rows.size() * sizeof (float)));
    return 0;
}

/** What the listener hears in an accompaniment: rows of 28 floats (seconds, chroma, bass, tuning in cents, how sure, sounding). */
int listen (const std::string& inPath, const std::string& outPath)
{
    zygote::tools::AudioData in;
    std::string err;
    if (! zygote::tools::readWav (inPath, in, err))
    {
        std::fprintf (stderr, "%s\n", err.c_str());
        return 1;
    }
    BackingListener listener;
    listener.prepare (in.sampleRate);
    std::vector<float> rows;
    BackingFrame f;
    const auto& left = in.channels[0];
    const auto& right = in.channels[in.channels.size() > 1 ? 1 : 0];
    for (std::size_t n = 0; n < left.size(); ++n)
    {
        listener.push (left[n], right[n]);
        if (! listener.pop (f))
            continue;
        rows.push_back ((float) (f.time / in.sampleRate));
        rows.insert (rows.end(), f.chroma.begin(), f.chroma.end());
        rows.insert (rows.end(), f.bass.begin(), f.bass.end());
        rows.insert (rows.end(), { (float) f.tuningCents, (float) f.tuningSure, f.sounding ? 1.0f : 0.0f });
    }
    std::ofstream out (outPath, std::ios::binary);
    out.write (reinterpret_cast<const char*> (rows.data()), (std::streamsize) (rows.size() * sizeof (float)));
    return 0;
}

/** The correction planner alone, on analyses written by --analyze: seconds for hours of singing. */
int planFolder (const std::string& inDir, const std::string& outDir, int lookahead, const ZviaParameters& params, const std::string& guideDir,
                const std::shared_ptr<const IntentModel>& model, bool take, bool studio)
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
        if (params.correction.rescueMemory || params.correction.smartNotes)
            planner.prepareIntent (model);
        std::vector<float> keys, rows, stretches, looks; // stretches: when it was over, cents, seconds, gap, steady (IntentDecoder::Stretch);
        long long heard = 0, looked = 0;           // looks: how many stretches were learned, time, and the same of the one going on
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
            if (const auto& s = planner.getIntent().lastStretch(); s.count != heard)
            {
                heard = s.count;
                for (double x : { (double) f.time / 48000.0, s.cents, s.seconds, s.gap, s.steady })
                    stretches.push_back ((float) x);
                // the key so far: of the detector (sure of itself, which, how likely), of who reads the song and of who only looks for the key (which, how likely its
                // notes are the right ones)
                const auto found = planner.getKeyEstimate();
                std::vector<double> told { (double) f.time / 48000.0, found.confident ? 1.0 : 0.0, (double) (found.top[0].root + (found.top[0].minor ? 12 : 0)), found.top[0].probability };
                for (const auto* k : { &planner.getIntent().getFilter().keys(), &planner.getIntent().getFilter().found() })
                {
                    const auto best = (std::size_t) (std::max_element (k->begin(), k->end()) - k->begin());
                    told.push_back ((double) best);
                    told.push_back ((double) ((*k)[best] + (*k)[best < 12 ? 12 + (best + 9) % 12 : (best + 3) % 12]));
                }
                for (double x : told)
                    keys.push_back ((float) x);
            }
            if (const auto& l = planner.getIntent().lastLook(); l.count != looked)
            {
                looked = l.count;
                for (double x : { (double) heard, (double) f.time / 48000.0, l.cents, l.seconds, l.gap, l.steady })
                    looks.push_back ((float) x);
            }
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
        if (! stretches.empty()) // what the network was told (rescueMemory)
        {
            std::ofstream told (fs::path (outDir) / entry.path().stem().concat (".str"), std::ios::binary);
            told.write (reinterpret_cast<const char*> (stretches.data()), (std::streamsize) (stretches.size() * sizeof (float)));
            std::ofstream seen (fs::path (outDir) / entry.path().stem().concat (".look"), std::ios::binary);
            seen.write (reinterpret_cast<const char*> (looks.data()), (std::streamsize) (looks.size() * sizeof (float)));
            std::ofstream in_ (fs::path (outDir) / entry.path().stem().concat (".key"), std::ios::binary);
            in_.write (reinterpret_cast<const char*> (keys.data()), (std::streamsize) (keys.size() * sizeof (float)));
        }
        if (take && ! looks.empty()) // the studio: the take read again when it is over. When every stretch was over, seconds, pause before it, note
        {
            const auto& c = params.correction;
            const int origin = c.scaleMask == 0xFFF ? 24 : 24 + ((c.keyRoot % 12) + 12) % 12;
            const float* l = looks.data() + looks.size() - 6;
            if ((long long) l[0] == heard && l[3] > 0.03f) // the last one: nothing began after it
                stretches.insert (stretches.end(), { l[1] + 0.0025f, l[2], l[3], l[4], l[5] });
            std::vector<TakeReader::Stretch> sung;
            for (std::size_t i = 0; i < stretches.size(); i += 5)
                sung.push_back ({ stretches[i + 1] * 0.01f - (float) origin, stretches[i + 2], stretches[i + 4], stretches[i + 3] });
            const auto read = TakeReader::read (sung, c.scaleMask, ((c.scaleMask >> 3) & 1) != 0 && ((c.scaleMask >> 4) & 1) == 0, (float) c.rescueAmount, model.get());
            std::vector<float> notes;
            for (std::size_t j = 0; j < read.size(); ++j)
            {
                const auto best = std::max_element (read[j].begin(), read[j].end());
                const int from = *best > -1.0e3f ? (int) (best - read[j].begin()) - 8 : 0; // no note there at all: as sung
                notes.insert (notes.end(), { stretches[5 * j], sung[j].seconds, sung[j].gap, (float) ((int) std::nearbyint (sung[j].pitch) + from + origin) });
            }
            std::ofstream told (fs::path (outDir) / entry.path().stem().concat (".take"), std::ios::binary);
            told.write (reinterpret_cast<const char*> (notes.data()), (std::streamsize) (notes.size() * sizeof (float)));
        }
        if (studio) // the same through the Pitch Editing Studio: captured, cut into notes, read. When every note is over, seconds, pause before it, note, probability
        {
            const auto& c = params.correction;
            StudioModel notes;
            std::vector<CaptureFrame> captured;
            for (std::size_t i = 0; i + kTrackColumns <= data.size(); i += kTrackColumns)
                captured.push_back ({ (double) data[i], data[i + 3], data[i + 4], data[i + 7], data[i + 1] > 0.5f });
            notes.addCapture (captured.data(), (int) captured.size());
            const double at = 1200.0 * std::log2 (std::clamp (c.referenceHz, 380.0, 500.0) / 440.0);
            notes.segmentPending ({ absoluteMask (c.scaleMask, c.keyRoot), at }, 0.0);
            notes.applyReading (StudioReader::read ({ notes.grid(), notes.track(), notes.notes(), { c.scaleMask, c.keyRoot, c.referenceHz, c.rescueAmount } }, model.get()), at);
            std::vector<float> told;
            for (const auto& n : notes.notes())
                if (n.meant >= 0)
                    told.insert (told.end(), { (float) n.end, (float) (n.end - n.start), 0.0f, (float) n.meant, n.sure });
            std::ofstream file (fs::path (outDir) / entry.path().stem().concat (".studio"), std::ios::binary);
            file.write (reinterpret_cast<const char*> (told.data()), (std::streamsize) (told.size() * sizeof (float)));
        }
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
    if (std::string (argv[1]) == "--listen" && argc >= 4)
        return listen (argv[2], argv[3]);
    if (std::string (argv[1]) == "--harmony" && argc >= 4)
        return harmony (argv[2], argv[3]);
    if (std::string (argv[1]) == "--song-filter" && argc >= 4)
        return filterFile (argv[2], argv[3], argc > 4 ? argv[4] : "");
    if (std::string (argv[1]) == "--plan" && argc >= 4)
    {
        ZviaParameters p;
        int lookahead = 8;
        std::string guideDir;
        std::shared_ptr<const IntentModel> model;
        bool take = false, studio = false;
        for (int i = 4; i + 1 < argc; i += 2)
        {
            const std::string k = argv[i], val = argv[i + 1];
            const auto eq = val.find ('=');
            if (k == "--lookahead") lookahead = std::atoi (val.c_str());
            else if (k == "--guide") guideDir = val;
            else if (k == "--model") model = readModel (val);
            else if (k == "--take") take = val != "0";
            else if (k == "--studio") studio = val != "0";
            else if (k != "--set" || eq == std::string::npos || ! applySetting (p, val.substr (0, eq), std::atof (val.substr (eq + 1).c_str())))
            {
                std::fprintf (stderr, "unknown option %s %s\n", k.c_str(), val.c_str());
                return 2;
            }
        }
        return planFolder (argv[2], argv[3], lookahead, p, guideDir, model, take, studio);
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
    std::string framesPath, trackPath, timesPath;
    int block = 512;
    std::bitset<128> held;
    for (int i = 3; i + 1 < argc; i += 2)
    {
        const std::string k = argv[i], v = argv[i + 1];
        if (k == "--block") block = std::clamp (std::atoi (v.c_str()), 1, 8192);
        else if (k == "--times") timesPath = v; // research: microseconds of every block, 32-bit floats
        else if (k == "--model") config.intentModel = readModel (v); // the network that reads the song live
        else if (k == "--quality")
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
        else if (k == "--core") // 070: the sound of 0.7.0, as for a session saved by it
            config.sound070 = v == "070";
        else if (k == "--grains") // research: smoothMs,centre,soft,fromCents,fullCents
        {
            std::stringstream ss (v);
            std::string tok;
            const auto& g = config.grains;
            double p[5] { g.smoothSeconds * 1000.0, (double) g.centre, g.soft, g.fromCents, g.fullCents };
            for (int j = 0; j < 5 && std::getline (ss, tok, ','); ++j)
                p[j] = std::atof (tok.c_str());
            config.grains = { p[0] * 0.001, (int) p[1], p[2], p[3], p[4] };
        }
        else if (k == "--live-formants") // research: off, or hop,smoothMs,dipDb,fromCents,fullCents,trim,exactCents,wholeCents
        {
            config.liveFormants.enabled = v != "off";
            std::stringstream ss (v);
            std::string tok;
            double p[8] { (double) config.liveFormants.hop, config.liveFormants.smoothSeconds * 1000.0, config.liveFormants.dipDb,
                          config.liveFormants.fromCents, config.liveFormants.fullCents, config.liveFormants.trim, config.liveFormants.exactCents, config.liveFormants.wholeCents };
            for (int j = 0; config.liveFormants.enabled && j < 8 && std::getline (ss, tok, ','); ++j)
                p[j] = std::atof (tok.c_str());
            config.liveFormants.hop = (int) p[0];
            config.liveFormants.smoothSeconds = p[1] * 0.001;
            config.liveFormants.dipDb = p[2];
            config.liveFormants.fromCents = p[3];
            config.liveFormants.fullCents = p[4];
            config.liveFormants.exactCents = p[6];
            config.liveFormants.wholeCents = p[7];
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
        else if (k == "--track") // a backing track in the side-chain, listened to
            trackPath = v;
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
    zygote::tools::AudioData track;
    if (! trackPath.empty())
    {
        if (! zygote::tools::readWav (trackPath, track, err) || track.sampleRate != in.sampleRate)
        {
            std::fprintf (stderr, "the track cannot be read, or has another sample rate: %s\n", err.c_str());
            return 1;
        }
        params.correction.listenTrack = true;
    }
    const int channels = std::min (2, in.numChannels());
    const auto engine = std::make_unique<ZviaProcessor>(); // too large for the stack
    auto& zvia = *engine;
    zvia.setParameters (params);
    zvia.prepare (in.sampleRate, std::max (512, block), channels, config);
    zvia.setHeldNotes (held);
    const int latency = zvia.getLatencySamples();

    // Process the input plus a tail of `latency` samples, then remove the latency so the output
    // is time-aligned with the input.
    const int n = in.numSamples();
    std::vector<std::vector<float>> io ((std::size_t) channels, std::vector<float> ((std::size_t) (n + latency), 0.0f));
    for (int c = 0; c < channels; ++c)
        std::copy (in.channels[(std::size_t) c].begin(), in.channels[(std::size_t) c].end(), io[(std::size_t) c].begin());
    for (auto& c : track.channels)
        c.resize ((std::size_t) (n + latency), 0.0f);
    std::ofstream frames;
    if (! framesPath.empty())
    {
        frames.open (framesPath);
        frames << "time_s,voiced,input_cents,centre_cents,target_cents,output_cents,shift_cents,formant_ratio,wet,confidence,phase,vibrato,vibrato_rate,vibrato_depth,engine_weight\n";
    }
    CorrectionFrame f;
    std::vector<float> times;
    times.reserve ((std::size_t) ((n + latency) / block + 1));
    for (int pos = 0; pos < n + latency; pos += block)
    {
        const int len = std::min (block, n + latency - pos);
        float* ch[2] { io[0].data() + pos, io[(std::size_t) (channels - 1)].data() + pos };
        const auto since = std::chrono::steady_clock::now();
        if (track.channels.empty())
            zvia.process (ch, channels, len);
        else
        {
            const float* side[2] { track.channels.front().data() + pos, track.channels.back().data() + pos };
            zvia.process (ch, channels, len, side, 2);
        }
        times.push_back ((float) std::chrono::duration<double, std::micro> (std::chrono::steady_clock::now() - since).count());
        while (zvia.popFrame (f))
            if (frames.is_open())
                frames << (double) f.time / in.sampleRate << ',' << (f.voiced ? 1 : 0) << ',' << f.inputCents << ',' << f.centreCents << ','
                       << f.targetCents << ',' << f.outputCents << ',' << f.shiftCents << ',' << f.formantRatio << ',' << f.wet << ','
                       << f.confidence << ',' << (int) f.phase << ',' << (f.vibrato ? 1 : 0) << ',' << f.vibratoRateHz << ','
                       << f.vibratoDepthCents << ',' << f.engineWeight << '\n';
    }
    if (! timesPath.empty())
        std::ofstream (timesPath, std::ios::binary).write (reinterpret_cast<const char*> (times.data()), (std::streamsize) (times.size() * sizeof (float)));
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
    if (! track.channels.empty())
    {
        ZviaStatus s;
        zvia.readStatus (s);
        std::printf ("track: %s %s, sure %.2f, %+.1f cents\n", kNoteNames[(std::size_t) (s.trackKey % 12)], s.trackKey < 12 ? "major" : "minor", s.trackKeySure, s.trackCents);
    }
    return 0;
}
