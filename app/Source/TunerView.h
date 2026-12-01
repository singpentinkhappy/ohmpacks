#pragma once
// Tuner strip: listens to the audio input and shows the nearest note, a cents
// needle, and the nearest step of the song's scale (useful for Pelog, Slendro
// or Maqam, where the strings are not tuned to 12-TET).

#include "Session.h"
#include "Theme.h"

class TunerView final : public juce::Component, private juce::Timer {
public:
    explicit TunerView(Session& session);
    ~TunerView() override;
    void paint(juce::Graphics&) override;
    void setActive(bool on);
    bool isActive() const { return active; }
    // For the self-test: analyse these samples as if they came from the input.
    void feed(const float* samples, size_t n, double sampleRate);
    double shownHz() const { return hz; }
    juce::String shownNote() const { return note; }

private:
    void timerCallback() override;
    void analyse(double sampleRate);

    Session& session;
    bool active = false;
    std::vector<float> buffer; // the latest input, oldest first
    double hz = 0, cents = 0, stepCents = 0;
    juce::String note, step;
    float needle = 0; // smoothed cents
    int silentFrames = 0;
};
