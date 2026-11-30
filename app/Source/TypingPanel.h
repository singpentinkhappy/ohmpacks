#pragma once
// Musical typing: the computer keyboard plays the selected instrument in the
// song's tuning. Shows which key plays which scale step; keys can also be
// clicked. While recording, played notes are written into the track.

#include "Session.h"
#include "Widgets.h"

class TypingPanel final : public juce::Component,
                          private juce::ChangeListener {
public:
    explicit TypingPanel(Session& session);
    ~TypingPanel() override;

    // Returns true when the key was a musical-typing key.
    bool keyDown(const juce::KeyPress& key);
    void checkReleases();     // call from keyStateChanged
    void releaseAll();
    bool recordInto = false;  // write played notes into the selected track while the transport runs

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    struct Held { int keyCode; uint32_t tag; int degree; double start; int track; int step; };
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    void press(int keyCode, int step);
    void releaseHeld(const Held& h);
    juce::Rectangle<float> keyBounds(int row, int i) const;

    Session& session;
    int octave = 0;
    float velocity = 0.8f;
    std::vector<Held> held;
    int mouseHeldCode = 0;
};
