#include "TouchView.h"

#include "Motion.h"
#include "Widgets.h"

namespace {
constexpr int kTop = 44, kChordH = 46;
}

TouchView::TouchView(Session& s) : session(s)
{
    title.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(title);
    octDown.onClick = [this] { octave = juce::jmax(-2, octave - 1); repaint(); };
    octUp.onClick = [this] { octave = juce::jmin(2, octave + 1); repaint(); };
    octDown.setTooltip("Octave down");
    octUp.setTooltip("Octave up");
    dampButton.setTooltip("Stop every ringing bar");
    dampButton.onClick = [this] { dampAll(); };
    widgets::styleToggle(recButton, theme::red);
    recButton.setTooltip("While the song plays, what you play is written into the track");
    recButton.onClick = [this] { recordNotes = recButton.getToggleState(); };
    for (auto* b : {&octDown, &octUp, &dampButton, &recButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(b); }
    setWantsKeyboardFocus(false);
    session.addChangeListener(this);
    rebuild();
}

TouchView::~TouchView()
{
    stopTimer();
    if (motionOn) motion::stop();
    *alive = false;
    session.removeChangeListener(this);
    for (auto& f : fingers) session.liveNoteOff(f.second.tag);
    for (auto& r : ringing) session.liveNoteOff(r.second.tag);
    for (auto t : stringVoices) session.liveNoteOff(t);
}

void TouchView::changeListenerCallback(juce::ChangeBroadcaster*) { rebuild(); }

void TouchView::rebuild()
{
    const auto& p = session.project;
    std::string sig = std::to_string(session.selected) + "|" + p.scale + "|" + std::to_string(p.key) + "|" + std::to_string(p.tracks.size());
    const ohm::Track* t = session.selected >= 0 && session.selected < static_cast<int>(p.tracks.size()) ? &p.tracks[static_cast<size_t>(session.selected)] : nullptr;
    if (t) sig += "|" + t->instrument;
    if (sig == signature) return;
    signature = sig;
    dampAll();
    if (t && t->kind == ohm::Track::Kind::Instrument) {
        lay = ohm::touchLayoutFor(p, *t);
        titleText = theme::utf8(t->name) + theme::dot + ohm::touchKindName(lay.kind);
        titleHint = lay.ringsUntilDamped ? juce::String("  (a second finger damps a bar)")
                  : lay.rattles        ? juce::String("  (hold a bar to rattle it; shake the phone to play the bars you hold)")
                                       : juce::String();
    } else {
        lay = {};
        titleText = "Select an instrument track to play it here";
        titleHint = {};
    }
    if (lay.rattles) {
        if (!motionOn) motionOn = motion::start();
        shake.reset();
        startTimerHz(60);
    } else {
        stopTimer();
        if (motionOn) motion::stop();
        motionOn = false;
    }
    chords = ohm::chordStrip(p);
    chord = juce::jlimit(0, juce::jmax(0, static_cast<int>(chords.size()) - 1), chord);
    chordButtons.clear();
    const bool showChords = lay.kind == ohm::TouchKind::Keys || lay.kind == ohm::TouchKind::Strings;
    if (showChords)
        for (size_t i = 0; i < chords.size(); ++i) {
            auto* b = chordButtons.add(new juce::TextButton(theme::utf8(chords[i].name)));
            b->setWantsKeyboardFocus(false);
            b->setClickingTogglesState(false);
            b->setColour(juce::TextButton::buttonColourId, static_cast<int>(i) == chord ? theme::brass.withAlpha(0.5f) : theme::panel2);
            const int idx = static_cast<int>(i);
            b->onClick = [this, idx] {
                chord = idx;
                for (int k = 0; k < chordButtons.size(); ++k)
                    chordButtons[k]->setColour(juce::TextButton::buttonColourId, k == chord ? theme::brass.withAlpha(0.5f) : theme::panel2);
                if (lay.kind == ohm::TouchKind::Keys) playChord(idx, true);
                repaint();
            };
            addAndMakeVisible(b);
        }
    dampButton.setVisible(lay.ringsUntilDamped);
    const bool pitched = lay.kind != ohm::TouchKind::Pads;
    octDown.setVisible(pitched);
    octUp.setVisible(pitched);
    resized();
    repaint();
}

void TouchView::resized()
{
    auto r = getLocalBounds().reduced(8, 6);
    auto top = r.removeFromTop(kTop - 12);
    recButton.setBounds(top.removeFromRight(90));
    top.removeFromRight(6);
    if (dampButton.isVisible()) { dampButton.setBounds(top.removeFromRight(86)); top.removeFromRight(6); }
    if (octUp.isVisible()) {
        octUp.setBounds(top.removeFromRight(32));
        top.removeFromRight(2);
        octDown.setBounds(top.removeFromRight(32));
        top.removeFromRight(8);
    }
    title.setBounds(top);
    title.setText(titleText + (top.getWidth() > 420 ? titleHint : juce::String()), juce::dontSendNotification);
    if (!chordButtons.isEmpty()) {
        auto row = getLocalBounds().reduced(8, 0).withTop(kTop).withHeight(kChordH - 6);
        const int w = row.getWidth() / chordButtons.size();
        for (auto* b : chordButtons) b->setBounds(row.removeFromLeft(w).reduced(3, 0));
    }
}

juce::Rectangle<int> TouchView::playArea() const
{
    auto r = getLocalBounds().reduced(8, 6);
    r.removeFromTop(kTop - 6 + (chordButtons.isEmpty() ? 0 : kChordH));
    return r;
}

juce::Rectangle<float> TouchView::padBounds(int i) const
{
    const auto a = playArea().toFloat();
    const int n = static_cast<int>(lay.pads.size());
    if (n == 0 || i < 0 || i >= n) return {};
    switch (lay.kind) {
    case ohm::TouchKind::Pads: { // a grid of square-ish pads, kit order from the bottom left
        const int cols = n <= 4 ? n : (n <= 8 ? 4 : (n <= 12 ? 4 : 5));
        const int rows = (n + cols - 1) / cols;
        const float w = a.getWidth() / cols, h = a.getHeight() / rows;
        const int c = i % cols, row = rows - 1 - i / cols;
        return {a.getX() + c * w + 4, a.getY() + row * h + 4, w - 8, h - 8};
    }
    case ohm::TouchKind::Bars: { // bars getting shorter as they go up, like a saron
        const float w = a.getWidth() / n;
        const float frac = 1.0f - 0.35f * static_cast<float>(i) / static_cast<float>(juce::jmax(1, n - 1));
        const float h = a.getHeight() * frac;
        return {a.getX() + i * w + 5, a.getCentreY() - h / 2, w - 10, h};
    }
    case ohm::TouchKind::Keys:
    case ohm::TouchKind::Strings:
    default: {
        const float w = a.getWidth() / n;
        return {a.getX() + i * w + 1, a.getY(), w - 2, a.getHeight()};
    }
    }
}

juce::Rectangle<float> TouchView::stringBounds(int i) const
{
    const auto a = playArea().toFloat();
    if (chords.empty()) return {};
    const int n = static_cast<int>(chords[static_cast<size_t>(chord)].degrees.size());
    const float h = a.getHeight() / n;
    // Low string at the top, like a guitar seen from above.
    return {a.getX(), a.getY() + i * h, a.getWidth(), h};
}

void TouchView::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    auto a = playArea().toFloat();
    if (lay.pads.empty()) {
        g.setColour(theme::mute);
        g.drawFittedText("No instrument here", a.toNearestInt(), juce::Justification::centred, 1);
        return;
    }
    const juce::Colour colour = session.selected >= 0 && session.selected < static_cast<int>(session.project.tracks.size())
                                    ? theme::fromHex(session.project.tracks[static_cast<size_t>(session.selected)].color) : theme::brass;
    auto isDown = [&](int pad) {
        for (const auto& f : fingers) if (f.second.pad == pad) return true;
        return ringing.count(pad) > 0;
    };
    if (lay.kind == ohm::TouchKind::Strings && !chords.empty()) {
        const auto& c = chords[static_cast<size_t>(chord)];
        g.setColour(juce::Colour(0xff2a2117));
        g.fillRoundedRectangle(a, 10);
        for (int i = 0; i < static_cast<int>(c.degrees.size()); ++i) {
            const auto b = stringBounds(i);
            const float th = 1.5f + 3.0f * (1.0f - static_cast<float>(i) / static_cast<float>(c.degrees.size()));
            g.setColour(juce::Colour(0xffd8c9a8).withAlpha(0.9f));
            g.fillRect(b.getX() + 20, b.getCentreY() - th / 2, b.getWidth() - 40, th);
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText(theme::utf8(ohm::stepName(session.tuning(), session.project.key, c.degrees[static_cast<size_t>(i)])), b.withWidth(60).translated(-2, -12),
                       juce::Justification::centredLeft);
        }
        g.setColour(theme::mute);
        g.setFont(juce::FontOptions(13.0f));
        g.drawText("Swipe down or up across the strings to strum " + theme::utf8(c.name), a.removeFromBottom(22), juce::Justification::centred);
        return;
    }
    g.setFont(juce::FontOptions(lay.kind == ohm::TouchKind::Pads ? 15.0f : 13.0f, juce::Font::bold));
    for (int i = 0; i < static_cast<int>(lay.pads.size()); ++i) {
        auto b = padBounds(i);
        const auto& pad = lay.pads[static_cast<size_t>(i)];
        const bool down = isDown(i);
        if (lay.kind == ohm::TouchKind::Bars) {
            g.setColour(theme::panel2);
            g.fillRoundedRectangle(b.translated(0, 7).expanded(3, 0), 6); // the frame the bar rests on
            juce::ColourGradient metal(juce::Colour(0xffe7c76d).brighter(down ? 0.35f : 0.0f), b.getX(), b.getY(),
                                       juce::Colour(0xff8c6b25), b.getRight(), b.getBottom(), false);
            g.setGradientFill(metal);
            g.fillRoundedRectangle(b, 5);
            if (down) { g.setColour(juce::Colours::white.withAlpha(0.25f)); g.drawRoundedRectangle(b.reduced(2), 5, 3); }
            g.setColour(juce::Colour(0xff2a1f0c));
            g.drawText(theme::utf8(pad.label), b.removeFromBottom(30), juce::Justification::centred);
        } else if (lay.kind == ohm::TouchKind::Pads) {
            g.setColour(down ? colour : colour.withAlpha(0.25f));
            g.fillRoundedRectangle(b, 10);
            g.setColour(down ? theme::bg : theme::ink);
            g.drawFittedText(theme::utf8(pad.label), b.toNearestInt().reduced(6), juce::Justification::centred, 2);
        } else {
            g.setColour(down ? colour : (pad.tonic ? theme::panel2.brighter(0.15f) : theme::panel2));
            g.fillRoundedRectangle(b, 5);
            g.setColour(down ? theme::bg : (pad.tonic ? theme::brass : theme::ink));
            g.drawText(theme::utf8(pad.label), b.removeFromBottom(26), juce::Justification::centred);
        }
    }
}

float TouchView::velocityAt(juce::Point<float> p, int pad) const
{
    if (lay.kind == ohm::TouchKind::Pads || lay.kind == ohm::TouchKind::Bars) {
        // Pressure when the device has it, else harder towards the centre of the pad.
        const auto b = padBounds(pad);
        const float d = b.getCentre().getDistanceFrom(p) / juce::jmax(1.0f, b.getHeight() * 0.5f);
        return juce::jlimit(0.35f, 1.0f, 1.0f - 0.5f * d);
    }
    const auto b = padBounds(pad); // keys: lower on the key = louder
    return juce::jlimit(0.3f, 1.0f, 0.4f + 0.6f * (p.y - b.getY()) / juce::jmax(1.0f, b.getHeight()));
}

int TouchView::padAt(juce::Point<float> p) const
{
    for (int i = 0; i < static_cast<int>(lay.pads.size()); ++i)
        if (padBounds(i).contains(p)) return i;
    return -1;
}

int TouchView::stringAt(float y) const
{
    if (chords.empty()) return -1;
    for (int i = 0; i < static_cast<int>(chords[static_cast<size_t>(chord)].degrees.size()); ++i)
        if (stringBounds(i).contains(stringBounds(i).getCentreX(), y)) return i;
    return -1;
}

TouchView::Voice TouchView::strike(int pad, int degree, float velocity)
{
    Voice v;
    v.pad = pad;
    v.degree = degree;
    v.velocity = velocity;
    v.start = session.engine.position();
    v.tag = session.liveNoteOn(session.selected, degree, velocity);
    return v;
}

void TouchView::writeNote(int degree, double start, double end, float velocity)
{
    if (!recordNotes || !session.engine.isPlaying()) return;
    const int track = session.selected;
    if (track < 0 || track >= static_cast<int>(session.project.tracks.size())) return;
    const auto& p = session.project;
    if (end < start) end = p.loop ? p.loopEnd : start + 0.25;
    ohm::Note note{std::max(0.0, start), std::max(1.0 / 16.0, end - start), degree, velocity, ""};
    session.edit([&](ohm::Project& pr) {
        pr.tracks[static_cast<size_t>(track)].notes.push_back(note);
        pr.bars = std::max(pr.bars, static_cast<int>(std::ceil(note.end() / 4.0)));
    });
}

void TouchView::release(const Voice& v)
{
    session.liveNoteOff(v.tag);
    writeNote(v.degree, v.start, session.engine.position(), v.velocity);
}

void TouchView::damp(int pad)
{
    auto it = ringing.find(pad);
    if (it == ringing.end()) return;
    const Voice v = it->second;
    ringing.erase(it);
    release(v);
}

void TouchView::dampAll()
{
    auto copy = ringing;
    ringing.clear();
    for (auto& r : copy) release(r.second);
    repaint();
}

void TouchView::playChord(int index, bool down)
{
    if (index < 0 || index >= static_cast<int>(chords.size())) return;
    for (auto t : stringVoices) session.liveNoteOff(t); // the hand mutes the strings before the next strum
    stringVoices.clear();
    const int n = juce::jmax(1, session.tuning().notesPerOctave());
    for (const auto& sn : ohm::strum(chords[static_cast<size_t>(index)], down, 0.6)) {
        const int degree = sn.degree + octave * n;
        const float vel = sn.velocity;
        const double start = session.engine.position();
        auto play = [this, degree, vel, start, flag = alive] {
            if (!*flag) return;
            const uint32_t tag = session.liveNoteOn(session.selected, degree, vel);
            stringVoices.push_back(tag);
            juce::Timer::callAfterDelay(2500, [this, tag, flag] { if (*flag) session.liveNoteOff(tag); });
            writeNote(degree, start, start + 1.0, vel);
        };
        const int ms = static_cast<int>(sn.delay * 1000.0);
        if (ms <= 0) play();
        else juce::Timer::callAfterDelay(ms, play);
    }
}

void TouchView::mouseDown(const juce::MouseEvent& e)
{
    const int src = e.source.getIndex();
    const int n = juce::jmax(1, session.tuning().notesPerOctave());
    if (lay.kind == ohm::TouchKind::Strings) {
        const int s = stringAt(e.position.y);
        lastString[src] = s;
        if (s >= 0 && !chords.empty()) {
            const int degree = chords[static_cast<size_t>(chord)].degrees[static_cast<size_t>(s)] + octave * n;
            const uint32_t tag = session.liveNoteOn(session.selected, degree, 0.8f);
            stringVoices.push_back(tag);
            juce::Timer::callAfterDelay(2500, [this, tag, flag = alive] { if (*flag) session.liveNoteOff(tag); });
            writeNote(degree, session.engine.position(), session.engine.position() + 1.0, 0.8f);
        }
        return;
    }
    const int pad = padAt(e.position);
    if (pad < 0) return;
    const int degree = lay.kind == ohm::TouchKind::Pads ? lay.pads[static_cast<size_t>(pad)].degree
                                                        : lay.pads[static_cast<size_t>(pad)].degree + octave * n;
    if (lay.ringsUntilDamped) {
        // A second finger on a bar that a first finger holds damps it instead of striking.
        bool held = false;
        for (const auto& f : fingers) held = held || (f.first != src && f.second.pad == pad);
        if (held || (e.mods.isRightButtonDown())) { damp(pad); repaint(); return; }
        damp(pad); // striking a ringing bar again restarts it
        ringing[pad] = strike(pad, degree, velocityAt(e.position, pad));
        Voice marker;
        marker.pad = pad; // the finger rests on the bar (for a damping second finger), the note is the bar's
        fingers[src] = marker;
    } else {
        fingers[src] = strike(pad, degree, velocityAt(e.position, pad));
        if (lay.rattles) lastRattle = juce::Time::getMillisecondCounterHiRes() * 0.001;
    }
    repaint();
}

void TouchView::mouseDrag(const juce::MouseEvent& e)
{
    const int src = e.source.getIndex();
    if (lay.kind == ohm::TouchKind::Strings) {
        const int s = stringAt(e.position.y);
        auto it = lastString.find(src);
        const int prev = it == lastString.end() ? -1 : it->second;
        if (s >= 0 && s != prev && !chords.empty()) {
            const int n = juce::jmax(1, session.tuning().notesPerOctave());
            // Every string between the last one and this one sounds (fast swipes skip none).
            const int from = prev < 0 ? s : prev + (s > prev ? 1 : -1);
            for (int k = from;; k += (s >= from ? 1 : -1)) {
                const int degree = chords[static_cast<size_t>(chord)].degrees[static_cast<size_t>(k)] + octave * n;
                const uint32_t tag = session.liveNoteOn(session.selected, degree, 0.75f);
                stringVoices.push_back(tag);
                juce::Timer::callAfterDelay(2500, [this, tag, flag = alive] { if (*flag) session.liveNoteOff(tag); });
                writeNote(degree, session.engine.position(), session.engine.position() + 1.0, 0.75f);
                if (k == s) break;
            }
            lastString[src] = s;
        }
        return;
    }
    if (lay.kind != ohm::TouchKind::Keys) return; // pads and bars: one strike per touch
    auto it = fingers.find(src);
    if (it == fingers.end()) return;
    const int pad = padAt(e.position);
    if (pad < 0 || pad == it->second.pad) return;
    const int n = juce::jmax(1, session.tuning().notesPerOctave());
    release(it->second); // glissando: slide onto the next key
    it->second = strike(pad, lay.pads[static_cast<size_t>(pad)].degree + octave * n, it->second.velocity);
    repaint();
}

void TouchView::mouseUp(const juce::MouseEvent& e)
{
    const int src = e.source.getIndex();
    lastString.erase(src);
    auto it = fingers.find(src);
    if (it == fingers.end()) return;
    const Voice v = it->second;
    fingers.erase(it);
    if (!lay.ringsUntilDamped) release(v); // bars keep ringing
    repaint();
}

// ------------------------------------------------------------------ angklung

int TouchView::rattle(float velocity)
{
    int n = 0;
    for (auto& f : fingers) {
        if (f.second.pad < 0) continue;
        const Voice old = f.second;
        release(old);
        f.second = strike(old.pad, old.degree, juce::jlimit(0.1f, 1.0f, velocity));
        ++n;
    }
    lastRattle = juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (n > 0) repaint();
    return n;
}

int TouchView::motionReading(double seconds, float x, float y, float z)
{
    const float stroke = shake.feed(seconds, x, y, z);
    return stroke > 0 ? rattle(stroke) : 0;
}

void TouchView::timerCallback()
{
    if (!lay.rattles) return;
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    float x = 0, y = 0, z = 0;
    if (motionOn && motion::read(x, y, z)) motionReading(now, x, y, z);
    // Held without shaking: the player's tremolo.
    if (!fingers.empty() && !shake.shaking(now) && now - lastRattle >= ohm::kAngklungRattleSeconds) rattle(0.55f);
}
