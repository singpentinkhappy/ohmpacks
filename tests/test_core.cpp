// Minimal self-contained tests for ohm_core (no framework needed).
#include "ohm/Dsp.h"
#include "ohm/Project.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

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
    CHECK(ohm::builtInTunings().size() == 11);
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

int main()
{
    testTunings();
    testScala();
    testDsp();
    testProject();
    if (failures == 0) std::printf("All ohm_core tests passed\n");
    return failures == 0 ? 0 : 1;
}
