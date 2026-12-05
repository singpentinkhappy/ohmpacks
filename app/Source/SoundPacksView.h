#pragma once
// File > Sound Packs...: the recorded instruments. Shows which packs are
// installed (with the app or downloaded), downloads more from the OHMPACKS
// repository, and turns recorded instruments on or off (to compare with the
// synthesized sound, or to save memory). Credits every sample library used.

#include "Session.h"
#include "Theme.h"

class SoundPacksView final : public juce::Component, private juce::ListBoxModel {
public:
    explicit SoundPacksView(Session& session);
    void resized() override;
    void paint(juce::Graphics&) override;

private:
    int getNumRows() override { return static_cast<int>(packs.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged(int) override { refreshButtons(); }
    void refreshList(bool online, std::vector<SoundPackManager::Available> list);
    void refreshButtons();
    void refreshCredits();
    void act();

    Session& session;
    std::vector<SoundPackManager::Available> packs;
    bool online = false;
    float progress = -1;
    juce::ToggleButton useRecorded{"Use recorded instruments (turn off to hear the synthesized versions)"};
    juce::ListBox list{"packs", this};
    juce::TextButton action{"Download"}, refresh{"Refresh"};
    juce::Label status;
    juce::TextEditor credits;
};
