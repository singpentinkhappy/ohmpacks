#pragma once
// Rig: the same effect chain drawn as hardware. Stompboxes sit on a
// pedalboard, the amp head stands on its cabinet, and glowing cables run from
// the guitar input through the pedals into the amp; effects after the cabinet
// hang in the amp's effects loop. Drag a knob up or down to turn it
// (double-click = default), click a footswitch to bypass, click the amp or
// cabinet badge to pick a model.

#include "Session.h"
#include "Theme.h"

#include "ohm/Effects.h"

#include <functional>

class RigView final : public juce::Component {
public:
    RigView(Session& session, std::function<std::string()> target);
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

    // For the self-test.
    int stompboxCount() const { return stomps; }
    bool hasAmp() const { return ampSlot >= 0; }
    bool hasCabinet() const { return cabSlot >= 0; }
    void layoutNow(); // works out the parts without painting

private:
    struct Hot {
        enum class Kind { Knob, Foot, AmpModel, CabModel } kind;
        juce::Rectangle<float> area;
        int slot = -1;
        std::string param;
    };
    void drawStomp(juce::Graphics&, const ohm::FxSlot&, int slot, juce::Rectangle<float>);
    void drawAmp(juce::Graphics&, const ohm::FxSlot&, int slot, juce::Rectangle<float>);
    void drawCab(juce::Graphics&, const ohm::FxSlot&, int slot, juce::Rectangle<float>);
    void drawKnob(juce::Graphics&, juce::Rectangle<float>, const ohm::FxParamInfo&, double value, bool chicken, juce::Colour, int slot);
    static void drawCable(juce::Graphics&, juce::Point<float> a, juce::Point<float> b, juce::Colour, bool live, float sag);
    void modelMenu(int slot, const std::string& param, juce::Rectangle<float> near);
    const Hot* hit(juce::Point<float>) const;

    Session& session;
    std::function<std::string()> target;
    std::vector<Hot> hots;
    int stomps = 0, ampSlot = -1, cabSlot = -1;
    // Dragging a knob.
    int dragSlot = -1;
    std::string dragParam;
    double dragStart = 0;
};
