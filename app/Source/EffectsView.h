#pragma once
// Effects: an effect chain as a row of pedals, left to right in signal order.
// Track shows the selected track's chain, Master the master bus (mixing and
// mastering, with a loudness readout). Every effect has a plain name
// (Overdrive, Delay, Limiter...). "+ Add Effect" picks one by category,
// Presets loads a whole chain, the footswitch bypasses a pedal, right-click a
// pedal to move or remove it, right-click a knob to modulate it or to MIDI
// learn it. The Modulators column holds the song's LFOs and envelope
// followers; a knob being modulated shows a coloured ring.

#include "Session.h"
#include "Widgets.h"

#include "ohm/Effects.h"

class EffectsView final : public juce::Component,
                          private juce::ChangeListener,
                          private juce::Timer {
public:
    explicit EffectsView(Session& session);
    ~EffectsView() override;
    void resized() override;
    void paint(juce::Graphics&) override;

    // For the self-test and the menus.
    void showMaster(bool master);
    bool showingMaster() const { return master; }
    std::string target() const; // track id or "master"
    void addEffect(const std::string& id);
    void loadPreset(int index);
    int pedalCount() const { return static_cast<int>(pedals.size()); }
    int modulatorCardCount() const { return static_cast<int>(modCards.size()); }

    static juce::Colour modulatorColour(int index);

private:
    class Knob;
    class Pedal;
    class ModCard;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    void rebuildModulators();
    void refresh();
    std::string layoutSignature() const; // the target and the effect ids, in order
    std::string modulatorSignature() const;
    void showAddMenu();
    void showPresetMenu();

    Session& session;
    bool master = false;
    juce::Label title, loudness;
    juce::TextButton trackButton{"Track"}, masterButton{"Master"};
    juce::TextButton addButton{"+ Add Effect"}, presetButton{"Presets"}, clearButton{"Clear"};
    juce::Slider sendKnob;
    juce::Label sendLabel;
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<Pedal>> pedals;
    std::string shownLayout;

    juce::Label modTitle;
    juce::TextButton addLfoButton{"+ LFO"}, addFollowerButton{"+ Follower"};
    juce::Viewport modViewport;
    juce::Component modContent;
    std::vector<std::unique_ptr<ModCard>> modCards;
    std::string shownMods;
};
