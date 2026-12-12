#include "RackView.h"

#include "EffectsView.h"

#include <cmath>

namespace {
constexpr float kPi = 3.14159265f;

ohm::FxSlot* slotOf(ohm::Project& p, const std::string& target, int slot)
{
    auto* chain = Session::effectsOf(p, target);
    return chain && slot >= 0 && slot < static_cast<int>(chain->size()) ? &(*chain)[static_cast<size_t>(slot)] : nullptr;
}

double toTravel(const ohm::FxParamInfo& p, double v)
{
    if (p.max <= p.min) return 0;
    if (p.isLog()) return std::log(std::max(v, static_cast<double>(p.min)) / p.min) / std::log(static_cast<double>(p.max) / p.min);
    return (v - p.min) / (p.max - p.min);
}
double fromTravel(const ohm::FxParamInfo& p, double t)
{
    t = std::clamp(t, 0.0, 1.0);
    if (p.isLog()) return p.min * std::pow(static_cast<double>(p.max) / p.min, t);
    return p.min + t * (p.max - p.min);
}

juce::String valueText(const ohm::FxParamInfo& p, double v)
{
    const juce::String unit = theme::utf8(p.unit);
    if (unit == "%" || (p.min == 0 && p.max == 1 && unit.isEmpty())) return juce::String(juce::roundToInt(v * 100)) + "%";
    if (std::fabs(v) >= 1000) return juce::String(v / 1000.0, 1) + "k" + unit;
    return juce::String(v, std::fabs(v) < 10 ? 1 : 0) + unit;
}

// Brushed metal for a front panel.
void panel(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour tint)
{
    g.setGradientFill(juce::ColourGradient(tint.brighter(0.25f), r.getX(), r.getY(), tint.darker(0.35f), r.getX(), r.getBottom(), false));
    g.fillRect(r);
    for (float y = r.getY() + 1; y < r.getBottom(); y += 2) {
        g.setColour(juce::Colours::white.withAlpha(std::fmod(y * 7.31f, 3.0f) < 1.5f ? 0.025f : 0.0f));
        g.drawHorizontalLine(static_cast<int>(y), r.getX(), r.getRight());
    }
    g.setColour(juce::Colours::black.withAlpha(0.7f));
    g.drawRect(r, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawHorizontalLine(static_cast<int>(r.getY()) + 1, r.getX() + 1, r.getRight() - 1);
}

void screw(juce::Graphics& g, juce::Point<float> c)
{
    g.setColour(juce::Colour(0xff0b0b0c));
    g.fillRoundedRectangle(juce::Rectangle<float>(13, 7).withCentre(c), 3.5f); // the rail's slot
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffc9c9cc), c.x - 4, c.y - 4, juce::Colour(0xff5d5e63), c.x + 4, c.y + 4, false));
    g.fillEllipse(juce::Rectangle<float>(8, 8).withCentre(c));
    g.setColour(juce::Colour(0xff2a2a2d));
    g.drawLine(c.x - 2.5f, c.y + 2.5f, c.x + 2.5f, c.y - 2.5f, 1.2f);
}

bool hasCaptureSlot(const ohm::FxInfo& info) { return info.id == "ampcapture"; }
} // namespace

RackView::RackView(Session& s, std::function<std::string()> t) : session(s), target(std::move(t))
{
    setRepaintsOnMouseActivity(false);
}

void RackView::layoutNow()
{
    juce::Image img(juce::Image::ARGB, std::max(1, getWidth()), std::max(1, getHeight()), true);
    juce::Graphics g(img);
    paint(g);
}

void RackView::paint(juce::Graphics& g)
{
    hots.clear();
    units = knobs = 0;
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff17181c), 0, 0, juce::Colour(0xff0c0c0f), 0, bounds.getBottom(), false));
    g.fillAll();
    const auto* chain = Session::effectsOf(session.project, target());
    if (!chain || chain->empty()) {
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText("The rack is empty.\nAdd units with + Add Effect, or load a chain from Presets.", getLocalBounds(), juce::Justification::centred, 3);
        return;
    }
    // The rack: two rails with holes, the units screwed between them.
    auto rack = bounds.reduced(12, 8);
    rack = rack.withSizeKeepingCentre(std::min(rack.getWidth(), 1100.0f), rack.getHeight());
    const int n = static_cast<int>(chain->size());
    const float unitH = std::clamp((rack.getHeight() - 4.0f * static_cast<float>(n - 1)) / static_cast<float>(n), 46.0f, 96.0f);
    const float railW = 22;
    for (const float x : {rack.getX(), rack.getRight() - railW}) {
        const juce::Rectangle<float> rail(x, rack.getY(), railW, rack.getHeight());
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3b3c42), rail.getX(), 0, juce::Colour(0xff1d1e22), rail.getRight(), 0, false));
        g.fillRect(rail);
        g.setColour(juce::Colour(0xff0a0a0b));
        for (float y = rail.getY() + 8; y < rail.getBottom() - 4; y += 15) g.fillRect(rail.getCentreX() - 3, y, 6.0f, 6.0f);
    }
    float y = rack.getY() + 2;
    for (int i = 0; i < n; ++i) {
        if (y + unitH > rack.getBottom() + 1) break;
        const juce::Rectangle<float> r(rack.getX() + 4, y, rack.getWidth() - 8, unitH);
        drawUnit(g, (*chain)[static_cast<size_t>(i)], i, r);
        y += unitH + 4;
    }
    if (y < rack.getBottom() - 30) { // a blank panel fills the rest
        const juce::Rectangle<float> blank(rack.getX() + 4, y, rack.getWidth() - 8, rack.getBottom() - y - 2);
        g.setColour(juce::Colour(0xff141518));
        g.fillRect(blank);
        g.setColour(juce::Colours::black);
        g.drawRect(blank);
    }
}

void RackView::drawUnit(juce::Graphics& g, const ohm::FxSlot& slot, int index, juce::Rectangle<float> r)
{
    const ohm::FxInfo* info = ohm::findFx(slot.type);
    if (!info) return;
    ++units;
    const juce::Colour accent = EffectsView::categoryColour(info->category);
    panel(g, r, juce::Colour(0xff2b2c31).interpolatedWith(accent, 0.08f));
    // Rack ears with screws.
    for (const float x : {r.getX() + 11, r.getRight() - 11}) {
        screw(g, {x, r.getY() + 12});
        if (r.getHeight() > 60) screw(g, {x, r.getBottom() - 12});
    }
    auto face = r.reduced(26, 6);
    // Power switch and lamp.
    auto power = face.removeFromLeft(34);
    const auto sw = juce::Rectangle<float>(16, 24).withCentre({power.getCentreX(), power.getCentreY() - 6});
    g.setColour(juce::Colour(0xff0d0d0f));
    g.fillRoundedRectangle(sw, 3);
    const auto rocker = slot.on ? sw.withTrimmedBottom(sw.getHeight() * 0.45f) : sw.withTrimmedTop(sw.getHeight() * 0.45f);
    g.setColour(juce::Colour(0xff4a4b50));
    g.fillRoundedRectangle(rocker.reduced(2), 2);
    const auto lamp = juce::Rectangle<float>(7, 7).withCentre({power.getCentreX(), sw.getBottom() + 9});
    g.setColour(slot.on ? accent.brighter(0.4f) : juce::Colour(0xff2a1a1a));
    g.fillEllipse(lamp);
    if (slot.on) { g.setColour(accent.withAlpha(0.25f)); g.fillEllipse(lamp.expanded(4)); }
    hots.push_back({Hot::Kind::Power, sw.expanded(4), index, {}});
    face.removeFromLeft(8);

    // The name plate.
    auto plate = face.removeFromLeft(std::min(170.0f, face.getWidth() * 0.22f));
    g.setColour(accent);
    g.fillRect(plate.getX(), plate.getY() + 4, 3.0f, plate.getHeight() - 8);
    g.setColour(juce::Colour(0xffeceae4).withAlpha(slot.on ? 1.0f : 0.5f));
    g.setFont(juce::FontOptions(std::min(16.0f, r.getHeight() * 0.24f), juce::Font::bold));
    g.drawFittedText(theme::utf8(info->name).toUpperCase(), plate.withTrimmedLeft(10).withTrimmedBottom(plate.getHeight() * 0.4f).toNearestInt(),
                     juce::Justification::bottomLeft, 1, 0.7f);
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(10.0f));
    g.drawFittedText(theme::utf8(info->category) + "  #" + juce::String(index + 1),
                     plate.withTrimmedLeft(10).withTrimmedTop(plate.getHeight() * 0.62f).toNearestInt(), juce::Justification::topLeft, 1);
    face.removeFromLeft(10);

    // Displays: the capture's name, then each switch.
    std::vector<const ohm::FxParamInfo*> choices, dials;
    for (const auto& p : info->params) (p.isChoice() ? choices : dials).push_back(&p);
    auto lcd = [&](juce::Rectangle<float> box, const juce::String& text, Hot::Kind kind, const std::string& param) {
        g.setColour(juce::Colour(0xff0a120d));
        g.fillRoundedRectangle(box, 3);
        g.setColour(juce::Colours::black);
        g.drawRoundedRectangle(box, 3, 1.5f);
        g.setColour(juce::Colour(0xff8ff0b0).withAlpha(slot.on ? 0.95f : 0.4f));
        g.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), std::min(12.0f, box.getHeight() * 0.5f), juce::Font::plain));
        g.drawFittedText(text, box.reduced(5, 1).toNearestInt(), juce::Justification::centredLeft, 1, 0.6f);
        hots.push_back({kind, box, index, param});
    };
    const float lcdW = std::min(150.0f, face.getWidth() * 0.2f), lcdH = std::min(24.0f, face.getHeight() * 0.42f);
    if (hasCaptureSlot(*info)) {
        auto col = face.removeFromLeft(lcdW);
        juce::String name = slot.file.empty() ? juce::String("NO CAPTURE") : theme::utf8(slot.file);
        if (!slot.file.empty() && !ohm::findCapture(slot.file)) name << " (missing)";
        lcd(juce::Rectangle<float>(col.getWidth(), lcdH).withCentre(col.getCentre()), name, Hot::Kind::Capture, {});
        face.removeFromLeft(10);
    }
    for (const auto* p : choices) {
        if (face.getWidth() < lcdW + 60) break;
        auto col = face.removeFromLeft(lcdW * 0.8f);
        const int v = static_cast<int>(ohm::fxParam(slot, p->id));
        const juce::String text = v >= 0 && v < static_cast<int>(p->choices.size()) ? theme::utf8(p->choices[static_cast<size_t>(v)]) : juce::String(v);
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
        const auto box = juce::Rectangle<float>(col.getWidth(), lcdH).withCentre({col.getCentreX(), col.getCentreY() + 4});
        g.drawText(theme::utf8(p->name).toUpperCase(), box.translated(0, -lcdH * 0.5f - 7).withHeight(10).toNearestInt(), juce::Justification::centredLeft);
        lcd(box, text, Hot::Kind::Choice, p->id);
        face.removeFromLeft(8);
    }
    // Knobs, evenly spread over what is left.
    if (dials.empty()) return;
    const float knobW = std::clamp(face.getWidth() / static_cast<float>(dials.size()), 44.0f, 86.0f);
    const size_t fit = std::min(dials.size(), static_cast<size_t>(std::max(1.0f, face.getWidth() / knobW)));
    auto row = face.withSizeKeepingCentre(knobW * static_cast<float>(fit), face.getHeight());
    row.setX(face.getX());
    for (size_t i = 0; i < fit; ++i)
        drawKnob(g, row.removeFromLeft(knobW).reduced(4, 0), *dials[i], ohm::fxParam(slot, dials[i]->id), accent, index);
}

void RackView::drawKnob(juce::Graphics& g, juce::Rectangle<float> r, const ohm::FxParamInfo& p, double value, juce::Colour accent, int slot)
{
    ++knobs;
    const float labelH = 11, d = std::max(12.0f, std::min(r.getWidth() - 6, r.getHeight() - 2 * labelH - 2));
    const auto k = juce::Rectangle<float>(d, d).withCentre({r.getCentreX(), r.getY() + labelH + d / 2 + 1});
    const float t = static_cast<float>(toTravel(p, value));
    const float start = kPi * -0.75f, angle = start + kPi * 1.5f * t;
    // The value arc around the knob.
    juce::Path track, lit;
    track.addCentredArc(k.getCentreX(), k.getCentreY(), d * 0.5f + 3, d * 0.5f + 3, 0, start, kPi * 0.75f, true);
    lit.addCentredArc(k.getCentreX(), k.getCentreY(), d * 0.5f + 3, d * 0.5f + 3, 0, start, angle, true);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.strokePath(track, juce::PathStrokeType(2.0f));
    g.setColour(accent);
    g.strokePath(lit, juce::PathStrokeType(2.0f));
    // An aluminium cap.
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffd8d8dc), k.getX(), k.getY(), juce::Colour(0xff6b6c72), k.getRight(), k.getBottom(), false));
    g.fillEllipse(k);
    g.setColour(juce::Colour(0xff1b1b1e));
    g.drawEllipse(k, 1.0f);
    const juce::Point<float> dir(std::sin(angle), -std::cos(angle));
    g.drawLine(juce::Line<float>(k.getCentre() + dir * d * 0.12f, k.getCentre() + dir * d * 0.44f), 2.0f);
    g.setColour(juce::Colour(0xffd9d6cc));
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.drawFittedText(theme::utf8(p.name).toUpperCase(), juce::Rectangle<float>(r.getX() - 4, r.getY(), r.getWidth() + 8, labelH).toNearestInt(),
                     juce::Justification::centred, 1, 0.6f);
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(9.0f));
    g.drawFittedText(valueText(p, value), juce::Rectangle<float>(r.getX() - 4, k.getBottom() + 3, r.getWidth() + 8, labelH).toNearestInt(),
                     juce::Justification::centred, 1, 0.6f);
    hots.push_back({Hot::Kind::Knob, k.expanded(4), slot, p.id});
}

const RackView::Hot* RackView::hit(juce::Point<float> pt) const
{
    for (auto it = hots.rbegin(); it != hots.rend(); ++it) if (it->area.contains(pt)) return &*it;
    return nullptr;
}

void RackView::setParam(int slot, const std::string& param, double value, bool undo)
{
    const std::string t = target();
    session.edit([&](ohm::Project& pr) {
        if (auto* s = slotOf(pr, t, slot)) {
            bool found = false;
            for (auto& [k, v] : s->params) if (k == param) { v = value; found = true; }
            if (!found) s->params.emplace_back(param, value);
        }
    }, undo);
}

void RackView::choiceMenu(int slot, const std::string& param, juce::Rectangle<float> near)
{
    const auto* x = slotOf(session.project, target(), slot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(param) : -1;
    if (pi < 0) return;
    const auto& choices = info->params[static_cast<size_t>(pi)].choices;
    const int current = static_cast<int>(ohm::fxParam(*x, param));
    juce::PopupMenu m;
    for (size_t i = 0; i < choices.size(); ++i) m.addItem(static_cast<int>(i) + 1, theme::utf8(choices[i]), true, static_cast<int>(i) == current);
    juce::Component::SafePointer<RackView> self(this);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(near.toNearestInt())), [self, slot, param](int r) {
        if (r > 0 && self) self->setParam(slot, param, r - 1, true);
    });
}

void RackView::mouseDown(const juce::MouseEvent& e)
{
    dragSlot = -1;
    const Hot* found = hit(e.position);
    if (!found) return;
    const Hot h = *found; // the list is rebuilt by the next paint
    const std::string t = target();
    switch (h.kind) {
        case Hot::Kind::Power:
            session.edit([&](ohm::Project& p) { if (auto* x = slotOf(p, t, h.slot)) x->on = !x->on; });
            break;
        case Hot::Kind::Choice:
            choiceMenu(h.slot, h.param, h.area);
            break;
        case Hot::Kind::Capture:
            if (onCaptureMenu) onCaptureMenu(h.slot, localAreaToGlobal(h.area.toNearestInt()));
            break;
        case Hot::Kind::Knob:
            if (const auto* x = slotOf(session.project, t, h.slot)) {
                dragSlot = h.slot;
                dragParam = h.param;
                dragStart = ohm::fxParam(*x, h.param);
                session.beginGesture();
            }
            break;
    }
}

bool RackView::dragKnob(int slot, const std::string& param, float pixels)
{
    const auto* x = slotOf(session.project, target(), slot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(param) : -1;
    if (pi < 0) return false;
    const auto& p = info->params[static_cast<size_t>(pi)];
    setParam(slot, param, fromTravel(p, toTravel(p, ohm::fxParam(*x, param)) + pixels / 180.0), true);
    return true;
}

void RackView::mouseDrag(const juce::MouseEvent& e)
{
    if (dragSlot < 0) return;
    const auto* x = slotOf(session.project, target(), dragSlot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(dragParam) : -1;
    if (pi < 0) return;
    const auto& p = info->params[static_cast<size_t>(pi)];
    const double fine = e.mods.isShiftDown() ? 0.2 : 1.0;
    setParam(dragSlot, dragParam, fromTravel(p, toTravel(p, dragStart) - fine * e.getDistanceFromDragStartY() / 180.0), false);
    repaint();
}

void RackView::mouseUp(const juce::MouseEvent&) { dragSlot = -1; }

void RackView::mouseDoubleClick(const juce::MouseEvent& e)
{
    const Hot* h = hit(e.position);
    if (!h || h->kind != Hot::Kind::Knob) return;
    const auto* x = slotOf(session.project, target(), h->slot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(h->param) : -1;
    if (pi >= 0) setParam(h->slot, h->param, info->params[static_cast<size_t>(pi)].def, true);
}
