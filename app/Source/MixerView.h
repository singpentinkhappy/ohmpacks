#pragma once
// Mixer: one channel strip per track (fader, pan, mute, solo, meter) plus
// the master strip.

#include "Session.h"
#include "Widgets.h"

class MixerView final : public juce::Component,
                        private juce::ChangeListener {
public:
    explicit MixerView(Session& session);
    ~MixerView() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void updateMeters();

private:
    class Strip;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void rebuild();

    Session& session;
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Strip>> strips;
    std::unique_ptr<Strip> master;
};
