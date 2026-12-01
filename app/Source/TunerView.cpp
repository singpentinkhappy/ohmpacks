#include "TunerView.h"

#include "Theme.h"

#include "ohm/Tuner.h"
#include "ohm/Vocal.h"

#include <cmath>

namespace {
constexpr size_t kWindow = 4096;
}

TunerView::TunerView(Session& s) : session(s) { buffer.assign(kWindow, 0.0f); }

TunerView::~TunerView() { if (active) session.engine.setTuner(false); }

void TunerView::setActive(bool on)
{
    if (active == on) return;
    active = on;
    session.engine.setTuner(on);
    session.engine.tunerRing().drain([](float) {}); // start fresh
    hz = 0;
    note.clear();
    if (on) startTimerHz(20); else stopTimer();
    repaint();
}

void TunerView::timerCallback()
{
    std::vector<float> fresh;
    session.engine.tunerRing().drain([&](float x) { fresh.push_back(x); });
    if (!fresh.empty()) feed(fresh.data(), fresh.size(), session.engine.sampleRate());
    else if (++silentFrames > 10) { hz = 0; repaint(); }
}

void TunerView::feed(const float* samples, size_t n, double sampleRate)
{
    silentFrames = 0;
    if (n >= kWindow) buffer.assign(samples + (n - kWindow), samples + n);
    else {
        buffer.erase(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(n));
        buffer.insert(buffer.end(), samples, samples + n);
    }
    analyse(sampleRate);
}

void TunerView::analyse(double sampleRate)
{
    double clarity = 0;
    const double f = ohm::tunerPitch(buffer.data(), buffer.size(), sampleRate > 0 ? sampleRate : 48000.0, &clarity);
    if (f <= 0 || clarity < 0.75) { hz = 0; repaint(); return; }
    // The song's scale: nearest degree, named as the tuning names it.
    const ohm::Tuning& tuning = ohm::projectTuning(session.project);
    const auto steps = ohm::scaleStepsCents(tuning, session.project.key);
    const ohm::TunerReading r = ohm::readTuner(f, steps);
    hz = f;
    cents = r.cents;
    stepCents = r.stepCents;
    note = theme::utf8(r.note);
    step.clear();
    const int nper = std::max(1, tuning.notesPerOctave());
    double best = 1e9;
    for (int deg = -6 * nper; deg <= 6 * nper; ++deg) {
        const double c = 1200.0 * std::log2(tuning.frequency(deg, session.project.key, 0) / f);
        if (std::fabs(c) < best) {
            best = std::fabs(c);
            const int d = ((deg % nper) + nper) % nper;
            step = static_cast<size_t>(d) < tuning.degreeNames.size() ? theme::utf8(tuning.degreeNames[static_cast<size_t>(d)]) : juce::String(d + 1);
        }
    }
    needle += 0.5f * (static_cast<float>(cents) - needle);
    repaint();
}

void TunerView::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced(2);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 8);
    g.setColour(theme::line);
    g.drawRoundedRectangle(r, 8, 1);
    const bool has = hz > 0;
    // The note.
    auto left = r.removeFromLeft(110);
    g.setColour(has ? (std::fabs(cents) < 3 ? theme::green : theme::ink) : theme::mute);
    g.setFont(juce::FontOptions(30.0f, juce::Font::bold));
    g.drawText(has ? note : juce::String("--"), left.withTrimmedBottom(14), juce::Justification::centred);
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(has ? juce::String(hz, 1) + " Hz" : juce::String("play a note"), left.removeFromBottom(18), juce::Justification::centred);
    // The scale step on the right.
    auto right = r.removeFromRight(200);
    const ohm::Tuning& tuning = ohm::projectTuning(session.project);
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText(theme::utf8(tuning.name), right.removeFromTop(right.getHeight() / 2).reduced(6, 0), juce::Justification::bottomLeft);
    g.setColour(has ? theme::brass : theme::mute);
    g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    g.drawText(has ? "step " + step + "  " + (stepCents >= 0 ? "+" : "") + juce::String(stepCents, 0) + " c" : juce::String("--"),
               right.reduced(6, 0), juce::Justification::topLeft);
    // The needle meter: -50..+50 cents.
    auto meter = r.reduced(14, 10);
    const float cx = meter.getCentreX();
    g.setColour(theme::line);
    g.drawHorizontalLine(static_cast<int>(meter.getCentreY()), meter.getX(), meter.getRight());
    g.setFont(juce::FontOptions(10.0f));
    for (int c = -50; c <= 50; c += 10) {
        const float x = cx + meter.getWidth() / 2 * static_cast<float>(c) / 50.0f;
        const float h = c == 0 ? 14.0f : (c % 50 == 0 ? 10.0f : 6.0f);
        g.setColour(c == 0 ? theme::green : theme::mute);
        g.drawVerticalLine(static_cast<int>(x), meter.getCentreY() - h, meter.getCentreY() + h);
        if (c % 25 == 0 || c == -50 || c == 50)
            g.drawText(juce::String(c), juce::Rectangle<float>(x - 15, meter.getBottom() - 12, 30, 12), juce::Justification::centred);
    }
    if (has) {
        const float x = cx + meter.getWidth() / 2 * std::clamp(needle, -50.0f, 50.0f) / 50.0f;
        const auto c = std::fabs(needle) < 3 ? theme::green : (std::fabs(needle) < 15 ? theme::brass : theme::red);
        g.setColour(c.withAlpha(0.3f));
        g.fillRoundedRectangle(x - 6, meter.getY(), 12, meter.getHeight() - 12, 4);
        g.setColour(c);
        g.fillRoundedRectangle(x - 2, meter.getY(), 4, meter.getHeight() - 12, 2);
    }
    if (!has) {
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("Tuner listens to the audio input", meter.withHeight(14), juce::Justification::centred);
    }
}
