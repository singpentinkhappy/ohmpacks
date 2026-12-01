#pragma once
// AI Compose window: type what the song should be ("dangdut koplo 140 bpm
// sedih, suling lead") or set genre, mood, tempo, key, scale, length, energy,
// complexity and swing, then Compose writes every part as editable tracks with
// the song's sections. Locked tracks are kept (Hybrid); the composer writes the rest.

#include "Session.h"
#include "Theme.h"

#include "ohm/Composer.h"

#include <functional>

class ComposeView final : public juce::Component {
public:
    explicit ComposeView(Session& session);
    void resized() override;
    void paint(juce::Graphics&) override;

    void setPrompt(const juce::String& text); // as if typed
    const ohm::ComposeRequest& request() const { return req; }
    void compose();                           // writes the song
    std::function<void()> onDone;             // closes the window

    static void show(Session& session);       // a dialog window over the app

private:
    void fromPrompt();
    void refreshControls();
    void refreshSummary();
    static void slider(juce::Slider&, double lo, double hi, double step);

    Session& session;
    ohm::ComposeRequest req;
    juce::Label title, promptLabel, summary, note;
    juce::TextEditor prompt;
    juce::ComboBox genre, mood, key, scale;
    juce::Slider tempo, length, energy, complexity, swing;
    juce::Label genreL, moodL, tempoL, keyL, scaleL, lengthL, energyL, complexityL, swingL;
    juce::TextButton composeButton{"Compose"}, cancelButton{"Cancel"};
};
