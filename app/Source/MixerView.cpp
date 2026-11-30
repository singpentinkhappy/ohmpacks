#include "MixerView.h"

namespace {
constexpr int kStripWidth = 92;
}

class MixerView::Strip final : public juce::Component {
public:
    Strip(Session& s, int idx) : session(s), index(idx) // idx < 0 = master
    {
        fader.setSliderStyle(juce::Slider::LinearVertical);
        fader.setRange(0.0, index < 0 ? 2.0 : 1.5, 0.001);
        fader.setTextBoxStyle(juce::Slider::TextBoxBelow, true, 64, 18);
        fader.textFromValueFunction = [](double v) { return v <= 0.0001 ? juce::String("-inf") : juce::String(20.0 * std::log10(v), 1) + " dB"; };
        fader.setDoubleClickReturnValue(true, 0.8);
        fader.setWantsKeyboardFocus(false);
        fader.onDragStart = [this] { session.beginGesture(); };
        fader.onValueChange = [this] {
            const double v = fader.getValue();
            session.edit([&](ohm::Project& p) { if (index < 0) p.masterVolume = v; else p.tracks[static_cast<size_t>(index)].volume = v; }, false);
        };
        addAndMakeVisible(fader);
        if (index >= 0) {
            pan.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
            pan.setRange(-1.0, 1.0, 0.01);
            pan.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            pan.setDoubleClickReturnValue(true, 0.0);
            pan.setTooltip("Pan (double-click = centre)");
            pan.setWantsKeyboardFocus(false);
            pan.onDragStart = [this] { session.beginGesture(); };
            pan.onValueChange = [this] {
                const double v = pan.getValue();
                session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].pan = v; }, false);
            };
            addAndMakeVisible(pan);
            widgets::styleToggle(muteButton, juce::Colour(0xff5aa9ff));
            widgets::styleToggle(soloButton);
            muteButton.onClick = [this] { const bool v = muteButton.getToggleState(); session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].mute = v; }, false); };
            soloButton.onClick = [this] { const bool v = soloButton.getToggleState(); session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].solo = v; }, false); };
            addAndMakeVisible(muteButton);
            addAndMakeVisible(soloButton);
        }
        refresh();
    }

    void refresh()
    {
        if (index < 0) { if (!fader.isMouseButtonDown()) fader.setValue(session.project.masterVolume, juce::dontSendNotification); repaint(); return; }
        const auto& t = session.project.tracks[static_cast<size_t>(index)];
        if (!fader.isMouseButtonDown()) fader.setValue(t.volume, juce::dontSendNotification);
        if (!pan.isMouseButtonDown()) pan.setValue(t.pan, juce::dontSendNotification);
        muteButton.setToggleState(t.mute, juce::dontSendNotification);
        soloButton.setToggleState(t.solo, juce::dontSendNotification);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const bool sel = index >= 0 && index == session.selected;
        g.setColour(index < 0 ? theme::panel2 : (sel ? theme::panel2 : theme::panel));
        g.fillRoundedRectangle(getLocalBounds().reduced(2).toFloat(), 6);
        const juce::Colour c = index < 0 ? theme::brass : theme::fromHex(session.project.tracks[static_cast<size_t>(index)].color);
        g.setColour(c);
        g.fillRect(8, 6, getWidth() - 16, 3);
        g.setColour(theme::ink);
        g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        const juce::String name = index < 0 ? juce::String("Master") : theme::utf8(session.project.tracks[static_cast<size_t>(index)].name);
        g.drawFittedText(name, 6, 12, getWidth() - 12, 18, juce::Justification::centred, 1);
        // Meter next to the fader.
        auto m = meterBounds();
        g.setColour(theme::bg);
        g.fillRoundedRectangle(m.toFloat(), 2);
        const float level = index < 0 ? session.engine.masterLevel() : session.engine.trackLevel(index);
        const float frac = juce::jlimit(0.0f, 1.0f, (ohm::PeakMeter::toDb(level) + 60.0f) / 60.0f);
        const auto fill = m.withTop(m.getBottom() - static_cast<int>(m.getHeight() * frac));
        g.setGradientFill(juce::ColourGradient(theme::red, 0, static_cast<float>(m.getY()), theme::green, 0, static_cast<float>(m.getBottom()), false));
        g.fillRect(fill);
    }

    juce::Rectangle<int> meterBounds() const { return {getWidth() - 16, 62, 6, getHeight() - 62 - 34}; }

    void resized() override
    {
        auto r = getLocalBounds().reduced(6);
        r.removeFromTop(26);
        if (index >= 0) {
            auto row = r.removeFromTop(28);
            muteButton.setBounds(row.removeFromLeft(row.getWidth() / 2).reduced(2));
            soloButton.setBounds(row.reduced(2));
            pan.setBounds(r.removeFromBottom(40).reduced(14, 0));
        } else r.removeFromTop(28);
        fader.setBounds(r.withTrimmedRight(14));
    }

    void mouseDown(const juce::MouseEvent&) override { if (index >= 0) session.select(index); }
    void updateMeter() { repaint(meterBounds()); }

private:
    Session& session;
    int index;
    juce::Slider fader, pan;
    juce::TextButton muteButton{"M"}, soloButton{"S"};
};

MixerView::MixerView(Session& s) : session(s)
{
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(false, true);
    viewport.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport);
    master = std::make_unique<Strip>(session, -1);
    addAndMakeVisible(*master);
    session.addChangeListener(this);
    rebuild();
}

MixerView::~MixerView() { session.removeChangeListener(this); }

void MixerView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (strips.size() != session.project.tracks.size()) rebuild();
    else { for (auto& s : strips) s->refresh(); master->refresh(); }
}

void MixerView::rebuild()
{
    strips.clear();
    for (size_t i = 0; i < session.project.tracks.size(); ++i) {
        strips.push_back(std::make_unique<Strip>(session, static_cast<int>(i)));
        content.addAndMakeVisible(*strips.back());
    }
    resized();
}

void MixerView::resized()
{
    auto r = getLocalBounds().reduced(6);
    master->setBounds(r.removeFromRight(kStripWidth + 10));
    r.removeFromRight(8);
    viewport.setBounds(r);
    const int h = viewport.getMaximumVisibleHeight();
    content.setSize(std::max(viewport.getMaximumVisibleWidth(), static_cast<int>(strips.size()) * kStripWidth), h);
    for (size_t i = 0; i < strips.size(); ++i) strips[i]->setBounds(static_cast<int>(i) * kStripWidth, 0, kStripWidth, h);
}

void MixerView::paint(juce::Graphics& g) { g.fillAll(theme::bg); }

void MixerView::updateMeters()
{
    for (auto& s : strips) s->updateMeter();
    master->updateMeter();
}
