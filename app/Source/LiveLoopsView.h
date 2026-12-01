#pragma once
// Live Loops: a grid of the song's sections (columns, "scenes") and tracks (rows).
// Tap a scene's launch button to loop that section; while the song plays, the
// change waits for the next bar line, so it stays in time. Tap a cell to switch a
// track on or off in that scene. Saved in the song, so a sketch made on a phone
// plays the same on the desktop.

#include "Session.h"
#include "Theme.h"

#include "ohm/Touch.h"

class LiveLoopsView final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::Timer {
public:
    explicit LiveLoopsView(Session& session);
    ~LiveLoopsView() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

    // Also used by the self-test.
    void launch(int scene);          // now when stopped (and starts playing), at the next bar when playing
    void toggleCell(int scene, int track);
    int queuedScene() const { return queued; }
    juce::Rectangle<int> cellBounds(int scene, int track) const;
    juce::Rectangle<int> launchBounds(int scene) const;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    void timerCallback() override;
    void apply(int scene);

    Session& session;
    juce::TextButton stopButton{"Stop"};
    int queued = -1;
    double queuedBar = 0;
};
