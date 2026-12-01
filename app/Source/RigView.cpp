#include "RigView.h"

#include "EffectsView.h"
#include "Theme.h"

#include <cmath>
#include <random>

namespace {
constexpr float kPi = 3.14159265f;

ohm::FxSlot* slotOf(ohm::Project& p, const std::string& target, int slot)
{
    auto* chain = Session::effectsOf(p, target);
    return chain && slot >= 0 && slot < static_cast<int>(chain->size()) ? &(*chain)[static_cast<size_t>(slot)] : nullptr;
}

// 0..1 along a knob's travel (log for frequencies and times).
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

std::vector<const ohm::FxParamInfo*> knobParams(const ohm::FxInfo& info, size_t most)
{
    std::vector<const ohm::FxParamInfo*> v;
    for (const auto& p : info.params) if (!p.isChoice() && v.size() < most) v.push_back(&p);
    return v;
}

// Tolex: dark vinyl with a fine grain.
void tolex(juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff2a2826), r.getX(), r.getY(), juce::Colour(0xff121110), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, corner);
    std::mt19937 rng(static_cast<unsigned>(r.getWidth() * 7 + r.getHeight()));
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    const int dots = static_cast<int>(r.getWidth() * r.getHeight() / 40);
    for (int i = 0; i < dots; ++i) {
        g.setColour(juce::Colours::white.withAlpha(0.02f + 0.03f * u(rng)));
        g.fillRect(r.getX() + u(rng) * r.getWidth(), r.getY() + u(rng) * r.getHeight(), 1.0f, 1.0f);
    }
    g.setColour(juce::Colours::black);
    g.drawRoundedRectangle(r, corner, 2.0f);
}
} // namespace

RigView::RigView(Session& s, std::function<std::string()> t) : session(s), target(std::move(t))
{
    setRepaintsOnMouseActivity(false);
}

void RigView::layoutNow()
{
    juce::Image img(juce::Image::ARGB, std::max(1, getWidth()), std::max(1, getHeight()), true);
    juce::Graphics g(img);
    paint(g);
}

void RigView::paint(juce::Graphics& g)
{
    hots.clear();
    stomps = 0;
    ampSlot = cabSlot = -1;
    const auto bounds = getLocalBounds().toFloat();
    // The floor and the wall.
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff1c1d22), 0, 0, juce::Colour(0xff101014), 0, bounds.getBottom(), false));
    g.fillAll();
    const auto* chain = Session::effectsOf(session.project, target());
    if (!chain || chain->empty()) {
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(14.0f));
        g.drawFittedText("No effects here yet.\nAdd pedals with + Add Effect, or load a rig from Presets.", getLocalBounds(), juce::Justification::centred, 3);
        return;
    }
    // Which slot is the amp and which the cabinet; the rest are stompboxes.
    for (size_t i = 0; i < chain->size(); ++i) {
        const auto& type = (*chain)[i].type;
        if (type == "amp" && ampSlot < 0) ampSlot = static_cast<int>(i);
        else if ((type == "cabinet" || type == "ircab") && cabSlot < 0) cabSlot = static_cast<int>(i);
    }
    std::vector<int> pre, post;
    const int splitAt = ampSlot >= 0 ? std::max(ampSlot, cabSlot) : static_cast<int>(chain->size());
    for (size_t i = 0; i < chain->size(); ++i) {
        const int si = static_cast<int>(i);
        if (si == ampSlot || si == cabSlot || !ohm::findFx((*chain)[i].type)) continue;
        (si < splitAt ? pre : post).push_back(si);
    }
    stomps = static_cast<int>(pre.size() + post.size());

    // Layout: the amp stack on the right, the pedalboard along the bottom left.
    auto area = bounds.reduced(14, 10);
    const bool stack = ampSlot >= 0 || cabSlot >= 0;
    const float stackW = stack ? std::min(420.0f, area.getWidth() * 0.38f) : 0.0f;
    auto stackArea = area.removeFromRight(stackW);
    area.removeFromRight(stack ? 24.0f : 0.0f);
    const float boardH = std::min(220.0f, area.getHeight() * 0.72f);
    auto board = area.removeFromBottom(boardH);
    // The pedalboard: a rail frame.
    g.setColour(juce::Colour(0xff2b2d33));
    g.fillRoundedRectangle(board, 8);
    g.setColour(juce::Colour(0xff3a3d45));
    for (float y = board.getY() + 20; y < board.getBottom() - 6; y += 26) g.fillRect(board.getX() + 6, y, board.getWidth() - 12, 9.0f);
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.drawRoundedRectangle(board, 8, 2);

    // Stompboxes: pre-amp pedals, then (a gap) the effects loop.
    const int n = stomps;
    std::vector<juce::Rectangle<float>> boxes;
    if (n > 0) {
        const float gap = 12, loopGap = post.empty() || pre.empty() ? 0.0f : 26.0f;
        const float w = std::clamp((board.getWidth() - 40 - gap * static_cast<float>(n - 1) - loopGap) / static_cast<float>(n), 66.0f, 126.0f);
        const float h = std::min(board.getHeight() - 34, w * 2.0f);
        float x = board.getX() + 20;
        const float y = board.getBottom() - h - 14;
        for (int i = 0; i < n; ++i) {
            if (i == static_cast<int>(pre.size()) && i > 0) x += loopGap;
            boxes.push_back({x, y, w, h});
            x += w + gap;
        }
    }
    auto order = pre;
    order.insert(order.end(), post.begin(), post.end());

    // The amp head on its cabinet.
    juce::Rectangle<float> head, cab;
    if (stack) {
        const float headH = ampSlot >= 0 ? std::min(132.0f, stackArea.getHeight() * 0.36f) : 0.0f;
        auto s = stackArea;
        head = s.removeFromTop(headH);
        s.removeFromTop(ampSlot >= 0 ? 4.0f : 0.0f);
        cab = cabSlot >= 0 ? s.withSizeKeepingCentre(std::min(s.getWidth(), stackArea.getWidth() - 20), s.getHeight()) : juce::Rectangle<float>();
    }

    // Cables first, under the gear.
    const juce::Point<float> input{bounds.getX() + 22, board.getY() - 18};
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
    g.drawText("GUITAR IN", juce::Rectangle<float>(input.x - 14, input.y - 22, 80, 14), juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff9da0a8));
    g.fillEllipse(input.x - 5, input.y - 5, 10, 10);
    auto inJack = [&](size_t i) { return juce::Point<float>(boxes[i].getX() + 6, boxes[i].getY() + 24); };
    auto outJack = [&](size_t i) { return juce::Point<float>(boxes[i].getRight() - 6, boxes[i].getY() + 24); };
    bool live = true; // the signal stays lit until it reaches a bypassed pedal
    const juce::Colour cableColour = juce::Colour(0xff57c7ff);
    juce::Point<float> from = input;
    for (size_t i = 0; i < pre.size(); ++i) {
        drawCable(g, from, inJack(i), cableColour, live, 30);
        live = live && (*chain)[static_cast<size_t>(pre[i])].on;
        from = outJack(i);
    }
    const juce::Point<float> ampIn = head.isEmpty() ? juce::Point<float>() : juce::Point<float>(head.getX() + 34, head.getBottom() - 30);
    const juce::Point<float> fxSend = head.isEmpty() ? juce::Point<float>() : juce::Point<float>(head.getX() + 14, head.getY() + 30);
    if (stack) {
        const juce::Point<float> stackIn = !head.isEmpty() ? ampIn : juce::Point<float>(cab.getX() + 20, cab.getCentreY());
        drawCable(g, from, stackIn, cableColour, live, 60);
        if (!head.isEmpty() && !cab.isEmpty()) // the speaker cable
            drawCable(g, {head.getRight() - 24, head.getBottom() - 12}, {cab.getRight() - 30, cab.getY() + 22}, juce::Colour(0xffffb347), live, 8);
        from = fxSend;
    }
    for (size_t k = 0; k < post.size(); ++k) {
        const size_t i = pre.size() + k;
        drawCable(g, from, inJack(i), cableColour, live, 40);
        live = live && (*chain)[static_cast<size_t>(post[k])].on;
        from = outJack(i);
    }
    if (!post.empty() && stack) drawCable(g, from, {fxSend.x, fxSend.y + 18}, cableColour, live, 40); // effects return
    else if (!stack && n > 0) {
        const juce::Point<float> out{board.getRight() - 10, board.getY() - 18};
        drawCable(g, from, out, cableColour, live, 30);
        g.setColour(theme::mute);
        g.drawText("OUT", juce::Rectangle<float>(out.x - 40, out.y - 22, 40, 14), juce::Justification::centredRight);
    }

    // The gear.
    for (size_t i = 0; i < boxes.size(); ++i) drawStomp(g, (*chain)[static_cast<size_t>(order[i])], order[i], boxes[i]);
    if (ampSlot >= 0) drawAmp(g, (*chain)[static_cast<size_t>(ampSlot)], ampSlot, head);
    if (cabSlot >= 0) drawCab(g, (*chain)[static_cast<size_t>(cabSlot)], cabSlot, cab);
    if (!post.empty() && stack) {
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
        g.drawText("EFFECTS LOOP", juce::Rectangle<float>(boxes[pre.size()].getX(), board.getY() + 4, 120, 12), juce::Justification::centredLeft);
    }
}

void RigView::drawCable(juce::Graphics& g, juce::Point<float> a, juce::Point<float> b, juce::Colour c, bool live, float sag)
{
    juce::Path p;
    p.startNewSubPath(a);
    const float dx = (b.x - a.x) * 0.35f;
    p.cubicTo(a.x + dx, std::max(a.y, b.y) + sag, b.x - dx, std::max(a.y, b.y) + sag, b.x, b.y);
    if (live) {
        g.setColour(c.withAlpha(0.16f));
        g.strokePath(p, juce::PathStrokeType(11.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(c.withAlpha(0.32f));
        g.strokePath(p, juce::PathStrokeType(6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour(juce::Colour(0xff15161a));
    g.strokePath(p, juce::PathStrokeType(4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(live ? c.brighter(0.3f) : juce::Colour(0xff3c3f48));
    g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (auto pt : {a, b}) { // plugs
        g.setColour(juce::Colour(0xffb9bcc4));
        g.fillEllipse(pt.x - 4.5f, pt.y - 4.5f, 9, 9);
    }
}

void RigView::drawKnob(juce::Graphics& g, juce::Rectangle<float> r, const ohm::FxParamInfo& p, double value, bool chicken,
                       juce::Colour accent, int slot)
{
    const float d = std::min(r.getWidth(), r.getHeight() - 14);
    auto k = juce::Rectangle<float>(d, d).withCentre({r.getCentreX(), r.getY() + d / 2});
    const float t = static_cast<float>(toTravel(p, value));
    const float angle = kPi * (-0.75f + 1.5f * t);
    if (chicken) { // a round skirt with a pointer
        g.setColour(juce::Colour(0xff0d0d0e));
        g.fillEllipse(k);
        g.setColour(juce::Colour(0xff34353a));
        g.drawEllipse(k.reduced(1), 1.2f);
        juce::Path ptr;
        const float len = d * 0.5f;
        ptr.addTriangle(-d * 0.13f, 0, d * 0.13f, 0, 0, -len);
        ptr.addEllipse(-d * 0.17f, -d * 0.17f, d * 0.34f, d * 0.34f);
        g.setColour(juce::Colour(0xff1b1b1d));
        g.fillPath(ptr, juce::AffineTransform::rotation(angle).translated(k.getCentre()));
        g.setColour(juce::Colour(0xfff2efe6));
        g.drawLine(juce::Line<float>(k.getCentre(), k.getCentre() + juce::Point<float>(std::sin(angle), -std::cos(angle)) * len * 0.92f), 1.6f);
    } else { // a stompbox knob: dark cap with a white line
        g.setColour(juce::Colours::black.withAlpha(0.4f));
        g.fillEllipse(k.translated(0, 1.5f));
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3a3b40), k.getX(), k.getY(), juce::Colour(0xff111114), k.getRight(), k.getBottom(), false));
        g.fillEllipse(k);
        g.setColour(juce::Colours::white);
        g.drawLine(juce::Line<float>(k.getCentre() + juce::Point<float>(std::sin(angle), -std::cos(angle)) * d * 0.15f,
                                     k.getCentre() + juce::Point<float>(std::sin(angle), -std::cos(angle)) * d * 0.45f), 2.0f);
    }
    g.setColour(accent);
    g.setFont(juce::FontOptions(chicken ? 9.5f : 8.5f, juce::Font::bold));
    const int pad = chicken ? 6 : 1;
    g.drawFittedText(theme::utf8(p.name).toUpperCase(), juce::Rectangle<int>(static_cast<int>(r.getX()) - pad, static_cast<int>(k.getBottom()) + 1,
                     static_cast<int>(r.getWidth()) + 2 * pad, 12), juce::Justification::centred, 1, 0.6f);
    hots.push_back({Hot::Kind::Knob, k.expanded(3), slot, p.id});
}

void RigView::drawStomp(juce::Graphics& g, const ohm::FxSlot& slot, int index, juce::Rectangle<float> r)
{
    const ohm::FxInfo* info = ohm::findFx(slot.type);
    if (!info) return;
    const auto colour = EffectsView::categoryColour(info->category);
    g.setColour(juce::Colours::black.withAlpha(0.45f));
    g.fillRoundedRectangle(r.translated(2, 4), 8);
    g.setGradientFill(juce::ColourGradient(colour.withMultipliedBrightness(0.95f), r.getX(), r.getY(), colour.withMultipliedBrightness(0.5f),
                                           r.getRight(), r.getBottom(), false));
    g.fillRoundedRectangle(r, 8);
    g.setColour(juce::Colours::white.withAlpha(0.25f));
    g.drawRoundedRectangle(r.reduced(1), 8, 1);
    // Jacks on the sides.
    g.setColour(juce::Colour(0xff8d9099));
    g.fillRect(r.getX() - 3, r.getY() + 19, 6.0f, 10.0f);
    g.fillRect(r.getRight() - 3, r.getY() + 19, 6.0f, 10.0f);
    // LED.
    const auto led = juce::Rectangle<float>(7, 7).withCentre({r.getCentreX(), r.getY() + 12});
    if (slot.on) { g.setColour(theme::red.withAlpha(0.4f)); g.fillEllipse(led.expanded(4)); }
    g.setColour(slot.on ? theme::red : juce::Colour(0xff4a2224));
    g.fillEllipse(led);
    // Knobs.
    const auto params = knobParams(*info, 3);
    const float kw = std::min(34.0f, (r.getWidth() - 12) / std::max<float>(1.0f, static_cast<float>(std::min<size_t>(params.size(), 3))));
    auto row = juce::Rectangle<float>(r.getX() + 6, r.getY() + 22, r.getWidth() - 12, kw + 16);
    const float left = row.getCentreX() - kw * static_cast<float>(params.size()) / 2;
    for (size_t i = 0; i < params.size(); ++i)
        drawKnob(g, {left + kw * static_cast<float>(i) + 2, row.getY(), kw - 4, kw + 10}, *params[i], ohm::fxParam(slot, params[i]->id), false,
                 juce::Colours::white.withAlpha(0.85f), index);
    // Name plate.
    auto plate = juce::Rectangle<float>(r.getX() + 6, row.getBottom() + 4, r.getWidth() - 12, 30);
    g.setColour(juce::Colours::black.withAlpha(0.25f));
    g.fillRoundedRectangle(plate, 4);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
    g.drawFittedText(theme::utf8(info->name).toUpperCase(), plate.toNearestInt().reduced(3, 0), juce::Justification::centred, 2);
    // Footswitch.
    const float fd = std::min(30.0f, r.getWidth() * 0.4f);
    const auto foot = juce::Rectangle<float>(fd, fd).withCentre({r.getCentreX(), r.getBottom() - fd / 2 - 10});
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffeeeef0), foot.getX(), foot.getY(), juce::Colour(0xff6c6e75), foot.getRight(), foot.getBottom(), false));
    g.fillEllipse(foot);
    g.setColour(juce::Colour(0xff2a2c31));
    g.drawEllipse(foot, 1.6f);
    hots.push_back({Hot::Kind::Foot, foot.expanded(4), index, {}});
}

void RigView::drawAmp(juce::Graphics& g, const ohm::FxSlot& slot, int index, juce::Rectangle<float> r)
{
    const ohm::FxInfo* info = ohm::findFx(slot.type);
    if (!info || r.isEmpty()) return;
    tolex(g, r, 6);
    // Brass-coloured control panel.
    auto panel = r.reduced(12, 0).withTrimmedTop(r.getHeight() * 0.42f).withTrimmedBottom(10);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xffd8bf7a), panel.getX(), panel.getY(), juce::Colour(0xff9c8040), panel.getX(), panel.getBottom(), false));
    g.fillRoundedRectangle(panel, 3);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawRoundedRectangle(panel, 3, 1);
    // Model badge (click to change).
    const auto& models = info->params[0].choices;
    const int model = std::clamp(static_cast<int>(ohm::fxParam(slot, "model")), 0, static_cast<int>(models.size()) - 1);
    auto badge = r.withHeight(r.getHeight() * 0.42f).reduced(r.getWidth() * 0.18f, 10);
    g.setColour(juce::Colour(0xfff1e6c8));
    g.setFont(juce::FontOptions(std::min(20.0f, badge.getHeight() * 0.62f), juce::Font::bold | juce::Font::italic));
    g.drawFittedText(theme::utf8(models[static_cast<size_t>(model)]), badge.toNearestInt(), juce::Justification::centred, 1);
    hots.push_back({Hot::Kind::AmpModel, badge, index, "model"});
    // Power jewel.
    const auto jewel = juce::Rectangle<float>(12, 12).withCentre({r.getRight() - 24, r.getY() + r.getHeight() * 0.21f});
    g.setColour(theme::red.withAlpha(slot.on ? 0.45f : 0.0f));
    g.fillEllipse(jewel.expanded(5));
    g.setColour(slot.on ? theme::red : juce::Colour(0xff4a2224));
    g.fillEllipse(jewel);
    hots.push_back({Hot::Kind::Foot, jewel.expanded(6), index, {}});
    // Input jack and the effects loop jacks.
    g.setColour(juce::Colour(0xff222222));
    g.setFont(juce::FontOptions(8.5f, juce::Font::bold));
    g.drawText("INPUT", juce::Rectangle<float>(r.getX() + 16, panel.getBottom() - 12, 40, 10), juce::Justification::centredLeft);
    g.setColour(juce::Colour(0xff8d9099));
    g.fillEllipse(r.getX() + 29, r.getBottom() - 35, 10, 10);
    // Chicken-head knobs.
    const auto params = knobParams(*info, 6);
    auto row = panel.withTrimmedLeft(52).reduced(4, 6);
    const float kw = row.getWidth() / static_cast<float>(std::max<size_t>(1, params.size()));
    for (size_t i = 0; i < params.size(); ++i)
        drawKnob(g, {row.getX() + kw * static_cast<float>(i) + kw * 0.12f, row.getY(), kw * 0.76f, row.getHeight()}, *params[i],
                 ohm::fxParam(slot, params[i]->id), true, juce::Colour(0xff2a2216), index);
}

void RigView::drawCab(juce::Graphics& g, const ohm::FxSlot& slot, int index, juce::Rectangle<float> r)
{
    const ohm::FxInfo* info = ohm::findFx(slot.type);
    if (!info || r.isEmpty()) return;
    tolex(g, r, 8);
    auto grille = r.reduced(16);
    const auto& models = info->params[0].choices;
    const int model = std::clamp(static_cast<int>(ohm::fxParam(slot, "model")), 0, static_cast<int>(models.size()) - 1);
    const bool user = slot.type == "ircab" && model == static_cast<int>(models.size()) - 1;
    // Grille cloth: a woven weave.
    g.setColour(juce::Colour(0xff3b3a36));
    g.fillRect(grille);
    g.saveState();
    g.reduceClipRegion(grille.toNearestInt());
    // The speakers, faintly through the cloth.
    std::vector<juce::Rectangle<float>> cones;
    auto inner = grille.reduced(10);
    auto cone = [&](float cx, float cy, float d) { cones.push_back(juce::Rectangle<float>(d, d).withCentre({cx, cy})); };
    const float W = inner.getWidth(), H = inner.getHeight();
    switch (user ? 2 : model) {
        case 0: case 4: cone(inner.getCentreX(), inner.getCentreY(), std::min(W, H) * (model == 4 ? 0.9f : 0.75f)); break;
        case 1: for (int i = 0; i < 2; ++i) cone(inner.getX() + W * (0.25f + 0.5f * static_cast<float>(i)), inner.getCentreY(), std::min(W * 0.46f, H * 0.85f)); break;
        case 5: cone(inner.getCentreX(), inner.getCentreY(), std::min(W, H) * 0.5f); break; // the sound hole
        default:
            for (int i = 0; i < 4; ++i)
                cone(inner.getX() + W * (0.25f + 0.5f * static_cast<float>(i % 2)), inner.getY() + H * (0.25f + 0.5f * static_cast<float>(i / 2)),
                     std::min(W * 0.46f, H * 0.46f));
    }
    for (const auto& c : cones) {
        g.setColour(juce::Colours::black.withAlpha(0.35f));
        g.fillEllipse(c);
        g.setColour(juce::Colours::black.withAlpha(0.25f));
        g.fillEllipse(c.reduced(c.getWidth() * 0.36f));
    }
    g.setColour(juce::Colour(0xffc9b98f).withAlpha(0.16f));
    for (float x = grille.getX() - grille.getHeight(); x < grille.getRight(); x += 4.0f) {
        g.drawLine(x, grille.getBottom(), x + grille.getHeight(), grille.getY(), 1.0f);
        g.drawLine(x, grille.getY(), x + grille.getHeight(), grille.getBottom(), 0.6f);
    }
    g.restoreState();
    g.setColour(juce::Colours::black);
    g.drawRect(grille, 2.0f);
    // Badge (click to change the cabinet).
    auto badge = juce::Rectangle<float>(std::min(190.0f, grille.getWidth() - 20), 22).withCentre({grille.getCentreX(), grille.getY() + 18});
    g.setColour(juce::Colour(0xff151515));
    g.fillRoundedRectangle(badge, 4);
    g.setColour(juce::Colour(0xffd8bf7a));
    g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
    juce::String label = theme::utf8(models[static_cast<size_t>(model)]);
    if (user) label = "USER IR: " + juce::File(theme::utf8(slot.file)).getFileNameWithoutExtension();
    else if (slot.type == "ircab") label << "  (IR)";
    g.drawFittedText(label, badge.toNearestInt().reduced(4, 0), juce::Justification::centred, 1);
    hots.push_back({Hot::Kind::CabModel, badge, index, "model"});
    if (!slot.on) {
        g.setColour(juce::Colours::black.withAlpha(0.5f));
        g.fillRoundedRectangle(r, 8);
        g.setColour(theme::mute);
        g.drawText("BYPASSED", r, juce::Justification::centred);
    }
    hots.push_back({Hot::Kind::Foot, juce::Rectangle<float>(18, 18).withCentre({r.getRight() - 14, r.getBottom() - 14}), index, {}});
}

const RigView::Hot* RigView::hit(juce::Point<float> pt) const
{
    for (auto it = hots.rbegin(); it != hots.rend(); ++it) if (it->area.contains(pt)) return &*it;
    return nullptr;
}

void RigView::modelMenu(int slot, const std::string& param, juce::Rectangle<float> near)
{
    const auto* chain = Session::effectsOf(session.project, target());
    if (!chain || slot >= static_cast<int>(chain->size())) return;
    const ohm::FxInfo* info = ohm::findFx((*chain)[static_cast<size_t>(slot)].type);
    const int pi = info ? info->paramIndex(param) : -1;
    if (pi < 0) return;
    const auto& choices = info->params[static_cast<size_t>(pi)].choices;
    const int current = static_cast<int>(ohm::fxParam((*chain)[static_cast<size_t>(slot)], param));
    juce::PopupMenu m;
    for (size_t i = 0; i < choices.size(); ++i) m.addItem(static_cast<int>(i) + 1, theme::utf8(choices[i]), true, static_cast<int>(i) == current);
    Session* s = &session;
    const std::string t = target();
    m.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea(localAreaToGlobal(near.toNearestInt())), [s, t, slot, param](int r) {
        if (r <= 0) return;
        s->edit([&](ohm::Project& p) {
            if (auto* x = slotOf(p, t, slot)) {
                bool found = false;
                for (auto& [k, v] : x->params) if (k == param) { v = r - 1; found = true; }
                if (!found) x->params.emplace_back(param, r - 1);
            }
        });
    });
}

void RigView::mouseDown(const juce::MouseEvent& e)
{
    dragSlot = -1;
    const Hot* found = hit(e.position);
    if (!found) return;
    const Hot hot = *found; // the list is rebuilt by the next paint
    const Hot* h = &hot;
    const std::string t = target();
    switch (h->kind) {
        case Hot::Kind::Foot:
            session.edit([&](ohm::Project& p) { if (auto* x = slotOf(p, t, h->slot)) x->on = !x->on; });
            break;
        case Hot::Kind::AmpModel:
        case Hot::Kind::CabModel:
            modelMenu(h->slot, h->param, h->area);
            break;
        case Hot::Kind::Knob:
            if (const auto* x = slotOf(session.project, t, h->slot)) {
                dragSlot = h->slot;
                dragParam = h->param;
                dragStart = ohm::fxParam(*x, h->param);
                session.beginGesture();
            }
            break;
    }
}

void RigView::mouseDrag(const juce::MouseEvent& e)
{
    if (dragSlot < 0) return;
    const std::string t = target();
    const auto* x = slotOf(session.project, t, dragSlot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(dragParam) : -1;
    if (pi < 0) return;
    const auto& p = info->params[static_cast<size_t>(pi)];
    const double travel = toTravel(p, dragStart) - e.getDistanceFromDragStartY() / 180.0 + e.getDistanceFromDragStartX() / 360.0;
    const double v = fromTravel(p, travel);
    const std::string id = dragParam;
    const int slot = dragSlot;
    session.edit([&](ohm::Project& pr) {
        if (auto* s = slotOf(pr, t, slot))
            for (auto& [k, val] : s->params) if (k == id) val = v;
    }, false);
    repaint();
}

void RigView::mouseDoubleClick(const juce::MouseEvent& e)
{
    const Hot* h = hit(e.position);
    if (!h || h->kind != Hot::Kind::Knob) return;
    const std::string t = target();
    const auto* x = slotOf(session.project, t, h->slot);
    const ohm::FxInfo* info = x ? ohm::findFx(x->type) : nullptr;
    const int pi = info ? info->paramIndex(h->param) : -1;
    if (pi < 0) return;
    const double def = info->params[static_cast<size_t>(pi)].def;
    const std::string id = h->param;
    const int slot = h->slot;
    session.edit([&](ohm::Project& pr) {
        if (auto* s = slotOf(pr, t, slot))
            for (auto& [k, val] : s->params) if (k == id) val = def;
    });
}
