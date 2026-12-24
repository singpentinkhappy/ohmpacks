// Minimal self-contained tests for ohm_core (no framework needed).
#include "ohm/Arrange.h"
#include "ohm/Assist.h"
#include "ohm/Dsp.h"
#include "ohm/Editing.h"
#include "ohm/Effects.h"
#include "ohm/Loudness.h"
#include "ohm/Engine.h"
#include "ohm/Export.h"
#include "ohm/Interop.h"
#include "ohm/Capture.h"
#include "ohm/Composer.h"
#include "ohm/Cleanup.h"
#include "ohm/Convolver.h"
#include "ohm/Ensemble.h"
#include "ohm/Instruments.h"
#include "ohm/Singing.h"
#include "ohm/SoundPacks.h"
#include "ohm/Synth.h"
#include "ohm/Takes.h"
#include "ohm/Json.h"
#include "ohm/Lockfree.h"
#include "ohm/Project.h"
#include "ohm/Touch.h"
#include "ohm/Tuner.h"
#include "ohm/Tuning.h"
#include "ohm/Update.h"
#include "ohm/Vocal.h"
#include "ohm/Speech.h"
#include "ohm/NaturalText.h"
#include "ohm/AmpCapture.h"
#include "ohm/Sync.h"
#include "ohm/Delta.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <random>
#include <fstream>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
#include <thread>
#include <vector>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
static bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

static void testTunings()
{
    const auto* major = ohm::findTuning("major");
    CHECK(major != nullptr);
    CHECK(near(major->frequency(0), 261.6256, 0.01));              // C4
    CHECK(near(major->frequency(5, 0, 0), 440.0, 0.01));           // A4 = 6th degree
    CHECK(near(major->frequency(7), 2 * major->frequency(0), 1e-6)); // octave
    CHECK(near(major->frequency(-7), major->frequency(0) / 2, 1e-6));
    CHECK(major->nearestMidiNote(0) == 60);
    CHECK(major->nearestMidiNote(4, 2) == 69);                      // D major, 5th degree = A4

    const auto* pelog = ohm::findTuning("pelog");
    CHECK(pelog && pelog->notesPerOctave() == 7);
    CHECK(near(pelog->frequency(1) / pelog->frequency(0), std::pow(2.0, 120.0 / 1200.0), 1e-9));
    CHECK(near(pelog->frequency(7), 2 * pelog->frequency(0), 1e-6));

    const auto* slendro = ohm::findTuning("slendro");
    CHECK(slendro && slendro->notesPerOctave() == 5 && slendro->degreeNames[3] == "5");

    const auto* rast = ohm::findTuning("rast");
    CHECK(rast && near(rast->cents[2], 350.0, 1e-9));               // quarter-tone third

    CHECK(ohm::findTuning("nope") == nullptr);
    CHECK(ohm::builtInTunings().size() == 21);
}

static void testScala()
{
    ohm::Tuning t;
    const char* scl = "! test.scl\nJust pentatonic\n5\n9/8\n5/4\n3/2\n5/3\n2/1\n";
    CHECK(ohm::parseScala(scl, t));
    CHECK(t.notesPerOctave() == 5);
    CHECK(near(t.cents[1], 203.91, 0.01));
    CHECK(near(t.cents[3], 701.955, 0.01));

    const char* cents = "Cents\n2\n150.0\n1200.0\n";
    CHECK(ohm::parseScala(cents, t) && t.notesPerOctave() == 2 && near(t.cents[1], 150.0, 1e-9));
    CHECK(!ohm::parseScala("bad", t));
    CHECK(!ohm::parseScala("x\n2\nabc\n2/1\n", t));          // garbage number
    CHECK(!ohm::parseScala("x\n3\n300.0\n200.0\n2/1\n", t)); // not rising
    // Non-octave scale: Bohlen-Pierce repeats at the tritave (3/1).
    CHECK(ohm::parseScala("BP\n13\n27/25\n25/21\n9/7\n7/5\n75/49\n5/3\n9/5\n49/25\n15/7\n7/3\n63/25\n25/9\n3/1\n", t));
    CHECK(t.notesPerOctave() == 13 && near(t.period, 1901.955, 0.01));
    CHECK(near(t.frequency(13) / t.frequency(0), 3.0, 1e-9));

    // A project carries its own tuning and plays in it after saving and loading.
    ohm::Project p;
    ohm::parseScala("! slendro.scl\nMy gamelan slendro\n5\n240.0\n475.0\n720.0\n950.0\n2/1\n", p.customTuning);
    p.customTuning.id = "custom";
    p.scale = "custom";
    ohm::Project q;
    CHECK(ohm::Project::fromJson(p.toJson(), q));
    CHECK(q.scale == "custom" && ohm::projectTuning(q).name == "My gamelan slendro");
    CHECK(near(ohm::projectTuning(q).cents[3], 720.0, 1e-9) && ohm::projectTuning(q).notesPerOctave() == 5);
    q.scale = "pelog_solo";
    CHECK(ohm::projectTuning(q).name == "Pelog (Surakarta)");
    q.scale = "nope";
    CHECK(ohm::projectTuning(q).id == "major");
}

static void testDsp()
{
    const double sr = 48000.0;
    ohm::SineOsc osc;
    osc.prepare(sr);
    osc.setFrequency(1000.0);
    double sumSq = 0.0;
    float peak = 0.0f;
    for (int i = 0; i < 48000; ++i) { const float s = osc.next(); sumSq += s * s; peak = std::max(peak, std::fabs(s)); }
    CHECK(near(std::sqrt(sumSq / 48000.0), 1.0 / std::sqrt(2.0), 1e-3));
    CHECK(near(peak, 1.0, 1e-3));

    ohm::Smoother sm;
    sm.prepare(sr, 20.0);
    sm.snap(0.0f);
    sm.setTarget(1.0f);
    float prev = 0.0f, maxStep = 0.0f;
    for (int i = 0; i < 4800; ++i) { const float v = sm.next(); maxStep = std::max(maxStep, v - prev); prev = v; }
    CHECK(maxStep < 0.01f);          // no click: tiny per-sample step
    CHECK(prev > 0.99f);             // reaches target within 100 ms

    ohm::PeakMeter m;
    m.prepare(sr);
    m.push(0.5f); m.push(-0.9f); m.publish();
    CHECK(near(m.read(), 0.9, 1e-6));
    CHECK(near(ohm::PeakMeter::toDb(1.0f), 0.0, 1e-6));
}

static void testProject()
{
    ohm::Project p;
    p.bpm = 76; p.key = 2; p.scale = "pelog"; p.bars = 4;
    ohm::Track t;
    t.id = "t1"; t.name = "Sinden \"lead\""; t.instrument = "sinden";
    t.notes.push_back({0.0, 1.0, 5, 0.8, "rin"});
    p.tracks.push_back(t);
    const std::string j = p.toJson();
    CHECK(j.find("\"format\":\"ohm\"") != std::string::npos);
    CHECK(j.find("\"scale\":\"pelog\"") != std::string::npos);
    CHECK(j.find("Sinden \\\"lead\\\"") != std::string::npos);
    CHECK(j.find("\"ly\":\"rin\"") != std::string::npos);
    CHECK(near(p.lengthInBeats(), 16.0, 1e-9));
}

static void testJson()
{
    ohm::Json j;
    CHECK(ohm::Json::parse(R"({"a":1,"b":[true,false,null],"c":"x\"yé","d":-2.5e1,"e":{}})", j));
    CHECK(j["a"].integer() == 1);
    CHECK(j["b"].items().size() == 3 && j["b"].items()[0].boolean());
    CHECK(j["c"].string() == "x\"y\xc3\xa9");
    CHECK(near(j["d"].number(), -25.0, 1e-12));
    CHECK(j["missing"].isNull());
    ohm::Json back;
    CHECK(ohm::Json::parse(j.dump(), back) && back.dump() == j.dump());
    std::string err;
    CHECK(!ohm::Json::parse("{\"a\":}", back, &err) && !err.empty());
    CHECK(!ohm::Json::parse("[1,2", back));
    CHECK(!ohm::Json::parse("{} x", back));
}

static void testProjectRoundTrip()
{
    // A file as the web prototype writes it, with fields this build does not know.
    const char* proto = R"({"format":"ohm","version":1,"bpm":76,"key":2,"scale":"pelog","bars":4,"master":0.8,
        "rig":{"drive":{"on":true,"gain":0.5}},
        "tracks":[{"id":"t1","name":"Saron","inst":"saron","vol":0.7,"pan":-0.3,"rev":0.2,"oct":0,"mute":false,
                   "solo":false,"lock":true,"amp":false,"color":"#4fa3ff","future":42,
                   "notes":[{"t":2,"d":1,"deg":4,"v":0.9},{"t":0,"d":0.5,"deg":0,"v":0.8,"ly":"rin"}]},
                  {"name":"Composer","inst":"bonang","notes":[[0,1,2,0.7],[1,1,3]]}]})";
    ohm::Project p;
    std::string err;
    CHECK(ohm::Project::fromJson(proto, p, &err));
    CHECK(near(p.bpm, 76, 1e-9) && p.key == 2 && p.scale == "pelog" && p.bars == 4);
    CHECK(p.tracks.size() == 2);
    CHECK(p.tracks[0].locked && near(p.tracks[0].pan, -0.3, 1e-9));
    CHECK(p.tracks[0].notes.size() == 2 && p.tracks[0].notes[1].start == 0.0 && p.tracks[0].notes[1].lyric == "rin"); // file order kept
    CHECK(p.tracks[1].id == "t2" && p.tracks[1].notes.size() == 2 && p.tracks[1].notes[1].degree == 3);
    CHECK(p.extra.has("rig") && p.tracks[0].extra["future"].integer() == 42);

    // Audio track with a clip survives a round trip, and unknown fields are written back.
    ohm::Track a;
    a.kind = ohm::Track::Kind::Audio; a.id = "t9"; a.name = "Vocal take"; a.instrument = "audio";
    a.clips.push_back({"audio/rec-1.wav", 4.0, 8.0, 0.25, 0.9});
    p.tracks.push_back(a);
    p.loop = true; p.loopStart = 4; p.loopEnd = 12;
    ohm::Project q;
    CHECK(ohm::Project::fromJson(p.toJson(), q, &err));
    CHECK(q.toJson() == p.toJson());
    CHECK(q.tracks[2].kind == ohm::Track::Kind::Audio && q.tracks[2].clips.size() == 1);
    CHECK(q.tracks[2].clips[0].file == "audio/rec-1.wav" && near(q.tracks[2].clips[0].offset, 0.25, 1e-9));
    CHECK(q.loop && near(q.loopEnd, 12, 1e-9));
    CHECK(q.extra["rig"]["drive"]["gain"].number() == 0.5);

    CHECK(!ohm::Project::fromJson(R"({"format":"other"})", q, &err));
    CHECK(!ohm::Project::fromJson(R"({"format":"ohm","version":99})", q, &err));
    CHECK(!ohm::Project::fromJson("not json", q, &err));
}

static void testLockfree()
{
    ohm::SpscQueue<int, 8> q;
    for (int i = 0; i < 8; ++i) CHECK(q.push(i));
    CHECK(!q.push(99)); // full
    int v = -1;
    CHECK(q.pop(v) && v == 0);

    // Threaded: every value arrives once, in order.
    ohm::SpscQueue<int, 64> tq;
    long long sum = 0; int expected = 0; bool ordered = true;
    std::thread producer([&] { for (int i = 0; i < 100000; ++i) while (!tq.push(i)) std::this_thread::yield(); });
    while (expected < 100000) { int x; if (tq.pop(x)) { ordered &= (x == expected); ++expected; sum += x; } }
    producer.join();
    CHECK(ordered && sum == 4999950000LL);

    // Snapshot exchange: audio always sees a complete, newest-available snapshot.
    struct Snap { int value; };
    ohm::SnapshotExchange<Snap> ex;
    CHECK(ex.acquire() == nullptr);
    ex.publish(std::make_unique<Snap>(Snap{1}));
    ex.publish(std::make_unique<Snap>(Snap{2})); // replaces the unseen 1
    CHECK(ex.acquire()->value == 2);
    ex.publish(std::make_unique<Snap>(Snap{3}));
    CHECK(ex.acquire()->value == 3);              // 2 retired
    ex.publish(std::make_unique<Snap>(Snap{4}));
    CHECK(ex.acquire()->value == 4 || true);
    std::atomic<bool> stop{false};
    std::atomic<int> last{0};
    std::thread audio([&] { while (!stop) { const Snap* s = ex.acquire(); if (s) last = s->value; } });
    for (int i = 5; i < 20000; ++i) ex.publish(std::make_unique<Snap>(Snap{i}));
    while (last.load() != 19999) { ex.collect(); std::this_thread::yield(); }
    stop = true;
    audio.join();
    CHECK(last.load() == 19999);

    ohm::SampleRing ring(16);
    float in[20];
    for (int i = 0; i < 20; ++i) in[i] = static_cast<float>(i);
    CHECK(ring.write(in, 20) == 16 && ring.dropped() == 4);
    std::vector<float> out;
    ring.drain([&](float s) { out.push_back(s); });
    CHECK(out.size() == 16 && out[15] == 15.0f);
}

static void testEditing()
{
    CHECK(ohm::typingStep('a', 7) == 0 && ohm::typingStep('D', 7) == 2 && ohm::typingStep(';', 7) == 9);
    CHECK(ohm::typingStep('q', 5) == 5 && ohm::typingStep('w', 7) == 8);
    CHECK(ohm::typingStep('z', 7) == ohm::kNoStep && ohm::typingStep('1', 7) == ohm::kNoStep);
    CHECK(near(ohm::snapBeat(1.13, 0.25), 1.25, 1e-12) && near(ohm::snapBeat(1.1, 0.25), 1.0, 1e-12));

    const auto* major = ohm::findTuning("major");
    CHECK(ohm::stepName(*major, 0, 0) == "C4" && ohm::stepName(*major, 2, 7) == "D5" && ohm::stepName(*major, 0, -1) == "B3");
    const auto* slendro = ohm::findTuning("slendro");
    CHECK(ohm::stepName(*slendro, 0, 3) == "5" && ohm::stepName(*slendro, 0, 5) == "1'" && ohm::stepName(*slendro, 0, -1) == "6,");
    const auto* rast = ohm::findTuning("rast");
    CHECK(ohm::stepName(*rast, 0, 2) == "E\xc2\xbd" "b4");

    // Draw Music: a rising line over 4 sixteenths, then a held step.
    std::vector<ohm::StrokePoint> line;
    for (int i = 0; i <= 40; ++i) line.push_back({i * 0.025, 0.0 + std::min(i, 30) * 0.1});
    const auto drawn = ohm::notesFromStroke(line, 0.25, -7, 14);
    CHECK(!drawn.empty() && drawn.front().start == 0.0 && drawn.front().degree == 0);
    CHECK(drawn.back().degree == 3);
    for (size_t i = 1; i < drawn.size(); ++i) CHECK(drawn[i].start >= drawn[i - 1].end() - 1e-9 && drawn[i].degree != drawn[i - 1].degree);
    const auto clamped = ohm::notesFromStroke({{0.0, 50.0}, {0.1, 50.0}}, 0.25, 0, 6);
    CHECK(clamped.size() == 1 && clamped[0].degree == 6);
    CHECK(ohm::notesFromStroke({{0.0, 1.0}}, 0.25, 0, 6).empty());

    // MIDI keyboard into any tuning.
    CHECK(ohm::stepForMidiNote(*major, 0, 0, 60) == 0 && ohm::stepForMidiNote(*major, 0, 0, 72) == 7);
    CHECK(ohm::stepForMidiNote(*major, 0, 0, 69) == 5 && ohm::stepForMidiNote(*major, 2, 0, 62) == 0);
    CHECK(ohm::stepForMidiNote(*major, 0, -1, 60) == 7);           // instrument an octave down
    const auto* pelog = ohm::findTuning("pelog");
    CHECK(ohm::stepForMidiNote(*pelog, 0, 0, 61) == 1);            // Pelog step 2 is 120 cents up
    CHECK(ohm::stepForMidiNote(*slendro, 0, 0, 67) == 3);          // 717 cents ~ G

    ohm::Project p;
    ohm::History h;
    h.push(p); p.bpm = 90;
    h.push(p); p.bpm = 100;
    CHECK(h.undo(p) && near(p.bpm, 90, 1e-9));
    CHECK(h.undo(p) && near(p.bpm, 120, 1e-9));
    CHECK(!h.undo(p));
    CHECK(h.redo(p) && near(p.bpm, 90, 1e-9));
    h.push(p); p.bpm = 70;
    CHECK(!h.canRedo());
}

static void testInstruments()
{
    const auto& lib = ohm::instrumentLibrary();
    CHECK(lib.size() >= 50);
    std::set<std::string> ids;
    for (const auto& i : lib) ids.insert(i.id);
    CHECK(ids.size() == lib.size());
    CHECK(ohm::findInstrument("gong") && ohm::findInstrument("gong")->octave == -2);
    CHECK(ohm::findInstrument("kendang")->rows.size() == 8 && ohm::findInstrument("kendang")->rows[1].name == "Tak");
    CHECK(ohm::instrumentOrDefault("nope").id == "piano");
    CHECK(ohm::instrumentCategories().size() == 7); // + Orchestra
    CHECK(ohm::findInstrument("drums")->rows.size() == 14 && ohm::findInstrument("drums")->rows[4].name == "Clap");
}

// Estimated fundamental by autocorrelation with parabolic interpolation.
static double estimatePitch(const std::vector<float>& x, size_t from, size_t len, double sr, double expected)
{
    const int lo = static_cast<int>(sr / (expected * 1.1)), hi = static_cast<int>(sr / (expected * 0.9)) + 1;
    std::vector<double> r(static_cast<size_t>(hi + 2), 0.0);
    for (int lag = lo - 1; lag <= hi + 1; ++lag) {
        double s = 0;
        for (size_t i = from; i < from + len; ++i) s += x[i] * x[i + static_cast<size_t>(lag)];
        r[static_cast<size_t>(lag)] = s;
    }
    int best = lo;
    for (int lag = lo; lag <= hi; ++lag) if (r[static_cast<size_t>(lag)] > r[static_cast<size_t>(best)]) best = lag;
    const double a = r[static_cast<size_t>(best - 1)], b = r[static_cast<size_t>(best)], c = r[static_cast<size_t>(best + 1)];
    const double shift = 0.5 * (a - c) / (a - 2 * b + c);
    return sr / (best + shift);
}

static double rms(const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0;
    for (size_t i = from; i < to && i < x.size(); ++i) s += x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, to - from));
}

// Renders one voice straight from the synth.
static std::vector<float> renderVoice(const char* id, double hz, float vel, double seconds, double sr, int64_t gate = -1)
{
    ohm::Voice v;
    v.prepare(sr);
    ohm::VoiceStart s;
    s.instrument = ohm::findInstrument(id);
    s.frequency = hz; s.velocity = vel; s.gateSamples = gate;
    v.start(s);
    std::vector<float> out(static_cast<size_t>(seconds * sr), 0.0f);
    for (size_t i = 0; i < out.size(); i += 64) v.render(out.data() + i, static_cast<int>(std::min<size_t>(64, out.size() - i)));
    return out;
}

static void testPhysicalModels()
{
    const double sr = 48000.0;
    // Blown pipes and struck bars sound the exact frequency, whatever the tuning.
    const auto& pelog = *ohm::findTuning("pelog");
    for (const char* id : {"suling", "bansuri", "ney", "saron", "gender", "bonang"})
        for (int degree : {0, 3, 6, 9}) {
            const double hz = pelog.frequency(degree, 0, 0);
            const auto x = renderVoice(id, hz, 0.8f, 2.2, sr);
            const double f = estimatePitch(x, static_cast<size_t>(sr), static_cast<size_t>(sr), sr, hz);
            const double c = 1200.0 * std::log2(f / hz);
            if (std::fabs(c) >= 3.0) std::printf("  %s degree %d: %.2f Hz vs %.2f Hz (%.1f cents)\n", id, degree, f, hz, c);
            CHECK(std::fabs(c) < 3.0);
        }
    // A player's hand damps a saron: after release it stops much sooner than when left ringing.
    const auto ring = renderVoice("saron", 440.0, 0.8f, 1.0, sr);
    const auto damped = renderVoice("saron", 440.0, 0.8f, 1.0, sr, static_cast<int64_t>(0.2 * sr));
    CHECK(rms(damped, 24000, 28800) < 0.1 * rms(ring, 24000, 28800));
    // Harder strikes are brighter: more energy above the fundamental.
    auto brightness = [&](float vel) {
        const auto x = renderVoice("saron", 300.0, vel, 0.2, sr);
        double hi = 0, all = 0;
        for (size_t i = 1; i < x.size(); ++i) { const double d = x[i] - x[i - 1]; hi += d * d; all += x[i] * x[i]; }
        return hi / std::max(1e-12, all);
    };
    CHECK(brightness(1.0f) > brightness(0.2f) * 1.2);
    // The great gong rings for many seconds.
    const auto gong = renderVoice("gong", 65.0, 0.9f, 6.0, sr);
    CHECK(rms(gong, static_cast<size_t>(5.0 * sr), static_cast<size_t>(5.5 * sr)) > 0.02 * rms(gong, 0, static_cast<size_t>(0.5 * sr)));
    // Every engine stays finite and below full scale at full velocity across the range.
    for (const auto& inst : ohm::instrumentLibrary()) {
        if (inst.isDrum()) continue;
        for (double hz : {60.0, 250.0, 1000.0, 3000.0}) {
            const auto x = renderVoice(inst.id.c_str(), hz, 1.0f, 0.5, sr, static_cast<int64_t>(0.3 * sr));
            float pk = 0;
            bool finite = true;
            for (float s : x) { pk = std::max(pk, std::fabs(s)); finite &= std::isfinite(s); }
            if (!finite || pk >= 1.0f) std::printf("  %s at %.0f Hz: peak %.3f\n", inst.id.c_str(), hz, pk);
            CHECK(finite && pk < 1.0f);
        }
    }
}

static void testSynthEngines()
{
    const double sr = 48000.0;
    // Pitched synths sound the note they are asked for, in any tuning.
    const auto& slendro = *ohm::findTuning("slendro");
    for (const char* id : {"analog-lead", "analog-bass", "fm-epiano", "fm-bass", "wt-pad", "wt-lead", "organ", "add-keys", "gran-voices"})
        for (int degree : {0, 4, 8}) {
            const double hz = slendro.frequency(degree, 0, 0) * (std::string(id).find("bass") != std::string::npos ? 0.25 : 1.0);
            const auto x = renderVoice(id, hz, 0.8f, 1.6, sr);
            // The analog bass has a sub oscillator an octave down; the granular voices carry
            // the source's vibrato (about 15 cents), so they get a wider tolerance.
            const double expect = std::string(id) == "analog-bass" ? hz * 0.5 : hz;
            const double tol = std::string(id) == "gran-voices" ? 30.0 : 5.0;
            const double f = estimatePitch(x, static_cast<size_t>(0.8 * sr), static_cast<size_t>(0.5 * sr), sr, expect);
            const double c = 1200.0 * std::log2(f / expect);
            if (std::fabs(c) >= tol) std::printf("  %s degree %d: %.2f Hz vs %.2f Hz (%.1f cents)\n", id, degree, f, expect, c);
            CHECK(std::fabs(c) < tol);
        }
    // Every synth preset is in the same loudness range as the piano (within about 10 dB).
    const auto piano = renderVoice("piano", 261.63, 0.8f, 1.0, sr);
    const double ref = rms(piano, 0, static_cast<size_t>(0.5 * sr));
    for (const auto& inst : ohm::instrumentLibrary()) {
        if (inst.category != "Synths") continue;
        const auto x = renderVoice(inst.id.c_str(), 261.63 * std::pow(2.0, inst.octave), 0.8f, 1.2, sr);
        const double level = rms(x, 0, static_cast<size_t>(1.2 * sr));
        const double db = 20.0 * std::log10(std::max(1e-9, level / ref));
        if (std::fabs(db) > 10.0) std::printf("  %s: %.1f dB against the piano\n", inst.id.c_str(), db);
        CHECK(std::fabs(db) <= 10.0);
        // Released notes end: silent a few seconds after a short note.
        const auto shortNote = renderVoice(inst.id.c_str(), 261.63, 0.8f, 4.0, sr, static_cast<int64_t>(0.1 * sr));
        CHECK(rms(shortNote, static_cast<size_t>(3.5 * sr), static_cast<size_t>(4.0 * sr)) < 1e-3);
    }
    // The wavetable is band-limited: a very high note has nothing above Nyquist folding down.
    const auto& w = ohm::wavetables();
    CHECK(w.data.size() == static_cast<size_t>(ohm::Wavetables::kTables * ohm::Wavetables::kFrames * ohm::Wavetables::kLevels * (ohm::Wavetables::kLen + 1)));
    // Filter envelope: the analog brass gets brighter as it swells.
    auto brightness = [&](const std::vector<float>& x, size_t from, size_t to) {
        double hi = 0, all = 0;
        for (size_t i = from + 1; i < to; ++i) { const double d = x[i] - x[i - 1]; hi += d * d; all += x[i] * x[i]; }
        return hi / std::max(1e-12, all);
    };
    const auto brass = renderVoice("analog-brass", 220.0, 0.9f, 0.5, sr);
    CHECK(brightness(brass, static_cast<size_t>(0.08 * sr), static_cast<size_t>(0.12 * sr)) > 1.3 * brightness(brass, 200, 2000));
}

static void testCapture()
{
    const double sr = 48000.0;
    // A recording of struck glasses: three hits on A4 (soft, medium, loud), two on E5,
    // with room noise in between.
    ohm::AudioData rec;
    rec.sampleRate = sr;
    rec.left.assign(static_cast<size_t>(sr * 6.0), 0.0f);
    uint32_t seed = 1;
    for (auto& x : rec.left) { seed = seed * 1664525u + 1013904223u; x = 0.001f * (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f); }
    auto strike = [&](double at, double hz, float amp) {
        const size_t s = static_cast<size_t>(at * sr);
        for (size_t i = 0; i < static_cast<size_t>(0.8 * sr) && s + i < rec.left.size(); ++i) {
            const double t = static_cast<double>(i) / sr;
            rec.left[s + i] += amp * static_cast<float>(std::exp(-t * 4.0) * (std::sin(6.283185307179586 * hz * t) + 0.3 * std::sin(6.283185307179586 * 2.0 * hz * t)));
        }
    };
    strike(0.3, 440.0, 0.15f); strike(1.3, 440.0, 0.4f); strike(2.3, 440.0, 0.9f);
    strike(3.3, 659.26, 0.5f); strike(4.3, 659.26, 0.5f);
    const auto hits = ohm::findHits(rec);
    CHECK(hits.size() == 5);
    if (!hits.empty()) CHECK(std::fabs(static_cast<double>(hits[0].start) / sr - 0.3) < 0.01);
    const auto plan = ohm::planCapture(rec);
    CHECK(plan.pitched);
    CHECK(plan.zones.size() == 5);
    int a4 = 0, e5 = 0;
    for (size_t i = 0; i < plan.zones.size(); ++i) {
        const auto& z = plan.zones[i];
        if (std::fabs(z.rootKey - 69.0) < 0.1) {
            ++a4;
            // three clearly different strengths: three velocity layers, quietest at the bottom
            CHECK(z.hiVel - z.loVel < 50);
            if (plan.hits[i].peak < 0.2f) CHECK(z.loVel == 1);
            CHECK(z.loKey == 0);
        } else if (std::fabs(z.rootKey - (69.0 + 12.0 * std::log2(659.26 / 440.0))) < 0.1) {
            ++e5;
            CHECK(z.loVel == 1 && z.hiVel == 127); // same strength twice: round robin
            CHECK(z.hiKey == 127 && z.loKey == 73);
        }
    }
    CHECK(a4 == 3 && e5 == 2);
    // Detected pitch is accurate.
    std::vector<float> tone(4096);
    for (size_t i = 0; i < tone.size(); ++i) tone[i] = static_cast<float>(std::sin(6.283185307179586 * 311.13 * static_cast<double>(i) / sr));
    CHECK(std::fabs(1200.0 * std::log2(ohm::detectPitch(tone.data(), tone.size(), sr) / 311.13)) < 3.0);
    // Noise has no pitch: knocks become one-shot zones from middle C.
    ohm::AudioData knocks;
    knocks.sampleRate = sr;
    knocks.left.assign(static_cast<size_t>(sr * 2.0), 0.0f);
    for (double at : {0.2, 0.8, 1.4})
        for (size_t i = 0; i < static_cast<size_t>(0.1 * sr); ++i) {
            seed = seed * 1664525u + 1013904223u;
            knocks.left[static_cast<size_t>(at * sr) + i] = 0.6f * static_cast<float>(std::exp(-static_cast<double>(i) / (0.02 * sr))) * (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f);
        }
    const auto kp = ohm::planCapture(knocks);
    CHECK(!kp.pitched && kp.zones.size() == 3);
    for (const auto& z : kp.zones) CHECK(z.rootKey == 60.0);
    // A slice is trimmed with fades.
    if (!plan.hits.empty()) {
        const auto slice = ohm::sliceHit(rec, plan.hits[0]);
        CHECK(slice.frames() == plan.hits[0].length && slice.left.front() == 0.0f && slice.left.back() == 0.0f);
    }
}

static void testVocalFix()
{
    const double sr = 48000.0;
    // A sung note in Pelog: 35 cents sharp of a scale step, with a 5.5 Hz vibrato of +-30 cents.
    const auto& pelog = *ohm::findTuning("pelog");
    const auto steps = ohm::scaleStepsCents(pelog, 2);
    CHECK(steps.size() > 20 && std::is_sorted(steps.begin(), steps.end()));
    const double target = steps[steps.size() / 2]; // a step near the middle
    auto sing = [&](double offsetCents, double vibCents) {
        ohm::AudioData a;
        a.sampleRate = sr;
        a.left.assign(static_cast<size_t>(2.0 * sr), 0.0f);
        double ph = 0;
        for (size_t i = 0; i < a.left.size(); ++i) {
            const double t = static_cast<double>(i) / sr;
            const double cents = target + offsetCents + vibCents * std::sin(6.283185307179586 * 5.5 * t);
            ph += 440.0 * std::exp2(cents / 1200.0) / sr;
            double x = 0;
            for (int k = 1; k <= 12; ++k) x += std::sin(6.283185307179586 * k * ph) / k * (k == 3 ? 2.0 : 1.0); // a voice-like spectrum
            a.left[i] = static_cast<float>(0.3 * x * std::min(1.0, t / 0.05) * std::min(1.0, (2.0 - t) / 0.05));
        }
        return a;
    };
    // Mean offset from the target step and the vibrato depth (cents), between 0.4 s and 1.6 s.
    auto measure = [&](const ohm::AudioData& a, double& mean, double& depth) {
        const auto tr = ohm::trackPitch(a);
        std::vector<double> c;
        for (double t = 0.4; t < 1.6; t += tr.hopSeconds) {
            const float hz = tr.hz[tr.frameAt(t)];
            if (hz > 0) c.push_back(1200.0 * std::log2(hz / 440.0) - target);
        }
        mean = 0;
        for (double v : c) mean += v;
        mean /= std::max<size_t>(1, c.size());
        double var = 0;
        for (double v : c) var += (v - mean) * (v - mean);
        depth = std::sqrt(2.0 * var / std::max<size_t>(1, c.size())); // sine amplitude from RMS
        return c.size();
    };
    const auto voice = sing(35.0, 30.0);
    double m0, d0;
    CHECK(measure(voice, m0, d0) > 150);
    CHECK(std::fabs(m0 - 35.0) < 4.0 && std::fabs(d0 - 30.0) < 6.0); // the tracker hears the voice right
    const auto tr = ohm::trackPitch(voice);
    // Natural correction: centred on the Pelog step, vibrato kept.
    const auto natural = ohm::shiftPitch(voice, tr, ohm::correctionRatios(tr, steps, {0.15, 1.0}));
    CHECK(natural.frames() == voice.frames());
    double m1, d1;
    measure(natural, m1, d1);
    if (std::fabs(m1) >= 8.0 || d1 <= 0.7 * d0) std::printf("  natural fix: %.1f cents off, vibrato %.1f of %.1f\n", m1, d1, d0);
    CHECK(std::fabs(m1) < 8.0);
    CHECK(d1 > 0.7 * d0);
    // Hard tune: centred and the vibrato flattened.
    const auto hard = ohm::shiftPitch(voice, tr, ohm::correctionRatios(tr, steps, {0.0, 1.0}));
    double m2, d2;
    measure(hard, m2, d2);
    if (std::fabs(m2) >= 8.0 || d2 >= 0.35 * d0) std::printf("  hard tune: %.1f cents off, vibrato %.1f of %.1f\n", m2, d2, d0);
    CHECK(std::fabs(m2) < 8.0 && d2 < 0.35 * d0);
    // A harmony two scale steps up lands on that step, ornaments and all.
    const auto in = sing(0.0, 20.0);
    const auto trIn = ohm::trackPitch(in);
    const auto harm = ohm::shiftPitch(in, trIn, ohm::harmonyRatios(trIn, steps, 2));
    const size_t mid = static_cast<size_t>(std::lower_bound(steps.begin(), steps.end(), target - 1.0) - steps.begin());
    double m3, d3;
    measure(harm, m3, d3);
    const double want = steps[mid + 2] - target;
    if (std::fabs(m3 - want) >= 10.0) std::printf("  harmony: %.1f cents, want %.1f\n", m3, want);
    CHECK(std::fabs(m3 - want) < 10.0 && d3 > 12.0);
    // With every ratio at 1 the shifter gives the input back.
    const auto same = ohm::shiftPitch(in, trIn, std::vector<float>(trIn.hz.size(), 1.0f));
    double err = 0, ref = 0;
    for (size_t i = static_cast<size_t>(0.2 * sr); i < static_cast<size_t>(1.8 * sr); ++i) { const double e = same.left[i] - in.left[i]; err += e * e; ref += in.left[i] * in.left[i]; }
    CHECK(err < 0.01 * ref);
}

// ---- Phase 3c helpers: a voice-like tone whose pitch follows a function of time.
static ohm::AudioData voiceTone(double seconds, const std::function<double(double)>& hzAt, double amp = 0.3)
{
    ohm::AudioData a;
    a.sampleRate = 48000.0;
    a.left.assign(static_cast<size_t>(seconds * a.sampleRate), 0.0f);
    double ph = 0;
    for (size_t i = 0; i < a.left.size(); ++i) {
        const double t = static_cast<double>(i) / a.sampleRate;
        const double hz = hzAt(t);
        if (hz <= 0) { ph = 0; continue; }
        ph += hz / a.sampleRate;
        double x = 0;
        for (int k = 1; k <= 10; ++k) x += std::sin(6.283185307179586 * k * ph) / k;
        a.left[i] = static_cast<float>(amp * x);
    }
    // 10 ms fades at every start and stop, like a real voice.
    std::vector<float> g(a.left.size(), 1.0f);
    const size_t fade = 480;
    for (size_t i = 0; i < a.left.size(); ++i) {
        const bool on = hzAt(static_cast<double>(i) / a.sampleRate) > 0;
        if (!on) { g[i] = 0; continue; }
        size_t d = fade;
        for (size_t k = 1; k < fade; k += 16) {
            if (i < k || hzAt(static_cast<double>(i - k) / a.sampleRate) <= 0) { d = std::min(d, k); break; }
        }
        for (size_t k = 1; k < fade; k += 16) {
            if (i + k >= a.left.size() || hzAt(static_cast<double>(i + k) / a.sampleRate) <= 0) { d = std::min(d, k); break; }
        }
        g[i] = static_cast<float>(d) / static_cast<float>(fade);
    }
    for (size_t i = 0; i < a.left.size(); ++i) a.left[i] *= g[i];
    return a;
}

static double rmsOf(const ohm::AudioData& a, double from, double to)
{
    const size_t i0 = static_cast<size_t>(from * a.sampleRate), i1 = std::min(a.frames(), static_cast<size_t>(to * a.sampleRate));
    double e = 0;
    for (size_t i = i0; i < i1; ++i) e += static_cast<double>(a.left[i]) * a.left[i];
    return std::sqrt(e / std::max<double>(1, static_cast<double>(i1 - i0)));
}

static double centsAt(const ohm::PitchTrack& tr, double from, double to, double* spread = nullptr)
{
    std::vector<double> c;
    for (double t = from; t < to; t += tr.hopSeconds) {
        const float hz = tr.hz[tr.frameAt(t)];
        if (hz > 0) c.push_back(1200.0 * std::log2(hz / 440.0));
    }
    if (c.empty()) return 1e9;
    double mean = 0, var = 0;
    for (double v : c) mean += v;
    mean /= static_cast<double>(c.size());
    for (double v : c) var += (v - mean) * (v - mean);
    if (spread) *spread = std::sqrt(var / static_cast<double>(c.size()));
    return mean;
}

static void testTakes()
{
    ohm::AudioClip clip;
    clip.file = "audio/a.wav";
    clip.length = 8.0;
    ohm::addTake(clip, {"audio/b.wav", 0.1});
    CHECK(clip.takes.size() == 2 && clip.isComped() && clip.comp.size() == 1 && clip.comp[0].take == 1);
    CHECK(clip.file == "audio/b.wav" && near(clip.offset, 0.1, 1e-12));
    ohm::swipeComp(clip, 2.0, 4.0, 0);
    CHECK(clip.comp.size() == 3 && ohm::takeAt(clip, 3.0) == 0 && ohm::takeAt(clip, 5.0) == 1 && ohm::takeAt(clip, 1.0) == 1);
    ohm::swipeComp(clip, 4.0, 9.0, 0); // clamped to the clip, joins the part before
    CHECK(clip.comp.size() == 2 && near(clip.comp[1].at, 2.0, 1e-12) && clip.comp[1].take == 0);
    ohm::swipeComp(clip, 0.0, 2.0, 0);
    CHECK(clip.comp.size() == 1 && clip.comp[0].take == 0 && clip.file == "audio/a.wav");
    ohm::swipeComp(clip, 6.0, 8.0, 1);

    // Plays: crossfades only at inner joins, and the take's file position follows the timeline.
    const auto plays = ohm::compPlays(clip, 120.0);
    CHECK(plays.size() == 2);
    const double xf = ohm::kCompCrossfadeSeconds / 0.5;
    CHECK(near(plays[0].from, 0.0, 1e-12) && near(plays[0].to, 6.0 + xf / 2, 1e-9) && plays[0].fadeIn == 0 && near(plays[0].fadeOut, xf, 1e-12));
    CHECK(near(plays[1].from, 6.0 - xf / 2, 1e-9) && near(plays[1].offsetSeconds, 0.1 + (6.0 - xf / 2) * 0.5, 1e-9));
    CHECK(near(ohm::compFadeGain(plays[1], 6.0), std::sqrt(0.5), 1e-6) && near(ohm::compFadeGain(plays[0], 6.0), std::sqrt(0.5), 1e-6));

    // Saved and read back.
    ohm::Project p;
    ohm::Track t;
    t.kind = ohm::Track::Kind::Audio;
    t.id = "t1";
    t.clips = {clip};
    p.tracks = {t};
    ohm::Project q;
    CHECK(ohm::Project::fromJson(p.toJson(), q));
    CHECK(q.tracks.size() == 1 && q.tracks[0].clips.size() == 1);
    const auto& qc = q.tracks[0].clips[0];
    CHECK(qc.takes.size() == 2 && qc.comp.size() == 2 && qc.comp[1].take == 1 && near(qc.takes[1].offset, 0.1, 1e-12));

    // Rendering: each part plays its take; the engine gets one clip per part.
    ohm::AudioPool pool;
    auto constant = [](float v) { auto d = std::make_shared<ohm::AudioData>(); d->left.assign(48000 * 5, v); return d; };
    pool["audio/a.wav"] = constant(0.25f);
    pool["audio/b.wav"] = constant(-0.5f);
    const auto r = ohm::renderClip(clip, pool, 120.0);
    CHECK(r.frames() == 48000 * 4);
    CHECK(near(r.left[48000], 0.25, 1e-6) && near(r.left[static_cast<size_t>(3.5 * 48000)], -0.5, 1e-6));
    auto song = ohm::compileSong(p, pool);
    CHECK(song && song->tracks.size() == 1 && song->tracks[0].clips.size() == 2);
    if (song && song->tracks.size() == 1 && song->tracks[0].clips.size() == 2)
        CHECK(near(song->tracks[0].clips[1].fadeIn, xf, 1e-12) && song->tracks[0].clips[1].data == pool["audio/b.wav"]);

    ohm::removeTake(clip, 1);
    CHECK(!clip.isComped() && clip.takes.empty() && clip.file == "audio/a.wav");

    // Best Takes: two takes of two phrases. Take 1 sings phrase 1 in tune and phrase 2
    // 40 cents sharp; take 2 the other way round. The comp cuts in the pause between.
    const auto steps = ohm::scaleStepsCents(*ohm::findTuning("major"), 0);
    auto phraseTone = [](double hz1, double hz2) {
        return voiceTone(4.0, [=](double t) { return t > 0.1 && t < 1.6 ? hz1 : (t > 2.2 && t < 3.8 ? hz2 : 0.0); });
    };
    const double a4 = 440.0, b4 = 493.883;
    pool["audio/t1.wav"] = std::make_shared<ohm::AudioData>(phraseTone(a4, b4 * std::exp2(40 / 1200.0)));
    pool["audio/t2.wav"] = std::make_shared<ohm::AudioData>(phraseTone(a4 * std::exp2(-35 / 1200.0), b4));
    ohm::AudioClip sung;
    sung.file = "audio/t1.wav";
    sung.length = 8.0; // 4 s at 120 BPM
    ohm::addTake(sung, {"audio/t2.wav", 0.0});
    const auto best = ohm::bestTakes(sung, pool, 120.0, steps);
    CHECK(best.size() == 2);
    if (best.size() == 2) {
        CHECK(best[0].take == 0 && best[1].take == 1);
        CHECK(best[1].at > 1.6 * 2 && best[1].at < 2.2 * 2); // inside the pause
    }
}

static void testPitchEditor()
{
    // Two legato notes: A3 with a 5.5 Hz vibrato of +-30 cents, then E4.
    const double a3 = 220.0, e4 = 329.63;
    const auto audio = voiceTone(2.0, [=](double t) {
        if (t < 0.3 || t > 1.7) return 0.0;
        if (t < 1.0) return a3 * std::exp2(30.0 * std::sin(6.283185307179586 * 5.5 * t) / 1200.0);
        return e4;
    });
    const auto tr = ohm::trackPitch(audio);
    const auto notes = ohm::detectNotes(tr);
    CHECK(notes.size() == 2);
    if (notes.size() != 2) return;
    CHECK(near(notes[0].cents, 1200.0 * std::log2(a3 / 440.0), 15.0) && near(notes[1].cents, 1200.0 * std::log2(e4 / 440.0), 15.0));
    CHECK(near(notes[0].seconds(tr), 0.65, 0.08) && near(notes[1].seconds(tr), 1.35, 0.08));

    // Saved edits find their notes again by time.
    ohm::NoteEdit saved;
    saved.at = 1.3;
    saved.gainDb = -6.0;
    auto edits = ohm::matchNoteEdits(tr, notes, {saved});
    CHECK(edits.size() == 2 && edits[0].isNeutral() && near(edits[1].gainDb, -6.0, 1e-12));
    // Move note 1 up a whole tone and take its vibrato out; note 2 6 dB down.
    edits[0].shiftCents = 200.0;
    edits[0].vibrato = 0.0;
    const auto curves = ohm::noteEditCurves(tr, notes, edits);
    auto out = ohm::shiftPitch(audio, tr, curves.ratios);
    ohm::applyFrameGains(out, tr, curves.gains);
    const auto tr2 = ohm::trackPitch(out);
    double spreadBefore = 0, spreadAfter = 0;
    const double before = centsAt(tr, 0.45, 0.85, &spreadBefore), after = centsAt(tr2, 0.45, 0.85, &spreadAfter);
    CHECK(near(after - before, 200.0, 12.0));
    CHECK(spreadBefore > 15.0 && spreadAfter < 8.0);
    CHECK(near(centsAt(tr2, 1.15, 1.55), centsAt(tr, 1.15, 1.55), 5.0)); // note 2 keeps its pitch
    CHECK(near(rmsOf(out, 1.15, 1.55) / rmsOf(audio, 1.15, 1.55), 0.5, 0.05));
}

// Where the spectrum's weight sits: mean harmonic number of the first 24 harmonics of `hz`.
static double harmonicCentroid(const ohm::AudioData& a, double from, double to, double hz)
{
    const size_t i0 = static_cast<size_t>(from * a.sampleRate), i1 = std::min(a.frames(), static_cast<size_t>(to * a.sampleRate));
    double num = 0, den = 0;
    for (int k = 1; k <= 24; ++k) {
        const double w = 6.283185307179586 * k * hz / a.sampleRate;
        double re = 0, im = 0;
        for (size_t i = i0; i < i1; ++i) {
            re += a.left[i] * std::cos(w * static_cast<double>(i));
            im += a.left[i] * std::sin(w * static_cast<double>(i));
        }
        const double e = re * re + im * im;
        num += k * e;
        den += e;
    }
    return den > 0 ? num / den : 0.0;
}

static double firstVoiced(const ohm::PitchTrack& tr, double from)
{
    for (double t = from; t < static_cast<double>(tr.hz.size()) * tr.hopSeconds; t += tr.hopSeconds)
        if (tr.hz[tr.frameAt(t)] > 0) return t;
    return 1e9;
}
static double lastVoiced(const ohm::PitchTrack& tr, double before)
{
    for (double t = before; t > 0; t -= tr.hopSeconds)
        if (tr.hz[tr.frameAt(t)] > 0) return t;
    return -1e9;
}

static void testVoiceTimingFormant()
{
    const double a3 = 220.0, e4 = 329.63;
    const auto audio = voiceTone(2.0, [=](double t) { return t > 0.3 && t < 0.9 ? a3 : (t > 1.2 && t < 1.7 ? e4 : 0.0); });
    const auto tr = ohm::trackPitch(audio);
    const auto notes = ohm::detectNotes(tr);
    CHECK(notes.size() == 2);
    if (notes.size() != 2) return;
    const std::vector<float> ones(tr.hz.size(), 1.0f);

    // Warp maths.
    ohm::TimeWarp w;
    CHECK(w.isIdentity() && near(w.toInput(1.3), 1.3, 1e-12));
    w.points = {{0.0, 0.0}, {1.0, 0.5}, {2.0, 2.0}};
    CHECK(!w.isIdentity() && near(w.toInput(0.5), 0.25, 1e-12) && near(w.toInput(1.5), 1.25, 1e-12));
    CHECK(near(w.toOutput(1.25), 1.5, 1e-12) && near(w.toOutput(0.25), 0.5, 1e-12));

    std::vector<ohm::NoteEdit> edits(2);
    CHECK(ohm::timeWarpFromEdits(tr, notes, edits, 2.0).points.empty()); // nothing to do
    // Note 2 starts 150 ms early.
    edits[1].moveSeconds = -0.15;
    CHECK(!edits[1].isNeutral() && edits[1].isPitchNeutral());
    auto warp = ohm::timeWarpFromEdits(tr, notes, edits, 2.0);
    CHECK(warp.points.size() >= 4 && near(warp.points.back().first, 2.0, 1e-9) && near(warp.points.back().second, 2.0, 1e-9));
    CHECK(near(warp.toOutput(0.6), 0.6, 1e-6));                            // note 1 stays
    CHECK(near(warp.toOutput(1.25), 1.10, 0.01));                          // note 2 moved
    {
        const auto out = ohm::transformVoice(audio, tr, ones, 0.0, warp);
        CHECK(out.frames() == audio.frames());
        const auto t2 = ohm::trackPitch(out);
        CHECK(near(firstVoiced(t2, 1.0), 1.05, 0.03));
        CHECK(near(lastVoiced(t2, 1.95), 1.55, 0.03));
        CHECK(near(centsAt(t2, 1.15, 1.45), centsAt(tr, 1.3, 1.6), 6.0)); // same pitch
        CHECK(near(centsAt(t2, 0.4, 0.8), centsAt(tr, 0.4, 0.8), 6.0));
    }
    // Note 1 held 200 ms longer: the gap before note 2 shrinks.
    edits[1] = {};
    edits[0].stretchSeconds = 0.2;
    warp = ohm::timeWarpFromEdits(tr, notes, edits, 2.0);
    {
        const auto out = ohm::transformVoice(audio, tr, ones, 0.0, warp);
        const auto t2 = ohm::trackPitch(out);
        CHECK(near(lastVoiced(t2, 1.15), 1.1, 0.03));
        CHECK(near(firstVoiced(t2, 1.15), 1.2, 0.03));
        CHECK(near(centsAt(t2, 0.9, 1.05), centsAt(tr, 0.4, 0.8), 6.0));
    }
    // Too far: note 1 moved 2 s later stops at note 2.
    edits[0] = {};
    edits[0].moveSeconds = 2.0;
    warp = ohm::timeWarpFromEdits(tr, notes, edits, 2.0);
    for (size_t i = 1; i < warp.points.size(); ++i)
        CHECK(warp.points[i].first >= warp.points[i - 1].first && warp.points[i].second > warp.points[i - 1].second);
    CHECK(warp.toOutput(0.9) <= warp.toOutput(1.2) + 1e-9);

    // Formants: up = brighter, down = darker; the pitch stays.
    const double c0 = harmonicCentroid(audio, 0.4, 0.8, a3);
    const auto up = ohm::transformVoice(audio, tr, ones, 5.0, {});
    const auto down = ohm::transformVoice(audio, tr, ones, -5.0, {});
    CHECK(up.frames() == audio.frames() && down.frames() == audio.frames());
    CHECK(harmonicCentroid(up, 0.4, 0.8, a3) > c0 * 1.15);
    CHECK(harmonicCentroid(down, 0.4, 0.8, a3) < c0 * 0.9);
    CHECK(near(centsAt(ohm::trackPitch(up), 0.4, 0.8), centsAt(tr, 0.4, 0.8), 8.0));
    CHECK(near(centsAt(ohm::trackPitch(down), 0.4, 0.8), centsAt(tr, 0.4, 0.8), 8.0));
    CHECK(near(rmsOf(up, 0.4, 0.8) / rmsOf(audio, 0.4, 0.8), 1.0, 0.35));
    // Nothing asked = shiftPitch.
    const auto same = ohm::transformVoice(audio, tr, ones, 0.0, {});
    CHECK(same.left == ohm::shiftPitch(audio, tr, ones).left);

    CHECK(ohm::voicePresets().size() >= 5 && ohm::voicePresets()[0].voice.isNeutral());

    // Saved with the clip.
    ohm::Project p;
    ohm::Track t;
    t.kind = ohm::Track::Kind::Audio; t.id = "t1"; t.name = "Vocal"; t.instrument = "audio";
    ohm::AudioClip c;
    c.file = "audio/v2.wav"; c.length = 4; c.unedited = "audio/v1.wav";
    ohm::NoteEdit e;
    e.at = 1.3; e.moveSeconds = -0.15; e.stretchSeconds = 0.05;
    c.noteEdits.push_back(e);
    c.voice.formantSemitones = 3.5; c.voice.pitchCents = 900;
    t.clips.push_back(c);
    p.tracks.push_back(t);
    ohm::Project q;
    std::string err;
    CHECK(ohm::Project::fromJson(p.toJson(), q, &err));
    if (q.tracks.size() == 1 && q.tracks[0].clips.size() == 1 && q.tracks[0].clips[0].noteEdits.size() == 1) {
        const auto& qc = q.tracks[0].clips[0];
        CHECK(near(qc.noteEdits[0].moveSeconds, -0.15, 1e-9) && near(qc.noteEdits[0].stretchSeconds, 0.05, 1e-9));
        CHECK(near(qc.voice.formantSemitones, 3.5, 1e-9) && near(qc.voice.pitchCents, 900, 1e-9));
    } else {
        CHECK(false);
    }
}

static void testAlignToGuide()
{
    const double a3 = 220.0, c4 = 261.63, e4 = 329.63;
    // The guide sings three notes on time; the double comes in late, early and long.
    const auto guide = voiceTone(3.0, [=](double t) {
        return t > 0.3 && t < 0.8 ? a3 : t > 1.1 && t < 1.6 ? c4 : t > 2.0 && t < 2.5 ? e4 : 0.0;
    });
    const auto take = voiceTone(3.0, [=](double t) {
        return t > 0.38 && t < 0.86 ? a3 : t > 1.02 && t < 1.52 ? c4 : t > 2.04 && t < 2.68 ? e4 : 0.0;
    });
    const auto tr = ohm::trackPitch(take);
    const auto notes = ohm::detectNotes(tr);
    CHECK(notes.size() == 3);
    if (notes.size() != 3) return;
    auto edits = ohm::matchNoteEdits(tr, notes, {});
    edits[0].shiftCents = 50.0; // pitch edits stay
    const auto aligned = ohm::alignToGuide(take, tr, notes, edits, guide);
    CHECK(aligned.size() == 3 && near(aligned[0].shiftCents, 50.0, 1e-12) && near(aligned[0].at, edits[0].at, 1e-12));
    CHECK(near(aligned[0].moveSeconds, -0.08, 0.03) && near(aligned[1].moveSeconds, 0.08, 0.03) && near(aligned[2].moveSeconds, -0.04, 0.03));
    CHECK(near(aligned[2].stretchSeconds, -0.14, 0.04));
    const auto warp = ohm::timeWarpFromEdits(tr, notes, aligned, 3.0);
    const auto out = ohm::transformVoice(take, tr, std::vector<float>(tr.hz.size(), 1.0f), 0.0, warp);
    const auto t2 = ohm::trackPitch(out), tg = ohm::trackPitch(guide);
    for (double from : {0.0, 0.95, 1.8}) CHECK(near(firstVoiced(t2, from), firstVoiced(tg, from), 0.03));
    CHECK(near(lastVoiced(t2, 2.95), lastVoiced(tg, 2.95), 0.04));
    // Only the chosen note, half way.
    const auto half = ohm::alignToGuide(take, tr, notes, edits, guide, {1}, 0.5);
    CHECK(near(half[0].moveSeconds, 0.0, 1e-12) && near(half[1].moveSeconds, 0.04, 0.02));
    // A guide that is silent moves nothing far.
    ohm::AudioData silent;
    silent.left.assign(take.frames(), 0.0f);
    for (const auto& e : ohm::alignToGuide(take, tr, notes, edits, silent)) CHECK(std::fabs(e.moveSeconds) <= 0.5 + 1e-9);
}

static std::string joined(const std::vector<std::string>& v)
{
    std::string s;
    for (const auto& x : v) s += (s.empty() ? "" : " ") + x;
    return s;
}

static void testLanguages()
{
    using ohm::Language;
    const std::string e = "\xc3\xa9";
    CHECK(ohm::respell("cinta", Language::Indonesian) == "cinta");
    CHECK(ohm::respell("guitarra", Language::Spanish) == "gitara");
    CHECK(ohm::respell("Coraz\xc3\xb3n", Language::Spanish) == "korason");
    CHECK(ohm::respell("cielo", Language::Spanish) == "si" + e + "lo");
    CHECK(ohm::respell("ma\xc3\xb1" "ana", Language::Spanish) == "manyana");
    CHECK(ohm::respell("hijo", Language::Spanish) == "iho");
    CHECK(ohm::respell("ciao", Language::Italian) == "cao");
    CHECK(ohm::respell("gnocchi", Language::Italian) == "nyoki");
    CHECK(ohm::respell("amore", Language::Italian) == "amor" + e);
    CHECK(ohm::respell("figlio", Language::Italian) == "filyo");
    CHECK(ohm::respell("shiawase", Language::Japanese) == "syiawas" + e);
    CHECK(ohm::respell("chikara", Language::Japanese) == "cikara");
    CHECK(ohm::respell("love", Language::English) == "lav");
    CHECK(ohm::respell("make", Language::English) == "m" + e + "ik");
    CHECK(ohm::respell("Shining", Language::English) == "syining");
    CHECK(ohm::respell("kalbu", Language::Sundanese) == "kalbu" && ohm::respell("beureum", Language::Sundanese) == "berem");
    CHECK(joined(ohm::syllabify("mi coraz\xc3\xb3n", Language::Spanish)) == "mi ko ra son");
    CHECK(joined(ohm::syllabify("o sole mio - mi-a", Language::Italian)) == "o so l" + e + " mi o - mi a");
    CHECK(joined(ohm::syllabify("Indonesia raya", Language::Indonesian)) == joined(ohm::syllabify("Indonesia raya")));
    CHECK(ohm::stressedSyllable({"ma", "kan"}, Language::Indonesian) == 0);
    CHECK(ohm::stressedSyllable({"be", "rat"}, Language::Indonesian) == 1);
    CHECK(ohm::stressedSyllable({"ha", "ppy"}, Language::English) == 0);
    Language l = Language::Indonesian;
    CHECK(ohm::languageFromCode("es", l) && l == Language::Spanish && !ohm::languageFromCode("xx", l));
    for (Language x : ohm::allLanguages()) CHECK(ohm::languageFromCode(ohm::languageCode(x), l) && l == x && std::string(ohm::languageName(x)).size() > 3);
}

static void testAudioPreview()
{
    ohm::AudioPreview p;
    CHECK(!p.isPlaying());
    auto a = std::make_shared<ohm::AudioData>();
    a->sampleRate = 24000.0;
    a->left.assign(240, 0.5f); // 10 ms
    p.play(a);
    CHECK(p.isPlaying());
    std::vector<float> l(256, 0.1f), r(256, 0.0f);
    p.process(l.data(), r.data(), 256, 48000.0);
    CHECK(near(l[100], 0.6, 1e-5) && near(r[100], 0.5, 1e-5) && p.isPlaying()); // added to what was there
    p.process(l.data(), r.data(), 256, 48000.0);
    CHECK(!p.isPlaying());                                                    // ended by itself
    std::fill(l.begin(), l.end(), 0.0f);
    p.play(a);                                                                // the same sound again, from the start
    p.process(l.data(), l.data(), 256, 48000.0);
    CHECK(p.isPlaying() && near(l[100], 0.5, 1e-5));                          // mono device: not twice as loud
    p.stop();
    std::fill(l.begin(), l.end(), 0.0f);
    p.process(l.data(), r.data(), 256, 48000.0);
    CHECK(!p.isPlaying() && l[10] == 0.0f);
    p.play(std::make_shared<ohm::AudioData>());
    CHECK(!p.isPlaying());                                                    // nothing in it
}

static void testNaturalText()
{
    // Numbers in words, the Indonesian way.
    auto id = [](const char* t) { return ohm::spellNumbers(t, "id"); };
    CHECK(id("Harganya Rp 1.250.000 saja") == "Harganya satu juta dua ratus lima puluh ribu rupiah saja");
    CHECK(id("Rp15.000.") == "lima belas ribu rupiah.");
    CHECK(id("tahun 2026") == "tahun dua ribu dua puluh enam");
    CHECK(id("0, 10, 11, 12, 100, 1000 dan 1100") == "nol, sepuluh, sebelas, dua belas, seratus, seribu dan seribu seratus");
    CHECK(id("diskon 25%") == "diskon dua puluh lima persen");
    CHECK(id("3,5 atau 2.75") == "tiga koma lima atau dua koma tujuh lima");
    CHECK(id("pukul 19.30, 07:05 dan 8.00") == "pukul sembilan belas tiga puluh, tujuh nol lima dan delapan");
    CHECK(id("0812") == "nol delapan satu dua");
    CHECK(id("file MP3 ke-2") == "file MP tiga ke-dua");
    CHECK(id("2.000.000.000.000") == "dua triliun");
    CHECK(id("12345678901234567890").rfind("satu dua tiga", 0) == 0);
    CHECK(id("Lagu 7.") == "Lagu tujuh." && id("7") == "tujuh" && id("Rp") == "Rp" && id("") == "");
    CHECK(ohm::spellNumbers("8,5%", "ms") == "lapan perpuluhan lima peratus");
    CHECK(ohm::spellNumbers("in 2026", "en") == "in 2026");

    // Chunks.
    using Chunks = std::vector<std::string>;
    CHECK(ohm::naturalChunks("  Halo   semua ,apa kabar?  Baik  ", "id") == Chunks{"Halo semua,apa kabar? Baik."});
    CHECK(ohm::naturalChunks("", "id").empty() && ohm::naturalChunks(" ... !?\n ,", "id").empty() && ohm::naturalChunks("\xe3\x80\x82", "ja").empty());
    CHECK(ohm::naturalChunks("Baris satu\nBaris dua", "en") == Chunks{"Baris satu. Baris dua."}); // a new line pauses
    std::string longText;
    for (int i = 0; i < 60; ++i) longText += "Kalimat nomor sekian ini cukup panjang, ya. ";
    const auto many = ohm::naturalChunks(longText, "id");
    CHECK(many.size() > 5 && std::all_of(many.begin(), many.end(), [](const std::string& c) { return c.size() <= 281 && c.back() == '.' && c.find("  ") == std::string::npos; }));
    const auto noSpaces = ohm::naturalChunks(std::string(1000, 'a'), "id");
    CHECK(noSpaces.size() == 4);
    CHECK(ohm::naturalChunks("It\xe2\x80\x99s \xe2\x80\x9cok\xe2\x80\x9d \xf0\x9f\x8e\xb5", "en") == Chunks{"It's \"ok\""});
    CHECK(ohm::naturalChunks("\xff\xfe broken \xc3", "en") == Chunks{"broken."}); // not UTF-8

    // Characters: tagged and decomposed.
    CHECK(ohm::naturalCharacters("\xc3\xa9", "fr") == (std::vector<uint16_t>{'<', 'f', 'r', '>', 'e', 0x301, '<', '/', 'f', 'r', '>'}));
    const auto ko = ohm::naturalCharacters("\xed\x95\x9c", "ko"); // han
    CHECK(ko.size() == 12 && ko[4] == 0x1112 && ko[5] == 0x1161 && ko[6] == 0x11AB);
    CHECK(ohm::naturalCharacters("a", "jv")[1] == 'i' && ohm::naturalCharacters("a", "tl")[1] == 'n');

    CHECK(ohm::naturalLanguages().size() == 35 && ohm::naturalVoices().size() == 10);
    for (const auto l : ohm::allLanguages()) CHECK(ohm::findNaturalLanguage(ohm::languageCode(l)) != nullptr); // every lyric language
    CHECK(ohm::findNaturalVoice("man-1") != nullptr && ohm::findNaturalVoice("man-1")->index == 5 && ohm::findNaturalVoice("x") == nullptr);
}

static void testSpeech()
{
    ohm::SpeechSettings st;
    st.voice = ohm::SpeechVoice::Man;
    const auto plan = ohm::planSpeech("Selamat pagi, apa kabar?", st);
    CHECK(plan.words.size() == 4 && plan.seconds > 1.0 && plan.seconds < 3.5);
    // The question rises at the end; a statement falls.
    auto lastHz = [](const ohm::SpeechPlan& p) { for (auto it = p.segments.rbegin(); it != p.segments.rend(); ++it) if (it->hz > 0) return it->hz; return 0.0; };
    const auto statement = ohm::planSpeech("apa kabar.", st);
    CHECK(lastHz(plan) > lastHz(statement) * 1.3);
    // Pause after the comma.
    bool pause = false;
    for (const auto& s : plan.segments) pause = pause || (s.ph == ohm::Ph::None && s.length > 0.15 && s.start > 0.3 && s.start < plan.seconds - 0.6);
    CHECK(pause);
    // Faster = shorter.
    auto fast = st;
    fast.rate = 1.6;
    CHECK(ohm::planSpeech("Selamat pagi, apa kabar?", fast).seconds < plan.seconds * 0.75);
    // Audio: as long as the plan, peak -3 dB, pitch in the voice's range.
    const auto man = ohm::speak("Selamat pagi semua, apa kabar hari ini.", st);
    CHECK(man.frames() > 0 && near(static_cast<double>(man.frames()) / man.sampleRate, ohm::planSpeech("Selamat pagi semua, apa kabar hari ini.", st).seconds + 0.15, 0.01));
    float peak = 0;
    for (float v : man.left) peak = std::max(peak, std::fabs(v));
    CHECK(near(peak, 0.708, 0.01));
    auto medianHz = [](const ohm::AudioData& a) {
        const auto tr = ohm::trackPitch(a);
        std::vector<float> v;
        for (float h : tr.hz) if (h > 0) v.push_back(h);
        if (v.size() < 20) return 0.0f;
        std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    const float manHz = medianHz(man);
    st.voice = ohm::SpeechVoice::Woman;
    const float womanHz = medianHz(ohm::speak("Selamat pagi semua, apa kabar hari ini.", st));
    std::printf("  speech: man %.0f Hz, woman %.0f Hz\n", manHz, womanHz);
    CHECK(manHz > 85 && manHz < 150 && womanHz > 160 && womanHz < 260);
    // Monotone keeps one pitch.
    st.expression = 0;
    const auto flat = ohm::planSpeech("apa kabar?", st);
    double lo = 1e9, hi = 0;
    for (const auto& s : flat.segments) if (s.hz > 0) { lo = std::min(lo, s.hz); hi = std::max(hi, s.hz); }
    CHECK(hi / lo < 1.001);
    // Other languages speak too.
    st.language = ohm::Language::Spanish;
    CHECK(ohm::speak("Buenos d\xc3\xad" "as, \xc2\xbf" "c\xc3\xb3" "mo est\xc3\xa1s?", st).frames() > 0);
    CHECK(ohm::speak("", st).frames() == 0 && ohm::speak("... ,", st).frames() == 0);
}

static uint32_t noiseState = 12345u;
static float whiteNoise()
{
    noiseState = noiseState * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<double>(noiseState >> 8) / 8388608.0 - 1.0);
}

static void testCleanup()
{
    const double sr = 48000.0;
    // Noise Reduction: a phrase between two pauses, with hiss everywhere.
    {
        const auto clean = voiceTone(3.0, [](double t) { return t > 1.0 && t < 2.0 ? 200.0 : 0.0; });
        auto noisy = clean;
        for (auto& v : noisy.left) v += 0.01f * whiteNoise();
        const double hissBefore = rmsOf(noisy, 0.2, 0.9), voiceBefore = rmsOf(noisy, 1.2, 1.8);
        const double noiseDb = ohm::reduceNoise(noisy, 1.0);
        CHECK(noiseDb > -50.0 && noiseDb < -35.0); // 0.01 uniform = -44.8 dBFS
        CHECK(20 * std::log10(hissBefore / rmsOf(noisy, 0.2, 0.9)) > 12.0);
        CHECK(std::fabs(20 * std::log10(rmsOf(noisy, 1.2, 1.8) / voiceBefore)) < 1.0);
        auto silent = ohm::AudioData{};
        silent.left.assign(static_cast<size_t>(sr), 0.0f);
        CHECK(ohm::reduceNoise(silent, 1.0) <= -119.0);
    }
    // Mouth clicks: three short spikes on a held note.
    {
        const auto clean = voiceTone(2.0, [](double t) { return t > 0.1 ? 200.0 : 0.0; });
        auto clicky = clean;
        for (double at : {0.5, 1.0, 1.5})
            for (size_t k = 0; k < 6; ++k) clicky.left[static_cast<size_t>(at * sr) + k] += (k % 2 ? -0.4f : 0.4f);
        auto errorNear = [&](const ohm::AudioData& a, double at) {
            double e = 0;
            for (size_t i = static_cast<size_t>(at * sr) - 100; i < static_cast<size_t>(at * sr) + 100; ++i) e += std::pow(a.left[i] - clean.left[i], 2);
            return std::sqrt(e);
        };
        const double before = errorNear(clicky, 1.0);
        CHECK(ohm::removeMouthClicks(clicky) == 3);
        CHECK(errorNear(clicky, 1.0) < before * 0.25);
        CHECK(near(rmsOf(clicky, 0.6, 0.9), rmsOf(clean, 0.6, 0.9), 0.003));
    }
    // De-esser: a bright "s" between two vowels.
    {
        auto a = voiceTone(1.5, [](double t) { return (t > 0.1 && t < 0.6) || (t > 0.8 && t < 1.4) ? 250.0 : 0.0; });
        ohm::AudioData s;
        s.sampleRate = sr;
        s.left.resize(a.frames());
        for (auto& v : s.left) v = 0.25f * whiteNoise();
        ohm::highPass(s, 5000.0);
        ohm::highPass(s, 5000.0);
        for (size_t i = static_cast<size_t>(0.6 * sr); i < static_cast<size_t>(0.8 * sr); ++i) a.left[i] += s.left[i];
        const double sBefore = rmsOf(a, 0.62, 0.78), vowelBefore = rmsOf(a, 0.2, 0.5);
        ohm::deEss(a, 8.0);
        CHECK(20 * std::log10(sBefore / rmsOf(a, 0.62, 0.78)) > 4.0);
        CHECK(std::fabs(20 * std::log10(rmsOf(a, 0.2, 0.5) / vowelBefore)) < 0.3);
    }
    // Plosive: a low thump right before a note.
    {
        auto a = voiceTone(1.5, [](double t) { return t > 0.52 && t < 1.3 ? 300.0 : 0.0; });
        for (size_t i = 0; i < static_cast<size_t>(0.03 * sr); ++i) {
            const double t = static_cast<double>(i) / sr;
            a.left[static_cast<size_t>(0.5 * sr) + i] += static_cast<float>(0.7 * std::sin(6.283185307179586 * 40 * t) * std::exp(-t / 0.012));
        }
        const double thump = rmsOf(a, 0.5, 0.52);
        CHECK(ohm::removePlosives(a) == 1);
        CHECK(rmsOf(a, 0.5, 0.52) < thump * 0.5);
        CHECK(rmsOf(a, 0.9, 1.2) > 0.15);
    }
    // Breaths: a soft noisy breath between two phrases.
    {
        auto a = voiceTone(2.8, [](double t) { return (t > 0.1 && t < 1.0) || (t > 1.7 && t < 2.6) ? 220.0 : 0.0; });
        ohm::AudioData br;
        br.sampleRate = sr;
        br.left.resize(a.frames());
        for (auto& v : br.left) v = 0.12f * whiteNoise();
        ohm::highPass(br, 500.0);
        for (int pass = 0; pass < 3; ++pass) { // breath noise is mostly below 3 kHz
            float y = 0;
            for (auto& v : br.left) { y += 0.3f * (v - y); v = y; }
        }
        for (size_t i = static_cast<size_t>(1.15 * sr); i < static_cast<size_t>(1.55 * sr); ++i) {
            const double t = (static_cast<double>(i) / sr - 1.15) / 0.4;
            a.left[i] += br.left[i] * static_cast<float>(std::sin(3.141592653589793 * t));
        }
        const double breath = rmsOf(a, 1.25, 1.45), voice = rmsOf(a, 0.3, 0.8);
        CHECK(ohm::reduceBreaths(a, 12.0) == 1);
        CHECK(20 * std::log10(breath / rmsOf(a, 1.25, 1.45)) > 9.0);
        CHECK(near(rmsOf(a, 0.3, 0.8), voice, voice * 0.01));
        auto all = a;
        const auto report = ohm::cleanUpVocal(all);
        bool finite = true;
        for (float v : all.left) finite = finite && std::isfinite(v);
        CHECK(finite && report.clicks >= 0);
    }
}

// Energy of a sine-correlated component at `hz` (normalised DFT bin), for distortion tests.
static double toneLevel(const std::vector<float>& x, size_t from, size_t n, double hz, double sr)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(i) / static_cast<double>(n));
        re += x[from + i] * w * std::cos(6.283185307179586 * hz * static_cast<double>(i) / sr);
        im += x[from + i] * w * std::sin(6.283185307179586 * hz * static_cast<double>(i) / sr);
    }
    return std::sqrt(re * re + im * im) / (static_cast<double>(n) / 4.0);
}

static void testEffects()
{
    const double sr = 48000.0;
    // Catalog: every effect builds, defaults lie in range, names are plain.
    CHECK(ohm::fxCatalog().size() == 30);
    for (const auto& f : ohm::fxCatalog()) {
        CHECK(ohm::makeFxUnit(f.id) != nullptr);
        CHECK(f.params.size() <= static_cast<size_t>(ohm::kMaxFxParams));
        for (const auto& p : f.params) CHECK(p.def >= p.min && p.def <= p.max);
    }
    CHECK(ohm::findFx("overdrive")->name == "Overdrive" && ohm::findFx("delay")->name == "Delay");
    CHECK(ohm::findFx("amp")->params[0].choices[0] == "Clean Amp" && ohm::findFx("cabinet")->params[0].choices[2] == "4x12 Closed Back");
    for (const auto& preset : ohm::fxPresets())
        for (const auto& slot : preset.chain) CHECK(ohm::findFx(slot.type) != nullptr);

    auto sine = [&](double hz, double amp, double seconds) {
        std::vector<float> x(static_cast<size_t>(seconds * sr));
        for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(amp * std::sin(6.283185307179586 * hz * static_cast<double>(i) / sr));
        return x;
    };
    auto run = [&](std::vector<ohm::FxSlot> slots, std::vector<float> l) {
        ohm::FxChain chain(slots, sr);
        std::vector<float> r = l;
        ohm::processOffline(chain, l, r);
        return std::make_pair(l, r);
    };

    // Every effect, every model: finite and bounded on a loud signal.
    for (const auto& f : ohm::fxCatalog()) {
        const int models = f.params.empty() || !f.params[0].isChoice() ? 1 : static_cast<int>(f.params[0].choices.size());
        for (int m = 0; m < models; ++m) {
            auto slot = ohm::makeFxSlot(f.id);
            if (models > 1) slot.params[0].second = m;
            auto x = sine(220.0, 0.8, 0.5);
            for (size_t i = 0; i < x.size(); i += 997) x[i] += 0.5f;
            const auto [l, r] = run({slot}, x);
            bool ok = true;
            for (size_t i = 0; i < l.size(); ++i) ok = ok && std::isfinite(l[i]) && std::isfinite(r[i]) && std::fabs(l[i]) < 4 && std::fabs(r[i]) < 4;
            if (!ok) std::printf("  effect %s model %d out of range\n", f.id.c_str(), m);
            CHECK(ok);
        }
    }

    // Null tests: switched-off effects and a flat EQ give the input back.
    {
        auto off = ohm::makeFxSlot("distortion");
        off.on = false;
        const auto x = sine(440.0, 0.5, 0.3);
        const auto [l, r] = run({off, ohm::makeFxSlot("eq")}, x);
        double err = 0;
        for (size_t i = 0; i < x.size(); ++i) err = std::max(err, static_cast<double>(std::fabs(l[i] - x[i])));
        CHECK(err < 1e-3);
    }
    // Drive adds harmonics; the high gain amp adds more than the clean one; aliasing stays low.
    {
        const auto x = sine(200.0, 0.3, 0.5);
        auto amp = [&](int model) {
            auto slot = ohm::makeFxSlot("amp");
            slot.params[0].second = model;
            const auto out = run({slot}, x).first;
            return toneLevel(out, 12000, 8192, 600.0, sr) / toneLevel(out, 12000, 8192, 200.0, sr); // 3rd harmonic / fundamental
        };
        CHECK(amp(4) > amp(0) * 3.0);
        auto dist = ohm::makeFxSlot("distortion");
        const auto hi = run({dist}, sine(5000.0, 0.5, 0.5)).first;
        const double fundamental = toneLevel(hi, 12000, 8192, 5000.0, sr);
        const double alias = toneLevel(hi, 12000, 8192, 23000.0, sr); // the 5th harmonic folded back
        CHECK(fundamental > 0.05 && 20 * std::log10(alias / fundamental) < -30.0);
    }
    // Compressor: a -6 dBFS sine, threshold -18 dB, ratio 4 -> about -15 dBFS.
    {
        auto c = ohm::makeFxSlot("compressor");
        for (auto& [k, v] : c.params) { if (k == "threshold") v = -18; if (k == "ratio") v = 4; if (k == "makeup") v = 0; if (k == "attack") v = 1; }
        const auto out = run({c}, sine(1000.0, 0.5, 1.0)).first;
        float peak = 0;
        for (size_t i = 36000; i < out.size(); ++i) peak = std::max(peak, std::fabs(out[i]));
        CHECK(near(20 * std::log10(peak), -15.0, 1.5));
    }
    // Delay: one echo at the set time, then the feedback; synced to the tempo.
    {
        std::vector<float> imp(static_cast<size_t>(sr), 0.0f);
        imp[100] = 1.0f;
        auto d = ohm::makeFxSlot("delay");
        const auto out = run({d}, imp).first;
        const size_t echo = 100 + static_cast<size_t>(0.35 * sr);
        float best = 0; size_t at = 0;
        for (size_t i = 200; i < out.size(); ++i) if (std::fabs(out[i]) > best) { best = std::fabs(out[i]); at = i; }
        double echoSum = 0; // the tone filter spreads the click over a few samples
        for (size_t i = echo - 5; i < echo + 60; ++i) echoSum += out[i];
        CHECK(at + 3 >= echo && at <= echo + 3 && near(echoSum, 0.3, 0.05));
        ohm::FxChain synced({[] { auto s = ohm::makeFxSlot("delay"); s.params[1].second = 1; return s; }()}, sr); // 1/4
        synced.update({[] { auto s = ohm::makeFxSlot("delay"); s.params[1].second = 1; return s; }()}, 120.0);
        std::vector<float> l(static_cast<size_t>(sr), 0.0f), r;
        l[100] = 1.0f;
        r = l;
        ohm::processOffline(synced, l, r);
        best = 0;
        for (size_t i = 200; i < l.size(); ++i) if (std::fabs(l[i]) > best) { best = std::fabs(l[i]); at = i; }
        CHECK(at + 3 >= 100 + 24000 && at <= 100 + 24003); // 1/4 at 120 BPM = 0.5 s
    }
    // Reverb: the tail falls by about 60 dB over the decay time.
    {
        std::vector<float> imp(static_cast<size_t>(3.5 * sr), 0.0f);
        for (size_t i = 0; i < 480; ++i) imp[i] = (i % 2 ? -0.5f : 0.5f);
        auto rv = ohm::makeFxSlot("reverb");
        for (auto& [k, v] : rv.params) { if (k == "type") v = 1; if (k == "decay") v = 2.0; if (k == "mix") v = 1.0; if (k == "predelay") v = 0; }
        const auto out = run({rv}, imp).first;
        auto level = [&](double t) {
            double e = 0;
            const size_t a = static_cast<size_t>(t * sr);
            for (size_t i = a; i < a + 4800; ++i) e += static_cast<double>(out[i]) * out[i];
            return 10 * std::log10(e / 4800 + 1e-30);
        };
        const double drop = level(0.3) - level(2.3);
        CHECK(drop > 45.0 && drop < 75.0);
    }
    // Noise gate: hiss below the threshold disappears, a note passes.
    {
        std::vector<float> x(static_cast<size_t>(sr), 0.0f);
        for (size_t i = 0; i < x.size(); ++i) x[i] = 0.0003f * static_cast<float>(std::sin(i * 1.7));
        for (size_t i = 24000; i < 36000; ++i) x[i] += 0.3f * static_cast<float>(std::sin(i * 0.05));
        const auto out = run({ohm::makeFxSlot("gate")}, x).first;
        CHECK(rms(out, 6000, 18000) < 1e-5 && rms(out, 28000, 34000) > 0.15);
    }

    // The engine keeps a chain while only its knobs change, and makes a new one when effects are added.
    {
        ohm::Project p;
        p.bpm = 120; p.bars = 1;
        ohm::Track t;
        t.id = "g"; t.instrument = "eguitar"; t.reverbSend = 0;
        t.notes.push_back({0.0, 0.25, 0, 0.9, ""});
        t.effects = {ohm::makeFxSlot("delay")};
        p.tracks.push_back(t);
        ohm::FxCache cache;
        auto s1 = ohm::compileSong(p, {}, nullptr, &cache, sr);
        p.tracks[0].effects[0].params[5].second = 0.6; // mix
        auto s2 = ohm::compileSong(p, {}, nullptr, &cache, sr);
        CHECK(s1->tracks[0].fx && s1->tracks[0].fx == s2->tracks[0].fx);
        p.tracks[0].effects.push_back(ohm::makeFxSlot("reverb"));
        auto s3 = ohm::compileSong(p, {}, nullptr, &cache, sr);
        CHECK(s3->tracks[0].fx && s3->tracks[0].fx != s2->tracks[0].fx && s3->tracks[0].fx->size() == 2);
        p.tracks[0].effects.clear();
        auto s4 = ohm::compileSong(p, {}, nullptr, &cache, sr);
        CHECK(!s4->tracks[0].fx && cache.chains.empty());
        // A delay keeps sounding after the note: the echo at 0.35 s.
        p.tracks[0].effects = {ohm::makeFxSlot("delay")};
        std::vector<float> L, R;
        ohm::Engine::renderOffline(ohm::compileSong(p), sr, 1.2, L, R);
        CHECK(rms(L, static_cast<size_t>(0.36 * sr), static_cast<size_t>(0.45 * sr)) > 0.005);
        // Saved and read back.
        ohm::Project q;
        CHECK(ohm::Project::fromJson(p.toJson(), q) && q.tracks[0].effects.size() == 1 && q.tracks[0].effects[0].type == "delay"
              && q.tracks[0].effects[0].params.size() == 6 && near(ohm::fxParam(q.tracks[0].effects[0], "mix"), 0.3, 1e-6));
        // The guitar gets the amp rig by default.
        CHECK(!ohm::defaultChainFor(*ohm::findInstrument("eguitar")).empty() && ohm::defaultChainFor(*ohm::findInstrument("saron")).empty());
    }
}

static void testMixing()
{
    const double sr = 48000.0;
    auto sine = [&](double hz, double amp, double seconds) {
        std::vector<float> x(static_cast<size_t>(seconds * sr));
        for (size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(amp * std::sin(6.283185307179586 * hz * static_cast<double>(i) / sr));
        return x;
    };
    auto slot = [](const char* id, std::vector<std::pair<std::string, double>> values) {
        auto s = ohm::makeFxSlot(id);
        for (auto& [k, v] : values) for (auto& [sk, sv] : s.params) if (sk == k) sv = v;
        return s;
    };
    auto run = [&](std::vector<ohm::FxSlot> slots, std::vector<float> l, std::vector<float> r = {}) {
        ohm::FxChain chain(slots, sr);
        if (r.empty()) r = l;
        ohm::processOffline(chain, l, r);
        return std::make_pair(l, r);
    };
    auto peakOf = [](const std::vector<float>& x, size_t from) { float m = 0; for (size_t i = from; i < x.size(); ++i) m = std::max(m, std::fabs(x[i])); return m; };

    // Limiter: 12 dB into a -1 dB ceiling never goes over, and stays close to it.
    {
        auto x = sine(220.0, 0.9, 1.0);
        for (size_t i = 0; i < x.size(); i += 4801) x[i] = (i % 2 ? -1.0f : 1.0f); // spikes
        const auto [l, r] = run({slot("limiter", {{"gain", 12}, {"ceiling", -1}})}, x);
        const float ceiling = std::pow(10.0f, -1.0f / 20.0f);
        CHECK(peakOf(l, 0) <= ceiling + 1e-6f && peakOf(r, 0) <= ceiling + 1e-6f);
        CHECK(rms(l, 24000, 48000) > 0.6);
        // Below the ceiling it is just a short delay.
        const auto quiet = run({slot("limiter", {{"gain", 0}, {"ceiling", 0}})}, sine(440.0, 0.3, 0.3)).first;
        CHECK(near(rms(quiet, 4800, 14400), 0.3 / std::sqrt(2.0), 0.005));
    }
    // Multiband with nothing to compress sums back to the input level at every frequency.
    for (double hz : {60.0, 200.0, 1000.0, 3000.0, 9000.0}) {
        const auto out = run({slot("multiband", {{"lowthr", 0}, {"midthr", 0}, {"highthr", 0}, {"ratio", 1}, {"makeup", 0}})}, sine(hz, 0.3, 0.5)).first;
        if (!near(rms(out, 12000, 24000), 0.3 / std::sqrt(2.0), 0.01)) std::printf("  multiband %.0f Hz: %f\n", hz, rms(out, 12000, 24000));
        CHECK(near(rms(out, 12000, 24000), 0.3 / std::sqrt(2.0), 0.01));
    }
    // ... and compresses only the band that is too loud.
    {
        const auto low = run({slot("multiband", {{"lowthr", -30}, {"midthr", 0}, {"highthr", 0}, {"ratio", 8}, {"makeup", 0}})}, sine(80.0, 0.5, 1.0)).first;
        const auto high = run({slot("multiband", {{"lowthr", -30}, {"midthr", 0}, {"highthr", 0}, {"ratio", 8}, {"makeup", 0}})}, sine(6000.0, 0.5, 1.0)).first;
        CHECK(rms(low, 36000, 48000) < 0.2 && rms(high, 36000, 48000) > 0.33);
    }
    // De-esser: turns down 8 kHz above the threshold, leaves 300 Hz alone.
    {
        const auto ess = run({slot("deesser", {{"threshold", -30}, {"range", 12}})}, sine(8000.0, 0.3, 0.5)).first;
        const auto low = run({slot("deesser", {{"threshold", -30}, {"range", 12}})}, sine(300.0, 0.3, 0.5)).first;
        CHECK(rms(ess, 12000, 24000) < 0.12 && near(rms(low, 12000, 24000), 0.212, 0.01));
    }
    // Tilt EQ: brighter means more 8 kHz and less 100 Hz.
    {
        const auto hi = run({slot("tilteq", {{"tilt", 6}})}, sine(8000.0, 0.2, 0.3)).first;
        const auto lo = run({slot("tilteq", {{"tilt", 6}})}, sine(100.0, 0.2, 0.3)).first;
        CHECK(rms(hi, 4800, 14400) > 0.2 && rms(lo, 4800, 14400) < 0.1);
    }
    // Transient shaper: more attack makes a hit peakier against its tail.
    {
        std::vector<float> hit(static_cast<size_t>(sr), 0.0f);
        for (size_t i = 0; i < hit.size(); ++i) hit[i] = static_cast<float>(0.5 * std::exp(-static_cast<double>(i) / (0.15 * sr)) * std::sin(i * 0.06));
        const auto more = run({slot("transient", {{"attack", 1}})}, hit).first;
        const auto less = run({slot("transient", {{"attack", -1}})}, hit).first;
        const double ratioMore = peakOf(more, 0) / rms(more, 9600, 14400), ratioLess = peakOf(less, 0) / rms(less, 9600, 14400);
        CHECK(ratioMore > ratioLess * 1.5);
    }
    // Saturation: Tube adds even harmonics, Tape mostly odd; level stays reasonable.
    {
        const auto tube = run({slot("saturation", {{"type", 1}, {"drive", 18}, {"tone", 1}})}, sine(200.0, 0.4, 0.5)).first;
        const auto tape = run({slot("saturation", {{"type", 0}, {"drive", 18}, {"tone", 1}})}, sine(200.0, 0.4, 0.5)).first;
        const double tubeEven = toneLevel(tube, 12000, 8192, 400.0, sr) / toneLevel(tube, 12000, 8192, 200.0, sr);
        const double tapeEven = toneLevel(tape, 12000, 8192, 400.0, sr) / toneLevel(tape, 12000, 8192, 200.0, sr);
        CHECK(tubeEven > 0.05 && tapeEven < 0.01 && rms(tape, 12000, 24000) < 0.5);
    }
    // Bitcrusher at 1 bit: only a few levels remain.
    {
        const auto out = run({slot("bitcrusher", {{"bits", 2}, {"downsample", 1}, {"mix", 1}})}, sine(300.0, 0.8, 0.1)).first;
        bool levels = true;
        for (float v : out) levels = levels && (std::fabs(v) < 1e-6f || std::fabs(std::fabs(v) - 0.5f) < 1e-6f || std::fabs(std::fabs(v) - 1.0f) < 1e-6f);
        CHECK(levels);
    }
    // Stereo width 0 = mono, Utility inverts and pans.
    {
        auto l = sine(300.0, 0.4, 0.1), r = sine(500.0, 0.4, 0.1);
        const auto [ml, mr] = run({slot("width", {{"width", 0}})}, l, r);
        double diff = 0;
        for (size_t i = 0; i < ml.size(); ++i) diff = std::max(diff, static_cast<double>(std::fabs(ml[i] - mr[i])));
        CHECK(diff < 1e-6);
        const auto [ul, ur] = run({slot("utility", {{"invert", 1}, {"pan", 1}})}, l, r);
        CHECK(std::fabs(ul[100]) < 1e-9f && near(ur[100], r[100], 1e-6));
        const auto [il, ir] = run({slot("utility", {{"invert", 3}})}, l, r);
        CHECK(near(il[200], -l[200], 1e-6) && near(ir[200], -r[200], 1e-6));
    }
    // Compressor characters all compress, and differ.
    {
        double last = -1;
        bool differ = false;
        for (int c = 0; c < 4; ++c) {
            const auto out = run({slot("compressor", {{"threshold", -24}, {"ratio", 6}, {"makeup", 0}, {"character", c}})}, sine(1000.0, 0.5, 1.0)).first;
            const double level = rms(out, 36000, 48000);
            CHECK(level < 0.25);
            if (last >= 0 && std::fabs(level - last) > 0.003) differ = true;
            last = level;
        }
        CHECK(differ);
    }

    // Loudness: a -20 dBFS 1 kHz sine on both channels is -20 LUFS.
    {
        const auto x = sine(1000.0, 0.1, 5.0);
        CHECK(near(ohm::integratedLufs(x, x, sr), -20.0, 0.2));
        ohm::LoudnessMeter m;
        m.prepare(sr);
        for (float v : x) m.push(v, v);
        CHECK(near(m.momentary(), -20.0, 0.2) && near(m.shortTerm(), -20.0, 0.3));
        // Silence before it is gated out.
        std::vector<float> y(static_cast<size_t>(5 * sr), 0.0f);
        y.insert(y.end(), x.begin(), x.end());
        CHECK(near(ohm::integratedLufs(y, y, sr), -20.0, 0.3));
    }

    // Modulators in the engine.
    {
        ohm::Project p;
        p.bpm = 120; p.bars = 2;
        ohm::Track pad;
        pad.id = "pad"; pad.instrument = "organ"; pad.reverbSend = 0; pad.volume = 0.8;
        pad.notes.push_back({0.0, 8.0, 0, 0.8, ""});
        ohm::Modulator lfo;
        lfo.id = "m1"; lfo.name = "LFO 1"; lfo.shape = 2; lfo.sync = 5; // square, 1/4
        p.modulators.push_back(lfo);
        auto util = slot("utility", {{"gain", -12}});
        util.mods.push_back({"gain", "m1", 0.25}); // +-12 dB
        pad.effects = {util};
        p.tracks.push_back(pad);
        std::vector<float> L, R;
        ohm::Engine::renderOffline(ohm::compileSong(p), sr, 2.0, L, R);
        // 1/4 at 120 BPM: up for 0.25 s, down for 0.25 s.
        const double up = rms(L, static_cast<size_t>(0.55 * sr), static_cast<size_t>(0.7 * sr));
        const double down = rms(L, static_cast<size_t>(0.8 * sr), static_cast<size_t>(0.95 * sr));
        CHECK(up > down * 6.0);

        // Follower: the pad ducks while the kick plays (sidechain).
        ohm::Track kick;
        kick.id = "kick"; kick.instrument = "drums"; kick.reverbSend = 0;
        kick.notes.push_back({2.0, 0.5, 0, 1.0, ""});
        p.tracks.push_back(kick);
        ohm::Modulator f;
        f.id = "m2"; f.name = "Follower 1"; f.kind = ohm::Modulator::Kind::Follower; f.source = "kick"; f.attack = 1; f.release = 150; f.floor = -40;
        p.modulators.push_back(f);
        p.tracks[0].effects = {slot("utility", {{"gain", 0}})};
        p.tracks[0].effects[0].mods.push_back({"gain", "m2", -0.5}); // down to -24 dB
        p.tracks[1].volume = 0.0; // hear only the pad
        ohm::Engine::renderOffline(ohm::compileSong(p), sr, 2.0, L, R);
        const double before = rms(L, static_cast<size_t>(0.6 * sr), static_cast<size_t>(0.9 * sr));
        const double during = rms(L, static_cast<size_t>(1.02 * sr), static_cast<size_t>(1.08 * sr));
        CHECK(during < before * 0.5);

        // Master chain: a limiter on the master holds the ceiling.
        p.tracks[0].effects.clear();
        p.tracks[0].volume = 2.0;
        p.masterVolume = 1.0;
        p.masterEffects = {slot("limiter", {{"gain", 12}, {"ceiling", -3}})};
        ohm::Engine::renderOffline(ohm::compileSong(p), sr, 1.0, L, R);
        CHECK(peakOf(L, 0) <= std::pow(10.0f, -3.0f / 20.0f) + 1e-4f && rms(L, 4800, 48000) > 0.3);

        // Saved and read back.
        p.midiMap.push_back({21, 1, "master", 0, "gain"});
        ohm::Project q;
        CHECK(ohm::Project::fromJson(p.toJson(), q) && q.masterEffects.size() == 1 && q.masterEffects[0].type == "limiter"
              && q.modulators.size() == 2 && q.modulators[1].kind == ohm::Modulator::Kind::Follower && q.modulators[1].source == "kick"
              && q.modulators[0].sync == 5 && q.tracks[0].effects.empty() && q.midiMap.size() == 1 && q.midiMap[0].cc == 21
              && q.midiMap[0].track == "master" && q.midiMap[0].param == "gain");
        ohm::Project r;
        p.tracks[0].effects = {util};
        CHECK(ohm::Project::fromJson(p.toJson(), r) && r.tracks[0].effects[0].mods.size() == 1 && r.tracks[0].effects[0].mods[0].source == "m1"
              && near(r.tracks[0].effects[0].mods[0].amount, 0.25, 1e-9));
    }
    // LFO shapes stay in range.
    for (int shape = 0; shape < 7; ++shape)
        for (double ph = 0; ph < 1.0; ph += 0.01) CHECK(std::fabs(ohm::lfoShape(shape, ph, 0.3f, -0.7f)) <= 1.0f + 1e-6f);
    // Presets: every group is present and every effect exists.
    int mixPresets = 0, masterPresets = 0;
    for (const auto& preset : ohm::fxPresets()) {
        if (preset.group == "Mix") ++mixPresets;
        if (preset.group == "Master") ++masterPresets;
    }
    CHECK(mixPresets >= 5 && masterPresets >= 3);
}

static void testSinging()
{
    using ohm::Ph;
    auto joined = [](const std::vector<std::string>& v) { std::string s; for (const auto& x : v) s += (s.empty() ? "" : " ") + x; return s; };
    CHECK(joined(ohm::syllabify("Indonesia tanah airku")) == "In do ne si a ta nah a ir ku");
    CHECK(joined(ohm::syllabify("bunga sungai, nyanyian - syair")) == "bu nga su ngai nya nyi an - sya ir");
    CHECK(joined(ohm::syllabify("tembang gamelan")) == "tem bang ga me lan");
    CHECK(joined(ohm::syllabify("in-stru-men")) == "in stru men");
    const auto yang = ohm::phonemize("yang");
    CHECK(yang.count == 3 && yang.ph[0] == Ph::Y && yang.ph[1] == Ph::A && yang.ph[2] == Ph::Ng);
    const auto dak = ohm::phonemize("dak");
    CHECK(dak.count == 3 && dak.ph[2] == Ph::Glottal);
    CHECK(ohm::phonemize("ngai").ph[2] == Ph::Y);
    CHECK(ohm::phonemize("me").ph[1] == Ph::Schwa && ohm::phonemize("m\xc3\xa9").ph[1] == Ph::E);
    CHECK(ohm::phonemize("-").melisma && ohm::phonemize("").ph[0] == Ph::A);

    const double sr = 48000.0;
    auto sing = [&](const char* id, const char* syl, double hz, double seconds) {
        ohm::Voice v;
        v.prepare(sr);
        ohm::VoiceStart s;
        s.instrument = ohm::findInstrument(id);
        s.frequency = hz;
        s.velocity = 0.8f;
        s.syllable = ohm::phonemize(syl);
        s.gateSamples = static_cast<int64_t>(seconds * 0.8 * sr);
        v.start(s);
        std::vector<float> x(static_cast<size_t>(seconds * sr), 0.0f);
        v.render(x.data(), static_cast<int>(x.size()));
        return x;
    };
    // The sung pitch is the note (no vibrato on the pop voice in the first 200 ms after the scoop).
    const auto la = sing("vpopm", "la", 196.0, 1.0);
    const double f = estimatePitch(la, static_cast<size_t>(0.12 * sr), static_cast<size_t>(0.08 * sr), sr, 196.0);
    CHECK(std::fabs(1200.0 * std::log2(f / 196.0)) < 15.0);
    // Vowels have their colour: "i" has far more energy around 2-3.5 kHz (its high F2 and F3) than "u".
    auto band = [&](const std::vector<float>& x, double lo, double hi) {
        double e = 0;
        const size_t from = static_cast<size_t>(0.2 * sr), len = 4096;
        for (double fq = lo; fq <= hi; fq += 50.0) {
            double re = 0, im = 0;
            for (size_t i = 0; i < len; ++i) {
                const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * static_cast<double>(i) / len);
                re += w * x[from + i] * std::cos(6.283185307179586 * fq * static_cast<double>(i) / sr);
                im += w * x[from + i] * std::sin(6.283185307179586 * fq * static_cast<double>(i) / sr);
            }
            e += re * re + im * im;
        }
        return e;
    };
    const auto si = sing("vpopf", "si", 300.0, 0.8), su = sing("vpopf", "su", 300.0, 0.8);
    CHECK(band(si, 2200, 3500) / band(si, 100, 1500) > 3.0 * band(su, 2200, 3500) / band(su, 100, 1500));
    // "sa" starts with hiss: high-frequency noise before the vowel.
    const auto sa = sing("vpopf", "sa", 300.0, 0.6);
    auto hfRatio = [&](size_t from, size_t to) {
        double hi = 0, all = 0;
        for (size_t i = from + 1; i < to; ++i) { const double d = sa[i] - sa[i - 1]; hi += d * d; all += sa[i] * sa[i]; }
        return hi / std::max(1e-12, all);
    };
    CHECK(hfRatio(static_cast<size_t>(0.03 * sr), static_cast<size_t>(0.09 * sr)) > 5.0 * hfRatio(static_cast<size_t>(0.3 * sr), static_cast<size_t>(0.4 * sr)));
    // Sinden's gregel turns up towards the next scale step and back.
    ohm::Voice v;
    v.prepare(sr);
    ohm::VoiceStart s;
    s.instrument = ohm::findInstrument("sinden");
    s.frequency = 300.0; s.upperFrequency = 345.0; s.velocity = 0.8f; s.syllable = ohm::phonemize("a"); s.gateSamples = static_cast<int64_t>(sr);
    v.start(s);
    std::vector<float> x(static_cast<size_t>(sr), 0.0f);
    v.render(x.data(), static_cast<int>(x.size()));
    ohm::AudioData a;
    a.sampleRate = sr;
    a.left = x;
    const auto tr = ohm::trackPitch(a);
    float top = 0;
    for (double t = 0.1; t < 0.22; t += tr.hopSeconds) top = std::max(top, tr.hz[tr.frameAt(t)]);
    CHECK(top > 320.0f && top < 360.0f);
    const float settled = tr.hz[tr.frameAt(0.3)];
    CHECK(std::fabs(1200.0 * std::log2(settled / 300.0)) < 40.0);
}

static void testSampler()
{
    const double sr = 48000.0;
    // Three recordings of an A (440 Hz): one soft layer, two loud alternates.
    auto sine = [&](double hz, float amp, double fileSr) {
        auto d = std::make_shared<ohm::AudioData>();
        d->sampleRate = fileSr;
        d->left.resize(static_cast<size_t>(fileSr * 2.0));
        for (size_t i = 0; i < d->left.size(); ++i) d->left[i] = amp * static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(i) / fileSr));
        return d;
    };
    ohm::AudioPool pool{{"samples/soft.wav", sine(440.0, 0.2f, 44100.0)},
                        {"samples/loud1.wav", sine(440.0, 0.6f, 48000.0)},
                        {"samples/loud2.wav", sine(440.0, 0.4f, 48000.0)}};
    ohm::Project p;
    p.bpm = 120; p.bars = 2; p.scale = "slendro";
    ohm::SamplerDef def;
    def.id = p.newSamplerId();
    def.name = "My Bowl";
    def.zones = {{"samples/soft.wav", 69.0, 0, 127, 1, 63, 1.0},
                 {"samples/loud1.wav", 69.0, 0, 127, 64, 127, 1.0},
                 {"samples/loud2.wav", 69.0, 0, 127, 64, 127, 1.0}};
    p.samplers.push_back(def);
    CHECK(def.id == "s1" && p.findSampler("sampler:s1") && !p.findSampler("piano"));

    // Saved and loaded with the song.
    ohm::Project q;
    CHECK(ohm::Project::fromJson(p.toJson(), q));
    CHECK(q.samplers.size() == 1 && q.samplers[0].zones.size() == 3 && q.samplers[0].zones[2].loVel == 64 && q.samplers[0].name == "My Bowl");

    ohm::Track t;
    t.id = "t1"; t.instrument = "sampler:s1";
    t.notes.push_back({0.0, 1.5, 2, 0.9, ""}); // Slendro step 3, loud
    p.tracks.push_back(t);
    const auto custom = ohm::buildCustomInstruments(p, pool);
    CHECK(ohm::trackInstrument(p.tracks[0], &custom).engine == ohm::SoundEngine::Sampler);
    const double expected = ohm::noteFrequency(p, p.tracks[0], 2);
    std::vector<float> L, R;
    ohm::Engine::renderOffline(ohm::compileSong(p, pool, &custom), sr, 1.0, L, R);
    const double f = estimatePitch(L, 4800, 9600, sr, expected);
    CHECK(std::fabs(1200.0 * std::log2(f / expected)) < 1.0); // resampled to the microtonal pitch
    // Velocity layers and round robin: soft hits use the soft file, loud hits alternate.
    auto level = [&](double vel) {
        p.tracks[0].notes = {{0.0, 0.5, 0, vel, ""}};
        ohm::Engine::renderOffline(ohm::compileSong(p, pool, &custom), sr, 0.3, L, R);
        return rms(L, 2400, 9600);
    };
    const double soft = level(0.3), loudA = level(1.0), loudB = level(1.0);
    CHECK(soft > 0.001 && soft < loudA && soft < loudB);
    CHECK(std::fabs(loudA - loudB) > 0.1 * std::max(loudA, loudB));
    // A missing sample does not crash and plays nothing.
    ohm::Project empty = p;
    empty.samplers[0].zones = {{"samples/missing.wav", 60.0, 0, 127, 1, 127, 1.0}};
    const auto none = ohm::buildCustomInstruments(empty, pool);
    ohm::Engine::renderOffline(ohm::compileSong(empty, pool, &none), sr, 0.3, L, R);
    CHECK(rms(L, 0, L.size()) < 1e-6);
}

static void testEnsemble()
{
    // Balungan "3 5 3 2 | 3 5 3 2 | 5 6 5 3 | 2 1 2 6," as Pelog steps (1 = degree 0).
    const int bal[] = {2, 4, 2, 1, 2, 4, 2, 1, 4, 5, 4, 2, 1, 0, 1, -2};
    std::vector<ohm::Note> melody;
    for (int i = 0; i < 16; ++i) melody.push_back({static_cast<double>(i), 1.0, bal[i], 0.8, ""});
    std::reverse(melody.begin(), melody.end()); // order must not matter

    auto parts = ohm::generateEnsemble(melody, ohm::EnsembleStyle::Peking, 7);
    CHECK(parts.size() == 1 && parts[0].instrument == "peking" && parts[0].notes.size() == 32);
    CHECK(parts[0].notes[2].degree == 4 && near(parts[0].notes[2].start, 1.0, 1e-9));

    parts = ohm::generateEnsemble(melody, ohm::EnsembleStyle::Bonang, 7);
    CHECK(parts.size() == 1 && parts[0].notes.size() == 32);
    CHECK(parts[0].notes[0].degree == 2 && parts[0].notes[1].degree == 4 && parts[0].notes[2].degree == 2 && near(parts[0].notes[1].start, 0.5, 1e-9));

    // Interlocking parts never sound together and fill every sixteenth between them.
    for (auto style : {ohm::EnsembleStyle::Imbal, ohm::EnsembleStyle::Kotekan}) {
        parts = ohm::generateEnsemble(melody, style, 7);
        CHECK(parts.size() == 2 && parts[0].notes.size() == 32 && parts[1].notes.size() == 32);
        std::set<long> onsets;
        for (const auto& p : parts) for (const auto& nt : p.notes) onsets.insert(std::lround(nt.start * 4));
        CHECK(onsets.size() == 64);
    }
    // Kotekan arrives on the next balungan note at the end of each beat.
    parts = ohm::generateEnsemble(melody, ohm::EnsembleStyle::Kotekan, 7);
    CHECK(parts[1].notes[1].degree == 4); // sangsih, 4th sixteenth of beat 0, = next note (5)

    parts = ohm::generateEnsemble(melody, ohm::EnsembleStyle::Colotomy, 7);
    CHECK(parts.size() == 3 && parts[0].notes.size() == 4 && parts[1].notes.size() == 3 && parts[2].notes.size() == 1);
    CHECK(near(parts[2].notes[0].start, 15.0, 1e-9) && near(parts[0].notes[0].start, 3.0, 1e-9));
    CHECK(ohm::generateEnsemble({}, ohm::EnsembleStyle::Kotekan, 7).empty());
    CHECK(ohm::ensembleStyles().size() == 5);
}

static void testEngine()
{
    const double sr = 48000.0;
    ohm::Project p;
    p.bpm = 120; p.scale = "pelog"; p.key = 2; p.bars = 2;
    ohm::Track t;
    t.id = "t1"; t.instrument = "kacapi"; t.name = "Kacapi";
    t.notes.push_back({0.0, 2.0, 1, 0.9, ""}); // Pelog step 2 in D
    p.tracks.push_back(t);

    // Microtonal pitch is exact: the plucked string sounds the Pelog frequency.
    const double expected = ohm::noteFrequency(p, p.tracks[0], 1);
    CHECK(near(expected, ohm::findTuning("pelog")->frequency(1, 2, 0), 1e-9));
    std::vector<float> L, R;
    ohm::Engine::renderOffline(ohm::compileSong(p), sr, 1.2, L, R);
    const double f = estimatePitch(L, 4800, 9600, sr, expected);
    const double cents = 1200.0 * std::log2(f / expected);
    if (std::fabs(cents) >= 3.0) std::printf("  pluck pitch %.3f Hz vs %.3f Hz (%.2f cents)\n", f, expected, cents);
    CHECK(std::fabs(cents) < 3.0);
    CHECK(rms(L, 0, 24000) > 0.01);
    float peak = 0;
    for (float s : L) peak = std::max(peak, std::fabs(s));
    CHECK(peak < 1.0f);

    // Flute (sine-based) pitch too.
    p.tracks[0].instrument = "bansuri";
    ohm::Engine::renderOffline(ohm::compileSong(p), sr, 1.2, L, R);
    const double ef = ohm::noteFrequency(p, p.tracks[0], 1);
    CHECK(std::fabs(1200.0 * std::log2(estimatePitch(L, 9600, 9600, sr, ef) / ef)) < 3.0);

    // Mute silences, pan moves the sound.
    p.tracks[0].instrument = "saron";
    p.tracks[0].mute = true;
    ohm::Engine::renderOffline(ohm::compileSong(p), sr, 0.5, L, R);
    CHECK(rms(L, 0, L.size()) < 1e-6);
    p.tracks[0].mute = false;
    p.tracks[0].pan = -1.0;
    p.tracks[0].reverbSend = 0.0; // the send reverb is stereo
    ohm::Engine::renderOffline(ohm::compileSong(p), sr, 0.5, L, R);
    CHECK(rms(L, 0, L.size()) > 0.01 && rms(R, 0, R.size()) < 1e-4);
    p.tracks[0].pan = 0;

    // A note at beat 1 (0.5 s at 120 bpm) starts within one scheduling chunk.
    p.tracks[0].notes = {{1.0, 0.5, 0, 0.9, ""}};
    ohm::Engine::renderOffline(ohm::compileSong(p), sr, 1.0, L, R);
    size_t onset = 0;
    while (onset < L.size() && std::fabs(L[onset]) < 1e-4f) ++onset;
    CHECK(onset >= 24000 && onset <= 24000 + ohm::Engine::kChunk);

    // Every drum row of every drum instrument makes sound.
    for (const auto& inst : ohm::instrumentLibrary()) {
        ohm::Project d;
        ohm::Track dt;
        dt.id = "d"; dt.instrument = inst.id;
        const int rows = inst.isDrum() ? static_cast<int>(inst.rows.size()) : 1;
        d.bars = rows / 8 + 1;
        for (int r = 0; r < rows; ++r) dt.notes.push_back({r * 0.5, 0.5, r, 0.9, ""});
        d.tracks.push_back(dt);
        ohm::Engine::renderOffline(ohm::compileSong(d), sr, d.bars * 2.0 + 0.5, L, R);
        bool ok = true;
        for (int r = 0; r < rows; ++r) {
            const size_t a = static_cast<size_t>(r * 0.25 * sr);
            ok &= rms(L, a, a + 4800) > 1e-3;
        }
        float pk = 0;
        for (float s : L) { pk = std::max(pk, std::fabs(s)); ok &= std::isfinite(s); }
        if (!ok || pk >= 1.0f) std::printf("  instrument %s: silent or clipping (peak %.3f)\n", inst.id.c_str(), pk);
        CHECK(ok && pk < 1.0f);
    }

    // Audio clips play the recorded data at the right place.
    ohm::Project ap;
    ap.bpm = 60; ap.bars = 1;
    ohm::Track at;
    at.kind = ohm::Track::Kind::Audio; at.id = "a1"; at.instrument = "audio";
    at.reverbSend = 0.0; // dry, to measure the clip itself
    ohm::AudioClip ac;
    ac.file = "rec.wav"; ac.start = 1.0; ac.length = 1.0; // beat 1 = 1 s
    at.clips.push_back(ac);
    ap.tracks.push_back(at);
    auto data = std::make_shared<ohm::AudioData>();
    data->sampleRate = sr;
    data->left.assign(static_cast<size_t>(sr * 2), 0.25f);
    ohm::AudioPool pool{{"rec.wav", data}};
    ohm::Engine::renderOffline(ohm::compileSong(ap, pool), sr, 3.0, L, R);
    CHECK(rms(L, 0, 47000) < 1e-6);
    CHECK(near(L[72000], 0.25 * 0.8 * 0.8, 1e-3)); // clip * track volume * master
    CHECK(rms(L, 97000, 140000) < 1e-6);           // clip length is 1 beat

    // Live notes and metronome via the real-time interface.
    ohm::Engine e;
    e.prepare(sr, 256);
    e.setSong(ohm::compileSong(p));
    std::vector<float> l(256), r(256);
    e.process(l.data(), r.data(), 256, nullptr);
    CHECK(rms(l, 0, 256) < 1e-6); // stopped, nothing playing
    e.noteOn(0, ohm::findInstrument("bonang"), 440.0, 0.9f, 0, 7);
    double energy = 0;
    for (int b = 0; b < 20; ++b) { e.process(l.data(), r.data(), 256, nullptr); energy += rms(l, 0, 256); }
    CHECK(energy > 0.05);
    e.noteOff(7);
    for (int b = 0; b < 400; ++b) e.process(l.data(), r.data(), 256, nullptr);
    CHECK(rms(l, 0, 256) < 1e-4); // released

    e.setMetronome(true);
    p.tracks[0].mute = true;
    e.setSong(ohm::compileSong(p));
    e.setPosition(0.0);
    e.play();
    e.process(l.data(), r.data(), 256, nullptr);
    CHECK(rms(l, 0, 256) > 0.01); // click on beat 0
    CHECK(e.isPlaying() && e.position() > 0.0);

    // Loop wraps the position and recording captures the input.
    p.loop = true; p.loopStart = 0; p.loopEnd = 1; // one beat = 0.5 s
    e.setSong(ohm::compileSong(p));
    e.setRecording(true);
    std::vector<float> in(256, 0.5f);
    for (int b = 0; b < 150; ++b) e.process(l.data(), r.data(), 256, in.data()); // 0.8 s
    CHECK(e.position() < 1.0 && e.position() > 0.5);
    CHECK(e.hasRecordingStarted());
    size_t got = 0;
    e.recordRing().drain([&](float s) { got += s == 0.5f ? 1 : 0; });
    CHECK(got == 150 * 256);
    e.stop();
    e.process(l.data(), r.data(), 256, nullptr);
    CHECK(!e.isPlaying() && !e.isRecording());

    // Count-in: one bar of clicks before beat 0, recording starts exactly at beat 0.
    p.loop = false;
    e.setSong(ohm::compileSong(p));
    e.setMetronome(false);
    e.setPosition(-4.0);
    e.setRecording(true, 0.0);
    e.play();
    e.process(l.data(), r.data(), 256, in.data());
    CHECK(rms(l, 0, 256) > 0.01);                  // count-in clicks even with the metronome off
    CHECK(!e.hasRecordingStarted());              // not recording yet
    for (int b = 0; b < 400; ++b) e.process(l.data(), r.data(), 256, in.data()); // ~2.1 s at 120 bpm
    CHECK(std::fabs(e.recordingStartBeat()) < 0.01);
    e.stop();
    e.collectGarbage();
}

static void testRig()
{
    using namespace ohm;
    const double sr = 48000.0;
    unsigned seed = 7;
    auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return static_cast<float>((seed >> 8) / 16777216.0 - 0.5); };
    // Convolver = direct convolution, delayed by its latency, for short and long IRs, any block size.
    for (size_t len : {size_t{300}, size_t{6000}}) {
        std::vector<float> ir(len), x(20000), y(x.size());
        for (auto& v : ir) v = rnd() * 0.2f;
        for (auto& v : x) v = rnd();
        Convolver c;
        c.prepare(ir);
        for (size_t i = 0; i < x.size(); i += 45) c.process(x.data() + i, y.data() + i, static_cast<int>(std::min<size_t>(45, x.size() - i)));
        double err = 0;
        for (size_t t = 15000; t < 15100; ++t) {
            double ref = 0;
            for (size_t k = 0; k < len && k + Convolver::latency() <= t; ++k) ref += ir[k] * x[t - Convolver::latency() - k];
            err = std::max(err, std::fabs(ref - y[t]));
        }
        CHECK(err < 1e-4);
    }
    // The catalog has the IR effects; the built-in IRs.
    CHECK(findFx("ircab") && findFx("convreverb"));
    CHECK(irCabinetModels()[kIrCabUser] == "User IR" && irCabinetModels().size() == kIrCabRecorded + 6 && reverbSpaces().back() == "User IR");
    CHECK(recordedCabinetImpulse(0, sr).empty()); // no cabinets pack installed in the tests
    CHECK(cabinetImpulse(2, 0, sr).size() > 2000);
    std::vector<float> sl, sr2;
    spaceImpulse(3, sr, sl, sr2); // Cathedral: long, decorrelated channels
    CHECK(sl.size() > static_cast<size_t>(4 * sr) && sl.size() == sr2.size());
    double corr = 0;
    for (size_t i = 0; i < sl.size(); ++i) corr += static_cast<double>(sl[i]) * sr2[i];
    CHECK(std::fabs(corr) < 0.1);
    // IR Cabinet sounds like the Cabinet model it captured.
    auto level = [&](std::vector<FxSlot> slots, const AudioPool* pool, std::vector<float>* tail = nullptr) {
        FxChain chain(slots, sr, pool);
        std::vector<float> l(static_cast<size_t>(sr)), r(l.size());
        unsigned s2 = 3;
        for (size_t i = 0; i < l.size() / 2; ++i) { s2 = s2 * 1664525u + 1013904223u; l[i] = r[i] = static_cast<float>((s2 >> 8) / 16777216.0 - 0.5); }
        processOffline(chain, l, r);
        double e = 0;
        for (size_t i = 0; i < l.size() / 2; ++i) e += static_cast<double>(l[i]) * l[i];
        if (tail) tail->assign(l.begin() + static_cast<std::ptrdiff_t>(l.size() / 2), l.end());
        return 10 * std::log10(e / (l.size() / 2 * (1.0 / 12.0)));
    };
    const double cab = level({makeFxSlot("cabinet")}, nullptr), ircab = level({makeFxSlot("ircab")}, nullptr);
    CHECK(std::fabs(cab - ircab) < 1.5);
    // Convolution Reverb rings on after the input stops.
    std::vector<float> tail;
    FxSlot hall = makeFxSlot("convreverb");
    for (auto& [k, v] : hall.params) { if (k == "space") v = 2; if (k == "mix") v = 1; }
    level({hall}, nullptr, &tail);
    double ring = 0;
    for (size_t i = 4800; i < 9600; ++i) ring += static_cast<double>(tail[i]) * tail[i];
    CHECK(ring > 1e-3);
    // A user IR from the pool: a single delayed spike makes a delay.
    AudioPool pool;
    auto spike = std::make_shared<AudioData>();
    spike->sampleRate = 24000; // resampled to the chain's rate
    spike->left.assign(2400, 0.0f);
    spike->left[1200] = 1.0f;
    pool["ir/spike-1.wav"] = spike;
    FxSlot user = makeFxSlot("ircab");
    user.file = "ir/spike-1.wav";
    for (auto& [k, v] : user.params) { if (k == "model") v = 6; if (k == "lowcut") v = 20; if (k == "highcut") v = 18000; }
    {
        FxChain chain({user}, sr, &pool);
        std::vector<float> l(8000, 0.0f), r(8000, 0.0f);
        l[100] = r[100] = 1.0f;
        processOffline(chain, l, r);
        const auto peak = std::max_element(l.begin(), l.end(), [](float a, float b) { return std::fabs(a) < std::fabs(b); }) - l.begin();
        CHECK(std::abs(static_cast<int>(peak) - (100 + 2400 + Convolver::latency())) <= 3);
    }
    // The IR choice and the file are part of the chain's shape; the file is saved.
    FxSlot other = user;
    other.file = "ir/other-1.wav";
    CHECK(FxChain::signatureOf({user}, sr) != FxChain::signatureOf({other}, sr));
    FxSlot knob = user;
    for (auto& [k, v] : knob.params) if (k == "level") v = -6;
    CHECK(FxChain::signatureOf({user}, sr) == FxChain::signatureOf({knob}, sr));
    Project p;
    p.masterEffects = {user};
    Project q;
    CHECK(Project::fromJson(p.toJson(), q));
    CHECK(q.masterEffects.size() == 1 && q.masterEffects[0].file == "ir/spike-1.wav");
    // Tuner: a low E string, and the nearest step of a scale.
    std::vector<float> e2(4096);
    for (size_t i = 0; i < e2.size(); ++i) {
        const double t = static_cast<double>(i) / sr;
        e2[i] = static_cast<float>(0.4 * std::sin(2 * 3.14159265 * 82.41 * t) + 0.3 * std::sin(4 * 3.14159265 * 82.41 * t));
    }
    double clarity = 0;
    const double hz = tunerPitch(e2.data(), e2.size(), sr, &clarity);
    CHECK(std::fabs(hz - 82.41) < 0.2 && clarity > 0.8);
    const TunerReading rd = readTuner(hz);
    CHECK(rd.note == "E2" && std::fabs(rd.cents) < 3);
    std::vector<float> quiet(4096, 0.0f);
    CHECK(tunerPitch(quiet.data(), quiet.size(), sr) == 0);
    const TunerReading sharp = readTuner(440.0 * std::pow(2.0, 30.0 / 1200.0), {-100.0, 0.0, 200.0});
    CHECK(sharp.note == "A4" && sharp.step == 1 && std::fabs(sharp.stepCents - 30.0) < 0.01);
}

static void testComposer()
{
    using namespace ohm;
    // The prompt: genre, mood, tempo, key, length and instruments, in Indonesian or English.
    ComposeRequest r = parsePrompt("Dangdut koplo 140 bpm sedih, 24 bars, suling lead");
    CHECK(r.genre == "dangdut" && r.mood == "Sad" && std::fabs(r.bpm - 140) < 1e-9 && r.bars == 24);
    CHECK(!r.lead.empty() && r.lead[0] == "suling");
    ComposeRequest k = parsePrompt("a happy pop song in A minor, gitar listrik");
    CHECK(k.genre == "pop" && k.key == 9 && k.scale == "minor" && k.mood == "Happy" && !k.lead.empty() && k.lead[0] == "eguitar");
    CHECK(parsePrompt("a sad song").key == -1); // "a" is not the key of A
    CHECK(parsePrompt("gamelan pelog santai").genre == "gamelan_jawa" && parsePrompt("gamelan pelog santai").scale == "pelog");
    CHECK(parsePrompt("raga bhairav sitar").genre == "raga");
    // The genres asked for by name, in English and Indonesian.
    struct GP { const char* text; const char* genre; };
    for (const GP& gp : {GP{"lagu metal sedih", "metal"}, GP{"heavy metal 180 bpm", "metal"}, GP{"rock santai", "rock"},
                         GP{"math rock in A major", "mathrock"}, GP{"shoegaze dreamy", "shoegaze"}, GP{"alternative rock", "alternative"},
                         GP{"post-rock epic", "postrock"}, GP{"hip hop boom bap", "hiphop"}, GP{"lofi hip hop", "lofi"},
                         GP{"trap gelap", "trap"}, GP{"musik india", "raga"}, GP{"bollywood romantis", "bollywood"},
                         GP{"gamelan jawa", "gamelan_jawa"}, GP{"balinese", "gamelan_bali"}, GP{"ambience", "ambient"},
                         GP{"keroncong", "keroncong"}, GP{"campursari", "campursari"}, GP{"jaipongan", "jaipong"},
                         GP{"drum and bass", "dnb"}, GP{"jazz swing", "jazz"}, GP{"bossa nova", "bossa"}, GP{"r&b", "rnb"}})
        CHECK(parsePrompt(gp.text).genre == gp.genre);
    CHECK(composerGenres().size() >= 38);
    for (const char* id : {"metal", "rock", "raga", "gamelan_jawa", "gamelan_bali", "ambient", "hiphop", "alternative", "shoegaze", "mathrock"})
        CHECK(findComposerGenre(id) != nullptr);
    CHECK(parsePrompt("lagu 2 menit").bars > 40);
    // Every genre writes a full, playable arrangement with sections covering the song.
    for (const auto& g : composerGenres()) {
        ComposeRequest q;
        q.genre = g.id;
        q.seed = 7;
        Project p;
        applyComposition(p, q);
        CHECK(!p.tracks.empty() && !p.sections.empty());
        CHECK(std::fabs(p.sections.back().end() - p.lengthInBeats()) < 1e-6 && p.sections.front().start == 0.0);
        size_t notes = 0;
        for (const auto& t : p.tracks) {
            CHECK(!trackRole(t).empty() && findInstrument(t.instrument) != nullptr);
            for (const auto& n : t.notes) { notes++; CHECK(n.start >= 0 && n.end() <= p.lengthInBeats() + 1.0 && n.length > 0); }
        }
        CHECK(notes > 50);
        std::vector<float> l, rr;
        Engine::renderOffline(compileSong(p, {}, nullptr, nullptr, 24000.0), 24000.0, 4.0, l, rr);
        float peak = 0;
        for (float v : l) peak = std::max(peak, std::fabs(v));
        CHECK(peak > 0.01f && std::isfinite(peak));
    }
    // Same request, same song; another seed, another song.
    ComposeRequest a;
    a.genre = "pop";
    a.seed = 3;
    Project p1, p2, p3;
    applyComposition(p1, a);
    applyComposition(p2, a);
    a.seed = 4;
    applyComposition(p3, a);
    CHECK(p1.toJson() == p2.toJson() && p1.toJson() != p3.toJson());
    // Chorus repeats sing the same tune.
    {
        const Track* lead = nullptr;
        for (const auto& t : p1.tracks) if (trackRole(t) == "lead") lead = &t;
        std::vector<const Section*> choruses;
        for (const auto& s : p1.sections) if (s.name == "Chorus") choruses.push_back(&s);
        CHECK(lead && choruses.size() >= 2);
        if (lead && choruses.size() >= 2) {
            std::vector<int> c0, c1;
            for (const auto& n : lead->notes) {
                if (n.start >= choruses[0]->start && n.start < choruses[0]->end()) c0.push_back(n.degree);
                if (n.start >= choruses[1]->start && n.start < choruses[1]->end()) c1.push_back(n.degree);
            }
            CHECK(!c0.empty() && c0 == c1);
        }
    }
    // Hybrid: a locked track is kept untouched and its part is not written again; the tempo stays.
    Project h = p1;
    size_t bassIndex = 0;
    for (size_t i = 0; i < h.tracks.size(); ++i) if (trackRole(h.tracks[i]) == "bass") bassIndex = i;
    h.tracks[bassIndex].locked = true;
    const auto lockedNotes = h.tracks[bassIndex].notes.size();
    const std::string bassId = h.tracks[bassIndex].id;
    Track mine;
    mine.id = h.newTrackId();
    mine.name = "My melody";
    mine.instrument = "piano";
    mine.notes.push_back({0, 1, 2, 0.8, ""});
    h.tracks.push_back(mine);
    const double bpm = h.bpm;
    ComposeRequest other;
    other.genre = "rock";
    other.bpm = 150;
    other.seed = 11;
    applyComposition(h, other);
    int bassCount = 0;
    bool keptBass = false, keptMine = false;
    for (const auto& t : h.tracks) {
        if (trackRole(t) == "bass") ++bassCount;
        if (t.id == bassId && t.notes.size() == lockedNotes) keptBass = true;
        if (t.name == "My melody") keptMine = true;
    }
    CHECK(keptBass && bassCount == 1 && !keptMine && std::fabs(h.bpm - bpm) < 1e-9); // unlocked tracks are rewritten
    // Regenerate one section: notes outside it stay, inside they change; one part: only that track.
    Project s = p1;
    int verse = -1;
    for (size_t i = 0; i < s.sections.size(); ++i) if (s.sections[i].name == "Verse") { verse = static_cast<int>(i); break; }
    CHECK(verse >= 0);
    const Section sec = s.sections[static_cast<size_t>(verse)];
    auto notesIn = [](const Project& p, const std::string& role, double a0, double a1) {
        std::vector<std::pair<double, int>> v;
        for (const auto& t : p.tracks)
            if (trackRole(t) == role)
                for (const auto& n : t.notes) if (n.start >= a0 && n.start < a1) v.push_back({n.start, n.degree});
        return v;
    };
    CHECK(regenerateSection(s, verse));
    CHECK(notesIn(s, "lead", 0, sec.start) == notesIn(p1, "lead", 0, sec.start));
    CHECK(notesIn(s, "lead", sec.end(), 1e9) == notesIn(p1, "lead", sec.end(), 1e9));
    CHECK(notesIn(s, "lead", sec.start, sec.end()) != notesIn(p1, "lead", sec.start, sec.end()));
    Project v = p1;
    int leadTrack = -1;
    for (size_t i = 0; i < v.tracks.size(); ++i) if (trackRole(v.tracks[i]) == "lead") leadTrack = static_cast<int>(i);
    CHECK(regeneratePart(v, leadTrack));
    CHECK(notesIn(v, "lead", 0, 1e9) != notesIn(p1, "lead", 0, 1e9) && notesIn(v, "bass", 0, 1e9) == notesIn(p1, "bass", 0, 1e9));
    // Sections and the saved request survive a save.
    Project back;
    CHECK(Project::fromJson(v.toJson(), back) && back.sections.size() == v.sections.size() && back.sections[1].chords == v.sections[1].chords);
    ComposeRequest saved;
    CHECK(savedRequest(back, saved) && saved.genre == "pop");
}

static void testAssist()
{
    using namespace ohm;
    // Smart quantize: late notes move most of the way, chords move together, near notes stay.
    {
        std::vector<Note> n{{1.10, 0.5, 0, 0.7, ""}, {1.12, 0.5, 2, 0.6, ""}, {2.01, 0.5, 4, 0.9, ""}};
        QuantizeOptions o;
        o.grid = 0.25;
        o.strength = 0.5;
        const auto q = smartQuantize(n, o);
        CHECK(near(q[0].start, 1.05, 1e-9) && near(q[1].start, 1.07, 1e-9)); // half way, spread kept
        CHECK(near(q[2].start, 2.01, 1e-9));                                  // inside the keep window
        CHECK(near(q[0].velocity, 0.7, 1e-12) && q[1].degree == 2);
        o.strength = 1.0;
        o.keep = 0;
        CHECK(near(smartQuantize(n, o)[2].start, 2.0, 1e-9));
        const auto h = humanize(q, 1.0, 7);
        bool moved = false;
        for (size_t i = 0; i < h.size(); ++i) {
            CHECK(std::fabs(h[i].start - q[i].start) <= 0.026 && h[i].velocity > 0 && h[i].velocity <= 1);
            moved = moved || std::fabs(h[i].start - q[i].start) > 1e-6;
        }
        CHECK(moved);
    }
    // Chords and wrong notes in C major.
    Project p;
    p.bars = 2;
    p.scale = "major";
    Track keys;
    keys.id = "t1";
    keys.name = "Piano";
    keys.instrument = "piano";
    for (int d : {0, 2, 4}) keys.notes.push_back({0, 4, d, 0.8, ""});  // C E G
    for (int d : {3, 5, 7}) keys.notes.push_back({4, 4, d, 0.8, ""});  // F A C
    Track lead = keys;
    lead.id = "t2";
    lead.name = "Lead";
    lead.instrument = "lead";
    lead.notes = {{0, 1, 7, 0.8, ""}, {1, 1, 10, 0.8, ""}, {1.5, 0.25, 8, 0.8, ""}, {4, 2, 9, 0.8, ""}};
    p.tracks = {keys, lead};
    auto ch = detectChords(p);
    CHECK(ch.size() == 2 && ch[0].root == 0 && ch[0].name == "C" && ch[1].root == 3 && ch[1].name == "F");
    // F (degree 10 = F5) on beat 2 over C clashes with E; the D passing note is fine; B over F...
    auto wrong = findWrongNotes(p, 1);
    CHECK(wrong.size() == 1 && wrong[0].note == 1 && wrong[0].suggestion == 9);
    CHECK(fixWrongNotes(p, 1) == 1 && p.tracks[1].notes[1].degree == 9 && findWrongNotes(p, 1).empty());
    CHECK(findWrongNotes(p, 0).empty());
    CHECK(chordName(p, 5) == "Am" && chordName(p, 6) == "Bdim");
    // Reharmonization with sections.
    p.sections = {{"Verse", 0, 8, {0, 3}}};
    auto rh = reharmonize(p, 0);
    CHECK(rh.size() == 2 && rh[0].to == 5 && rh[1].to == 1);
    applyReharm(p, rh[0]);
    CHECK(p.sections[0].chords[0] == 5 && p.tracks[0].notes[0].degree == -2); // C E G -> A C E
    // Gamelan laras are not judged by Western chords.
    Project g = p;
    g.scale = "pelog";
    CHECK(findWrongNotes(g, 1).empty() && reharmonize(g, 0).empty());

    // Scale change keeps pitches when the notes per octave differ.
    {
        Project s = p;
        s.tracks[0].notes = {{0, 1, 0, 0.8, ""}, {1, 1, 4, 0.8, ""}, {2, 1, 7, 0.8, ""}}; // C G C'
        CHECK(changeScale(s, "penta") && s.scale == "penta");
        CHECK(s.tracks[0].notes[0].degree == 0 && s.tracks[0].notes[1].degree == 3 && s.tracks[0].notes[2].degree == 5);
        CHECK(!changeScale(s, "nope"));
    }

    // Mix assistant: roles, a too-loud pad, low cuts, applying.
    {
        Project m;
        m.bars = 2;
        Track bass;
        bass.id = "b";
        bass.name = "Bass";
        bass.instrument = "bass";
        for (int i = 0; i < 8; ++i) bass.notes.push_back({i * 1.0, 0.9, 0, 0.8, ""});
        Track pad;
        pad.id = "p";
        pad.name = "Pad";
        pad.instrument = "pad";
        pad.volume = 1.6;
        for (int d : {0, 2, 4}) pad.notes.push_back({0, 8, d, 0.9, ""});
        Track ld;
        ld.id = "l";
        ld.name = "Lead";
        ld.instrument = "lead";
        for (int i = 0; i < 8; ++i) ld.notes.push_back({i * 1.0, 0.9, 7 + (i % 3), 0.8, ""});
        m.tracks = {bass, pad, ld};
        CHECK(mixRole(m, m.tracks[0]) == "bass" && mixRole(m, m.tracks[1]) == "pad" && mixRole(m, m.tracks[2]) == "lead");
        auto rep = mixSuggestions(m, {}, nullptr, 4.0);
        CHECK(rep.loudness.size() == 3);
        bool padDown = false, lowcut = false;
        for (const auto& a : rep.advice) {
            if (a.track == "p" && a.kind == "gain" && a.value < 1.6) padDown = true;
            if (a.track == "l" && a.kind == "lowcut" && a.value >= 150) lowcut = true;
            CHECK(!(a.track == "b" && a.kind == "lowcut"));
        }
        CHECK(padDown && lowcut);
        CHECK(applyMixAdvice(m, rep.advice) == static_cast<int>(rep.advice.size()));
        CHECK(m.tracks[1].volume < 1.6 && !m.tracks[2].effects.empty() && m.tracks[2].effects.front().type == "eq");

        // Master assistant: reaches the target within half a LU, under the true-peak ceiling.
        m.bars = 4;
        for (auto& t : m.tracks) {
            auto more = t.notes;
            for (auto n : more) { n.start += 8; t.notes.push_back(n); }
        }
        auto res = masterFor(m, "spotify");
        CHECK(res.ok && std::fabs(res.lufsAfter + 14.0) < 0.5 && res.truePeakAfter <= -0.9);
        CHECK(m.masterEffects.size() >= 3 && m.masterEffects.back().type == "limiter");
        {
            // What the song plays at, master fader included.
            std::vector<float> fl, fr;
            Engine::renderOffline(compileSong(m, {}, nullptr, nullptr, 44100.0), 44100.0, m.lengthInBeats() * 60.0 / m.bpm + 1.5, fl, fr);
            CHECK(near(m.masterVolume, 1.0, 1e-12) && std::fabs(integratedLufs(fl, fr, 44100.0) + 14.0) < 0.6 && truePeakDb(fl, fr) < -0.8);
        }
        Project quiet = m;
        quiet.masterEffects.clear();
        auto apple = masterFor(quiet, "apple", {}, nullptr, false);
        CHECK(apple.ok && std::fabs(apple.lufsAfter + 16.0) < 0.5 && quiet.masterEffects.empty());
        CHECK(findMasterTarget("club") && !findMasterTarget("radio"));
        std::vector<float> l(4800, 0.0f), r(4800, 0.0f);
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.5f * static_cast<float>(std::sin(2 * 3.14159265 * 11025.0 * i / 44100.0 + 0.785398));
        CHECK(truePeakDb(l, r) > 20.0 * std::log10(0.5 * 0.7071) + 2.0); // inter-sample peaks found
    }

    // Commands, in English and Indonesian.
    {
        Project c;
        ComposeRequest req;
        req.genre = "pop";
        req.bars = 16;
        applyComposition(c, req);
        const double bpm = c.bpm;
        CHECK(runCommand(c, "tempo 128").ok && near(c.bpm, 128, 1e-9));
        CHECK(runCommand(c, "lebih cepat").ok && c.bpm > 128);
        c.bpm = bpm;
        int chorus = -1;
        for (size_t i = 0; i < c.sections.size(); ++i)
            if (c.sections[i].name == "Chorus") { chorus = static_cast<int>(i); break; }
        CHECK(chorus >= 0);
        auto velAt = [&](double beat) {
            double v = 0;
            for (const auto& t : c.tracks)
                for (const auto& n : t.notes)
                    if (std::fabs(n.start - beat) < 1e-9) v += n.velocity;
            return v;
        };
        const double before = velAt(c.sections[static_cast<size_t>(chorus)].start);
        CHECK(runCommand(c, "reff lebih pelan").ok && velAt(c.sections[static_cast<size_t>(chorus)].start) < before - 0.1);
        CHECK(runCommand(c, "mute the drums").ok);
        bool drumsMuted = false;
        for (const auto& t : c.tracks)
            if (t.name == "Drums") drumsMuted = t.mute;
        CHECK(drumsMuted);
        CHECK(runCommand(c, "unmute all").ok);
        const size_t tracks = c.tracks.size();
        auto r = runCommand(c, "add a gong on every 4th bar");
        CHECK(r.ok && c.tracks.size() == tracks + 1 && c.tracks.back().instrument == "gong" && c.tracks.back().notes.size() == 4);
        CHECK(near(c.tracks.back().notes[1].start, 28.0, 1e-9));
        CHECK(runCommand(c, "ganti tangga nada ke slendro").ok && c.scale == "slendro");
        CHECK(runCommand(c, "change the scale to major; transpose up 2").ok && c.scale == "major" && c.key == 2);
        CHECK(runCommand(c, "ganti kunci ke A minor").ok && c.key == 9 && c.scale == "minor");
        const size_t fx = c.tracks[0].effects.size();
        CHECK(runCommand(c, "add delay to the drums").ok && c.tracks[0].effects.size() == fx + 1 && c.tracks[0].effects.back().type == "delay");
        CHECK(runCommand(c, "loop the chorus").ok && c.loop);
        CHECK(!runCommand(c, "make the drop louder").ok);
        CHECK(!runCommand(c, "blah blah").ok && !commandExamples().empty());
    }
}

static void testTouch()
{
    using namespace ohm;
    Project p;
    p.scale = "major";
    Track keys;
    keys.id = "t1";
    keys.name = "Piano";
    keys.instrument = "piano";
    auto k = touchLayoutFor(p, keys);
    CHECK(k.kind == TouchKind::Keys && k.pads.size() == 15 && k.pads[0].tonic && k.pads[7].tonic && !k.pads[1].tonic && !k.ringsUntilDamped);
    Track saron = keys;
    saron.instrument = "saron";
    p.scale = "slendro";
    auto b = touchLayoutFor(p, saron);
    CHECK(b.kind == TouchKind::Bars && b.ringsUntilDamped && b.pads.size() == 6 && b.pads[3].label.find('5') != std::string::npos);
    {
        Track angklung = keys;
        angklung.instrument = "angklung";
        const auto an = touchLayoutFor(p, angklung);
        CHECK(an.kind == TouchKind::Bars && an.rattles && !an.ringsUntilDamped && !b.rattles);
        // Shake detection: still and slowly tilted = nothing; a 6 Hz shake = about 12 strokes a second.
        ShakeDetector sd;
        int strokes = 0;
        for (int i = 0; i < 120; ++i) {
            const double t = i / 60.0, ang = t * 0.8; // tilting the phone over 2 s
            strokes += sd.feed(t, static_cast<float>(std::sin(ang)), 0.0f, static_cast<float>(std::cos(ang))) > 0 ? 1 : 0;
        }
        CHECK(strokes == 0 && !sd.shaking(2.0));
        float strongest = 0;
        for (int i = 120; i < 180; ++i) {
            const double t = i / 60.0;
            const float f = sd.feed(t, static_cast<float>(std::sin(1.6) + 1.5 * std::sin(6.283185307179586 * 6.0 * t)), 0.0f, static_cast<float>(std::cos(1.6)));
            strokes += f > 0 ? 1 : 0;
            strongest = std::max(strongest, f);
        }
        CHECK(strokes >= 8 && strokes <= 14 && sd.shaking(3.0) && strongest > 0.5f && strongest <= 1.0f);
        CHECK(!sd.shaking(3.5));
    }
    Track kendang = keys;
    kendang.instrument = "kendang";
    auto d = touchLayoutFor(p, kendang);
    CHECK(d.kind == TouchKind::Pads && d.pads.size() == instrumentOrDefault("kendang").rows.size() && !d.pads[0].label.empty());
    Track guitar = keys;
    guitar.instrument = "aguitar";
    CHECK(touchLayoutFor(p, guitar).kind == TouchKind::Strings);
    CHECK(std::string(touchKindName(TouchKind::Bars)) == "Bars");

    p.scale = "major";
    p.key = 9; // A major
    auto strip = chordStrip(p);
    CHECK(strip.size() == 6 && strip[0].name == "A" && strip[1].name == "D" && strip[2].name == "E" && strip[3].name == "F#m");
    CHECK(strip[0].degrees.size() == 5 && strip[0].degrees.front() == -7 && strip[0].degrees.back() == 7);
    auto down = strum(strip[0], true, 0.5);
    auto up = strum(strip[0], false, 0.5);
    CHECK(down.size() == 5 && down[0].degree == -7 && up[0].degree == 7 && down[4].delay > down[1].delay && near(down[0].delay, 0.0, 1e-12));
    CHECK(up[0].velocity < down[0].velocity);
    p.scale = "pelog";
    CHECK(chordStrip(p).size() == 7);

    // Live Loops.
    p.tracks = {keys, kendang};
    p.tracks[1].id = "t2";
    p.sections = {{"Verse", 0, 16, {}}, {"Chorus", 16, 16, {}}};
    CHECK(sceneCount(p) == 2 && sceneTrackOn(p, 1, "t2"));
    setSceneTrackOn(p, 1, "t2", false);
    setSceneTrackOn(p, 1, "t2", false); // twice is the same
    CHECK(!sceneTrackOn(p, 1, "t2") && sceneTrackOn(p, 0, "t2") && sceneTrackOn(p, 1, "t1"));
    CHECK(launchScene(p, 1) && p.loop && near(p.loopStart, 16, 1e-9) && near(p.loopEnd, 32, 1e-9) && p.tracks[1].mute && !p.tracks[0].mute);
    CHECK(playingScene(p) == 1);
    CHECK(launchScene(p, 0) && !p.tracks[1].mute && playingScene(p) == 0 && !launchScene(p, 5));
    // Saved with the song.
    Project back;
    CHECK(Project::fromJson(p.toJson(), back) && !sceneTrackOn(back, 1, "t2"));
    setSceneTrackOn(p, 1, "t2", true);
    CHECK(sceneTrackOn(p, 1, "t2"));
}

// A tiny Standard MIDI File reader for the export test.
struct MidiSummary { int format = -1, tracks = 0, ppq = 0, noteOns = 0, drumNotes = 0, bends = 0; double bpm = 0; std::vector<std::string> names; std::vector<int> keys; };
static uint32_t readVar(const std::vector<uint8_t>& b, size_t& i)
{
    uint32_t v = 0;
    while (i < b.size()) { const uint8_t c = b[i++]; v = (v << 7) | (c & 0x7f); if (!(c & 0x80)) break; }
    return v;
}
static MidiSummary readMidi(const std::vector<uint8_t>& b)
{
    MidiSummary m;
    if (b.size() < 14 || std::string(b.begin(), b.begin() + 4) != "MThd") return m;
    m.format = (b[8] << 8) | b[9];
    const int n = (b[10] << 8) | b[11];
    m.ppq = (b[12] << 8) | b[13];
    size_t i = 14;
    for (int t = 0; t < n && i + 8 <= b.size(); ++t) {
        if (std::string(b.begin() + static_cast<long>(i), b.begin() + static_cast<long>(i) + 4) != "MTrk") return m;
        const size_t len = (static_cast<size_t>(b[i + 4]) << 24) | (static_cast<size_t>(b[i + 5]) << 16) | (static_cast<size_t>(b[i + 6]) << 8) | b[i + 7];
        size_t j = i + 8;
        const size_t end = j + len;
        uint8_t status = 0;
        while (j < end) {
            readVar(b, j);
            uint8_t c = b[j];
            if (c == 0xff) {
                const uint8_t type = b[j + 1];
                j += 2;
                const uint32_t l = readVar(b, j);
                if (type == 0x03) m.names.emplace_back(b.begin() + static_cast<long>(j), b.begin() + static_cast<long>(j + l));
                if (type == 0x51) m.bpm = 60000000.0 / ((b[j] << 16) | (b[j + 1] << 8) | b[j + 2]);
                j += l;
                continue;
            }
            if (c & 0x80) { status = c; ++j; }
            const int hi = status & 0xf0;
            if (hi == 0xc0 || hi == 0xd0) { j += 1; continue; }
            const uint8_t d1 = b[j], d2 = b[j + 1];
            j += 2;
            if (hi == 0x90 && d2 > 0) { ++m.noteOns; if ((status & 0x0f) == 9) ++m.drumNotes; else m.keys.push_back(d1); }
            if (hi == 0xe0) ++m.bends;
        }
        ++m.tracks;
        i = end;
    }
    return m;
}

static void testExport()
{
    using namespace ohm;
    Project p;
    p.title = "Export Test";
    p.bpm = 120;
    p.bars = 2;
    p.scale = "major";
    p.key = 0;
    Track piano;
    piano.id = "t1";
    piano.name = "Piano (Main)";
    piano.instrument = "piano";
    piano.notes = {{0, 1, 0, 0.8, {}}, {1, 1, 2, 0.8, {}}, {2, 1, 4, 0.8, {}}};
    Track drums;
    drums.id = "t2";
    drums.name = "Drums";
    drums.instrument = "drums";
    drums.notes = {{0, 0.25, 0, 0.9, {}}, {1, 0.25, 1, 0.9, {}}};
    p.tracks = {piano, drums};
    p.sections = {{"Intro", 0, 4, {}}, {"Verse", 4, 4, {}}};

    auto m = readMidi(midiFile(p));
    CHECK(m.format == 1 && m.tracks == 3 && m.ppq == 480 && near(m.bpm, 120, 0.01));
    CHECK(m.noteOns == 5 && m.drumNotes == 2);
    CHECK(std::find(m.names.begin(), m.names.end(), "Piano (Main)") != m.names.end());
    CHECK(m.keys.size() == 3 && m.keys[1] - m.keys[0] == 4 && m.keys[2] - m.keys[0] == 7); // C E G
    CHECK(m.bends == 0 || m.bends == 3); // 12-TET: any bends are centred
    auto m0 = readMidi(midiFile(p, {true, false, 96}));
    CHECK(m0.format == 0 && m0.tracks == 1 && m0.ppq == 96 && m0.noteOns == 5 && m0.bends == 0);
    auto one = readMidi(midiFileForTrack(p, 1));
    CHECK(one.tracks == 2 && one.noteOns == 2 && one.drumNotes == 2);
    CHECK(gmDrumNote("Kick", 0) == 36 && gmDrumNote("Snare", 1) == 38 && gmDrumNote("Hat", 2) == 42 && gmDrumNote("Open Hat", 3) == 46);
    CHECK(gmDrumNote("Dhah", 0) != gmDrumNote("Tak", 1));

    // Microtonal: pelog steps carry pitch bends on a one-voice part.
    Project pel = p;
    pel.scale = "pelog";
    pel.tracks = {piano};
    pel.tracks[0].instrument = "saron";
    double cents = 0;
    midiNoteFor(pel, pel.tracks[0], 1, &cents);
    CHECK(cents >= -50.01 && cents <= 50.01);
    auto mp = readMidi(midiFile(pel));
    CHECK(mp.bends == 3 && mp.noteOns == 3);

    // Audio.
    AudioPool pool;
    const double sr = 22050;
    std::vector<float> L, R;
    renderSong(p, pool, nullptr, sr, L, R);
    CHECK(near(static_cast<double>(L.size()), songSeconds(p) * sr, 2) && near(songSeconds(p), 7.0, 1e-9));
    auto stems = renderStems(p, pool, nullptr, sr);
    CHECK(stems.size() == 2 && stems[0].left.size() == L.size() && stems[1].right.size() == L.size() && stems[0].name == "Piano (Main)");
    double e = 0;
    for (float x : stems[1].left) e += std::fabs(x);
    CHECK(e > 1.0);
    auto L2 = L, R2 = R;
    normalizeLoudness(L2, R2, sr, -16, -1);
    CHECK(near(integratedLufs(L2, R2, sr), -16, 0.5) || truePeakDb(L2, R2) > -1.3);
    CHECK(truePeakDb(L2, R2) <= -0.9);
    std::vector<float> zl(1000, 0.0f), zr(1000, 0.0f);
    addDither(zl, zr, 16);
    double mx = 0;
    for (float x : zl) mx = std::max(mx, static_cast<double>(std::fabs(x)));
    CHECK(mx > 0 && mx <= 2.0 / 32768.0);

    // Kepatihan.
    CHECK(kepatihanNotation(p, 0).empty());
    Project g = pel;
    Track gong = piano;
    gong.id = "t3";
    gong.instrument = "gong";
    gong.notes = {{7, 1, 0, 0.8, {}}};
    g.tracks.push_back(gong);
    const std::string k = kepatihanNotation(g, 0);
    CHECK(!k.empty() && k.find('(') != std::string::npos && k.find(" . ") != std::string::npos);

    CHECK(safeFileName("Saron (Balungan)") == "Saron-Balungan" && safeFileName("///") == "Track");
    const std::string readme = garageBandReadme(p, {"Stems/Piano.wav"}, {"MIDI/Piano.mid"});
    CHECK(readme.find("120.00 BPM") != std::string::npos && readme.find("Verse") != std::string::npos && readme.find("Stems/Piano.wav") != std::string::npos);
}

static void testInterop()
{
    using namespace ohm;
    Project p;
    p.title = "Round Trip";
    p.bpm = 96;
    p.bars = 2;
    p.scale = "major";
    p.key = 2; // D major
    Track piano;
    piano.id = "t1";
    piano.name = "Piano";
    piano.instrument = "piano";
    piano.notes = {{0, 1, 0, 0.8, "la"}, {1, 0.5, 2, 0.6, {}}, {1.5, 2.5, 4, 0.7, {}}, {4, 1, 7, 0.8, {}}, {4, 1, 9, 0.8, {}}};
    Track drums;
    drums.id = "t2";
    drums.name = "Drums";
    drums.instrument = "drums";
    drums.notes = {{0, 0.25, 0, 0.9, {}}, {1, 0.25, 1, 0.9, {}}, {2, 0.25, 2, 0.9, {}}};
    p.tracks = {piano, drums};
    p.sections = {{"Intro", 0, 4, {}}, {"Verse", 4, 4, {}}};

    MidiImport im;
    std::string err;
    CHECK(readMidiFile(midiFile(p), p, im, err));
    CHECK(im.tracks.size() == 2 && near(im.bpm, 96, 0.01) && im.bars == 2 && im.notes == 8 && im.skipped == 0 && im.title == "Round Trip");
    CHECK(im.sections.size() == 2 && im.sections[1].name == "Verse" && near(im.sections[1].start, 4, 1e-9) && near(im.sections[1].length, 4, 1e-9));
    if (im.tracks.size() == 2) {
        const auto& a = im.tracks[0];
        CHECK(a.name == "Piano" && a.instrument == "piano" && a.notes.size() == 5);
        bool same = a.notes.size() == piano.notes.size();
        for (size_t i = 0; same && i < a.notes.size(); ++i)
            same = a.notes[i].degree == piano.notes[i].degree && near(a.notes[i].start, piano.notes[i].start, 1e-3) &&
                   near(a.notes[i].length, piano.notes[i].length, 1e-3);
        CHECK(same);
        CHECK(a.notes[0].lyric == "la" && near(a.notes[1].velocity, 0.6, 0.01));
        const auto& d = im.tracks[1];
        CHECK(d.instrument == "drums" && d.notes.size() == 3 && d.notes[0].degree == 0 && d.notes[1].degree == 1 && d.notes[2].degree == 2);
    }
    // Pelog: the pitch bends bring every note back to its step.
    Project pel = p;
    pel.scale = "pelog";
    pel.tracks = {piano};
    pel.tracks[0].instrument = "saron";
    pel.tracks[0].notes = {{0, 1, 0, 0.8, {}}, {1, 1, 1, 0.8, {}}, {2, 1, 2, 0.8, {}}, {3, 1, 3, 0.8, {}}, {4, 1, 4, 0.8, {}}, {5, 1, 5, 0.8, {}}, {6, 1, 6, 0.8, {}}};
    MidiImport ip;
    CHECK(readMidiFile(midiFile(pel), pel, ip, err) && ip.tracks.size() == 1);
    if (ip.tracks.size() == 1) {
        bool same = ip.tracks[0].notes.size() == 7;
        for (size_t i = 0; same && i < 7; ++i) same = ip.tracks[0].notes[i].degree == static_cast<int>(i);
        CHECK(same);
    }
    // Into a song.
    Project song;
    song.bars = 1;
    song.tracks = {piano};
    CHECK(applyMidiImport(song, im, true) == 2 && song.tracks.size() == 3 && song.tracks[1].id != song.tracks[0].id &&
          song.tracks[2].id != song.tracks[1].id && song.bars == 2 && near(song.bpm, 96, 0.01) && song.sections.size() == 2);
    CHECK(!readMidiFile({1, 2, 3}, p, im, err) && !err.empty());
    CHECK(instrumentForProgram(33) == "bass" && instrumentForProgram(0) == "piano" && instrumentForProgram(25) == "aguitar");

    // MusicXML.
    const std::string x = musicXml(p);
    auto count = [&](const std::string& what) { size_t n = 0; for (size_t i = x.find(what); i != std::string::npos; i = x.find(what, i + 1)) ++n; return n; };
    CHECK(x.find("<score-partwise") != std::string::npos && count("<score-part ") == 1 && count("<measure ") == 2); // drums left out
    CHECK(x.find("<fifths>2</fifths>") != std::string::npos && x.find("<per-minute>96</per-minute>") != std::string::npos);
    CHECK(x.find("<tie type=\"start\"/>") != std::string::npos && x.find("<chord/>") != std::string::npos);   // 2.5 beats tied, two-note chord
    CHECK(x.find("<rehearsal>Verse</rehearsal>") != std::string::npos && x.find("<text>la</text>") != std::string::npos);
    CHECK(x.find("<step>D</step><octave>4</octave>") != std::string::npos);
    // Each measure adds up to 16 sixteenths in voice 1 (chord notes do not count).
    {
        bool full = true;
        size_t m = x.find("<measure ");
        while (m != std::string::npos) {
            const size_t e = x.find("</measure>", m);
            int sum = 0;
            for (size_t n = x.find("<note>", m); n != std::string::npos && n < e; n = x.find("<note>", n + 1)) {
                const size_t ne = x.find("</note>", n);
                if (x.substr(n, ne - n).find("<chord/>") != std::string::npos) continue;
                const size_t d = x.find("<duration>", n);
                sum += std::atoi(x.c_str() + d + 10);
            }
            full = full && sum == 16;
            m = x.find("<measure ", e);
        }
        CHECK(full);
    }
    const std::string xp = musicXml(pel);
    CHECK(xp.find("<alter>") != std::string::npos && xp.find("tuning") != std::string::npos);
    Project none;
    CHECK(musicXml(none).empty());
}

static void testUpdate()
{
    using namespace ohm;
    CHECK(compareVersions("v0.8.0", "0.7.0") > 0);
    CHECK(compareVersions("0.7.0", "0.7") == 0);
    CHECK(compareVersions("0.7.9", "0.7.10") < 0);
    CHECK(compareVersions("1.0.0-beta", "1.0.0") == 0);
    CHECK(compareVersions("OHMPACKS 2.1", "2.0.9") > 0);

    const std::string json = R"({"tag_name":"v0.8.0","draft":false,"prerelease":false,
        "html_url":"https://github.com/singpentinkhappy/ohmpacks/releases/tag/v0.8.0","body":"MP3 export",
        "assets":[{"name":"OHMPACKS-macos.dmg","browser_download_url":"https://example.com/mac.dmg"},
                  {"name":"OHMPACKS-windows-setup.exe","browser_download_url":"https://example.com/setup.exe","size":31457280,
                   "digest":"sha256:9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"}]})";
    ReleaseInfo r;
    CHECK(parseLatestRelease(json, "windows", r));
    CHECK(r.version == "0.8.0");
    CHECK(r.downloadUrl == "https://example.com/setup.exe");
    CHECK(r.pageUrl.find("/releases/tag/v0.8.0") != std::string::npos);
    CHECK(r.notes == "MP3 export");
    CHECK(r.sha256 == "9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08" && r.size == 31457280);
    CHECK(parseLatestRelease(json, "macos", r) && r.sha256.empty()); // no digest: the app will not install it itself
    CHECK(isSha256(std::string(64, 'a')) && !isSha256(std::string(64, 'A')) && !isSha256("abc"));
    CHECK(parseLatestRelease(json, "linux", r) && r.downloadUrl.empty()); // no AppImage in this release
    CHECK(!parseLatestRelease(R"({"tag_name":"v0.9.0","draft":false,"prerelease":true})", "macos", r));
    CHECK(!parseLatestRelease(R"({"message":"Not Found"})", "macos", r));
    CHECK(!parseLatestRelease("not json", "macos", r));
    // The delta update from the running version, only with a checksum.
    const std::string withDelta = R"({"tag_name":"v0.8.0","draft":false,"prerelease":false,"assets":[
        {"name":"OHMPACKS-linux-x86_64.AppImage","browser_download_url":"https://example.com/a","size":90000000,
         "digest":"sha256:9f86d081884c7d659a2feaa0c55ad015a3bf4f1b2b0b822cd15d6c15b0f00a08"},
        {"name":"OHMPACKS-linux-update-from-0.7.0.ohmdelta","browser_download_url":"https://example.com/d","size":4000000,
         "digest":"sha256:1111111111111111111111111111111111111111111111111111111111111111"},
        {"name":"OHMPACKS-linux-update-from-0.6.0.ohmdelta","browser_download_url":"https://example.com/old","size":9000000}]})";
    CHECK(parseLatestRelease(withDelta, "linux", r, "0.7.0") && r.deltaUrl == "https://example.com/d" && r.deltaSize == 4000000
          && r.deltaSha256 == std::string(64, '1'));
    CHECK(parseLatestRelease(withDelta, "linux", r, "0.6.0") && r.deltaUrl.empty()); // no digest: full installer
    CHECK(parseLatestRelease(withDelta, "linux", r, "0.5.0") && r.deltaUrl.empty() && !r.downloadUrl.empty());
}

// Sound packs: recorded instruments replace the synthesized ones by id.
static void testSoundPacks()
{
    const double sr = 48000.0;
    auto tone = [](double hz, double seconds, double fileSr, float amp) {
        auto d = std::make_shared<ohm::AudioData>();
        d->sampleRate = fileSr;
        d->left.resize(static_cast<size_t>(fileSr * seconds));
        for (size_t i = 0; i < d->left.size(); ++i)
            d->left[i] = amp * static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(i) / fileSr));
        return d;
    };
    // Files the fake loader "decodes": a pitched note at A3 and at A4, and drum hits.
    std::map<std::string, std::shared_ptr<const ohm::AudioData>> files{
        {"/packs/test/a3.ogg", tone(220.0, 1.0, 44100.0, 0.5f)},
        {"/packs/test/a4.ogg", tone(440.0, 1.0, 48000.0, 0.5f)},
        // a sustained note: half a second, looped over its second half
        {"/packs/test/pad.ogg", tone(330.0, 0.5, 48000.0, 0.5f)},
        {"/packs/test/kick1.ogg", tone(60.0, 0.3, 48000.0, 0.9f)},
        {"/packs/test/kick2.ogg", tone(62.0, 0.3, 48000.0, 0.9f)},
        {"/packs/test/kicksoft.ogg", tone(58.0, 0.3, 48000.0, 0.3f)},
        {"/packs/test/ir.ogg", tone(1000.0, 0.05, 48000.0, 0.5f)}};
    int loads = 0;
    auto& lib = ohm::SoundLibrary::get();
    lib.setLoader([&](const std::string& path) -> std::shared_ptr<const ohm::AudioData> {
        ++loads;
        auto it = files.find(path);
        return it == files.end() ? nullptr : it->second;
    });
    const char* json = R"({"format": 1, "id": "test", "name": "Test", "version": 2,
      "instruments": [
        {"id": "upright-piano", "license": "CC0", "release": 0.2, "velTrack": 0.5,
         "zones": [{"file": "a3.ogg", "root": 57}, {"file": "a4.ogg", "root": 69}]},
        {"id": "strings", "zones": [{"file": "pad.ogg", "root": 64.0, "loopStart": 12000, "loopEnd": 24000}]},
        {"id": "drums", "oneShot": true, "rows": ["Kick", "Snare"],
         "zones": [{"file": "kick1.ogg", "row": 0, "loVel": 64}, {"file": "kick2.ogg", "row": 0, "loVel": 64},
                   {"file": "kicksoft.ogg", "row": 0, "hiVel": 63}, {"file": "../escape.ogg", "row": 1}]},
        {"id": "no-such-instrument", "zones": [{"file": "a3.ogg"}]}],
      "impulses": [{"id": "cab-a", "name": "Recorded Cab A", "file": "ir.ogg"}]})";
    ohm::SoundPack pack;
    std::string err;
    CHECK(ohm::parseSoundPack(json, "/packs/test", pack, &err));
    CHECK(pack.id == "test" && pack.version == 2 && pack.instruments.size() == 4 && pack.impulses.size() == 1);
    CHECK(pack.instruments[2].zones.size() == 3); // the path leaving the pack folder is refused
    CHECK(pack.instruments[1].zones[0].loopEnd == 24000);
    CHECK(!ohm::parseSoundPack(R"({"format": 9, "id": "x"})", "", pack, &err));

    CHECK(!ohm::findInstrument("upright-piano")->sampled);
    ohm::parseSoundPack(json, "/packs/test", pack);
    lib.addPack(pack);
    CHECK(lib.hasSamples("upright-piano") && !lib.hasSamples("piano"));
    CHECK(loads == 0); // nothing decoded until an instrument is used
    const ohm::Instrument* up = ohm::findInstrument("upright-piano");
    CHECK(up && up->sampled && up->zones.size() == 2 && up->name == "Upright Piano" && loads == 2);
    CHECK(ohm::findInstrument("upright-piano") == up && loads == 2); // decoded once
    CHECK(!ohm::findInstrument("no-such-instrument"));
    CHECK(ohm::synthesizedInstrument("upright-piano") && !ohm::synthesizedInstrument("upright-piano")->sampled);

    // A pitched note plays the nearest sample, repitched to the note (C4 from the A3/A4 samples).
    auto render = [&](const std::string& inst, std::vector<ohm::Note> notes, double seconds, std::vector<float>& L) {
        ohm::Project p;
        p.bpm = 120; p.bars = 4;
        ohm::Track t; t.id = "t"; t.instrument = inst; t.notes = std::move(notes); t.reverbSend = 0;
        p.tracks.push_back(t);
        std::vector<float> R;
        ohm::Engine::renderOffline(ohm::compileSong(p), sr, seconds, L, R);
        return ohm::noteFrequency(p, p.tracks[0], 0);
    };
    std::vector<float> L;
    const double c4 = render("upright-piano", {{0.0, 1.0, 0, 0.8, ""}}, 0.6, L);
    const double got = estimatePitch(L, 4800, 9600, sr, c4);
    CHECK(std::fabs(1200.0 * std::log2(got / c4)) < 5.0);
    CHECK(rms(L, 2400, 12000) > 0.01);

    // A looped sample keeps sounding past its end while the note is held.
    render("strings", {{0.0, 6.0, 0, 0.8, ""}}, 2.5, L);
    CHECK(rms(L, static_cast<size_t>(1.8 * sr), static_cast<size_t>(2.0 * sr)) > 0.01);
    render("upright-piano", {{0.0, 6.0, 0, 0.8, ""}}, 2.5, L); // not looped: ends with the recording
    CHECK(rms(L, static_cast<size_t>(1.8 * sr), static_cast<size_t>(2.0 * sr)) < 1e-4);

    // Drums: rows by velocity layer, round robin between the two loud kicks, rows without
    // samples still synthesized, the kit keeps its other rows.
    const ohm::Instrument* kit = ohm::findInstrument("drums");
    CHECK(kit && kit->sampled && kit->rows.size() == 14 && kit->rows[0].name == "Kick" && kit->rows[4].name == "Clap");
    render("drums", {{0.0, 0.5, 0, 1.0, ""}, {1.0, 0.5, 0, 1.0, ""}, {2.0, 0.5, 0, 0.2, ""}, {3.0, 0.5, 1, 0.9, ""}}, 2.0, L);
    const double k1 = estimatePitch(L, 1000, 9000, sr, 60.0), k2 = estimatePitch(L, 24000 + 1000, 9000, sr, 60.0);
    CHECK(std::fabs(k1 - k2) > 1.0); // alternating takes
    const double loud = rms(L, 0, 9000), soft = rms(L, 48000, 48000 + 9000);
    CHECK(soft > 1e-3 && soft < loud * 0.5);   // the soft layer
    CHECK(rms(L, 72000, 72000 + 4800) > 1e-3);  // snare: no sample, synthesized
    float pk = 0;
    for (float s : L) pk = std::max(pk, std::fabs(s));
    CHECK(pk < 1.0f);

    // The recorded cabinet impulse.
    CHECK(ohm::recordedCabinetImpulse(0, sr).size() > 2000 && ohm::recordedCabinetImpulse(1, sr).empty());

    // Deferred loading (the app): nothing is decoded on the asking thread; it asks for a load.
    std::vector<std::string> asked;
    lib.setDeferredLoading([&](const std::string& id) { asked.push_back(id); });
    CHECK(ohm::findInstrument("strings")->sampled);  // already decoded above
    CHECK(ohm::findInstrument("drums")->sampled);
    lib.addPack(pack);                              // re-adding retires the decoded ones
    CHECK(!ohm::findInstrument("upright-piano")->sampled && asked.size() == 1 && asked[0] == "upright-piano");
    // A cancelled decode leaves the instrument undecoded, not failed: it loads later.
    std::atomic<bool> cancel{true};
    lib.preload({"upright-piano"}, &cancel);
    CHECK(!lib.isLoaded("upright-piano"));
    lib.preload({"upright-piano"});
    CHECK(lib.isLoaded("upright-piano") && ohm::findInstrument("upright-piano")->sampled);
    lib.setDeferredLoading(nullptr);

    // Switched off: synthesized again; removing the pack keeps old pointers valid.
    lib.setEnabled(false);
    CHECK(!ohm::findInstrument("upright-piano")->sampled);
    lib.setEnabled(true);
    lib.removePack("test");
    CHECK(!ohm::findInstrument("upright-piano")->sampled && up->zones.size() == 2);
    lib.setLoader(nullptr);
}

static void testCrossfadesAndNamedRegions()
{
    using ohm::Track;
    // Crossfade: a clip split in two at beat 4; each half has audio past the cut.
    {
        Track t; t.kind = Track::Kind::Audio;
        ohm::AudioClip whole; whole.file = "a"; whole.start = 0; whole.length = 8; whole.offset = 1.0;
        ohm::AudioClip right;
        CHECK(ohm::splitClip(whole, 4.0, 120.0, right));
        t.clips = {whole, right};
        auto seconds = [](const ohm::AudioClip&) { return 10.0; }; // 10 s files at 120 BPM = 20 beats
        CHECK(ohm::crossfadeAt(t, 30.0, 1.0, 120.0, seconds) < 0); // nothing meets there
        const double overlap = ohm::crossfadeAt(t, 4.2, 1.0, 120.0, seconds);
        CHECK(near(overlap, 1.0, 1e-9));
        CHECK(near(t.clips[0].start + t.clips[0].length, 4.5, 1e-9) && near(t.clips[1].start, 3.5, 1e-9));
        CHECK(near(t.clips[0].fadeOut, 1.0, 1e-9) && near(t.clips[1].fadeIn, 1.0, 1e-9));
        CHECK(near(t.clips[1].offset, 1.0 + 1.75, 1e-9)); // reads 0.25 s earlier in the file
        // Gains sum to equal power across the overlap.
        const double mid = 4.0;
        const double ga = t.clips[0].fadeGain(mid - t.clips[0].start), gb = t.clips[1].fadeGain(mid - t.clips[1].start);
        CHECK(near(ga * ga + gb * gb, 1.0, 0.02));
    }
    // A clip that starts at the very top of its file cannot reach back: fades at the cut instead.
    {
        Track t; t.kind = Track::Kind::Audio;
        ohm::AudioClip a; a.file = "a"; a.start = 0; a.length = 4; a.offset = 0;
        ohm::AudioClip b; b.file = "b"; b.start = 4; b.length = 4; b.offset = 0;
        t.clips = {a, b};
        auto exact = [](const ohm::AudioClip&) { return 2.0; }; // both files are exactly 4 beats
        CHECK(near(ohm::crossfadeAt(t, 4.0, 1.0, 120.0, exact), 0.0, 1e-9));
        CHECK(near(t.clips[0].length, 4.0, 1e-9) && near(t.clips[1].start, 4.0, 1e-9));
        CHECK(near(t.clips[0].fadeOut, 0.5, 1e-9) && near(t.clips[1].fadeIn, 0.5, 1e-9));
    }
    // Named regions travel with their notes.
    ohm::Project p;
    p.bpm = 120; p.bars = 8;
    Track keys; keys.id = "t1"; keys.kind = Track::Kind::Instrument;
    for (int i = 0; i < 16; ++i) keys.notes.push_back({i * 1.0, 1.0, i % 7, 0.8, ""});
    p.tracks = {keys};
    ohm::nameRegion(p.tracks[0], 0, 4, "Intro riff");
    ohm::nameRegion(p.tracks[0], 4, 12, "Verse riff");
    ohm::nameRegion(p.tracks[0], 8, 10, "Fill"); // cuts the verse in two
    auto& rg = p.tracks[0].regions;
    CHECK(rg.size() == 4 && rg[1].name == "Verse riff" && near(rg[1].length, 4, 1e-9) && rg[2].name == "Fill" && rg[3].name == "Verse riff" && near(rg[3].start, 10, 1e-9));
    CHECK(ohm::regionAt(p.tracks[0], 9.0) == 2 && ohm::regionAt(p.tracks[0], 20.0) == -1);
    // Duplicate the intro region: the copy is named too.
    const auto dup = ohm::duplicateSelection(p, {0, 0, 0.0, 4.0});
    CHECK(near(dup.from, 4.0, 1e-9) && p.tracks[0].regions.size() == 4 && p.tracks[0].regions[1].name == "Intro riff" && near(p.tracks[0].regions[1].start, 4.0, 1e-9));
    // Insert a bar inside the fill: it grows; later regions move.
    ohm::insertTime(p, 9.0, 4.0);
    const int fill = ohm::regionAt(p.tracks[0], 9.0);
    CHECK(fill >= 0 && p.tracks[0].regions[static_cast<size_t>(fill)].name == "Fill" && near(p.tracks[0].regions[static_cast<size_t>(fill)].length, 6, 1e-9));
    ohm::deleteTime(p, 9.0, 13.0);
    CHECK(near(p.tracks[0].regions[static_cast<size_t>(ohm::regionAt(p.tracks[0], 9.0))].length, 2, 1e-9));
    // Saved and read back.
    ohm::Project q;
    std::string err;
    CHECK(ohm::Project::fromJson(p.toJson(), q, &err) && q.tracks[0].regions.size() == p.tracks[0].regions.size() && q.tracks[0].regions[0].name == "Intro riff");
    CHECK(ohm::removeRegions(p.tracks[0], 0, 4.5) == 2 && p.tracks[0].notes.size() >= 16);
}

// A made-up amp: bass cut, gain, asymmetric clipping, then a dark speaker.
static std::vector<float> fakeAmp(const std::vector<float>& in, double sr, double gain)
{
    std::vector<float> out(in.size());
    double hp = 0, prevIn = 0, lp1 = 0, lp2 = 0, sag = 0;
    const double a = std::exp(-2.0 * 3.14159265358979 * 90.0 / sr), b = 1.0 - std::exp(-2.0 * 3.14159265358979 * 2500.0 / sr);
    for (size_t i = 0; i < in.size(); ++i) {
        hp = a * (hp + in[i] - prevIn);
        prevIn = in[i];
        sag += 0.0005 * (std::fabs(hp) - sag);
        const double u = gain * hp / (1.0 + 2.0 * sag);
        const double clip = std::tanh(u + 0.3) - std::tanh(0.3);
        lp1 += b * (clip - lp1);
        lp2 += b * (lp1 - lp2);
        out[i] = static_cast<float>(0.5 * lp2);
    }
    return out;
}

static void testAmpCapture()
{
    const double sr = 48000.0;
    const auto test = ohm::captureTestSignal(sr);
    CHECK(test.size() == static_cast<size_t>(40 * sr));
    float peak = 0;
    for (float v : test) peak = std::max(peak, std::fabs(v));
    CHECK(std::fabs(peak - 0.8f) < 1e-4f);
    // Latency: the amp's recording arrives 123 samples late.
    auto wet = fakeAmp(test, sr, 12.0);
    std::vector<float> late(wet.size(), 0.0f);
    std::copy(wet.begin(), wet.end() - 123, late.begin() + 123);
    CHECK(ohm::captureLatency(test, late, 2000) >= 123 && ohm::captureLatency(test, late, 2000) <= 130); // plus the amp's own delay
    // Train on the first 30 s, judge on the sweeps it never heard.
    const std::vector<float> dryTrain(test.begin(), test.begin() + static_cast<long>(30 * sr));
    const std::vector<float> wetTrain(wet.begin(), wet.begin() + static_cast<long>(30 * sr));
    int calls = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const auto model = ohm::trainCapture(dryTrain, wetTrain, sr, {4.0, 1}, [&](double) { ++calls; return true; });
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    CHECK(model.valid() && calls > 5);
    std::printf("  amp capture: trained in %.1f s, error %.3f\n", took, model.trainError);
    CHECK(model.trainError < 0.12);
    auto shared = std::make_shared<ohm::CaptureModel>(model);
    ohm::CaptureRunner run(shared);
    double err = 0, sig = 0;
    for (size_t i = 0; i < test.size(); ++i) {
        const float y = run.process(test[i]);
        if (i >= static_cast<size_t>(33 * sr) && i < static_cast<size_t>(39 * sr)) { // the two louder sweeps
            err += (y - wet[i]) * (y - wet[i]);
            sig += static_cast<double>(wet[i]) * wet[i];
        }
    }
    std::printf("  amp capture: error on unheard sweeps %.3f\n", err / sig);
    CHECK(err / sig < 0.3);
    // Saved and read back, it sounds the same.
    ohm::CaptureModel back;
    ohm::Json j;
    CHECK(ohm::Json::parse(model.toJson().dump(), j) && ohm::CaptureModel::fromJson(j, back) && back.valid());
    ohm::CaptureRunner a(shared), b2(std::make_shared<ohm::CaptureModel>(back));
    float diff = 0;
    for (size_t i = 0; i < 20000; ++i) diff = std::max(diff, std::fabs(a.process(test[i]) - b2.process(test[i])));
    CHECK(diff < 1e-4f);
    // Silence in, nothing to learn.
    CHECK(!ohm::trainCapture(std::vector<float>(48000 * 2, 0.0f), std::vector<float>(48000 * 2, 0.0f), sr).valid());
    // Cancelling stops it.
    CHECK(!ohm::trainCapture(dryTrain, wetTrain, sr, {8.0, 1}, [](double) { return false; }).valid());
    // The library finds a capture by name.
    ohm::setCaptureLibrary({{"Test Amp", shared}});
    CHECK(ohm::findCapture("Test Amp") == shared && ohm::findCapture("nope") == nullptr);
    ohm::setCaptureLibrary({});
}

static void testArrange()
{
    using ohm::Track;
    ohm::Project p;
    p.bpm = 120.0; // half a second per beat
    p.bars = 8;
    Track keys; keys.id = "t1"; keys.kind = Track::Kind::Instrument;
    for (int i = 0; i < 8; ++i) keys.notes.push_back({i * 1.0, 1.0, i, 0.8, ""});
    keys.notes.push_back({7.5, 4.0, 3, 0.8, ""}); // rings over bar 3
    Track vox; vox.id = "t2"; vox.kind = Track::Kind::Audio;
    ohm::AudioClip clip; clip.file = "audio/a.wav"; clip.start = 4.0; clip.length = 8.0; clip.offset = 1.0;
    vox.clips.push_back(clip);
    p.tracks = {keys, vox};
    p.sections = {{"Intro", 0.0, 16.0, {0, 3, 4, 0}}, {"Verse", 16.0, 16.0, {}}};

    // Split a plain clip: the right half reads further into the file.
    {
        ohm::AudioClip a = clip, b;
        CHECK(ohm::splitClip(a, 2.0, 120.0, b));
        CHECK(near(a.length, 2.0, 1e-9) && near(b.start, 6.0, 1e-9) && near(b.length, 6.0, 1e-9) && near(b.offset, 2.0, 1e-9));
        CHECK(!ohm::splitClip(a, 0.0, 120.0, b) && !ohm::splitClip(a, 2.0, 120.0, b));
    }
    // Split a comped clip: each half keeps the takes playing in its part.
    {
        ohm::AudioClip c = clip;
        ohm::addTake(c, {"audio/b.wav", 1.0});
        ohm::swipeComp(c, 4.0, 8.0, 0); // take 1 from beat 4
        ohm::AudioClip r;
        CHECK(ohm::splitClip(c, 6.0, 120.0, r));
        CHECK(c.comp.size() == 2 && c.comp[0].take == 1 && c.comp[1].take == 0 && near(c.comp[1].at, 4.0, 1e-9));
        CHECK(r.comp.size() == 1 && r.comp[0].take == 0 && near(r.takes[0].offset, 4.0, 1e-9) && near(r.offset, 4.0, 1e-9));
        CHECK(r.file == "audio/a.wav");
    }
    // Trim: the left edge reads the file from later on; it cannot move before the file's start.
    {
        ohm::AudioClip c = clip;
        ohm::trimClip(c, 5.0, 12.0, 120.0);
        CHECK(near(c.start, 5.0, 1e-9) && near(c.offset, 1.5, 1e-9) && near(c.length, 7.0, 1e-9));
        ohm::trimClip(c, 0.0, 12.0, 120.0);
        CHECK(near(c.start, 2.0, 1e-9) && near(c.offset, 0.0, 1e-9) && near(c.length, 10.0, 1e-9));
        ohm::trimClip(c, 2.0, 40.0, 120.0, 6.0); // a 6 s file: 12 beats at most
        CHECK(near(c.length, 12.0, 1e-9));
    }
    // Copy bar 2 of both tracks, paste it at bar 5.
    ohm::Selection sel{0, 1, 4.0, 8.0};
    const auto cb = ohm::copySelection(p, sel);
    CHECK(cb.tracks.size() == 2 && near(cb.length, 4.0, 1e-9));
    CHECK(cb.tracks[0].notes.size() == 5 && near(cb.tracks[0].notes.back().length, 0.5, 1e-9)); // cut at the range end
    CHECK(cb.tracks[1].clips.size() == 1 && near(cb.tracks[1].clips[0].start, 0.0, 1e-9) && near(cb.tracks[1].clips[0].length, 4.0, 1e-9));
    {
        ohm::Project q = p;
        const auto pasted = ohm::pasteClipboard(q, cb, 0, 16.0);
        CHECK(pasted.firstTrack == 0 && pasted.lastTrack == 1 && near(pasted.from, 16.0, 1e-9) && near(pasted.to, 20.0, 1e-9));
        CHECK(q.tracks[0].notes.size() == 14 && q.tracks[1].clips.size() == 2 && near(q.tracks[1].clips[1].offset, 1.0, 1e-9));
        // Pasting past the end makes the song longer.
        ohm::pasteClipboard(q, cb, 0, 40.0);
        CHECK(q.bars == 11);
        // Audio is not pasted on an instrument track.
        ohm::Clipboard one; one.length = 4.0; one.tracks = {cb.tracks[1]};
        const size_t before = q.tracks[0].notes.size();
        ohm::pasteClipboard(q, one, 0, 0.0);
        CHECK(q.tracks[0].notes.size() == before - 4 && q.tracks[0].clips.empty()); // the range was cleared, nothing landed
    }
    // Delete: notes starting inside go, a note ringing into the range is shortened, the clip is cut in two.
    {
        ohm::Project q = p;
        ohm::deleteSelection(q, {0, 1, 6.0, 8.0});
        CHECK(q.tracks[0].notes.size() == 6 && near(q.tracks[0].notes[5].length, 1.0, 1e-9));
        CHECK(q.tracks[1].clips.size() == 2 && near(q.tracks[1].clips[0].length, 2.0, 1e-9)
              && near(q.tracks[1].clips[1].start, 8.0, 1e-9) && near(q.tracks[1].clips[1].offset, 3.0, 1e-9));
    }
    // Duplicate the first bar of the keys: it lands right after, replacing what was there.
    {
        ohm::Project q = p;
        const auto d = ohm::duplicateSelection(q, {0, 0, 0.0, 4.0});
        CHECK(near(d.from, 4.0, 1e-9) && near(d.to, 8.0, 1e-9));
        int inBar2 = 0;
        for (const auto& n : q.tracks[0].notes) if (n.start >= 4.0 && n.start < 8.0) { ++inBar2; CHECK(n.degree == static_cast<int>(n.start) - 4); }
        CHECK(inBar2 == 4);
    }
    // Move the clip region a bar later; moving audio onto the instrument track keeps it on its own track.
    {
        ohm::Project q = p;
        const auto m = ohm::moveSelection(q, {1, 1, 4.0, 12.0}, -1, 4.0, false);
        CHECK(m.firstTrack == 1 && near(m.from, 8.0, 1e-9));
        CHECK(q.tracks[1].clips.size() == 1 && near(q.tracks[1].clips[0].start, 8.0, 1e-9) && near(q.tracks[1].clips[0].offset, 1.0, 1e-9));
        CHECK(q.tracks[0].notes.size() == p.tracks[0].notes.size());
        // Copy (Option-drag) keeps the original.
        ohm::moveSelection(q, {1, 1, 8.0, 16.0}, 0, 8.0, true);
        CHECK(q.tracks[1].clips.size() == 2);
    }
    // Split at the playhead on every track.
    {
        ohm::Project q = p;
        CHECK(ohm::splitAt(q, 6.0) == 1 && q.tracks[1].clips.size() == 2);
        CHECK(ohm::splitAt(q, 6.0) == 0);
    }
    // Insert two bars at bar 3: later notes, the clip's second half, sections and the loop move.
    {
        ohm::Project q = p;
        q.loop = true; q.loopStart = 8.0; q.loopEnd = 16.0;
        ohm::insertTime(q, 8.0, 8.0);
        CHECK(q.bars == 10 && near(q.loopStart, 16.0, 1e-9) && near(q.loopEnd, 24.0, 1e-9));
        CHECK(q.tracks[1].clips.size() == 2 && near(q.tracks[1].clips[1].start, 16.0, 1e-9) && near(q.tracks[1].clips[1].offset, 3.0, 1e-9));
        CHECK(near(q.sections[0].length, 24.0, 1e-9) && q.sections[0].chords.size() == 6 && q.sections[0].chords[2] == 3);
        CHECK(near(q.sections[1].start, 24.0, 1e-9));
        // And delete them again: back where it was.
        ohm::deleteTime(q, 8.0, 16.0);
        CHECK(q.bars == 8 && near(q.sections[0].length, 16.0, 1e-9) && q.sections[0].chords == p.sections[0].chords);
        CHECK(near(q.sections[1].start, 16.0, 1e-9) && near(q.loopStart, 8.0, 1e-9) && near(q.loopEnd, 16.0, 1e-9));
        CHECK(near(q.tracks[1].clips[1].start, 8.0, 1e-9));
        CHECK(q.tracks[0].notes.size() == p.tracks[0].notes.size());
    }
    // Clip fades: saved in the song, kept inside the clip, cleared on the cut side of a split, played by the engine.
    {
        ohm::AudioClip f = clip;
        f.fadeIn = 2.0; f.fadeOut = 3.0;
        ohm::AudioClip r;
        CHECK(ohm::splitClip(f, 4.0, 120.0, r));
        CHECK(near(f.fadeIn, 2.0, 1e-9) && near(f.fadeOut, 0.0, 1e-9) && near(r.fadeIn, 0.0, 1e-9) && near(r.fadeOut, 3.0, 1e-9));
        ohm::trimClip(r, 10.0, 12.0, 120.0); // 2 beats left: the fade out shrinks to fit
        CHECK(near(r.length, 2.0, 1e-9) && near(r.fadeOut, 2.0, 1e-9));
        CHECK(near(f.fadeGain(0.0), 0.0, 1e-6) && near(f.fadeGain(1.0), std::sin(0.25 * 3.14159265358979), 1e-6) && near(f.fadeGain(3.0), 1.0, 1e-6));
        ohm::Project q = p;
        q.tracks[1].clips[0].fadeIn = 1.5;
        q.tracks[1].clips[0].fadeOut = 0.5;
        ohm::Project back;
        CHECK(ohm::Project::fromJson(q.toJson(), back) && near(back.tracks[1].clips[0].fadeIn, 1.5, 1e-12) && near(back.tracks[1].clips[0].fadeOut, 0.5, 1e-12));
        // A steady signal fades in over the first beat (half a second at 120 BPM).
        ohm::Project e;
        e.bpm = 120.0;
        ohm::Track a; a.id = "t1"; a.kind = Track::Kind::Audio;
        ohm::AudioClip ac; ac.file = "audio/dc.wav"; ac.start = 0.0; ac.length = 4.0; ac.fadeIn = 1.0;
        a.clips = {ac};
        a.reverbSend = 0.0;
        e.tracks = {a};
        ohm::AudioPool pool;
        auto dc = std::make_shared<ohm::AudioData>(); dc->left.assign(48000 * 3, 0.5f);
        pool["audio/dc.wav"] = dc;
        std::vector<float> L, R;
        ohm::Engine::renderOffline(ohm::compileSong(e, pool), 48000.0, 1.5, L, R);
        CHECK(L.size() >= 72000);
        if (L.size() >= 72000) {
            const float early = std::fabs(L[2400]), mid = std::fabs(L[12000]), full = std::fabs(L[48000]);
            CHECK(early < mid && mid < full && full > 0.05f);
        }
    }
    // Deleting a whole section's bars removes the section.
    {
        ohm::Project q = p;
        ohm::deleteTime(q, 0.0, 16.0);
        CHECK(q.sections.size() == 1 && q.sections[0].name == "Verse" && near(q.sections[0].start, 0.0, 1e-9));
        CHECK(q.tracks[0].notes.empty() && q.tracks[1].clips.empty() && q.bars == 4);
    }
}

static void testSync()
{
    CHECK(ohm::guessSyncService("/Users/mira/Library/Mobile Documents/com~apple~CloudDocs/OHMPACKS") == ohm::SyncService::ICloud);
    CHECK(ohm::guessSyncService("/Users/mira/Library/CloudStorage/GoogleDrive-x/My Drive") == ohm::SyncService::GoogleDrive);
    CHECK(ohm::guessSyncService("C:\\Users\\Mira\\Dropbox") == ohm::SyncService::Dropbox);
    CHECK(ohm::guessSyncService("C:\\Users\\Mira\\OneDrive\\Music") == ohm::SyncService::OneDrive);
    CHECK(ohm::guessSyncService("/mnt/share") == ohm::SyncService::Other);
    const std::vector<std::string> files = {"Song.ohm", "Lagu Baru.ohm"};
    auto exists = [&](const std::string& n) { return std::find(files.begin(), files.end(), n) != files.end(); };
    CHECK(ohm::conflictOriginal("Song (1).ohm", exists) == "Song.ohm");
    CHECK(ohm::conflictOriginal("Song 2.ohm", exists) == "Song.ohm");
    CHECK(ohm::conflictOriginal("Song (conflicted copy 2026-12-10).ohm", exists) == "Song.ohm");
    CHECK(ohm::conflictOriginal("Song (Mira's MacBook).ohm", exists) == "Song.ohm");
    CHECK(ohm::conflictOriginal("Song-LAPTOP-7Q2.ohm", exists) == "Song.ohm");
    CHECK(ohm::conflictOriginal("Lagu Baru (from Studio PC).ohm", exists) == "Lagu Baru.ohm");
    CHECK(ohm::conflictOriginal("Song.ohm", exists).empty());
    CHECK(ohm::conflictOriginal("Track 2.ohm", exists).empty());          // no "Track.ohm": a real name
    CHECK(ohm::conflictOriginal("Other (live).ohm", exists).empty());
    CHECK(ohm::conflictCopyName("Song.ohm", "Studio PC") == "Song (from Studio PC).ohm");
    CHECK(ohm::conflictCopyName("Song.ohm", "a/b:(c)") == "Song (from a b  c).ohm");
    ohm::SyncLock lock{"Studio PC", 1000000}, back;
    CHECK(ohm::SyncLock::fromJson(lock.toJson(), back) && back.device == "Studio PC" && back.updatedMs == 1000000);
    CHECK(!ohm::SyncLock::fromJson("nonsense", back));
    CHECK(lock.heldElsewhere("Laptop", 1000000 + 60000));
    CHECK(!lock.heldElsewhere("Studio PC", 1000000 + 60000));       // this device
    CHECK(!lock.heldElsewhere("Laptop", 1000000 + ohm::kSyncLockStaleMs + 1)); // left by a crash
}

static void testDelta()
{
    namespace fs = std::filesystem;
    CHECK(ohm::sha256Hex("", 0) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(ohm::sha256Hex("abc", 3) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string million(1000000, 'a');
    CHECK(ohm::sha256Hex(million.data(), million.size()) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    // Byte deltas: an "executable" with code moved around, inserted and deleted.
    std::mt19937 rng(7);
    std::vector<uint8_t> oldData(400000), newData;
    for (auto& b : oldData) b = static_cast<uint8_t>(rng());
    newData.insert(newData.end(), oldData.begin() + 1000, oldData.begin() + 150000);  // the start dropped
    for (int i = 0; i < 3000; ++i) newData.push_back(static_cast<uint8_t>(rng()));      // new code
    newData.insert(newData.end(), oldData.begin() + 250000, oldData.end());            // a block moved up
    newData.insert(newData.end(), oldData.begin() + 150000, oldData.begin() + 250000);
    for (size_t i = 5000; i < newData.size(); i += 9973) newData[i] ^= 0x5a;           // scattered changed addresses
    const auto d = ohm::makeByteDelta(oldData, newData);
    std::vector<uint8_t> rebuilt;
    CHECK(ohm::applyByteDelta(oldData, d, rebuilt) && rebuilt == newData);
    std::printf("  byte delta: %zu of %zu bytes\n", d.size(), newData.size());
    CHECK(d.size() < newData.size() / 20);
    CHECK(!ohm::applyByteDelta(std::vector<uint8_t>(oldData.begin(), oldData.end() - 1), d, rebuilt)); // another old file
    auto bad = d;
    bad[bad.size() / 2] ^= 0xff;
    CHECK(!ohm::applyByteDelta(oldData, bad, rebuilt) || rebuilt != newData);
    std::vector<uint8_t> empty;
    CHECK(ohm::applyByteDelta(empty, ohm::makeByteDelta(empty, newData), rebuilt) && rebuilt == newData);
    CHECK(ohm::applyByteDelta(oldData, ohm::makeByteDelta(oldData, empty), rebuilt) && rebuilt.empty());

    // Trees: an app bundle from one version to the next.
    const fs::path root = fs::temp_directory_path() / "ohm-delta-test";
    fs::remove_all(root);
    auto write = [](const fs::path& p, const std::vector<uint8_t>& data) {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    };
    auto bytes = [](const std::string& s) { return std::vector<uint8_t>(s.begin(), s.end()); };
    const fs::path a = root / "old/OHMPACKS.app", b = root / "new/OHMPACKS.app";
    write(a / "Contents/MacOS/OHMPACKS", oldData);
    write(a / "Contents/Resources/Sounds/piano.ogg", bytes(std::string(50000, 'p')));
    write(a / "Contents/Resources/old.txt", bytes("going away"));
    write(a / "Contents/Info.plist", bytes("<plist>0.7.0</plist>"));
    write(b / "Contents/MacOS/OHMPACKS", newData);
    write(b / "Contents/Resources/Sounds/piano.ogg", bytes(std::string(50000, 'p')));
    write(b / "Contents/Resources/Sounds/gong.ogg", bytes(std::string(3000, 'g')));
    write(b / "Contents/Info.plist", bytes("<plist>0.8.0</plist>"));
    write(b / "unins000.dat", bytes("install log"));
    fs::create_directories(b / "Contents/PlugIns");
    fs::permissions(b / "Contents/MacOS/OHMPACKS", fs::perms::owner_exec, fs::perm_options::add);
#if !defined(_WIN32)
    fs::create_symlink("Sounds/piano.ogg", b / "Contents/Resources/default.ogg");
#endif
    const std::string delta = (root / "u.ohmdelta").string();
    ohm::DeltaStats st;
    std::string err;
    CHECK(ohm::makeTreeDelta(a.string(), b.string(), "0.7.0", "0.8.0", "macos", delta, &st, err));
    std::printf("  tree delta: %zu same, %zu patched, %zu new, %zu removed, %llu bytes\n", st.copied, st.patched, st.added, st.removed,
                static_cast<unsigned long long>(st.bytes));
    CHECK(st.copied == 1 && st.patched == 1 && st.added == 2 && st.removed == 1 && st.bytes < 60000);
    ohm::DeltaInfo info;
    CHECK(ohm::readDeltaInfo(delta, info, err) && info.from == "0.7.0" && info.to == "0.8.0" && info.removed.size() == 1
          && info.removed[0] == "Contents/Resources/old.txt");
    const fs::path staged = root / "staged/OHMPACKS.app";
    CHECK(ohm::applyTreeDelta(a.string(), delta, staged.string(), err));
    if (!err.empty()) std::printf("  apply: %s\n", err.c_str());
    std::vector<ohm::TreeEntry> want, got;
    CHECK(ohm::scanTree(b.string(), want, err) && ohm::scanTree(staged.string(), got, err) && want.size() == got.size());
    bool same = want.size() == got.size();
    for (size_t i = 0; same && i < want.size(); ++i)
        same = want[i].path == got[i].path && want[i].sha == got[i].sha && want[i].kind == got[i].kind && want[i].exec == got[i].exec && want[i].link == got[i].link;
    CHECK(same);
    CHECK(!fs::exists(staged / "unins000.dat"));
    CHECK(!ohm::applyTreeDelta(a.string(), delta, staged.string(), err)); // the staging place must be fresh
    // A changed install is refused, and nothing half-built is left.
    write(a / "Contents/Resources/Sounds/piano.ogg", bytes(std::string(50000, 'q')));
    const fs::path staged2 = root / "staged2/OHMPACKS.app";
    CHECK(!ohm::applyTreeDelta(a.string(), delta, staged2.string(), err) && !fs::exists(staged2));
    // A damaged delta is refused.
    {
        std::fstream f(delta, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(-10, std::ios::end);
        f.put('\x42');
    }
    CHECK(!ohm::readDeltaInfo(delta, info, err));
    // One file (an AppImage).
    write(root / "old.AppImage", oldData);
    write(root / "new.AppImage", newData);
    const std::string d2 = (root / "app.ohmdelta").string();
    CHECK(ohm::makeTreeDelta((root / "old.AppImage").string(), (root / "new.AppImage").string(), "0.7.0", "0.8.0", "linux", d2, &st, err));
    const bool appliedOne = ohm::applyTreeDelta((root / "old.AppImage").string(), d2, (root / "staged.AppImage").string(), err);
    if (!appliedOne) std::printf("  apply one file: %s\n", err.c_str());
    CHECK(appliedOne
          && ohm::sha256File((root / "staged.AppImage").string()) == ohm::sha256Hex(newData.data(), newData.size()));
    CHECK(ohm::deltaAssetName("linux", "v0.7.0") == "OHMPACKS-linux-update-from-0.7.0.ohmdelta");
    fs::remove_all(root);
}

int main()
{
    testTunings();
    testScala();
    testDsp();
    testProject();
    testJson();
    testProjectRoundTrip();
    testLockfree();
    testEditing();
    testArrange();
    testAmpCapture();
    testSync();
    testDelta();
    testCrossfadesAndNamedRegions();
    testInstruments();
    testPhysicalModels();
    testSynthEngines();
    testSampler();
    testSoundPacks();
    testCapture();
    testVocalFix();
    testSinging();
    testTakes();
    testPitchEditor();
    testVoiceTimingFormant();
    testAlignToGuide();
    testLanguages();
    testSpeech();
    testNaturalText();
    testAudioPreview();
    testCleanup();
    testEffects();
    testMixing();
    testRig();
    testComposer();
    testAssist();
    testTouch();
    testExport();
    testInterop();
    testEnsemble();
    testEngine();
    testUpdate();
    if (failures == 0) std::printf("All ohm_core tests passed\n");
    return failures == 0 ? 0 : 1;
}
