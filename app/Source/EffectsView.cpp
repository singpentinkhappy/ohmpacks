#include "EffectsView.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr int kKnob = 64;      // knob cell width
constexpr int kKnobRow = 86;   // knob cell height (name + knob + value)
constexpr int kHeader = 34;
constexpr int kCombo = 26;
constexpr int kFoot = 64;      // footswitch area

juce::Colour categoryColour(const std::string& category)
{
    if (category == "Dynamics") return juce::Colour(0xff3aa6a0);
    if (category == "EQ") return juce::Colour(0xff4f8fe0);
    if (category == "Drive") return juce::Colour(0xffe0773a);
    if (category == "Filter") return juce::Colour(0xffd0b03a);
    if (category == "Amp") return theme::brass;
    if (category == "Modulation") return juce::Colour(0xff9a6ce0);
    return juce::Colour(0xff3fbf7f); // Time
}

juce::String formatValue(const ohm::FxParamInfo& p, double v)
{
    if (p.unit == "dB") return (v > 0.05 ? "+" : "") + juce::String(v, 1) + " dB";
    if (p.unit == "ms") return v < 10 ? juce::String(v, 1) + " ms" : juce::String(juce::roundToInt(v)) + " ms";
    if (p.unit == "Hz") return v >= 1000 ? juce::String(v / 1000.0, v >= 10000 ? 1 : 2) + " kHz" : (v < 10 ? juce::String(v, 2) : juce::String(juce::roundToInt(v))) + " Hz";
    if (p.unit == "s") return juce::String(v, 2) + " s";
    if (p.unit == "%") return juce::String(juce::roundToInt(v * 100)) + "%";
    if (p.id == "ratio") return juce::String(v, 1) + ":1";
    if (p.min >= 0 && p.max <= 1) return juce::String(v * 10.0, 1); // amp-style 0 to 10
    return juce::String(v, 2);
}

void setParam(ohm::FxSlot& slot, const std::string& id, double v)
{
    for (auto& [k, value] : slot.params)
        if (k == id) { value = v; return; }
    slot.params.emplace_back(id, v);
}
} // namespace

// ------------------------------------------------------------------ one pedal

class EffectsView::Pedal final : public juce::Component {
public:
    Pedal(Session& s, int slotIndex) : session(s), index(slotIndex)
    {
        const ohm::FxSlot& slot = this->slot();
        info = ohm::findFx(slot.type);
        if (!info) return;
        for (const auto& p : info->params) {
            if (p.isChoice()) {
                auto box = std::make_unique<juce::ComboBox>();
                for (size_t i = 0; i < p.choices.size(); ++i) box->addItem(theme::utf8(p.choices[i]), static_cast<int>(i) + 1);
                box->setWantsKeyboardFocus(false);
                box->setTooltip(theme::utf8(p.name));
                const std::string id = p.id;
                auto* raw = box.get();
                box->onChange = [this, id, raw] {
                    const double value = raw->getSelectedId() - 1;
                    session.edit([&](ohm::Project& pr) { if (auto* sl = slotIn(pr)) setParam(*sl, id, value); });
                };
                addAndMakeVisible(*box);
                combos.push_back({p.id, std::move(box)});
            } else {
                auto knob = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
                const bool skew = p.unit == "Hz" || p.unit == "ms" || (p.unit == "s" && p.max / std::max(0.01f, p.min) > 20);
                knob->setRange(p.min, p.max, 0.0);
                if (skew && p.min > 0) knob->setSkewFactorFromMidPoint(std::sqrt(static_cast<double>(p.min) * p.max));
                knob->setTextBoxStyle(juce::Slider::TextBoxBelow, true, kKnob, 16);
                knob->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                knob->setColour(juce::Slider::rotarySliderFillColourId, categoryColour(info->category));
                const auto param = p;
                knob->textFromValueFunction = [param](double value) { return formatValue(param, value); };
                knob->setValue(p.def, juce::dontSendNotification);
                knob->updateText(); // the box was made before the formatter
                knob->setDoubleClickReturnValue(true, p.def);
                knob->setTooltip(theme::utf8(p.name) + " (double-click = default)");
                knob->setWantsKeyboardFocus(false);
                const std::string id = p.id;
                auto* raw = knob.get();
                knob->onDragStart = [this] { session.beginGesture(); };
                knob->onValueChange = [this, id, raw] {
                    const double value = raw->getValue();
                    session.edit([&](ohm::Project& pr) { if (auto* sl = slotIn(pr)) setParam(*sl, id, value); }, false);
                };
                addAndMakeVisible(*knob);
                knobs.push_back({p.id, theme::utf8(p.name), std::move(knob)});
            }
        }
        refresh();
    }

    int preferredWidth() const
    {
        const int n = static_cast<int>(knobs.size());
        const int perRow = n <= 3 ? std::max(1, n) : (n + 1) / 2;
        return std::max(150, perRow * kKnob + 20);
    }

    void refresh()
    {
        const ohm::FxSlot* sl = slotIn(session.project);
        if (!sl || !info) return;
        on = sl->on;
        for (auto& c : combos) c.box->setSelectedId(juce::roundToInt(ohm::fxParam(*sl, c.id)) + 1, juce::dontSendNotification);
        for (auto& k : knobs)
            if (!k.knob->isMouseButtonDown()) k.knob->setValue(ohm::fxParam(*sl, k.id), juce::dontSendNotification);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (!info) return;
        const auto colour = categoryColour(info->category);
        auto body = getLocalBounds().reduced(4).toFloat();
        g.setGradientFill(juce::ColourGradient(colour.withMultipliedBrightness(0.42f).withMultipliedSaturation(0.8f), 0, body.getY(),
                                               colour.withMultipliedBrightness(0.22f), 0, body.getBottom(), false));
        g.fillRoundedRectangle(body, 9);
        g.setColour(colour.withAlpha(on ? 0.9f : 0.35f));
        g.drawRoundedRectangle(body.reduced(0.5f), 9, 1.2f);
        // Screws.
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        for (auto p : {body.getTopLeft() + juce::Point<float>(9, 9), body.getTopRight() + juce::Point<float>(-9, 9),
                       body.getBottomLeft() + juce::Point<float>(9, -9), body.getBottomRight() + juce::Point<float>(-9, -9)})
            g.fillEllipse(p.x - 3, p.y - 3, 6, 6);
        // Name and LED.
        g.setColour(on ? theme::ink : theme::mute);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText(theme::utf8(info->name), 18, 8, getWidth() - 50, 22, juce::Justification::centredLeft);
        const auto led = juce::Rectangle<float>(static_cast<float>(getWidth()) - 30, 13, 11, 11);
        if (on) {
            g.setColour(theme::red.withAlpha(0.35f));
            g.fillEllipse(led.expanded(4));
        }
        g.setColour(on ? theme::red : juce::Colour(0xff4a2224));
        g.fillEllipse(led);
        // Knob names.
        g.setColour(theme::ink.withAlpha(on ? 0.85f : 0.45f));
        g.setFont(juce::FontOptions(11.0f));
        for (auto& k : knobs) {
            const auto b = k.knob->getBounds();
            g.drawText(k.name, b.getX() - 4, b.getY() - 15, b.getWidth() + 8, 14, juce::Justification::centred);
        }
        // Footswitch.
        const auto foot = footswitch().toFloat();
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xffe8e8ea), foot.getX(), foot.getY(), juce::Colour(0xff6c6e75),
                                               foot.getRight(), foot.getBottom(), false));
        g.fillEllipse(foot);
        g.setColour(juce::Colour(0xff2a2c31));
        g.drawEllipse(foot, 2.0f);
        g.setColour(juce::Colour(0xff9da0a8));
        g.fillEllipse(foot.reduced(7));
        if (!on) {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText("BYPASS", getLocalBounds().removeFromBottom(18), juce::Justification::centred);
        }
    }

    juce::Rectangle<int> footswitch() const { return {getWidth() / 2 - 19, getHeight() - kFoot + 6, 38, 38}; }

    void resized() override
    {
        auto r = getLocalBounds().reduced(12);
        r.removeFromTop(kHeader - 12);
        for (auto& c : combos) { c.box->setBounds(r.removeFromTop(kCombo - 4)); r.removeFromTop(4); }
        r.removeFromBottom(kFoot - 12);
        const int n = static_cast<int>(knobs.size());
        if (n == 0) return;
        const int perRow = n <= 3 ? n : (n + 1) / 2;
        const int rows = (n + perRow - 1) / perRow;
        const int rowH = std::min(kKnobRow, r.getHeight() / std::max(1, rows));
        const int top = r.getY() + (r.getHeight() - rows * rowH) / 2;
        for (int i = 0; i < n; ++i) {
            const int row = i / perRow, col = i % perRow;
            const int inRow = std::min(perRow, n - row * perRow);
            const int left = r.getX() + (r.getWidth() - inRow * kKnob) / 2;
            knobs[static_cast<size_t>(i)].knob->setBounds(left + col * kKnob, top + row * rowH + 15, kKnob, rowH - 21); // 6 px between rows
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { showMenu(); return; }
        if (footswitch().expanded(6).contains(e.getPosition())) {
            session.edit([&](ohm::Project& pr) { if (auto* sl = slotIn(pr)) sl->on = !sl->on; });
        }
    }

    void showMenu()
    {
        const int count = static_cast<int>(trackOf(session.project) ? trackOf(session.project)->effects.size() : 0);
        juce::PopupMenu m;
        m.addSectionHeader(info ? theme::utf8(info->name) : juce::String("Effect"));
        m.addItem(1, on ? "Bypass" : "Turn On");
        m.addItem(2, "Move Left", index > 0);
        m.addItem(3, "Move Right", index + 1 < count);
        m.addItem(4, "Reset to Default");
        m.addSeparator();
        m.addItem(5, "Remove");
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [this, safe = juce::Component::SafePointer<Pedal>(this)](int r) {
            if (!safe || r == 0) return;
            Session& s = session;
            const int i = index;
            s.edit([&](ohm::Project& pr) {
                ohm::Track* t = trackOf(pr);
                if (!t || i >= static_cast<int>(t->effects.size())) return;
                auto& fx = t->effects;
                const auto at = static_cast<size_t>(i);
                if (r == 1) fx[at].on = !fx[at].on;
                if (r == 2 && i > 0) std::swap(fx[at], fx[at - 1]);
                if (r == 3 && at + 1 < fx.size()) std::swap(fx[at], fx[at + 1]);
                if (r == 4) { const bool wasOn = fx[at].on; fx[at] = ohm::makeFxSlot(fx[at].type); fx[at].on = wasOn; }
                if (r == 5) fx.erase(fx.begin() + i);
            }); // `this` may be gone after the edit (the row is rebuilt)
        });
    }

private:
    ohm::Track* trackOf(ohm::Project& p) const
    {
        const int t = session.selected;
        return t >= 0 && t < static_cast<int>(p.tracks.size()) ? &p.tracks[static_cast<size_t>(t)] : nullptr;
    }
    ohm::FxSlot* slotIn(ohm::Project& p) const
    {
        ohm::Track* t = trackOf(p);
        return t && index < static_cast<int>(t->effects.size()) ? &t->effects[static_cast<size_t>(index)] : nullptr;
    }
    const ohm::FxSlot& slot() const { return *slotIn(session.project); }

    struct Knob { std::string id; juce::String name; std::unique_ptr<juce::Slider> knob; };
    struct Combo { std::string id; std::unique_ptr<juce::ComboBox> box; };
    Session& session;
    int index;
    const ohm::FxInfo* info = nullptr;
    bool on = true;
    std::vector<Knob> knobs;
    std::vector<Combo> combos;
};

// ------------------------------------------------------------------ the row

EffectsView::EffectsView(Session& s) : session(s)
{
    title.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(title);
    addButton.onClick = [this] { showAddMenu(); };
    presetButton.onClick = [this] { showPresetMenu(); };
    clearButton.onClick = [this] {
        if (auto* t = session.selectedTrack(); t && !t->effects.empty())
            session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(session.selected)].effects.clear(); });
    };
    clearButton.setTooltip("Remove every effect from this track");
    for (auto* b : {&addButton, &presetButton, &clearButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }

    sendLabel.setText("Reverb Send", juce::dontSendNotification);
    sendLabel.setColour(juce::Label::textColourId, theme::mute);
    sendLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(sendLabel);
    sendKnob.setSliderStyle(juce::Slider::LinearHorizontal);
    sendKnob.setRange(0.0, 1.0, 0.0);
    sendKnob.setTextBoxStyle(juce::Slider::TextBoxRight, true, 44, 20);
    sendKnob.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100)) + "%"; };
    sendKnob.setDoubleClickReturnValue(true, 0.2);
    sendKnob.setTooltip("How much of this track goes to the shared hall reverb (after the fader)");
    sendKnob.setWantsKeyboardFocus(false);
    sendKnob.onDragStart = [this] { session.beginGesture(); };
    sendKnob.onValueChange = [this] {
        const double v = sendKnob.getValue();
        const int t = session.selected;
        session.edit([&](ohm::Project& p) { if (t >= 0 && t < static_cast<int>(p.tracks.size())) p.tracks[static_cast<size_t>(t)].reverbSend = v; }, false);
    };
    addAndMakeVisible(sendKnob);

    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(false, true);
    viewport.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport);
    session.addChangeListener(this);
    rebuild();
}

EffectsView::~EffectsView() { session.removeChangeListener(this); }

std::string EffectsView::layoutSignature() const
{
    const int t = session.selected;
    if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return "-";
    std::string sig = session.project.tracks[static_cast<size_t>(t)].id + ":";
    for (const auto& s : session.project.tracks[static_cast<size_t>(t)].effects) sig += s.type + ",";
    return sig;
}

void EffectsView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (layoutSignature() != shownLayout) rebuild();
    else refresh();
}

void EffectsView::rebuild()
{
    pedals.clear();
    shownLayout = layoutSignature();
    if (const ohm::Track* t = session.selectedTrack())
        for (size_t i = 0; i < t->effects.size(); ++i) {
            if (!ohm::findFx(t->effects[i].type)) continue; // an effect from a newer version: kept, not shown
            pedals.push_back(std::make_unique<Pedal>(session, static_cast<int>(i)));
            content.addAndMakeVisible(*pedals.back());
        }
    refresh();
    resized();
}

void EffectsView::refresh()
{
    const ohm::Track* t = session.selectedTrack();
    title.setText(t ? theme::utf8(t->name) + theme::dot + juce::String(static_cast<int>(t->effects.size())) + " effect"
                          + (t->effects.size() == 1 ? "" : "s")
                    : juce::String("No track"),
                  juce::dontSendNotification);
    if (t && !sendKnob.isMouseButtonDown()) sendKnob.setValue(t->reverbSend, juce::dontSendNotification);
    for (auto* c : {static_cast<juce::Component*>(&addButton), static_cast<juce::Component*>(&presetButton),
                    static_cast<juce::Component*>(&clearButton), static_cast<juce::Component*>(&sendKnob)})
        c->setEnabled(t != nullptr);
    for (auto& p : pedals) p->refresh();
    repaint();
}

void EffectsView::resized()
{
    auto r = getLocalBounds().reduced(8, 6);
    auto bar = r.removeFromTop(28);
    addButton.setBounds(bar.removeFromLeft(110));
    bar.removeFromLeft(6);
    presetButton.setBounds(bar.removeFromLeft(80));
    bar.removeFromLeft(6);
    clearButton.setBounds(bar.removeFromLeft(60));
    bar.removeFromLeft(14);
    sendKnob.setBounds(bar.removeFromRight(190));
    sendLabel.setBounds(bar.removeFromRight(90));
    title.setBounds(bar);
    r.removeFromTop(6);
    viewport.setBounds(r);
    const int h = std::max(200, viewport.getMaximumVisibleHeight());
    int x = 0;
    for (auto& p : pedals) {
        const int w = p->preferredWidth();
        p->setBounds(x, 0, w, h);
        x += w + 4;
    }
    content.setSize(std::max(x, viewport.getMaximumVisibleWidth()), h);
}

void EffectsView::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    if (!pedals.empty() || !session.selectedTrack()) return;
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(14.0f));
    g.drawFittedText("No effects on this track yet.\nAdd one with + Add Effect, or load a whole chain from Presets.",
                     viewport.getBounds(), juce::Justification::centred, 3);
}

void EffectsView::addEffect(const std::string& id)
{
    const int t = session.selected;
    if (t < 0 || t >= static_cast<int>(session.project.tracks.size()) || !ohm::findFx(id)) return;
    if (session.project.tracks[static_cast<size_t>(t)].effects.size() >= 16) return;
    session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(t)].effects.push_back(ohm::makeFxSlot(id)); });
    viewport.setViewPosition(content.getWidth(), 0); // show the new pedal
}

void EffectsView::loadPreset(int index)
{
    const auto& presets = ohm::fxPresets();
    const int t = session.selected;
    if (index < 0 || index >= static_cast<int>(presets.size()) || t < 0 || t >= static_cast<int>(session.project.tracks.size())) return;
    session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(t)].effects = presets[static_cast<size_t>(index)].chain; });
}

void EffectsView::showAddMenu()
{
    juce::PopupMenu menu;
    const auto& cat = ohm::fxCatalog();
    std::vector<std::string> categories;
    for (const auto& f : cat)
        if (std::find(categories.begin(), categories.end(), f.category) == categories.end()) categories.push_back(f.category);
    for (const auto& c : categories) {
        juce::PopupMenu sub;
        for (size_t i = 0; i < cat.size(); ++i)
            if (cat[i].category == c) sub.addItem(static_cast<int>(i) + 1, theme::utf8(cat[i].name + "   " + cat[i].description));
        menu.addSubMenu(theme::utf8(c), sub);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addButton), [this](int r) {
        if (r > 0) addEffect(ohm::fxCatalog()[static_cast<size_t>(r - 1)].id);
    });
}

void EffectsView::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader("Replaces this track's effects");
    const auto& presets = ohm::fxPresets();
    for (size_t i = 0; i < presets.size(); ++i) menu.addItem(static_cast<int>(i) + 1, theme::utf8(presets[i].name + "   " + presets[i].description));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton), [this](int r) {
        if (r > 0) loadPreset(r - 1);
    });
}
