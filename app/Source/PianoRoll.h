#pragma once
// Piano roll for the selected instrument track. Rows are SCALE STEPS of the
// song's tuning (so Pelog shows 7 rows per octave with gamelan numbers), or
// drum sounds for percussion instruments.
//   click empty = add note (then drag to move), drag a note = move,
//   drag its right edge = resize, double-click or right-click = delete.

#include "Session.h"
#include "Widgets.h"

class PianoRoll final : public juce::Component,
                        private juce::ChangeListener {
public:
    explicit PianoRoll(Session& session);
    ~PianoRoll() override;

    void resized() override;
    void paint(juce::Graphics&) override;
    void updatePlayhead();

private:
    class Grid;
    class Keys;
    class SyncViewport final : public juce::Viewport {
    public:
        std::function<void()> onScroll;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScroll) onScroll(); }
    };
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void layoutGrid();

    Session& session;
    juce::Label title;
    juce::ComboBox snapBox;
    juce::Slider zoom;
    juce::TextButton quantize{"Quantize"}, clear{"Clear"};
    SyncViewport viewport;
    std::unique_ptr<Grid> grid;
    std::unique_ptr<Keys> keys;
    widgets::Playhead playhead;
};
