#include "TypingPanel.h"

#include <cmath>

namespace {
const char kHome[] = "ASDFGHJKL;'";
const char kTop[] = "QWERTYUIOP";
constexpr int kMouseCode = -1000; // pseudo key code for mouse-played notes
}

TypingPanel::TypingPanel(Session& s) : session(s) { session.addChangeListener(this); }
TypingPanel::~TypingPanel() { releaseAll(); session.removeChangeListener(this); }

bool TypingPanel::keyDown(const juce::KeyPress& key)
{
    if (key.getModifiers().isCommandDown() || key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown()) return false;
    const juce::juce_wchar c = juce::CharacterFunctions::toUpperCase(key.getTextCharacter());
    if (c == 'Z') { octave = std::max(-3, octave - 1); repaint(); return true; }
    if (c == 'X') { octave = std::min(3, octave + 1); repaint(); return true; }
    if (c == 'C') { velocity = std::max(0.1f, velocity - 0.1f); repaint(); return true; }
    if (c == 'V') { velocity = std::min(1.0f, velocity + 0.1f); repaint(); return true; }
    if (c > 127) return false;
    const int step = ohm::typingStep(static_cast<char>(c), session.tuning().notesPerOctave());
    if (step == ohm::kNoStep) return false;
    for (const auto& h : held) if (h.keyCode == key.getKeyCode()) return true; // auto-repeat
    press(key.getKeyCode(), step);
    return true;
}

void TypingPanel::press(int keyCode, int step)
{
    const ohm::Track* t = session.selectedTrack();
    if (!t || t->kind != ohm::Track::Kind::Instrument) return;
    const auto& inst = ohm::instrumentOrDefault(t->instrument);
    const int n = session.tuning().notesPerOctave();
    int degree = step + octave * n;
    if (inst.isDrum()) degree = juce::jlimit(0, static_cast<int>(inst.rows.size()) - 1, step % static_cast<int>(inst.rows.size()));
    startNote(keyCode, degree, step, velocity);
}

void TypingPanel::startNote(int keyCode, int degree, int step, float vel)
{
    const uint32_t tag = session.liveNoteOn(session.selected, degree, vel);
    held.push_back({keyCode, tag, degree, session.engine.position(), session.selected, step, vel});
    repaint();
}

void TypingPanel::externalNoteOn(int id, int midiNote, float vel)
{
    const ohm::Track* t = session.selectedTrack();
    if (!t || t->kind != ohm::Track::Kind::Instrument) return;
    const auto& inst = ohm::instrumentOrDefault(t->instrument);
    int degree;
    if (inst.isDrum()) { // C1 (MIDI 36) upwards plays the drum rows
        const int rows = static_cast<int>(inst.rows.size());
        degree = (((midiNote - 36) % rows) + rows) % rows;
    } else
        degree = ohm::stepForMidiNote(session.tuning(), session.project.key, inst.octave + t->octave, midiNote);
    const int n = session.tuning().notesPerOctave();
    startNote(id, degree, inst.isDrum() ? degree : degree - octave * n, vel);
}

void TypingPanel::externalNoteOff(int id)
{
    for (size_t i = 0; i < held.size(); ++i)
        if (held[i].keyCode == id) {
            const Held h = held[i];
            held.erase(held.begin() + static_cast<long>(i));
            releaseHeld(h);
            repaint();
            return;
        }
}

void TypingPanel::releaseHeld(const Held& h)
{
    session.liveNoteOff(h.tag);
    if (recordInto && session.engine.isPlaying() && h.start >= recordFrom - 0.05 && h.track < static_cast<int>(session.project.tracks.size())) {
        const auto& p = session.project;
        double end = session.engine.position();
        if (end < h.start) end = p.loop ? p.loopEnd : h.start + 0.25; // wrapped around the loop
        const double start = std::max(0.0, h.start);
        ohm::Note note{start, std::max(1.0 / 16.0, end - start), h.degree, h.velocity, ""};
        const int track = h.track;
        session.edit([&](ohm::Project& pr) {
            pr.tracks[static_cast<size_t>(track)].notes.push_back(note);
            pr.bars = std::max(pr.bars, static_cast<int>(std::ceil(note.end() / 4.0)));
        });
    }
}

void TypingPanel::checkReleases()
{
    for (size_t i = 0; i < held.size();) {
        if (held[i].keyCode != kMouseCode && !juce::KeyPress::isKeyCurrentlyDown(held[i].keyCode)) {
            const Held h = held[i];
            held.erase(held.begin() + static_cast<long>(i));
            releaseHeld(h);
        } else ++i;
    }
    repaint();
}

void TypingPanel::releaseAll()
{
    auto copy = held;
    held.clear();
    for (const auto& h : copy) releaseHeld(h);
    repaint();
}

juce::Rectangle<float> TypingPanel::keyBounds(int row, int i) const
{
    const float w = std::min(64.0f, (getWidth() - 40.0f) / 11.5f), h = w * 1.05f;
    const float x0 = 20.0f + (row == 0 ? w * 0.5f : 0.0f);
    const float y0 = 64.0f + (row == 0 ? 0.0f : h + 10.0f);
    return {x0 + i * w, y0, w - 6.0f, h};
}

void TypingPanel::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    const ohm::Track* t = session.selectedTrack();
    const auto& tun = session.tuning();
    const int n = tun.notesPerOctave();
    const bool usable = t && t->kind == ohm::Track::Kind::Instrument;
    const auto& inst = ohm::instrumentOrDefault(usable ? t->instrument : "piano");

    g.setColour(theme::ink);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(usable ? "Musical Typing" + theme::dot + theme::utf8(inst.name) + theme::dot + theme::utf8(tun.name)
                      : "Musical Typing" + theme::dot + "select an instrument track",
               20, 10, getWidth() - 40, 22, juce::Justification::centredLeft);
    g.setColour(theme::mute);
    g.setFont(juce::FontOptions(12.5f));
    g.drawText("Octave " + juce::String(octave >= 0 ? "+" : "") + juce::String(octave) + " (Z / X)     Velocity "
                   + juce::String(juce::roundToInt(velocity * 100)) + "% (C / V)     Space = play / stop"
                   + (recordInto ? juce::String::fromUTF8("     \xe2\x97\x8f recording notes") : juce::String()),
               20, 34, getWidth() - 40, 20, juce::Justification::centredLeft);

    auto drawKey = [&](int row, int i, char label, int step) {
        auto b = keyBounds(row, i);
        int degree = step + octave * n;
        bool down = false;
        for (const auto& h : held) down |= h.step == step && h.keyCode < 100000;
        const bool tonic = ((degree % n) + n) % n == 0;
        g.setColour(down ? theme::brass : (tonic ? theme::panel2.brighter(0.08f) : theme::panel2));
        g.fillRoundedRectangle(b, 6);
        g.setColour(down ? theme::bg : theme::ink);
        g.setFont(juce::FontOptions(16.0f, juce::Font::bold));
        g.drawText(juce::String::charToString(static_cast<juce::juce_wchar>(label)), b.withTrimmedBottom(b.getHeight() * 0.45f).toNearestInt(), juce::Justification::centred);
        g.setFont(juce::FontOptions(11.5f));
        g.setColour(down ? theme::bg : (tonic ? theme::brass : theme::mute));
        std::string name;
        if (inst.isDrum()) name = inst.rows[static_cast<size_t>(step % static_cast<int>(inst.rows.size()))].name;
        else name = ohm::stepName(tun, session.project.key, degree);
        g.drawFittedText(theme::utf8(name), b.withTrimmedTop(b.getHeight() * 0.5f).reduced(2, 0).toNearestInt(), juce::Justification::centred, 1);
    };
    for (int i = 0; i < 10; ++i) drawKey(0, i, kTop[i], n + i);
    for (int i = 0; i < 11; ++i) drawKey(1, i, kHome[i], i);
}

void TypingPanel::mouseDown(const juce::MouseEvent& e)
{
    const int n = session.tuning().notesPerOctave();
    for (int row = 0; row < 2; ++row)
        for (int i = 0; i < (row == 0 ? 10 : 11); ++i)
            if (keyBounds(row, i).contains(e.position)) {
                mouseHeldCode = kMouseCode;
                press(kMouseCode, row == 0 ? n + i : i);
                return;
            }
}

void TypingPanel::mouseUp(const juce::MouseEvent&)
{
    for (size_t i = 0; i < held.size();) {
        if (held[i].keyCode == kMouseCode) { const Held h = held[i]; held.erase(held.begin() + static_cast<long>(i)); releaseHeld(h); }
        else ++i;
    }
    repaint();
}
