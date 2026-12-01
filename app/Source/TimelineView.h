#pragma once
// Arrange view: track headers on the left, the song's lanes on the right,
// a bar ruler on top (click = move playhead, drag = set the loop) and under it
// the song's sections (right-click one to regenerate, loop, rename or remove it).

#include "Session.h"
#include "Widgets.h"

class TimelineView final : public juce::Component,
                           private juce::ChangeListener {
public:
    explicit TimelineView(Session& session);
    ~TimelineView() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void updatePlayhead();
    int sectionAt(float x) const; // -1 = none

    static constexpr int kHeaderWidth = 236, kRulerHeight = 44, kBarRuler = 24, kLaneHeight = 58;

private:
    class Header;
    class Rows;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void rebuild();
    void newSampler();
    void sectionMenu(int section);
    void captureFile();
    double beatAtX(float x) const;
    float xAtBeat(double beat) const;

    Session& session;
    juce::TextButton addInstrument{"+ Instrument"}, addAudio{"+ Audio"};
    juce::Viewport viewport;
    std::unique_ptr<Rows> rows;
    widgets::Playhead playhead;
    double dragStartBeat = -1;
    bool draggingLoop = false;
    std::unique_ptr<juce::FileChooser> chooser;
};
