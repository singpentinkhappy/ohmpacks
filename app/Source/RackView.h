#pragma once
// Rack: the same effect chain as 19-inch studio units stacked top to bottom in
// signal order. Each unit has its power switch (bypass) with a lamp, its name,
// a row of knobs (drag up or down, double-click = default) and small displays
// for its switches (click to pick). An Amp Capture unit shows which capture it
// runs; click its display to pick another or to make a new one.

#include "Session.h"
#include "Theme.h"

#include "ohm/Effects.h"

#include <functional>

class RackView final : public juce::Component {
public:
    RackView(Session& session, std::function<std::string()> target);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

    // Shows the capture menu for an Amp Capture unit (set by the Effects tab).
    std::function<void(int slot, juce::Rectangle<int> screenArea)> onCaptureMenu;

    // For the self-test.
    int unitCount() const { return units; }
    int knobCount() const { return knobs; }
    void layoutNow(); // works out the parts without painting
    // Turns a knob as a drag of `pixels` upwards would.
    bool dragKnob(int slot, const std::string& param, float pixels);

private:
    struct Hot {
        enum class Kind { Knob, Power, Choice, Capture } kind;
        juce::Rectangle<float> area;
        int slot = -1;
        std::string param;
    };
    void drawUnit(juce::Graphics&, const ohm::FxSlot&, int slot, juce::Rectangle<float>);
    void drawKnob(juce::Graphics&, juce::Rectangle<float>, const ohm::FxParamInfo&, double value, juce::Colour, int slot);
    void choiceMenu(int slot, const std::string& param, juce::Rectangle<float> near);
    const Hot* hit(juce::Point<float>) const;
    void setParam(int slot, const std::string& param, double value, bool undo);

    Session& session;
    std::function<std::string()> target;
    std::vector<Hot> hots;
    int units = 0, knobs = 0;
    int dragSlot = -1;
    std::string dragParam;
    double dragStart = 0;
};
