#include "VocalEditors.h"

#include "Theme.h"

#include "ohm/Takes.h"
#include "ohm/NaturalText.h"
#include "ohm/Speech.h"
#include "ohm/Vocal.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace vocaleditors {

namespace {

std::vector<juce::Component::SafePointer<juce::DialogWindow>>& windows()
{
    static std::vector<juce::Component::SafePointer<juce::DialogWindow>> w;
    return w;
}

void launch(juce::Component* content, const juce::String& title)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(content);
    o.dialogTitle = title;
    o.dialogBackgroundColour = theme::bg;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    if (auto* w = o.launchAsync()) {
        w->setResizeLimits(640, 300, 4000, 2400);
        windows().push_back(w);
    }
}

void warn(const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                     .withTitle(title).withMessage(message).withButton("OK"), nullptr);
}

juce::Colour takeColour(int take)
{
    const auto& c = ohm::trackColours();
    return theme::fromHex(c[static_cast<size_t>(take + 2) % c.size()]);
}

// Draws a file's waveform overview between `fromSec` and `toSec` into `box`.
void drawWave(juce::Graphics& g, Session& s, const std::string& file, double fromSec, double toSec, juce::Rectangle<float> box)
{
    const auto& peaks = s.overview(file);
    const auto it = s.pool.find(file);
    if (peaks.empty() || it == s.pool.end() || !it->second) return;
    const double sr = it->second->sampleRate;
    const float mid = box.getCentreY(), half = box.getHeight() * 0.45f;
    const double perPx = (toSec - fromSec) / std::max(1.0f, box.getWidth());
    for (int px = 0; px < static_cast<int>(box.getWidth()); ++px) {
        const double sec = fromSec + px * perPx;
        if (sec < 0) continue;
        const size_t bin = static_cast<size_t>(sec * sr / 256.0);
        if (bin >= peaks.size()) break;
        const float a = std::min(1.0f, peaks[bin]) * half;
        g.drawVerticalLine(static_cast<int>(box.getX()) + px, mid - a, mid + a + 1);
    }
}

// ------------------------------------------------------------------ takes

class TakesEditor final : public juce::Component, private juce::ChangeListener, private juce::Timer {
public:
    TakesEditor(Session& s, int track, int clipIdx) : session(s), clipIndex(clipIdx)
    {
        trackId = session.project.tracks[static_cast<size_t>(track)].id;
        best.setTooltip("Pick the best take for every phrase: in tune with the song's scale, complete and not clipped. Cuts go in the pauses.");
        best.onClick = [this] {
            if (const int t = trackIndex(); t >= 0) session.applyBestTakes(t, clipIndex);
        };
        play.onClick = [this] {
            const auto* c = clip();
            if (!c) return;
            if (!session.engine.isPlaying()) session.setPosition(c->start);
            session.togglePlay();
        };
        hint.setText("Drag across a take to use it there. Click a part of a take to use it for that part. Shift = no grid. Right-click a take to delete it.",
                     juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, theme::mute);
        hint.setFont(juce::FontOptions(12.0f));
        for (auto* b : {&best, &play}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(*b); }
        addAndMakeVisible(hint);
        session.addChangeListener(this);
        startTimerHz(30);
        setSize(980, kTop + kLane * static_cast<int>(std::max<size_t>(2, clipTakes())) + 52);
    }
    ~TakesEditor() override { session.removeChangeListener(this); }

    void resized() override
    {
        auto top = getLocalBounds().removeFromTop(40).reduced(8, 6);
        best.setBounds(top.removeFromLeft(110));
        top.removeFromLeft(6);
        play.setBounds(top.removeFromLeft(90));
        top.removeFromLeft(10);
        hint.setBounds(top);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::bg);
        const auto* c = clip();
        play.setButtonText(session.engine.isPlaying() ? "Stop" : "Play");
        if (!c || !c->isComped()) {
            best.setEnabled(false);
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(14.0f));
            g.drawText("This clip has one take. Record again over it to add takes.", getLocalBounds().withTrimmedTop(40), juce::Justification::centred);
            return;
        }
        best.setEnabled(true);
        const double spb = 60.0 / session.project.bpm;
        g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
        for (size_t k = 0; k < c->takes.size(); ++k) {
            const auto lane = laneBounds(static_cast<int>(k));
            const auto col = takeColour(static_cast<int>(k));
            g.setColour(theme::panel);
            g.fillRect(lane);
            g.setColour(col);
            g.drawText("Take " + juce::String(k + 1), lane.withWidth(kLeft).reduced(8, 0), juce::Justification::centredLeft);
            const auto wave = lane.withTrimmedLeft(kLeft).reduced(0, 4);
            // Parts of this take that are in the comp.
            for (const auto& p : ohm::compPlays(*c, session.project.bpm)) {
                if (p.take != static_cast<int>(k)) continue;
                const float x0 = xAt(std::max(0.0, p.from)), x1 = xAt(std::min(c->length, p.to));
                g.setColour(col.withAlpha(0.22f));
                g.fillRect(juce::Rectangle<float>(x0, wave.getY(), x1 - x0, wave.getHeight()));
            }
            g.setColour(theme::mute.withAlpha(0.6f));
            drawWave(g, session, c->takes[k].file, c->takes[k].offset, c->takes[k].offset + c->length * spb, wave);
            juce::RectangleList<int> used;
            for (const auto& p : ohm::compPlays(*c, session.project.bpm)) {
                if (p.take != static_cast<int>(k)) continue;
                const float x0 = xAt(std::max(0.0, p.from)), x1 = xAt(std::min(c->length, p.to));
                used.add(juce::Rectangle<float>(x0, wave.getY(), x1 - x0, wave.getHeight()).toNearestInt());
            }
            if (!used.isEmpty()) { // the parts in the comp, in colour
                g.saveState();
                g.reduceClipRegion(used);
                g.setColour(col);
                drawWave(g, session, c->takes[k].file, c->takes[k].offset, c->takes[k].offset + c->length * spb, wave);
                g.restoreState();
            }
            if (dragLane == static_cast<int>(k)) {
                const float a = xAt(std::min(dragFrom, dragTo)), b = xAt(std::max(dragFrom, dragTo));
                g.setColour(theme::ink.withAlpha(0.25f));
                g.fillRect(juce::Rectangle<float>(a, wave.getY(), std::max(1.0f, b - a), wave.getHeight()));
            }
        }
        // The comp: which take plays where.
        const auto comp = compBounds();
        g.setColour(theme::panel2);
        g.fillRect(comp);
        g.setColour(theme::ink);
        g.drawText("Comp", comp.withWidth(kLeft).reduced(8, 0), juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(12.0f));
        for (size_t i = 0; i < c->comp.size(); ++i) {
            const double from = c->comp[i].at, to = i + 1 < c->comp.size() ? c->comp[i + 1].at : c->length;
            const juce::Rectangle<float> r(xAt(from), comp.getY() + 4, xAt(to) - xAt(from), comp.getHeight() - 8);
            g.setColour(takeColour(c->comp[i].take).withAlpha(0.8f));
            g.fillRoundedRectangle(r.reduced(1, 0), 3);
            g.setColour(theme::bg);
            g.drawText(juce::String(c->comp[i].take + 1), r, juce::Justification::centred);
        }
        // Playhead.
        const double beat = session.engine.position() - c->start;
        if (beat >= 0 && beat <= c->length) {
            g.setColour(theme::red);
            g.drawVerticalLine(static_cast<int>(xAt(beat)), static_cast<float>(kTop), static_cast<float>(comp.getBottom()));
        }
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const auto* c = clip();
        dragLane = -1;
        if (!c || !c->isComped()) return;
        const int lane = laneAt(e.position);
        if (lane < 0) return;
        if (e.mods.isPopupMenu()) {
            juce::PopupMenu m;
            m.addItem(1, "Delete Take " + juce::String(lane + 1));
            m.showMenuAsync(juce::PopupMenu::Options(), [this, lane](int r) {
                if (r == 1) if (const int t = trackIndex(); t >= 0) session.removeTake(t, clipIndex, lane);
            });
            return;
        }
        dragLane = lane;
        dragFrom = dragTo = beatAt(e.position.x);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragLane < 0) return;
        dragTo = beatAt(e.position.x);
        if (!e.mods.isShiftDown()) {
            dragFrom = ohm::snapBeat(dragFrom, session.grid);
            dragTo = ohm::snapBeat(dragTo, session.grid);
        }
        repaint();
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        const auto* c = clip();
        const int t = trackIndex();
        const int lane = dragLane;
        dragLane = -1;
        if (!c || t < 0 || lane < 0) { repaint(); return; }
        if (e.getDistanceFromDragStart() < 4) {
            // A click: this take for the comp part under the mouse.
            const double at = beatAt(e.position.x);
            double from = 0, to = c->length;
            for (size_t i = 0; i < c->comp.size(); ++i) {
                const double end = i + 1 < c->comp.size() ? c->comp[i + 1].at : c->length;
                if (at >= c->comp[i].at && at < end) { from = c->comp[i].at; to = end; break; }
            }
            session.swipeTake(t, clipIndex, from, to, lane);
        } else {
            session.swipeTake(t, clipIndex, std::min(dragFrom, dragTo), std::max(dragFrom, dragTo), lane);
        }
        repaint();
    }

private:
    static constexpr int kLeft = 86, kLane = 64, kTop = 46;
    size_t clipTakes() const { const auto* c = clip(); return c ? c->takes.size() : 0; }
    int trackIndex() const { return session.project.indexOf(trackId); }
    const ohm::AudioClip* clip() const
    {
        const int t = trackIndex();
        if (t < 0) return nullptr;
        const auto& clips = session.project.tracks[static_cast<size_t>(t)].clips;
        return clipIndex >= 0 && clipIndex < static_cast<int>(clips.size()) ? &clips[static_cast<size_t>(clipIndex)] : nullptr;
    }
    juce::Rectangle<float> laneBounds(int k) const
    {
        return {4.0f, static_cast<float>(kTop + k * kLane), static_cast<float>(getWidth() - 8), static_cast<float>(kLane - 4)};
    }
    juce::Rectangle<float> compBounds() const
    {
        return {4.0f, static_cast<float>(kTop + static_cast<int>(clipTakes()) * kLane + 6), static_cast<float>(getWidth() - 8), 34.0f};
    }
    int laneAt(juce::Point<float> p) const
    {
        for (int k = 0; k < static_cast<int>(clipTakes()); ++k) if (laneBounds(k).contains(p)) return p.x >= kLeft ? k : -1;
        return -1;
    }
    float xAt(double beat) const
    {
        const auto* c = clip();
        const double len = c ? c->length : 1.0;
        return kLeft + 4 + static_cast<float>(beat / len) * static_cast<float>(getWidth() - kLeft - 12);
    }
    double beatAt(float x) const
    {
        const auto* c = clip();
        const double len = c ? c->length : 1.0;
        return std::clamp((x - kLeft - 4) / std::max(1.0f, static_cast<float>(getWidth() - kLeft - 12)) * len, 0.0, len);
    }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    void timerCallback() override { if (session.engine.isPlaying()) repaint(); }

    Session& session;
    std::string trackId;
    int clipIndex;
    juce::TextButton best{"Best Takes"}, play{"Play"};
    juce::Label hint;
    int dragLane = -1;
    double dragFrom = 0, dragTo = 0;
};

// ------------------------------------------------------------------ pitch editor

class PitchEditor final : public juce::Component {
public:
    PitchEditor(Session& s, int track, int clipIdx, Session::PitchEdit data) : session(s), clipIndex(clipIdx), pe(std::move(data))
    {
        trackId = session.project.tracks[static_cast<size_t>(track)].id;
        steps = ohm::scaleStepsCents(session.tuning(), session.project.key);
        rootCents = 1200.0 * std::log2(session.tuning().frequency(0, session.project.key, 0) / 440.0);
        // A name for every scale step: the tuning's own degree names (Kepatihan numbers...)
        // or the nearest Western note.
        const auto& tun = session.tuning();
        const int perOctave = std::max(1, tun.notesPerOctave());
        for (int deg = -6 * perOctave; deg <= 6 * perOctave; ++deg) {
            const double hz = tun.frequency(deg, session.project.key, 0);
            if (hz < 30.0 || hz > 4000.0) continue;
            const int d = ((deg % perOctave) + perOctave) % perOctave;
            juce::String name;
            if (static_cast<int>(tun.degreeNames.size()) == perOctave) {
                const int oct = (deg - d) / perOctave;
                name = theme::utf8(tun.degreeNames[static_cast<size_t>(d)]) + (oct > 0 ? juce::String::repeatedString("'", oct) : juce::String::repeatedString(",", -oct));
            } else {
                name = juce::MidiMessage::getMidiNoteName(juce::roundToInt(69.0 + 12.0 * std::log2(hz / 440.0)), true, true, 4);
            }
            labels.push_back({1200.0 * std::log2(hz / 440.0), name});
        }
        // The view: every note, with a scale step of room above and below.
        lo = 1e9; hi = -1e9;
        for (const auto& n : pe.notes) { lo = std::min(lo, n.cents); hi = std::max(hi, n.cents); }
        lo -= 400; hi += 400;
        recompute();

        auto button = [this](juce::TextButton& b, const char* tip, std::function<void()> f) {
            b.setTooltip(tip);
            b.setWantsKeyboardFocus(false);
            b.onClick = std::move(f);
            addAndMakeVisible(b);
        };
        button(snap, "Move the selected notes (or all) onto the nearest step of the song's scale", [this] { snapToScale(); });
        button(flatten, "Remove the slow pitch drift inside the selected notes (vibrato stays)", [this] {
            bool any = false;
            for (int i : targets()) any = any || pe.edits[static_cast<size_t>(i)].flatten < 0.5;
            for (int i : targets()) pe.edits[static_cast<size_t>(i)].flatten = any ? 1.0 : 0.0;
            changed();
        });
        button(quieter, "Turn the selected notes down 3 dB", [this] { for (int i : targets()) pe.edits[static_cast<size_t>(i)].gainDb -= 3; changed(); });
        button(louder, "Turn the selected notes up 3 dB", [this] { for (int i : targets()) pe.edits[static_cast<size_t>(i)].gainDb += 3; changed(); });
        button(reset, "Undo every change on the selected notes", [this] {
            for (int i : targets()) { const double at = pe.edits[static_cast<size_t>(i)].at; pe.edits[static_cast<size_t>(i)] = {}; pe.edits[static_cast<size_t>(i)].at = at; }
            changed();
        });
        button(apply, "Render the edits into the clip (you can keep editing)", [this] { applyNow(); });
        vibrato.addItemList({"Vibrato: none", "Vibrato: half", "Vibrato: as sung", "Vibrato: deeper", "Vibrato: double"}, 1);
        vibrato.setSelectedItemIndex(2, juce::dontSendNotification);
        vibrato.onChange = [this] {
            static constexpr double amounts[] = {0.0, 0.5, 1.0, 1.5, 2.0};
            const int i = vibrato.getSelectedItemIndex();
            if (i < 0) return;
            for (int n : targets()) pe.edits[static_cast<size_t>(n)].vibrato = amounts[i];
            changed();
        };
        vibrato.setWantsKeyboardFocus(false);
        addAndMakeVisible(vibrato);

        // Second row: timing mode and the voice of the whole clip.
        timing.setClickingTogglesState(true);
        timing.setColour(juce::TextButton::buttonOnColourId, theme::brass.withAlpha(0.6f));
        button(timing, "Timing mode: drag a note sideways to move it in time, drag its right edge to make it longer or shorter",
               [this] { updateStatus(); repaint(); });
        for (const auto& v : ohm::voicePresets()) voice.addItem(juce::String("Voice: ") + v.name, voice.getNumItems() + 1);
        voice.setTooltip("Gender and character presets: they move the formants (the colour of the vowels) and the pitch together");
        voice.setWantsKeyboardFocus(false);
        voice.onChange = [this] {
            const int i = voice.getSelectedItemIndex();
            if (i < 0 || i >= static_cast<int>(ohm::voicePresets().size())) return;
            pe.voice = ohm::voicePresets()[static_cast<size_t>(i)].voice;
            showVoice();
            changed();
        };
        addAndMakeVisible(voice);
        auto slider = [this](juce::Slider& sl, juce::Label& lab, const char* name, double range, const char* tip) {
            sl.setSliderStyle(juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, 52, 20);
            sl.setRange(-range, range, 0.5);
            sl.setDoubleClickReturnValue(true, 0.0);
            sl.setTextValueSuffix(" st");
            sl.setTooltip(tip);
            sl.setWantsKeyboardFocus(false);
            sl.onValueChange = [this] {
                pe.voice.formantSemitones = formant.getValue();
                pe.voice.pitchCents = voicePitch.getValue() * 100.0;
                showVoice();
                changed();
            };
            lab.setText(name, juce::dontSendNotification);
            lab.setFont(juce::FontOptions(12.0f));
            lab.setColour(juce::Label::textColourId, theme::mute);
            addAndMakeVisible(sl);
            addAndMakeVisible(lab);
        };
        button(align, "Line the notes (the selected ones, or all) up with another vocal track that plays here", [this] {
            juce::PopupMenu m;
            const int t = session.project.indexOf(trackId);
            const auto guides = session.guideTracks(t, clipIndex);
            if (guides.empty()) m.addItem(1, "No other audio track plays under this clip", false, false);
            for (int gt : guides) m.addItem(100 + gt, "Align to " + theme::utf8(session.project.tracks[static_cast<size_t>(gt)].name));
            m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&align), [this](int id) {
                if (id >= 100) alignTo(id - 100);
            });
        });
        slider(formant, formantLabel, "Formant", 12.0, "Formants in semitones: negative = bigger, darker voice; positive = smaller, brighter. The notes stay where they are.");
        slider(voicePitch, pitchLabel, "Voice pitch", 12.0, "Moves every note of the clip together, in semitones");
        showVoice();
        status.setColour(juce::Label::textColourId, theme::mute);
        status.setFont(juce::FontOptions(12.0f));
        addAndMakeVisible(status);
        setWantsKeyboardFocus(true);
        updateStatus();
        setSize(1040, 590);
    }

    void resized() override
    {
        auto rows = getLocalBounds().removeFromTop(76);
        auto top = rows.removeFromTop(38).reduced(8, 6);
        auto second = rows.reduced(8, 4);
        timing.setBounds(second.removeFromLeft(80));
        second.removeFromLeft(6);
        align.setBounds(second.removeFromLeft(120));
        second.removeFromLeft(10);
        voice.setBounds(second.removeFromLeft(200));
        second.removeFromLeft(12);
        formantLabel.setBounds(second.removeFromLeft(56));
        formant.setBounds(second.removeFromLeft(200));
        second.removeFromLeft(12);
        pitchLabel.setBounds(second.removeFromLeft(72));
        voicePitch.setBounds(second.removeFromLeft(200));
        for (auto* b : {&snap, &flatten}) { b->setBounds(top.removeFromLeft(118)); top.removeFromLeft(6); }
        vibrato.setBounds(top.removeFromLeft(150));
        top.removeFromLeft(6);
        for (auto* b : {&quieter, &louder}) { b->setBounds(top.removeFromLeft(64)); top.removeFromLeft(6); }
        reset.setBounds(top.removeFromLeft(70));
        apply.setBounds(top.removeFromRight(90));
        status.setBounds(getLocalBounds().removeFromBottom(24).reduced(8, 2));
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::bg);
        const auto area = plotArea();
        g.setColour(theme::panel);
        g.fillRect(area);
        // Scale steps; the key's root in every octave stands out.
        g.setFont(juce::FontOptions(10.0f));
        for (double st : steps) {
            if (st < lo || st > hi) continue;
            const float y = yAt(st);
            const double rel = std::fmod(std::fmod(st - rootCents, 1200.0) + 1200.0, 1200.0);
            const bool root = rel < 1.0 || rel > 1199.0;
            g.setColour(theme::line.withAlpha(root ? 1.0f : 0.55f));
            g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());
        }
        for (const auto& [cents, name] : labels) {
            if (cents < lo || cents > hi) continue;
            g.setColour(theme::mute);
            g.drawText(name, juce::Rectangle<float>(area.getX() + 3, yAt(cents) - 12, 40, 11), juce::Justification::left);
        }
        // One line per second.
        g.setColour(theme::mute);
        for (int sec = static_cast<int>(std::ceil(pe.offset)); sec <= pe.offset + pe.seconds; ++sec) {
            const float x = xAt(sec);
            g.setColour(theme::line.withAlpha(0.6f));
            g.drawVerticalLine(static_cast<int>(x), area.getY(), area.getBottom());
            g.setColour(theme::mute);
            g.drawText(juce::String(sec - pe.offset, 0) + " s", juce::Rectangle<float>(x + 2, area.getBottom() - 14, 40, 12), juce::Justification::left);
        }
        // Blobs.
        for (size_t i = 0; i < pe.notes.size(); ++i) {
            const auto r = blob(static_cast<int>(i));
            if (!r.intersects(area)) continue;
            const auto& e = pe.edits[i];
            const bool sel = selected.count(static_cast<int>(i)) > 0;
            const auto col = sel ? theme::brass : theme::ink;
            g.setColour(col.withAlpha(e.isNeutral() ? 0.22f : 0.38f));
            g.fillRoundedRectangle(r, 5);
            g.setColour(col.withAlpha(0.9f));
            g.drawRoundedRectangle(r, 5, e.flatten > 0.5 ? 2.0f : 1.0f);
            if (timing.getToggleState()) { // the stretch handle
                g.setColour(col.withAlpha(0.9f));
                g.fillRect(juce::Rectangle<float>(r.getRight() - 3, r.getY() + 2, 2, r.getHeight() - 4));
            }
        }
        // Pitch: as sung (faint) and as edited.
        auto curve = [&](bool edited, juce::Colour col, float thickness) {
            juce::Path path;
            bool open = false;
            for (size_t f = 0; f < pe.pitch.hz.size(); ++f) {
                const double t = static_cast<double>(f) * pe.pitch.hopSeconds;
                if (t < pe.offset || t > pe.offset + pe.seconds || pe.pitch.hz[f] <= 0) { open = false; continue; }
                double c = 1200.0 * std::log2(pe.pitch.hz[f] / 440.0);
                if (edited && f < curves.ratios.size()) c += 1200.0 * std::log2(curves.ratios[f]) + pe.voice.pitchCents;
                const juce::Point<float> pt(xAt(edited ? warp.toOutput(t) : t), yAt(c));
                if (open) path.lineTo(pt); else path.startNewSubPath(pt);
                open = true;
            }
            g.setColour(col);
            g.strokePath(path, juce::PathStrokeType(thickness));
        };
        curve(false, theme::mute.withAlpha(0.35f), 1.0f);
        curve(true, theme::green, 1.6f);
        g.setColour(theme::line);
        g.drawRect(area);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        grabKeyboardFocus();
        const int hit = noteAt(e.position);
        dragging = false;
        if (hit < 0) { if (!e.mods.isShiftDown()) selected.clear(); updateStatus(); repaint(); return; }
        if (e.mods.isShiftDown()) { if (!selected.erase(hit)) selected.insert(hit); }
        else if (!selected.count(hit)) selected = {hit};
        dragNote = hit;
        dragStart.clear();
        dragStretch = timing.getToggleState() && e.position.x > blob(hit).getRight() - 8 && selected.size() == 1;
        for (int i : selected) {
            const auto& ed = pe.edits[static_cast<size_t>(i)];
            dragStart[i] = !timing.getToggleState() ? ed.shiftCents : dragStretch ? ed.stretchSeconds : ed.moveSeconds;
        }
        updateStatus();
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragNote < 0 || !selected.count(dragNote)) return;
        dragging = true;
        if (timing.getToggleState()) {
            const auto a = plotArea();
            double secs = e.getDistanceFromDragStartX() / std::max(1.0f, a.getWidth()) * pe.seconds;
            if (!e.mods.isAltDown()) secs = std::round(secs / 0.01) * 0.01; // 10 ms steps (Alt = free)
            for (int i : selected) {
                auto& ed = pe.edits[static_cast<size_t>(i)];
                if (dragStretch) {
                    const auto& n = pe.notes[static_cast<size_t>(i)];
                    const double len = static_cast<double>(n.end - n.begin) * pe.pitch.hopSeconds;
                    ed.stretchSeconds = std::max(0.03 - len, dragStart[i] + secs);
                } else {
                    ed.moveSeconds = std::clamp(dragStart[i] + secs, -10.0, 10.0);
                }
            }
            changed();
            return;
        }
        const double cents = -e.getDistanceFromDragStartY() / pxPerCent();
        // Snap by the grabbed note: the others move by the same amount.
        double moved = dragStart[dragNote] + cents;
        if (!e.mods.isAltDown()) moved = nearestStep(pe.notes[static_cast<size_t>(dragNote)].cents + moved) - pe.notes[static_cast<size_t>(dragNote)].cents;
        const double delta = moved - dragStart[dragNote];
        for (int i : selected) pe.edits[static_cast<size_t>(i)].shiftCents = dragStart[i] + delta;
        changed();
    }
    void mouseUp(const juce::MouseEvent&) override { dragNote = -1; }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int hit = noteAt(e.position);
        if (hit < 0) return;
        auto& ed = pe.edits[static_cast<size_t>(hit)];
        ed.flatten = ed.flatten > 0.5 ? 0.0 : 1.0;
        changed();
    }
    bool keyPressed(const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress('a', juce::ModifierKeys::commandModifier, 0)) {
            for (size_t i = 0; i < pe.notes.size(); ++i) selected.insert(static_cast<int>(i));
            updateStatus();
            repaint();
            return true;
        }
        const bool up = k.getKeyCode() == juce::KeyPress::upKey, down = k.getKeyCode() == juce::KeyPress::downKey;
        const bool left = k.getKeyCode() == juce::KeyPress::leftKey, right = k.getKeyCode() == juce::KeyPress::rightKey;
        if ((left || right) && !selected.empty()) { // 10 ms, or 1 ms with Alt
            const double d = (k.getModifiers().isAltDown() ? 0.001 : 0.01) * (right ? 1 : -1);
            for (int i : selected) pe.edits[static_cast<size_t>(i)].moveSeconds += d;
            changed();
            return true;
        }
        if ((up || down) && !selected.empty()) {
            for (int i : selected) { // one scale step (or 10 cents with Alt)
                auto& ed = pe.edits[static_cast<size_t>(i)];
                const double now = pe.notes[static_cast<size_t>(i)].cents + ed.shiftCents;
                if (k.getModifiers().isAltDown()) ed.shiftCents += up ? 10 : -10;
                else ed.shiftCents = stepFrom(now, up ? 1 : -1) - pe.notes[static_cast<size_t>(i)].cents;
            }
            changed();
            return true;
        }
        return false;
    }

    // Timing edits from a guide vocal on another track; false when it plays nothing here.
    bool alignTo(int guideTrack)
    {
        const int t = session.project.indexOf(trackId);
        ohm::AudioData guide;
        juce::String err;
        if (t < 0 || !session.guideAudio(t, clipIndex, guideTrack, pe, guide, err)) {
            if (err.isNotEmpty()) warn("Pitch Editor", err);
            return false;
        }
        const auto which = selected.empty() ? std::vector<int>{} : std::vector<int>(selected.begin(), selected.end());
        pe.edits = ohm::alignToGuide(*pe.audio, pe.pitch, pe.notes, pe.edits, guide, which);
        timing.setToggleState(true, juce::dontSendNotification);
        changed();
        status.setText("Lined up with " + theme::utf8(session.project.tracks[static_cast<size_t>(guideTrack)].name)
                           + ". Fix any note by hand, then Apply.", juce::dontSendNotification);
        return true;
    }
    const Session::PitchEdit& edit() const { return pe; }

    bool applyNow()
    {
        const int t = session.project.indexOf(trackId);
        juce::String err;
        if (t < 0 || !session.applyPitchEdit(t, clipIndex, pe, err)) {
            if (err.isNotEmpty()) warn("Pitch Editor", err);
            return false;
        }
        status.setText("Applied. Play the song to hear it; you can keep editing.", juce::dontSendNotification);
        return true;
    }

private:
    juce::Rectangle<float> plotArea() const { return getLocalBounds().withTrimmedTop(80).withTrimmedBottom(26).reduced(8, 0).toFloat(); }
    double pxPerCent() const { return plotArea().getHeight() / std::max(1.0, hi - lo); }
    float yAt(double cents) const { const auto a = plotArea(); return a.getBottom() - static_cast<float>((cents - lo) * pxPerCent()); }
    float xAt(double seconds) const
    {
        const auto a = plotArea();
        return a.getX() + static_cast<float>((seconds - pe.offset) / std::max(0.01, pe.seconds)) * a.getWidth();
    }
    juce::Rectangle<float> blob(int i) const
    {
        const auto& n = pe.notes[static_cast<size_t>(i)];
        const auto& e = pe.edits[static_cast<size_t>(i)];
        const float x0 = xAt(warp.toOutput(static_cast<double>(n.begin) * pe.pitch.hopSeconds));
        const float x1 = xAt(warp.toOutput(static_cast<double>(n.end) * pe.pitch.hopSeconds));
        const float h = std::clamp(12.0f + static_cast<float>(e.gainDb) * 0.8f, 4.0f, 24.0f);
        return {x0, yAt(n.cents + e.shiftCents + pe.voice.pitchCents) - h / 2, std::max(3.0f, x1 - x0), h};
    }
    int noteAt(juce::Point<float> p) const
    {
        for (int i = static_cast<int>(pe.notes.size()); i-- > 0;) if (blob(i).expanded(0, 4).contains(p)) return i;
        return -1;
    }
    double nearestStep(double cents) const
    {
        if (steps.empty()) return cents;
        const auto it = std::lower_bound(steps.begin(), steps.end(), cents);
        if (it == steps.end()) return steps.back();
        if (it == steps.begin()) return *it;
        return (*it - cents) < (cents - *(it - 1)) ? *it : *(it - 1);
    }
    double stepFrom(double cents, int dir) const
    {
        const double here = nearestStep(cents);
        const auto it = std::lower_bound(steps.begin(), steps.end(), here - 0.5);
        if (it == steps.end()) return cents;
        const long i = std::clamp(static_cast<long>(it - steps.begin()) + dir, 0L, static_cast<long>(steps.size()) - 1);
        return steps[static_cast<size_t>(i)];
    }
    std::vector<int> targets() const
    {
        std::vector<int> v(selected.begin(), selected.end());
        if (v.empty()) for (size_t i = 0; i < pe.notes.size(); ++i) v.push_back(static_cast<int>(i));
        return v;
    }
    void snapToScale()
    {
        for (int i : targets()) {
            auto& ed = pe.edits[static_cast<size_t>(i)];
            const double c = pe.notes[static_cast<size_t>(i)].cents;
            ed.shiftCents = nearestStep(c + ed.shiftCents) - c;
        }
        changed();
    }
    void recompute()
    {
        curves = ohm::noteEditCurves(pe.pitch, pe.notes, pe.edits);
        warp = ohm::timeWarpFromEdits(pe.pitch, pe.notes, pe.edits, static_cast<double>(pe.audio->frames()) / pe.audio->sampleRate);
    }
    void showVoice()
    {
        formant.setValue(pe.voice.formantSemitones, juce::dontSendNotification);
        voicePitch.setValue(pe.voice.pitchCents / 100.0, juce::dontSendNotification);
        int match = -1;
        const auto& presets = ohm::voicePresets();
        for (size_t i = 0; i < presets.size(); ++i)
            if (std::fabs(presets[i].voice.formantSemitones - pe.voice.formantSemitones) < 0.01 && std::fabs(presets[i].voice.pitchCents - pe.voice.pitchCents) < 1.0)
                match = static_cast<int>(i);
        if (match >= 0) voice.setSelectedItemIndex(match, juce::dontSendNotification);
        else voice.setText("Voice: Custom", juce::dontSendNotification);
    }
    void changed()
    {
        recompute();
        updateStatus();
        repaint();
    }
    void updateStatus()
    {
        juce::String s;
        if (selected.size() == 1) {
            const int i = *selected.begin();
            const auto& n = pe.notes[static_cast<size_t>(i)];
            const auto& e = pe.edits[static_cast<size_t>(i)];
            const double now = n.cents + e.shiftCents;
            const double off = now - nearestStep(now);
            s << "Note " << (i + 1) << theme::dot << (std::fabs(off) < 3 ? juce::String("on the scale")
                                                                    : juce::String(juce::roundToInt(std::abs(off))) + " cents " + (off > 0 ? "above" : "below") + " the scale");
            if (std::fabs(e.shiftCents) > 0.5) s << theme::dot << "moved " << (e.shiftCents > 0 ? "+" : "") << juce::String(juce::roundToInt(e.shiftCents)) << " cents";
            if (e.flatten > 0.5) s << theme::dot << "drift flattened";
            if (std::fabs(e.vibrato - 1.0) > 0.01) s << theme::dot << "vibrato x" << juce::String(e.vibrato, 1);
            if (std::fabs(e.gainDb) > 0.01) s << theme::dot << (e.gainDb > 0 ? "+" : "") << juce::String(juce::roundToInt(e.gainDb)) << " dB";
            if (std::fabs(e.moveSeconds) > 0.0005) s << theme::dot << juce::String(juce::roundToInt(e.moveSeconds * 1000)) << " ms " << (e.moveSeconds > 0 ? "later" : "earlier");
            if (std::fabs(e.stretchSeconds) > 0.0005) s << theme::dot << juce::String(juce::roundToInt(std::abs(e.stretchSeconds) * 1000)) << " ms " << (e.stretchSeconds > 0 ? "longer" : "shorter");
        } else if (selected.size() > 1) {
            s << static_cast<int>(selected.size()) << " notes selected. Drag to move them together; the buttons change all of them.";
        } else if (timing.getToggleState()) {
            s << "Timing: drag a note sideways to move it (10 ms steps, Alt = free), drag its right edge to make it longer or shorter, "
              << "Left/Right = 10 ms. The gaps between the notes give or take the time.";
        } else {
            s << static_cast<int>(pe.notes.size()) << " notes. Drag a note to move it (snaps to the scale, Alt = free), double-click to flatten its drift, "
              << "Up/Down = one scale step. The buttons work on the selected notes, or on all when none is selected.";
        }
        status.setText(s, juce::dontSendNotification);
    }

    Session& session;
    std::string trackId;
    int clipIndex;
    Session::PitchEdit pe;
    ohm::NoteEditCurves curves;
    ohm::TimeWarp warp;
    std::vector<double> steps;
    std::vector<std::pair<double, juce::String>> labels;
    double rootCents = 0, lo = -1200, hi = 1200;
    std::set<int> selected;
    std::map<int, double> dragStart;
    int dragNote = -1;
    bool dragging = false, dragStretch = false;
    juce::TextButton timing{"Timing"}, align{"Align to Guide..."};
    juce::ComboBox voice;
    juce::Slider formant, voicePitch;
    juce::Label formantLabel, pitchLabel;
    juce::TextButton snap{"Snap to Scale"}, flatten{"Flatten Drift"}, quieter{"-3 dB"}, louder{"+3 dB"}, reset{"Reset"}, apply{"Apply"};
    juce::ComboBox vibrato;
    juce::Label status;
};

// ------------------------------------------------------------------ speak text

class SpeechDialog final : public juce::Component, private juce::Timer {
public:
    explicit SpeechDialog(Session& s) : session(s)
    {
        text.setMultiLine(true, true);
        text.setReturnKeyStartsNewLine(true);
        text.setFont(juce::FontOptions(16.0f));
        text.setTextToShowWhenEmpty("Type what to say. Commas pause, a question mark rises at the end.", theme::mute);
        addAndMakeVisible(text);
        voice.onChange = [this] { voiceChanged(); };
        addAndMakeVisible(language);
        addAndMakeVisible(voice);
        auto slider = [this](juce::Slider& sl, juce::Label& lab, const char* name, double lo, double hi, double def, double step, const char* suffix) {
            sl.setSliderStyle(juce::Slider::LinearHorizontal);
            sl.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
            sl.setRange(lo, hi, step);
            sl.setValue(def, juce::dontSendNotification);
            sl.setDoubleClickReturnValue(true, def);
            sl.setTextValueSuffix(suffix);
            lab.setText(name, juce::dontSendNotification);
            lab.setColour(juce::Label::textColourId, theme::mute);
            addAndMakeVisible(sl);
            addAndMakeVisible(lab);
        };
        slider(rate, rateLabel, "Speed", 0.5, 2.0, 1.0, 0.05, "x");
        slider(pitch, pitchLabel, "Pitch", -12.0, 12.0, 0.0, 0.5, " st");
        slider(expression, expressionLabel, "Expression", 0.0, 2.0, 1.0, 0.05, "");
        expression.setTooltip("0 = one pitch (robot), 1 = natural, 2 = lively. The natural voices find their own expression.");
        add.onClick = [this] { addToSong(); };
        add.setColour(juce::TextButton::buttonColourId, theme::brass);
        add.setColour(juce::TextButton::textColourOffId, theme::bg);
        addAndMakeVisible(add);
        listen.onClick = [this] {
            if (session.preview.isPlaying()) { session.preview.stop(); showListen(); return; }
            withAudio([this](std::shared_ptr<const ohm::AudioData> audio) { session.preview.play(std::move(audio)); showListen(); });
        };
        addAndMakeVisible(listen);
        voices.onClick = [this] { voicesClicked(); };
        addChildComponent(voices);
        addChildComponent(progressBar);
        note.setColour(juce::Label::textColourId, theme::mute);
        note.setFont(juce::FontOptions(12.0f));
        note.setMinimumHorizontalScale(0.8f);
        addAndMakeVisible(note);
        fillVoices(session.naturalVoices.installed() ? "woman-1" : "Woman");
        setSize(640, 400);
    }
    ~SpeechDialog() override
    {
        session.preview.stop();
        session.naturalVoices.cancel();
        session.naturalVoices.unload();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(10);
        auto bottom = r.removeFromBottom(30);
        add.setBounds(bottom.removeFromRight(130));
        bottom.removeFromRight(8);
        listen.setBounds(bottom.removeFromRight(90));
        bottom.removeFromRight(8);
        voices.setBounds(bottom.removeFromLeft(std::min(250, bottom.getWidth())));
        r.removeFromBottom(6);
        auto info = r.removeFromBottom(34);
        note.setBounds(info);
        progressBar.setBounds(info.reduced(0, 6));
        r.removeFromBottom(4);
        auto row = [&r] { auto x = r.removeFromBottom(26); r.removeFromBottom(4); return x; };
        auto r3 = row(), r2 = row(), r1 = row();
        expressionLabel.setBounds(r3.removeFromLeft(80)); expression.setBounds(r3);
        pitchLabel.setBounds(r2.removeFromLeft(80)); pitch.setBounds(r2);
        rateLabel.setBounds(r1.removeFromLeft(80)); rate.setBounds(r1);
        auto top = r.removeFromTop(26);
        voice.setBounds(top.removeFromLeft(200));
        top.removeFromLeft(8);
        language.setBounds(top.removeFromLeft(270));
        r.removeFromTop(8);
        text.setBounds(r);
    }
    void paint(juce::Graphics& g) override { g.fillAll(theme::bg); }

private:
    static constexpr ohm::SpeechVoice kFormantVoices[] = {ohm::SpeechVoice::Woman, ohm::SpeechVoice::Man, ohm::SpeechVoice::Child, ohm::SpeechVoice::Elder};
    static constexpr int kFormantId = 100; // item ids: natural voices from 1, the built-in ones from here

    // The voice list with this voice chosen (a natural voice's id or a built-in voice's name).
    void fillVoices(const juce::String& choose)
    {
        voice.clear(juce::dontSendNotification);
        int id = kFormantId;
        const bool have = session.naturalVoices.installed();
        if (have) {
            voice.addSectionHeading("Natural");
            int k = 1;
            for (const auto& v : ohm::naturalVoices()) {
                if (choose == v.id) id = k;
                voice.addItem(v.name, k++);
            }
            voice.addSectionHeading("Built-in (synthetic)");
        }
        for (int i = 0; i < 4; ++i) {
            const juce::String name = ohm::speechVoiceName(kFormantVoices[i]);
            if (choose == name) id = kFormantId + i;
            voice.addItem(name, kFormantId + i);
        }
        voice.setSelectedId(id, juce::dontSendNotification);
        voices.setVisible(NaturalVoices::supported());
        voices.setButtonText(have ? "Remove Natural Voices..." : "Get Natural Voices (" + juce::String((NaturalVoices::downloadBytes() + 500000) / 1000000) + " MB)...");
        voiceChanged();
    }
    bool natural() const { return voice.getSelectedId() > 0 && voice.getSelectedId() < kFormantId; }
    std::string languageChosen() const
    {
        const int i = language.getSelectedItemIndex();
        return i >= 0 && i < static_cast<int>(languageCodes.size()) ? languageCodes[static_cast<size_t>(i)] : std::string("id");
    }
    void voiceChanged()
    {
        const auto keep = languageChosen();
        language.clear(juce::dontSendNotification);
        languageCodes.clear();
        auto item = [this](const char* code, const char* name) { languageCodes.push_back(code); language.addItem(theme::utf8(name), static_cast<int>(languageCodes.size())); };
        if (natural()) for (const auto& l : ohm::naturalLanguages()) item(l.code, l.name);
        else for (const auto l : ohm::allLanguages()) item(ohm::languageCode(l), ohm::languageName(l));
        const auto at = std::find(languageCodes.begin(), languageCodes.end(), keep);
        language.setSelectedItemIndex(at == languageCodes.end() ? 0 : static_cast<int>(at - languageCodes.begin()), juce::dontSendNotification);
        expression.setEnabled(!natural());
        expressionLabel.setEnabled(!natural());
        showHint();
    }
    void showHint()
    {
        say(natural() ? "A neural voice, made on this computer. <laugh>, <breath> and <sigh> in the text are acted out. Type Japanese in Japanese script."
            : NaturalVoices::supported() && !session.naturalVoices.installed()
                ? "A synthetic voice made from rules. Get the natural voices for speech that sounds like a person, in 31 languages."
                : "A synthetic voice made from rules: clear, not natural. English is basic.");
    }
    void say(const juce::String& s) { note.setText(s, juce::dontSendNotification); }

    // Speaks the text with the settings shown, then hands the audio over; asking
    // again for the same (Listen, then Add to Song) reuses it.
    void withAudio(std::function<void(std::shared_ptr<const ohm::AudioData>)> use)
    {
        if (session.naturalVoices.busy()) return;
        const auto words = text.getText().toStdString();
        const juce::String wanted = juce::String(voice.getSelectedId()) + "/" + juce::String(languageChosen()) + "/" + juce::String(rate.getValue()) + "/"
                                  + juce::String(pitch.getValue()) + "/" + juce::String(natural() ? 0.0 : expression.getValue()) + "/" + text.getText();
        if (made && wanted == madeFrom) { use(made); return; }
        if (!natural()) {
            auto st = formantSettings();
            made = std::make_shared<ohm::AudioData>(ohm::speak(words, st));
            madeFrom = wanted;
            if (made->frames() == 0) { made = nullptr; warn("Speak Text", "There are no words to speak."); return; }
            use(made);
            return;
        }
        juce::Component::SafePointer<SpeechDialog> safe(this);
        setWorking("Speaking");
        session.naturalVoices.speak(words, naturalSettings(), [safe](float f) { if (safe) safe->progressValue = f; },
            [safe, use, wanted](std::shared_ptr<ohm::AudioData> audio, juce::String error) {
                if (!safe) return;
                safe->setWorking({});
                if (!audio) { if (error != "Cancelled.") warn("Speak Text", error); return; }
                safe->made = audio;
                safe->madeFrom = wanted;
                use(audio);
            });
    }
    ohm::SpeechSettings formantSettings() const
    {
        ohm::SpeechSettings st;
        ohm::languageFromCode(languageChosen(), st.language);
        st.voice = kFormantVoices[std::clamp(voice.getSelectedId() - kFormantId, 0, 3)];
        st.rate = rate.getValue();
        st.pitch = pitch.getValue();
        st.expression = expression.getValue();
        return st;
    }
    NaturalSpeechSettings naturalSettings() const
    {
        NaturalSpeechSettings st;
        st.language = languageChosen();
        st.voice = ohm::naturalVoices()[static_cast<size_t>(std::clamp(voice.getSelectedId() - 1, 0, static_cast<int>(ohm::naturalVoices().size()) - 1))].id;
        st.rate = rate.getValue();
        st.pitch = pitch.getValue();
        return st;
    }
    void addToSong()
    {
        // What the track keeps is what was asked for now, not what the dialog shows later.
        const auto words = text.getText().toStdString();
        ohm::Json details = ohm::Json::object();
        details.set("language", languageChosen());
        details.set("rate", rate.getValue());
        details.set("pitch", pitch.getValue());
        std::string name;
        if (natural()) {
            const auto id = naturalSettings().voice;
            name = ohm::findNaturalVoice(id)->name;
            details.set("engine", "natural");
            details.set("voice", id);
        } else {
            name = ohm::speechVoiceName(formantSettings().voice);
            details.set("voice", name);
            details.set("expression", expression.getValue());
        }
        withAudio([this, words, details, name](std::shared_ptr<const ohm::AudioData> audio) {
            session.preview.stop();
            showListen();
            juce::String err;
            if (!session.addSpeechAudio(words, std::move(audio), name, details, err)) { warn("Speak Text", err); return; }
            say("Added as a new track at the playhead.");
        });
    }

    void voicesClicked()
    {
        juce::Component::SafePointer<SpeechDialog> safe(this);
        if (session.naturalVoices.busy()) { session.naturalVoices.cancel(); return; }
        if (session.naturalVoices.installed()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon).withTitle("Remove Natural Voices")
                    .withMessage("Speech already in your songs stays. You can download the voices again at any time.").withButton("Remove").withButton("Cancel"),
                [safe](int button) {
                    if (!safe || button != 1) return;
                    safe->session.naturalVoices.remove();
                    safe->fillVoices("Woman");
                });
            return;
        }
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon).withTitle("Get Natural Voices")
                .withMessage("Ten voices in 31 languages, downloaded once (" + juce::String((NaturalVoices::downloadBytes() + 500000) / 1000000)
                             + " MB). They speak on this computer: your text is not sent anywhere.\n\n" + NaturalVoices::licenseSummary())
                .withButton("Agree and Download").withButton("Read the License").withButton("Cancel"),
            [safe](int button) {
                if (!safe) return;
                if (button == 2) juce::URL(NaturalVoices::licenseUrl()).launchInDefaultBrowser();
                if (button != 1) return;
                safe->setWorking("Downloading");
                safe->session.naturalVoices.download([safe](float f) { if (safe) safe->progressValue = f; },
                    [safe](bool ok, juce::String error) {
                        if (!safe) return;
                        safe->setWorking({});
                        if (!ok) { if (error != "Cancelled.") warn("Natural Voices", error); return; }
                        safe->fillVoices("woman-1");
                        safe->say("The natural voices are ready.");
                    });
            });
    }

    // Shows the progress bar while a background job runs ({} = done).
    void setWorking(const juce::String& what)
    {
        const bool on = what.isNotEmpty();
        progressValue = 0;
        progressBar.setTextToDisplay(what + "...");
        progressBar.setVisible(on);
        note.setVisible(!on);
        for (juce::Component* c : {static_cast<juce::Component*>(&add), static_cast<juce::Component*>(&listen), static_cast<juce::Component*>(&voice), static_cast<juce::Component*>(&language)})
            c->setEnabled(!on);
        voices.setButtonText(on ? "Cancel" : session.naturalVoices.installed() ? "Remove Natural Voices..."
                                           : "Get Natural Voices (" + juce::String((NaturalVoices::downloadBytes() + 500000) / 1000000) + " MB)...");
    }
    void showListen()
    {
        const bool playing = session.preview.isPlaying();
        listen.setButtonText(playing ? "Stop" : "Listen");
        if (playing) startTimerHz(10); else stopTimer();
    }
    void timerCallback() override { showListen(); }

    Session& session;
    juce::TextEditor text;
    juce::ComboBox language, voice;
    std::vector<std::string> languageCodes; // of the items in `language`
    juce::Slider rate, pitch, expression;
    juce::Label rateLabel, pitchLabel, expressionLabel, note;
    juce::TextButton add{"Add to Song"}, listen{"Listen"}, voices;
    double progressValue = 0;
    juce::ProgressBar progressBar{progressValue};
    std::shared_ptr<const ohm::AudioData> made; // the last audio and what it was made from
    juce::String madeFrom;
};

} // namespace

void openTakes(Session& session, int track, int clip)
{
    const auto& t = session.project.tracks[static_cast<size_t>(track)];
    launch(new TakesEditor(session, track, clip), "Takes" + theme::dot + theme::utf8(t.name));
}

void openPitchEditor(Session& session, int track, int clip)
{
    juce::String err;
    auto editor = makePitchEditor(session, track, clip, err);
    if (!editor) { warn("Pitch Editor", err.isNotEmpty() ? err : juce::String("This clip cannot be edited.")); return; }
    launch(editor.release(), "Pitch Editor" + theme::dot + theme::utf8(session.project.tracks[static_cast<size_t>(track)].name));
}

void openSpeech(Session& session)
{
    launch(new SpeechDialog(session), "Speak Text");
}

void closeAll()
{
    for (auto& w : windows()) if (w != nullptr) delete w.getComponent();
    windows().clear();
}

std::unique_ptr<juce::Component> makeSpeechDialog(Session& session)
{
    return std::make_unique<SpeechDialog>(session);
}

std::unique_ptr<juce::Component> makeTakesEditor(Session& session, int track, int clip)
{
    return std::make_unique<TakesEditor>(session, track, clip);
}

std::unique_ptr<juce::Component> makePitchEditor(Session& session, int track, int clip, juce::String& error)
{
    Session::PitchEdit pe;
    if (!session.beginPitchEdit(track, clip, pe, error)) return nullptr;
    return std::make_unique<PitchEditor>(session, track, clip, std::move(pe));
}

} // namespace vocaleditors
