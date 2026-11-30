#pragma once
// Effects: the selected track's insert chain as a row of pedals, left to right
// in signal order. Every effect has a plain name (Overdrive, Delay, Amp...).
// "+ Add Effect" picks one by category, Presets loads a whole chain, the
// footswitch bypasses a pedal, and right-click moves or removes it. The
// header also holds the track's send to the shared reverb.

#include "Session.h"
#include "Widgets.h"

#include "ohm/Effects.h"

class EffectsView final : public juce::Component,
                          private juce::ChangeListener {
public:
    explicit EffectsView(Session& session);
    ~EffectsView() override;
    void resized() override;
    void paint(juce::Graphics&) override;

    // For the self-test and the menus.
    void addEffect(const std::string& id);
    void loadPreset(int index);
    int pedalCount() const { return static_cast<int>(pedals.size()); }

private:
    class Pedal;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void rebuild();
    void refresh();
    std::string layoutSignature() const; // the selected track and the effect ids, in order
    void showAddMenu();
    void showPresetMenu();

    Session& session;
    juce::Label title;
    juce::TextButton addButton{"+ Add Effect"}, presetButton{"Presets"}, clearButton{"Clear"};
    juce::Slider sendKnob;
    juce::Label sendLabel;
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Pedal>> pedals;
    std::string shownLayout;
};
