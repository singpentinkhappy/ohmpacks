#include "EffectsView.h"
#include "CaptureDialog.h"
#include "Platform.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr int kKnob = 64;      // knob cell width
constexpr int kKnobRow = 86;   // knob cell height (name + knob + value)
constexpr int kHeader = 34;
constexpr int kCombo = 26;
constexpr int kFoot = 64;      // footswitch area
constexpr int kModColumn = 250;

juce::Colour fxCategoryColour(const std::string& category)
{
    if (category == "Dynamics") return juce::Colour(0xff3aa6a0);
    if (category == "EQ") return juce::Colour(0xff4f8fe0);
    if (category == "Drive") return juce::Colour(0xffe0773a);
    if (category == "Filter") return juce::Colour(0xffd0b03a);
    if (category == "Amp") return theme::brass;
    if (category == "Color") return juce::Colour(0xffd8566b);
    if (category == "Modulation") return juce::Colour(0xff9a6ce0);
    if (category == "Utility") return juce::Colour(0xff8a93a6);
    return juce::Colour(0xff3fbf7f); // Time
}

juce::String formatValue(const ohm::FxParamInfo& p, double v)
{
    if (p.unit == "dB") return (v > 0.05 ? "+" : "") + juce::String(v, 1) + " dB";
    if (p.unit == "ms") return v < 10 ? juce::String(v, 1) + " ms" : juce::String(juce::roundToInt(v)) + " ms";
    if (p.unit == "Hz") return v >= 1000 ? juce::String(v / 1000.0, v >= 10000 ? 1 : 2) + " kHz" : (v < 10 ? juce::String(v, 2) : juce::String(juce::roundToInt(v))) + " Hz";
    if (p.unit == "s") return juce::String(v, 2) + " s";
    if (p.unit == "%") return juce::String(juce::roundToInt(v * 100)) + "%";
    if (p.unit == "x") return juce::String(juce::roundToInt(v)) + "x";
    if (p.id == "bits") return juce::String(v, 1) + " bit";
    if (p.id == "ratio") return juce::String(v, 1) + ":1";
    if (p.id == "pan") return std::fabs(v) < 0.01 ? juce::String("C") : (v < 0 ? "L" : "R") + juce::String(juce::roundToInt(std::fabs(v) * 100));
    if (p.min >= 0 && p.max <= 1) return juce::String(v * 10.0, 1); // amp-style 0 to 10
    return juce::String(v, 2);
}

void setParam(ohm::FxSlot& slot, const std::string& id, double v)
{
    for (auto& [k, value] : slot.params)
        if (k == id) { value = v; return; }
    slot.params.emplace_back(id, v);
}

int modulatorIndex(const ohm::Project& p, const std::string& id)
{
    for (size_t i = 0; i < p.modulators.size(); ++i) if (p.modulators[i].id == id) return static_cast<int>(i);
    return -1;
}

// A value moved by a modulator, the way the engine does it.
double modulated(const ohm::FxParamInfo& p, double base, double offset)
{
    if (p.isLog()) return std::clamp(base * std::exp(offset * std::log(static_cast<double>(p.max) / p.min)), static_cast<double>(p.min), static_cast<double>(p.max));
    return std::clamp(base + offset * (p.max - p.min), static_cast<double>(p.min), static_cast<double>(p.max));
}
} // namespace

juce::Colour EffectsView::categoryColour(const std::string& category) { return fxCategoryColour(category); }

juce::Colour EffectsView::modulatorColour(int index)
{
    static const juce::Colour c[] = {juce::Colour(0xff36d6e7), juce::Colour(0xffff5fa2), juce::Colour(0xff9dff57), juce::Colour(0xffffc24a),
                                     juce::Colour(0xffa98bff), juce::Colour(0xffff7a45), juce::Colour(0xff57ffc8), juce::Colour(0xfff0f0f0)};
    return c[static_cast<size_t>(std::clamp(index, 0, 7))];
}

// ------------------------------------------------------------------ a knob

// A rotary knob that shows its modulation (a coloured ring and a moving dot)
// and its MIDI controller, and hands right-clicks to the pedal.
class EffectsView::Knob final : public juce::Slider {
public:
    Knob(Session& s, const ohm::FxParamInfo& p) : juce::Slider(RotaryHorizontalVerticalDrag, TextBoxBelow), session(s), info(p) {}

    struct Ring { int modulator = -1; double amount = 0; bool bipolar = true; };
    std::vector<Ring> rings;
    int cc = -1;
    bool learning = false;
    std::function<void()> onRightClick;

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
        juce::Slider::mouseDown(e);
    }

    void paint(juce::Graphics& g) override
    {
        juce::Slider::paint(g);
        const auto layout = getLookAndFeel().getSliderLayout(*this);
        const auto b = layout.sliderBounds.toFloat();
        const float radius = std::min(b.getWidth(), b.getHeight()) / 2.0f + 2.0f;
        const auto centre = b.getCentre();
        const auto rp = getRotaryParameters();
        auto angleOf = [&](double v) { return rp.startAngleRadians + static_cast<float>(valueToProportionOfLength(v)) * (rp.endAngleRadians - rp.startAngleRadians); };
        const double base = getValue();
        float r = radius;
        for (const auto& ring : rings) {
            const auto colour = EffectsView::modulatorColour(ring.modulator);
            const double from = ring.bipolar ? modulated(info, base, -std::fabs(ring.amount)) : base;
            const double to = modulated(info, base, ring.bipolar ? std::fabs(ring.amount) : ring.amount);
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, r, r, 0, angleOf(std::min(from, to)), angleOf(std::max(from, to)), true);
            g.setColour(colour.withAlpha(0.75f));
            g.strokePath(arc, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const double now = modulated(info, base, ring.amount * session.engine.modulatorValue(ring.modulator));
            const float a = angleOf(now) - juce::MathConstants<float>::halfPi;
            g.setColour(colour);
            g.fillEllipse(centre.x + r * std::cos(a) - 3.0f, centre.y + r * std::sin(a) - 3.0f, 6.0f, 6.0f);
            r += 3.5f;
        }
        if (learning || cc >= 0) {
            g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
            const auto tag = juce::Rectangle<float>(static_cast<float>(getWidth()) - 30.0f, 0.0f, 30.0f, 12.0f);
            g.setColour(learning ? theme::brass : juce::Colour(0xff0d0e11).withAlpha(0.8f));
            g.fillRoundedRectangle(tag, 3.0f);
            g.setColour(learning ? theme::bg : theme::brass);
            g.drawText(learning ? juce::String("MIDI?") : "CC" + juce::String(cc), tag, juce::Justification::centred);
        }
    }

    bool hasRings() const { return !rings.empty(); }

private:
    Session& session;
    ohm::FxParamInfo info;
};

// ------------------------------------------------------------------ one pedal

class EffectsView::Pedal final : public juce::Component {
public:
    Pedal(Session& s, EffectsView& v, int slotIndex) : session(s), view(v), index(slotIndex)
    {
        const ohm::FxSlot* sl = slotIn(session.project);
        info = sl ? ohm::findFx(sl->type) : nullptr;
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
                    session.edit([&](ohm::Project& pr) { if (auto* x = slotIn(pr)) setParam(*x, id, value); });
                };
                addAndMakeVisible(*box);
                combos.push_back({p.id, std::move(box)});
            } else {
                auto knob = std::make_unique<Knob>(session, p);
                knob->setRange(p.min, p.max, 0.0);
                if (p.isLog()) knob->setSkewFactorFromMidPoint(std::sqrt(static_cast<double>(p.min) * p.max));
                knob->setTextBoxStyle(juce::Slider::TextBoxBelow, true, kKnob, 16);
                knob->setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
                knob->setColour(juce::Slider::rotarySliderFillColourId, fxCategoryColour(info->category));
                const auto param = p;
                knob->textFromValueFunction = [param](double value) { return formatValue(param, value); };
                knob->setValue(p.def, juce::dontSendNotification);
                knob->updateText(); // the box was made before the formatter
                knob->setDoubleClickReturnValue(true, p.def);
                knob->setTooltip(theme::utf8(p.name) + " (double-click = default, right-click = modulate or MIDI learn)");
                knob->setWantsKeyboardFocus(false);
                const std::string id = p.id;
                auto* raw = knob.get();
                knob->onDragStart = [this] { session.beginGesture(); };
                knob->onValueChange = [this, id, raw] {
                    const double value = raw->getValue();
                    session.edit([&](ohm::Project& pr) { if (auto* x = slotIn(pr)) setParam(*x, id, value); }, false);
                };
                knob->onRightClick = [this, id] { knobMenu(id); };
                addAndMakeVisible(*knob);
                knobs.push_back({p.id, theme::utf8(p.name), std::move(knob)});
            }
        }
        if (info->id == "ampcapture") {
            irButton = std::make_unique<juce::TextButton>("Choose Capture...");
            irButton->setTooltip("Which amp capture this runs. Make one with Capture an Amp (it is saved inside the song).");
            irButton->setWantsKeyboardFocus(false);
            irButton->onClick = [this] { view.chooseCapture(index, irButton->getScreenBounds()); };
            addAndMakeVisible(*irButton);
        }
        if (info->id == "ircab" || info->id == "convreverb") {
            irButton = std::make_unique<juce::TextButton>("Load IR File...");
            irButton->setTooltip("Use your own impulse response (WAV, AIFF or FLAC, up to 10 s). It is saved inside the song.");
            irButton->setWantsKeyboardFocus(false);
            irButton->onClick = [this] { view.chooseImpulse(index); };
            addAndMakeVisible(*irButton);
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
        if (irButton && info->id == "ampcapture")
            irButton->setButtonText(sl->file.empty() ? juce::String("Choose Capture...")
                                                     : "Capture: " + theme::utf8(sl->file) + (ohm::findCapture(sl->file) ? "" : " (missing)"));
        else if (irButton)
            irButton->setButtonText(sl->file.empty() ? juce::String("Load IR File...")
                                                     : "IR: " + juce::File(theme::utf8(sl->file)).getFileNameWithoutExtension());
        for (auto& k : knobs) {
            if (!k.knob->isMouseButtonDown()) k.knob->setValue(ohm::fxParam(*sl, k.id), juce::dontSendNotification);
            k.knob->rings.clear();
            for (const auto& m : sl->mods) {
                if (m.param != k.id) continue;
                const int mi = modulatorIndex(session.project, m.source);
                if (mi < 0) continue;
                k.knob->rings.push_back({mi, m.amount, session.project.modulators[static_cast<size_t>(mi)].kind == ohm::Modulator::Kind::Lfo});
            }
            const Session::KnobRef ref{view.target(), index, k.id};
            k.knob->cc = session.midiCcFor(ref);
            k.knob->learning = session.isLearning(ref);
            k.knob->repaint();
        }
        repaint();
    }

    void repaintRings()
    {
        for (auto& k : knobs) if (k.knob->hasRings() || k.knob->learning) k.knob->repaint();
    }

    void paint(juce::Graphics& g) override
    {
        if (!info) return;
        const auto colour = fxCategoryColour(info->category);
        auto body = getLocalBounds().reduced(4).toFloat();
        g.setGradientFill(juce::ColourGradient(colour.withMultipliedBrightness(0.42f).withMultipliedSaturation(0.8f), 0, body.getY(),
                                               colour.withMultipliedBrightness(0.22f), 0, body.getBottom(), false));
        g.fillRoundedRectangle(body, 9);
        g.setColour(colour.withAlpha(on ? 0.9f : 0.35f));
        g.drawRoundedRectangle(body.reduced(0.5f), 9, 1.2f);
        g.setColour(juce::Colours::black.withAlpha(0.35f)); // screws
        for (auto pt : {body.getTopLeft() + juce::Point<float>(9, 9), body.getTopRight() + juce::Point<float>(-9, 9),
                        body.getBottomLeft() + juce::Point<float>(9, -9), body.getBottomRight() + juce::Point<float>(-9, -9)})
            g.fillEllipse(pt.x - 3, pt.y - 3, 6, 6);
        g.setColour(on ? theme::ink : theme::mute);
        g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawFittedText(theme::utf8(info->name), 18, 8, getWidth() - 50, 22, juce::Justification::centredLeft, 1);
        const auto led = juce::Rectangle<float>(static_cast<float>(getWidth()) - 30, 13, 11, 11);
        if (on) {
            g.setColour(theme::red.withAlpha(0.35f));
            g.fillEllipse(led.expanded(4));
        }
        g.setColour(on ? theme::red : juce::Colour(0xff4a2224));
        g.fillEllipse(led);
        g.setColour(theme::ink.withAlpha(on ? 0.85f : 0.45f));
        g.setFont(juce::FontOptions(11.0f));
        for (auto& k : knobs) {
            const auto b = k.knob->getBounds();
            g.drawText(k.name, b.getX() - 4, b.getY() - 15, b.getWidth() + 8, 14, juce::Justification::centred);
        }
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
        if (irButton) { irButton->setBounds(r.removeFromTop(kCombo - 4)); r.removeFromTop(4); }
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
        if (footswitch().expanded(6).contains(e.getPosition()))
            session.edit([&](ohm::Project& pr) { if (auto* x = slotIn(pr)) x->on = !x->on; });
    }

    void showMenu()
    {
        const auto* chain = Session::effectsOf(session.project, view.target());
        const int count = chain ? static_cast<int>(chain->size()) : 0;
        juce::PopupMenu m;
        m.addSectionHeader(info ? theme::utf8(info->name) : juce::String("Effect"));
        m.addItem(1, on ? "Bypass" : "Turn On");
        m.addItem(2, "Move Left", index > 0);
        m.addItem(3, "Move Right", index + 1 < count);
        m.addItem(4, "Reset to Default");
        const bool capture = info && info->id == "ampcapture";
        if (irButton) m.addItem(6, capture ? "Choose Capture..." : "Load IR File...");
        m.addSeparator();
        m.addItem(5, "Remove");
        const std::string target = view.target();
        Session* s = &session;
        const int i = index;
        EffectsView* v = &view;
        const auto area = getScreenBounds();
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [s, v, target, i, capture, area](int r) {
            if (r == 0) return;
            if (r == 6) { if (capture) v->chooseCapture(i, area); else v->chooseImpulse(i); return; }
            s->edit([&](ohm::Project& pr) {
                auto* fx = Session::effectsOf(pr, target);
                if (!fx || i >= static_cast<int>(fx->size())) return;
                const auto at = static_cast<size_t>(i);
                if (r == 1) (*fx)[at].on = !(*fx)[at].on;
                if (r == 2 && i > 0) std::swap((*fx)[at], (*fx)[at - 1]);
                if (r == 3 && at + 1 < fx->size()) std::swap((*fx)[at], (*fx)[at + 1]);
                if (r == 4) { const bool wasOn = (*fx)[at].on; (*fx)[at] = ohm::makeFxSlot((*fx)[at].type); (*fx)[at].on = wasOn; }
                if (r == 5) fx->erase(fx->begin() + i);
            });
        });
    }

    // Right-click on a knob: modulation and MIDI learn.
    void knobMenu(const std::string& param)
    {
        const ohm::FxSlot* sl = slotIn(session.project);
        if (!sl) return;
        const auto& mods = session.project.modulators;
        juce::PopupMenu menu, with, amount;
        bool routed = false;
        for (size_t i = 0; i < mods.size(); ++i) {
            const bool ticked = std::any_of(sl->mods.begin(), sl->mods.end(), [&](const ohm::FxMod& m) { return m.param == param && m.source == mods[i].id; });
            routed = routed || ticked;
            with.addItem(100 + static_cast<int>(i), theme::utf8(mods[i].name), true, ticked);
        }
        if (!mods.empty()) with.addSeparator();
        const bool full = mods.size() >= static_cast<size_t>(ohm::kMaxModulators);
        with.addItem(90, "New LFO", !full);
        with.addItem(91, "New Follower (sidechain)", !full);
        menu.addSubMenu("Modulate with", with);
        static const int kAmounts[] = {-100, -50, -25, -10, 10, 25, 50, 100};
        for (int a : kAmounts) amount.addItem(1000 + a, (a > 0 ? "+" : "") + juce::String(a) + "%");
        menu.addSubMenu("Modulation Amount", amount, routed);
        menu.addItem(80, "Remove Modulation", routed);
        menu.addSeparator();
        const Session::KnobRef ref{view.target(), index, param};
        const int cc = session.midiCcFor(ref);
        menu.addItem(70, session.isLearning(ref) ? "Cancel MIDI Learn" : "MIDI Learn (move a controller)");
        if (cc >= 0) menu.addItem(71, "Forget MIDI CC " + juce::String(cc));

        Session* s = &session;
        const std::string target = view.target();
        const int i = index;
        menu.showMenuAsync(juce::PopupMenu::Options(), [s, target, i, param, ref](int r) {
            if (r == 0) return;
            if (r == 70) { if (s->isLearning(ref)) s->cancelMidiLearn(); else s->beginMidiLearn(ref); return; }
            if (r == 71) { s->forgetMidi(ref); return; }
            std::string source;
            if (r == 90 || r == 91) {
                source = s->addModulator(r == 90 ? ohm::Modulator::Kind::Lfo : ohm::Modulator::Kind::Follower);
                if (source.empty()) return;
            } else if (r >= 100 && r < 100 + ohm::kMaxModulators) {
                const size_t mi = static_cast<size_t>(r - 100);
                if (mi < s->project.modulators.size()) source = s->project.modulators[mi].id;
            }
            s->edit([&](ohm::Project& pr) {
                auto* fx = Session::effectsOf(pr, target);
                if (!fx || i >= static_cast<int>(fx->size())) return;
                auto& m = (*fx)[static_cast<size_t>(i)].mods;
                if (r == 80) { m.erase(std::remove_if(m.begin(), m.end(), [&](const ohm::FxMod& x) { return x.param == param; }), m.end()); return; }
                if (r >= 900 && r <= 1100) { for (auto& x : m) if (x.param == param) x.amount = (r - 1000) / 100.0; return; }
                if (source.empty()) return;
                const auto it = std::find_if(m.begin(), m.end(), [&](const ohm::FxMod& x) { return x.param == param && x.source == source; });
                if (it != m.end()) { m.erase(it); return; } // ticked: take it off
                if (m.size() >= static_cast<size_t>(ohm::kMaxFxMods)) return;
                const ohm::Modulator* mod = pr.findModulator(source);
                const double amt = mod && mod->kind == ohm::Modulator::Kind::Follower ? -0.5 : 0.25; // followers duck by default
                m.push_back({param, source, amt});
            });
        });
    }

private:
    ohm::FxSlot* slotIn(ohm::Project& p) const
    {
        auto* chain = Session::effectsOf(p, view.target());
        return chain && index < static_cast<int>(chain->size()) ? &(*chain)[static_cast<size_t>(index)] : nullptr;
    }

    struct KnobItem { std::string id; juce::String name; std::unique_ptr<Knob> knob; };
    struct Combo { std::string id; std::unique_ptr<juce::ComboBox> box; };
    Session& session;
    EffectsView& view;
    int index;
    const ohm::FxInfo* info = nullptr;
    bool on = true;
    std::vector<KnobItem> knobs;
    std::vector<Combo> combos;
    std::unique_ptr<juce::TextButton> irButton;
};

// ------------------------------------------------------------------ a modulator

class EffectsView::ModCard final : public juce::Component {
public:
    ModCard(Session& s, int idx) : session(s), index(idx)
    {
        const ohm::Modulator& m = mod();
        id = m.id;
        lfo = m.kind == ohm::Modulator::Kind::Lfo;
        removeButton.setTooltip("Remove this modulator");
        removeButton.onClick = [this] { session.removeModulator(id); };
        addAndMakeVisible(removeButton);
        auto styleSlider = [&](juce::Slider& sl, double lo, double hi, double mid, const juce::String& suffix, int decimals, auto setter) {
            sl.setSliderStyle(juce::Slider::LinearHorizontal);
            sl.setRange(lo, hi, 0.0);
            sl.setSkewFactorFromMidPoint(mid);
            sl.setTextBoxStyle(juce::Slider::TextBoxRight, true, 62, 18);
            sl.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            sl.setTextValueSuffix(suffix);
            sl.setNumDecimalPlacesToDisplay(decimals);
            sl.setWantsKeyboardFocus(false);
            sl.onDragStart = [this] { session.beginGesture(); };
            sl.onValueChange = [this, &sl, setter] {
                const double v = sl.getValue();
                const std::string mid2 = id;
                session.edit([&](ohm::Project& p) { for (auto& x : p.modulators) if (x.id == mid2) setter(x, v); }, false);
            };
            addAndMakeVisible(sl);
        };
        if (lfo) {
            for (size_t i = 0; i < ohm::lfoShapeNames().size(); ++i) shape.addItem(theme::utf8(ohm::lfoShapeNames()[i]), static_cast<int>(i) + 1);
            for (size_t i = 0; i < ohm::lfoSyncNames().size(); ++i) sync.addItem(theme::utf8(ohm::lfoSyncNames()[i]), static_cast<int>(i) + 1);
            shape.onChange = [this] { const int v = shape.getSelectedId() - 1; edit([v](ohm::Modulator& x) { x.shape = v; }); };
            sync.onChange = [this] { const int v = sync.getSelectedId() - 1; edit([v](ohm::Modulator& x) { x.sync = v; }); };
            for (auto* c : {&shape, &sync}) { c->setWantsKeyboardFocus(false); addAndMakeVisible(*c); }
            styleSlider(rate, 0.02, 20.0, 1.0, " Hz", 2, [](ohm::Modulator& x, double v) { x.rate = v; });
            rate.setTooltip("Speed when Sync is Free");
        } else {
            source.setWantsKeyboardFocus(false);
            source.setTooltip("The track this follower listens to (sidechain)");
            source.onChange = [this] {
                const int t = source.getSelectedId() - 1;
                if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return;
                const std::string tid = session.project.tracks[static_cast<size_t>(t)].id;
                edit([tid](ohm::Modulator& x) { x.source = tid; });
            };
            addAndMakeVisible(source);
            styleSlider(attack, 0.5, 200.0, 10.0, " ms", 1, [](ohm::Modulator& x, double v) { x.attack = v; });
            styleSlider(release, 10.0, 2000.0, 200.0, " ms", 0, [](ohm::Modulator& x, double v) { x.release = v; });
            styleSlider(floor, -80.0, -6.0, -40.0, " dB", 0, [](ohm::Modulator& x, double v) { x.floor = v; });
            attack.setTooltip("Attack");
            release.setTooltip("Release");
            floor.setTooltip("Range: levels below this read as zero");
        }
        refresh();
    }

    static int heightFor(bool isLfo) { return isLfo ? 92 : 136; }
    bool isLfo() const { return lfo; }

    void refresh()
    {
        if (index >= static_cast<int>(session.project.modulators.size())) return;
        const ohm::Modulator& m = mod();
        if (lfo) {
            shape.setSelectedId(m.shape + 1, juce::dontSendNotification);
            sync.setSelectedId(m.sync + 1, juce::dontSendNotification);
            if (!rate.isMouseButtonDown()) rate.setValue(m.rate, juce::dontSendNotification);
            rate.setEnabled(m.sync == 0);
        } else {
            source.clear(juce::dontSendNotification);
            for (size_t i = 0; i < session.project.tracks.size(); ++i)
                source.addItem(theme::utf8(session.project.tracks[i].name), static_cast<int>(i) + 1);
            source.setSelectedId(session.project.indexOf(m.source) + 1, juce::dontSendNotification);
            if (!attack.isMouseButtonDown()) attack.setValue(m.attack, juce::dontSendNotification);
            if (!release.isMouseButtonDown()) release.setValue(m.release, juce::dontSendNotification);
            if (!floor.isMouseButtonDown()) floor.setValue(m.floor, juce::dontSendNotification);
        }
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto colour = EffectsView::modulatorColour(index);
        auto body = getLocalBounds().reduced(3).toFloat();
        g.setColour(juce::Colour(0xff15171c));
        g.fillRoundedRectangle(body, 7);
        g.setColour(colour.withAlpha(0.7f));
        g.drawRoundedRectangle(body.reduced(0.5f), 7, 1.2f);
        // Glowing value lamp.
        const float v = session.engine.modulatorValue(index);
        const float level = lfo ? 0.5f + 0.5f * v : v;
        const auto lamp = juce::Rectangle<float>(12, 11, 12, 12);
        g.setColour(colour.withAlpha(0.15f + 0.45f * level));
        g.fillEllipse(lamp.expanded(4.0f * level));
        g.setColour(colour.withMultipliedBrightness(0.4f + 0.6f * level));
        g.fillEllipse(lamp);
        g.setColour(theme::ink);
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        if (index < static_cast<int>(session.project.modulators.size()))
            g.drawText(theme::utf8(mod().name), 30, 6, getWidth() - 70, 22, juce::Justification::centredLeft);
        // Level bar.
        const auto bar = juce::Rectangle<float>(30, 27, static_cast<float>(getWidth()) - 44, 3);
        g.setColour(theme::line);
        g.fillRect(bar);
        g.setColour(colour);
        if (lfo) {
            const float x = bar.getCentreX() + v * bar.getWidth() / 2;
            g.fillRect(juce::Rectangle<float>(std::min(x, bar.getCentreX()), bar.getY(), std::fabs(x - bar.getCentreX()), 3));
        } else g.fillRect(bar.withWidth(bar.getWidth() * level));
        if (!lfo) {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(11.0f));
            for (auto* sl : {&attack, &release, &floor})
                g.drawText(sl == &attack ? "Attack" : (sl == &release ? "Release" : "Range"), 10, sl->getY(), 52, sl->getHeight(), juce::Justification::centredLeft);
        } else {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(11.0f));
            g.drawText("Rate", 10, rate.getY(), 52, rate.getHeight(), juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(8, 6);
        removeButton.setBounds(r.getRight() - 22, r.getY() + 2, 22, 20);
        r.removeFromTop(30);
        if (lfo) {
            auto row = r.removeFromTop(24);
            shape.setBounds(row.removeFromLeft(row.getWidth() / 2 - 2));
            row.removeFromLeft(4);
            sync.setBounds(row);
            r.removeFromTop(4);
            rate.setBounds(r.removeFromTop(22).withTrimmedLeft(52));
        } else {
            source.setBounds(r.removeFromTop(24));
            r.removeFromTop(4);
            for (auto* sl : {&attack, &release, &floor}) sl->setBounds(r.removeFromTop(22).withTrimmedLeft(52));
        }
    }

private:
    const ohm::Modulator& mod() const { return session.project.modulators[static_cast<size_t>(index)]; }
    void edit(const std::function<void(ohm::Modulator&)>& f)
    {
        const std::string mid = id;
        session.edit([&](ohm::Project& p) { for (auto& x : p.modulators) if (x.id == mid) f(x); });
    }

    Session& session;
    int index;
    std::string id;
    bool lfo = true;
    juce::TextButton removeButton{juce::String::fromUTF8("\xc3\x97")};
    juce::ComboBox shape, sync, source;
    juce::Slider rate, attack, release, floor;
};

// ------------------------------------------------------------------ the view

EffectsView::EffectsView(Session& s) : session(s), rig(s, [this] { return target(); }), rack(s, [this] { return target(); }), tuner(s)
{
    title.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(title);
    loudness.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::bold));
    loudness.setColour(juce::Label::textColourId, theme::brass);
    loudness.setJustificationType(juce::Justification::centredRight);
    loudness.setText("-inf LUFS", juce::dontSendNotification);
    loudness.setTooltip("Loudness of the master: short-term (last 3 s) and momentary (400 ms). Streaming plays around -14 LUFS.");
    addChildComponent(loudness);

    for (auto* b : {&trackButton, &masterButton}) {
        b->setClickingTogglesState(false);
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(*b);
    }
    trackButton.setTooltip("Effects of the selected track");
    masterButton.setTooltip("Effects on the master: mixing and mastering");
    trackButton.onClick = [this] { showMaster(false); };
    masterButton.onClick = [this] { showMaster(true); };

    addButton.onClick = [this] { showAddMenu(); };
    presetButton.onClick = [this] { showPresetMenu(); };
    clearButton.onClick = [this] {
        const std::string t = target();
        const auto* chain = Session::effectsOf(session.project, t);
        if (chain && !chain->empty()) session.edit([&](ohm::Project& p) { if (auto* c = Session::effectsOf(p, t)) c->clear(); });
    };
    clearButton.setTooltip("Remove every effect from this chain");
    for (auto* b : {&addButton, &presetButton, &clearButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
    viewButton.setTooltip("Switch between the pedal panels, the rig (stompboxes, amp head and cabinet with cables) and the rack (19-inch studio units)");
    viewButton.onClick = [this] {
        if (rigMode) showRack(true);
        else if (rackMode) showRack(false);
        else showRig(true);
    };
    tunerButton.setTooltip("Tuner on the audio input: nearest note and the nearest step of the song's scale");
    tunerButton.onClick = [this] { showTuner(!tuner.isActive()); };
    for (auto* b : {&viewButton, &tunerButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
    addChildComponent(rig);
    addChildComponent(rack);
    rack.onCaptureMenu = [this](int slot, juce::Rectangle<int> area) { chooseCapture(slot, area); };
    addChildComponent(tuner);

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

    modTitle.setText("Modulators", juce::dontSendNotification);
    modTitle.setFont(juce::FontOptions(13.0f, juce::Font::bold));
    modTitle.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(modTitle);
    addLfoButton.setTooltip("An LFO: moves any knob in a cycle (free or in time with the song)");
    addFollowerButton.setTooltip("An envelope follower: moves knobs with the level of a track (sidechain ducking)");
    addLfoButton.onClick = [this] { session.addModulator(ohm::Modulator::Kind::Lfo); };
    addFollowerButton.onClick = [this] { session.addModulator(ohm::Modulator::Kind::Follower); };
    for (auto* b : {&addLfoButton, &addFollowerButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
    modViewport.setViewedComponent(&modContent, false);
    modViewport.setScrollBarsShown(true, false);
    modViewport.setWantsKeyboardFocus(false);
    addAndMakeVisible(modViewport);

    session.addChangeListener(this);
    rebuild();
    rebuildModulators();
    startTimerHz(30);
}

EffectsView::~EffectsView() { session.removeChangeListener(this); }

std::string EffectsView::target() const
{
    if (master) return "master";
    const int t = session.selected;
    return t >= 0 && t < static_cast<int>(session.project.tracks.size()) ? session.project.tracks[static_cast<size_t>(t)].id : std::string();
}

void EffectsView::showRig(bool on)
{
    rigMode = on;
    if (on) rackMode = false;
    viewButton.setButtonText(rigMode ? "Rack View" : (rackMode ? "Pedal View" : "Rig View"));
    viewport.setVisible(!rigMode && !rackMode);
    rig.setVisible(rigMode);
    rack.setVisible(rackMode);
    resized();
    repaint();
}

void EffectsView::showRack(bool on)
{
    rackMode = on;
    showRig(false);
}

void EffectsView::setCapture(int slot, const std::string& name)
{
    const std::string t = target();
    session.edit([&](ohm::Project& p) {
        auto* fx = Session::effectsOf(p, t);
        if (fx && slot >= 0 && slot < static_cast<int>(fx->size()) && (*fx)[static_cast<size_t>(slot)].type == "ampcapture")
            (*fx)[static_cast<size_t>(slot)].file = name;
    });
}

void EffectsView::chooseCapture(int slot, juce::Rectangle<int> area)
{
    const auto* chain = Session::effectsOf(session.project, target());
    if (!chain || slot < 0 || slot >= static_cast<int>(chain->size())) return;
    const std::string current = (*chain)[static_cast<size_t>(slot)].file;
    const auto names = session.captureNames();
    juce::PopupMenu m;
    m.addSectionHeader("Captures in this song");
    if (names.empty()) m.addItem(-1, "(none yet)", false);
    for (size_t i = 0; i < names.size(); ++i) m.addItem(static_cast<int>(i) + 1, theme::utf8(names[i]), true, names[i] == current);
    m.addSeparator();
    m.addItem(10000, "Capture an Amp...");
    juce::Component::SafePointer<EffectsView> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(area), [self, slot, names](int r) {
        if (!self || r == 0) return;
        if (r == 10000) { capturedialog::open(self->session); return; }
        if (r > 0 && r <= static_cast<int>(names.size())) self->setCapture(slot, names[static_cast<size_t>(r - 1)]);
    });
}

void EffectsView::showTuner(bool on)
{
    tuner.setActive(on);
    tuner.setVisible(on);
    tunerButton.setToggleState(on, juce::dontSendNotification);
    resized();
}

void EffectsView::chooseImpulse(int slot)
{
    const std::string t = target();
    chooser = std::make_unique<juce::FileChooser>("Load an impulse response", juce::File(), platform::patterns("*.wav;*.aif;*.aiff;*.flac"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, t, slot](const juce::FileChooser& fc) {
        const juce::File f = platform::pickedFile(fc);
        if (f == juce::File()) return;
        juce::String error;
        if (!session.importImpulse(f, t, slot, error))
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Impulse response", error);
    });
}

void EffectsView::showMaster(bool m)
{
    if (master == m) return;
    master = m;
    rebuild();
}

std::string EffectsView::layoutSignature() const
{
    const std::string t = target();
    const auto* chain = Session::effectsOf(session.project, t);
    if (!chain) return "-";
    std::string sig = t + ":";
    for (const auto& s : *chain) sig += s.type + ",";
    return sig;
}

std::string EffectsView::modulatorSignature() const
{
    std::string sig;
    for (const auto& m : session.project.modulators) sig += m.id + (m.kind == ohm::Modulator::Kind::Lfo ? "l," : "f,");
    return sig;
}

void EffectsView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (layoutSignature() != shownLayout) rebuild();
    else refresh();
    if (modulatorSignature() != shownMods) rebuildModulators();
    else for (auto& c : modCards) c->refresh();
    if (rig.isVisible()) rig.repaint();
    if (rack.isVisible()) rack.repaint();
}

void EffectsView::timerCallback()
{
    if (!isShowing()) return;
    if (master) {
        auto fmt = [](float v) { return v < -99.0f ? juce::String("  -inf") : juce::String(v, 1).paddedLeft(' ', 6); };
        loudness.setText(fmt(session.engine.masterLoudness()).trim() + " LUFS  (M " + fmt(session.engine.masterMomentary()).trim() + ")",
                         juce::dontSendNotification);
    }
    for (auto& c : modCards) c->repaint();
    for (auto& p : pedals) p->repaintRings();
}

void EffectsView::rebuild()
{
    pedals.clear();
    shownLayout = layoutSignature();
    if (const auto* chain = Session::effectsOf(session.project, target()))
        for (size_t i = 0; i < chain->size(); ++i) {
            if (!ohm::findFx((*chain)[i].type)) continue; // an effect from a newer version: kept, not shown
            pedals.push_back(std::make_unique<Pedal>(session, *this, static_cast<int>(i)));
            content.addAndMakeVisible(*pedals.back());
        }
    refresh();
    resized();
}

void EffectsView::rebuildModulators()
{
    modCards.clear();
    shownMods = modulatorSignature();
    for (size_t i = 0; i < session.project.modulators.size(); ++i) {
        modCards.push_back(std::make_unique<ModCard>(session, static_cast<int>(i)));
        modContent.addAndMakeVisible(*modCards.back());
    }
    const bool full = session.project.modulators.size() >= static_cast<size_t>(ohm::kMaxModulators);
    addLfoButton.setEnabled(!full);
    addFollowerButton.setEnabled(!full);
    resized();
    for (auto& p : pedals) p->refresh();
}

void EffectsView::refresh()
{
    trackButton.setToggleState(!master, juce::dontSendNotification);
    masterButton.setToggleState(master, juce::dontSendNotification);
    const auto* chain = Session::effectsOf(session.project, target());
    const int n = chain ? static_cast<int>(chain->size()) : 0;
    const juce::String count = juce::String(n) + " effect" + (n == 1 ? "" : "s");
    const ohm::Track* t = session.selectedTrack();
    if (master) title.setText("Master" + theme::dot + count, juce::dontSendNotification);
    else title.setText(t ? theme::utf8(t->name) + theme::dot + count : juce::String("No track"), juce::dontSendNotification);
    if (t && !sendKnob.isMouseButtonDown()) sendKnob.setValue(t->reverbSend, juce::dontSendNotification);
    sendKnob.setVisible(!master);
    sendLabel.setVisible(!master);
    loudness.setVisible(master);
    for (auto* c : {static_cast<juce::Component*>(&addButton), static_cast<juce::Component*>(&presetButton),
                    static_cast<juce::Component*>(&clearButton), static_cast<juce::Component*>(&sendKnob)})
        c->setEnabled(chain != nullptr);
    for (auto& p : pedals) p->refresh();
    repaint();
}

void EffectsView::resized()
{
    auto r = getLocalBounds().reduced(8, 6);
    if (r.getWidth() > 700) {
        auto col = r.removeFromRight(kModColumn);
        r.removeFromRight(8);
        auto head = col.removeFromTop(28);
        addFollowerButton.setBounds(head.removeFromRight(84));
        head.removeFromRight(4);
        addLfoButton.setBounds(head.removeFromRight(54));
        modTitle.setBounds(head);
        col.removeFromTop(6);
        modViewport.setBounds(col);
        int y = 0;
        const int w = modViewport.getMaximumVisibleWidth();
        for (auto& c : modCards) {
            const int h = ModCard::heightFor(c->isLfo());
            c->setBounds(0, y, w, h);
            y += h + 2;
        }
        modContent.setSize(w, std::max(y, 1));
        for (auto* c : {static_cast<juce::Component*>(&modTitle), static_cast<juce::Component*>(&addLfoButton),
                        static_cast<juce::Component*>(&addFollowerButton), static_cast<juce::Component*>(&modViewport)})
            c->setVisible(true);
    } else {
        for (auto* c : {static_cast<juce::Component*>(&modTitle), static_cast<juce::Component*>(&addLfoButton),
                        static_cast<juce::Component*>(&addFollowerButton), static_cast<juce::Component*>(&modViewport)})
            c->setVisible(false);
    }

    auto bar = r.removeFromTop(28);
    trackButton.setBounds(bar.removeFromLeft(58));
    masterButton.setBounds(bar.removeFromLeft(64));
    bar.removeFromLeft(10);
    addButton.setBounds(bar.removeFromLeft(110));
    bar.removeFromLeft(6);
    presetButton.setBounds(bar.removeFromLeft(80));
    bar.removeFromLeft(6);
    clearButton.setBounds(bar.removeFromLeft(60));
    bar.removeFromLeft(10);
    viewButton.setBounds(bar.removeFromLeft(86));
    bar.removeFromLeft(6);
    tunerButton.setBounds(bar.removeFromLeft(58));
    bar.removeFromLeft(14);
    if (master) loudness.setBounds(bar.removeFromRight(std::min(380, bar.getWidth() / 2 + 60)));
    else {
        sendKnob.setBounds(bar.removeFromRight(150));
        sendLabel.setBounds(bar.removeFromRight(84));
    }
    title.setBounds(bar);
    r.removeFromTop(6);
    if (tuner.isVisible()) { tuner.setBounds(r.removeFromTop(64)); r.removeFromTop(6); }
    viewport.setBounds(r);
    rig.setBounds(r);
    rack.setBounds(r);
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
    if (modViewport.isVisible()) {
        g.setColour(theme::line);
        g.drawVerticalLine(modViewport.getX() - 5, 6.0f, static_cast<float>(getHeight() - 6));
        if (modCards.empty()) {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(12.0f));
            g.drawFittedText("LFOs and followers move any knob.\nAdd one here, or right-click a knob > Modulate with.",
                             modViewport.getBounds().reduced(6), juce::Justification::centredTop, 4);
        }
    }
    if (rigMode || rackMode || !pedals.empty() || !Session::effectsOf(session.project, target())) return;
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(14.0f));
    g.drawFittedText(master ? "No effects on the master yet.\nTry Presets > Master Polish, or add a Limiter."
                            : "No effects on this track yet.\nAdd one with + Add Effect, or load a whole chain from Presets.",
                     viewport.getBounds(), juce::Justification::centred, 3);
}

void EffectsView::addEffect(const std::string& id)
{
    const std::string t = target();
    const auto* chain = Session::effectsOf(session.project, t);
    if (!chain || !ohm::findFx(id) || chain->size() >= 16) return;
    session.edit([&](ohm::Project& p) { if (auto* c = Session::effectsOf(p, t)) c->push_back(ohm::makeFxSlot(id)); });
    viewport.setViewPosition(content.getWidth(), 0); // show the new pedal
}

void EffectsView::loadPreset(int index)
{
    const auto& presets = ohm::fxPresets();
    const std::string t = target();
    if (index < 0 || index >= static_cast<int>(presets.size()) || !Session::effectsOf(session.project, t)) return;
    session.edit([&](ohm::Project& p) { if (auto* c = Session::effectsOf(p, t)) *c = presets[static_cast<size_t>(index)].chain; });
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
    menu.addSeparator();
    menu.addItem(100000, "Capture an Amp...   teach Amp Capture your own amp");
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addButton), [this](int r) {
        if (r == 100000) { capturedialog::open(session); return; }
        if (r > 0) addEffect(ohm::fxCatalog()[static_cast<size_t>(r - 1)].id);
    });
}

void EffectsView::showPresetMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader(master ? "Replaces the master's effects" : "Replaces this track's effects");
    const auto& presets = ohm::fxPresets();
    // The group that fits the target first.
    const std::vector<std::string> order = master ? std::vector<std::string>{"Master", "Mix", "Guitar"} : std::vector<std::string>{"Guitar", "Mix", "Master"};
    for (const auto& group : order) {
        juce::PopupMenu sub;
        for (size_t i = 0; i < presets.size(); ++i)
            if (presets[i].group == group) sub.addItem(static_cast<int>(i) + 1, theme::utf8(presets[i].name + "   " + presets[i].description));
        menu.addSubMenu(theme::utf8(group == "Guitar" ? "Guitar and Amp" : (group == "Mix" ? "Mixing" : "Mastering")), sub);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton), [this](int r) {
        if (r > 0) loadPreset(r - 1);
    });
}
