#include "TimelineView.h"
#include "Platform.h"

#include "VocalEditors.h"

#include "ohm/Takes.h"

#include <algorithm>
#include <cmath>
#include <functional>

// Lyrics: typed as text, split into syllables and laid on the track's notes in order.
static void editLyrics(Session& s, int track)
{
    const auto& t = s.project.tracks[static_cast<size_t>(track)];
    std::vector<const ohm::Note*> order;
    for (const auto& n : t.notes) order.push_back(&n);
    std::stable_sort(order.begin(), order.end(), [](const ohm::Note* a, const ohm::Note* b) { return a->start < b->start; });
    juce::String current;
    for (const auto* n : order) if (!n->lyric.empty()) current << (current.isEmpty() ? "" : " ") << juce::String::fromUTF8(n->lyric.c_str());
    auto* w = new juce::AlertWindow("Lyrics", juce::String::fromUTF8(
        "Type the words to sing. Each syllable goes on the next note, in order. In Bahasa Indonesia "
        "write \xc3\xa9 for an open e. A - on its own holds the vowel over one more note."),
        juce::MessageBoxIconType::NoIcon);
    auto* editor = new juce::TextEditor("Lyrics");
    editor->setMultiLine(true, true);
    editor->setReturnKeyStartsNewLine(true);
    editor->setFont(juce::FontOptions(16.0f));
    editor->setText(current, false);
    editor->setSize(480, 120);
    w->addCustomComponent(editor);
    juce::StringArray langs;
    for (auto l : ohm::allLanguages()) langs.add(ohm::languageName(l));
    w->addComboBox("language", langs, "Language");
    const auto& all = ohm::allLanguages();
    const auto current_ = std::find(all.begin(), all.end(), s.lyricsLanguage(track));
    w->getComboBoxComponent("language")->setSelectedItemIndex(static_cast<int>(current_ - all.begin()), juce::dontSendNotification);
    w->addButton("Sing these words", 1);
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    const juce::String trackId = juce::String(t.id);
    w->enterModalState(true, juce::ModalCallbackFunction::create([w, editor, &s, trackId](int r) {
        std::unique_ptr<juce::TextEditor> owned(editor); // custom components are not owned by the window
        w->removeCustomComponent(0);
        if (r != 1) return;
        const int i = s.project.indexOf(trackId.toStdString());
        const int li = w->getComboBoxComponent("language")->getSelectedItemIndex();
        const auto lang = li >= 0 && li < static_cast<int>(ohm::allLanguages().size()) ? ohm::allLanguages()[static_cast<size_t>(li)] : ohm::Language::Indonesian;
        if (i >= 0) s.setLyrics(i, owned->getText().toStdString(), lang);
    }), true);
    editor->grabKeyboardFocus();
}

static void captureFailed(const juce::String& why)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                     .withTitle("Capture Anything").withMessage(why).withButton("OK"), nullptr);
}

// A small dialog that asks for a name.
static void askName(const juce::String& title, const juce::String& initial, std::function<void(const std::string&)> done)
{
    auto* w = new juce::AlertWindow(title, "", juce::MessageBoxIconType::NoIcon);
    w->addTextEditor("name", initial, "Name");
    w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    w->enterModalState(true, juce::ModalCallbackFunction::create([w, done = std::move(done)](int r) {
        const auto text = w->getTextEditorContents("name").trim();
        if (r == 1 && text.isNotEmpty()) done(text.toStdString());
    }), true);
}

// ------------------------------------------------------------------ edit commands

static constexpr int kEditBase = 900;

static juce::String shortcut(int key, bool shift = false)
{
    return juce::KeyPress(key, juce::ModifierKeys::commandModifier | (shift ? juce::ModifierKeys::shiftModifier : 0), 0).getTextDescriptionWithIcons();
}

// The arrange view's edit commands; `here` adds the commands that act where the mouse is.
static void addEditItems(juce::PopupMenu& m, Session& s, bool here)
{
    const bool sel = s.hasRegion;
    auto item = [&](int id, const juce::String& text, bool enabled, const juce::String& keys = {}) {
        juce::PopupMenu::Item it(text);
        it.itemID = kEditBase + id;
        it.isEnabled = enabled;
        it.shortcutKeyDescription = keys;
        m.addItem(std::move(it));
    };
    item(1, "Cut", sel, shortcut('X'));
    item(2, "Copy", sel, shortcut('C'));
    item(3, "Paste at Playhead", s.canPaste(), shortcut('V'));
    if (here) item(4, "Paste Here", s.canPaste());
    item(5, "Duplicate", sel, shortcut('D'));
    item(6, "Delete", sel, juce::KeyPress(juce::KeyPress::backspaceKey).getTextDescriptionWithIcons());
    m.addSeparator();
    item(7, "Split Clips at Playhead", true, shortcut('T'));
    item(8, "Split Clips at Selection Edges", sel);
    m.addSeparator();
    item(9, "Loop Selection", sel);
    item(10, "Select All", !s.project.tracks.empty(), shortcut('A'));
    m.addSeparator();
    item(11, here ? "Insert an Empty Bar Here" : "Insert an Empty Bar at the Playhead", true);
    if (sel) {
        const double beats = s.region.length();
        const juce::String len = std::fmod(beats, 4.0) < 1e-6 ? juce::String(static_cast<int>(beats / 4.0)) + (beats > 4.0 ? " bars" : " bar")
                                                              : juce::String(beats, 2) + " beats";
        item(12, "Insert Empty Space Before the Selection (" + len + ")", true);
        item(13, "Delete the Selection's Time (close the gap)", true);
    }
    m.addSeparator();
    item(14, "Name the Selection...   a region on instrument tracks", s.selectionHasInstrumentTrack());
}

static void runEditItem(Session& s, int r, int track, double beat)
{
    switch (r - kEditBase) {
        case 1: s.cutRegion(); break;
        case 2: s.copyRegion(); break;
        case 3: s.pasteAtPlayhead(); break;
        case 4: s.pasteAt(track, std::max(0.0, ohm::snapBeat(beat, s.grid > 0 ? s.grid : 0.25))); break;
        case 5: s.duplicateRegion(); break;
        case 6: s.deleteRegion(); break;
        case 7: s.splitAtPlayhead(); break;
        case 8: s.splitRegionEdges(); break;
        case 9: s.loopRegion(); break;
        case 10: s.selectAll(); break;
        case 11: s.insertSpace(std::floor((beat >= 0 ? beat : s.engine.position()) / 4.0 + 1e-9) * 4.0, 4.0); break;
        case 12: if (s.hasRegion) s.insertSpace(s.region.from, s.region.length()); break;
        case 13: s.deleteRegionTime(); break;
        case 14: askName("Name the Selection", "Verse", [&s](const std::string& n) { s.nameSelection(n); }); break;
        default: break;
    }
}

// The edit menu; beat < 0 = not opened from a place on the lanes.
static void editMenu(Session& s, juce::Component* target, int track, double beat)
{
    juce::PopupMenu m;
    addEditItems(m, s, beat >= 0);
    auto options = juce::PopupMenu::Options();
    if (target) options = options.withTargetComponent(target);
    m.showMenuAsync(options, [&s, track, beat](int r) { if (r >= kEditBase) runEditItem(s, r, track, beat); });
}

// ------------------------------------------------------------------ header

class TimelineView::Header final : public juce::Component {
public:
    Header(Session& s, int idx) : session(s), index(idx)
    {
        name.setEditable(false, true, false);
        name.setColour(juce::Label::textColourId, theme::ink);
        name.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        name.onTextChange = [this] {
            const std::string text = name.getText().toStdString();
            session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].name = text; });
        };
        addAndMakeVisible(name);

        widgets::fillInstrumentCombo(instrument, &session.project);
        comboSignature = widgets::instrumentComboSignature(session.project);
        instrument.onChange = [this] {
            const std::string id = widgets::instrumentFromItemId(instrument.getSelectedId(), &session.project);
            if (id == track().instrument) return;
            const std::string oldName = session.instrumentFor(track()).name, newName = session.instrumentFor(id).name;
            session.edit([&](ohm::Project& p) {
                auto& t = p.tracks[static_cast<size_t>(index)];
                if (t.name == oldName) t.name = newName; // keep custom names
                t.instrument = id;
            });
        };
        instrument.setWantsKeyboardFocus(false);
        addAndMakeVisible(instrument);

        widgets::styleToggle(muteButton, juce::Colour(0xff5aa9ff));
        widgets::styleToggle(soloButton, theme::brass);
        widgets::styleToggle(armButton, theme::red);
        muteButton.onClick = [this] { const bool v = muteButton.getToggleState(); session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].mute = v; }, false); };
        soloButton.onClick = [this] { const bool v = soloButton.getToggleState(); session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].solo = v; }, false); };
        armButton.onClick = [this] { const bool v = armButton.getToggleState(); session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].armed = v; }, false); };
        muteButton.setTooltip("Mute");
        soloButton.setTooltip("Solo");
        armButton.setTooltip("Record-arm this audio track");
        addAndMakeVisible(muteButton);
        addAndMakeVisible(soloButton);
        addChildComponent(armButton);

        volume.setSliderStyle(juce::Slider::LinearBar);
        volume.setRange(0.0, 1.5, 0.01);
        volume.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        volume.setColour(juce::Slider::trackColourId, theme::brass.withAlpha(0.45f));
        volume.setTooltip("Track volume");
        volume.setWantsKeyboardFocus(false);
        volume.onDragStart = [this] { session.beginGesture(); };
        volume.onValueChange = [this] {
            const double v = volume.getValue();
            session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(index)].volume = v; }, false);
        };
        addAndMakeVisible(volume);
        refresh();
    }

    const ohm::Track& track() const { return session.project.tracks[static_cast<size_t>(index)]; }

    void refresh()
    {
        const auto& t = track();
        name.setText(theme::utf8(t.name), juce::dontSendNotification);
        const bool audio = t.kind == ohm::Track::Kind::Audio;
        instrument.setVisible(!audio);
        armButton.setVisible(audio);
        if (!audio) {
            const std::string sig = widgets::instrumentComboSignature(session.project);
            if (sig != comboSignature) { comboSignature = sig; widgets::fillInstrumentCombo(instrument, &session.project); }
            instrument.setSelectedId(widgets::instrumentItemId(t.instrument, &session.project), juce::dontSendNotification);
        }
        muteButton.setToggleState(t.mute, juce::dontSendNotification);
        soloButton.setToggleState(t.solo, juce::dontSendNotification);
        armButton.setToggleState(t.armed, juce::dontSendNotification);
        if (!volume.isMouseButtonDown()) volume.setValue(t.volume, juce::dontSendNotification);
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const bool sel = session.selected == index;
        g.fillAll(sel ? theme::panel2 : theme::panel);
        g.setColour(theme::fromHex(track().color));
        g.fillRect(0, 0, 5, getHeight());
        g.setColour(theme::line);
        g.drawHorizontalLine(getHeight() - 1, 0.0f, static_cast<float>(getWidth()));
        if (track().locked) { // a small padlock next to the buttons
            const float x = static_cast<float>(muteButton.getX() - 16), y = 7.0f;
            g.setColour(theme::brass);
            g.drawRoundedRectangle(x + 2.0f, y, 6.0f, 7.0f, 3.0f, 1.4f);
            g.fillRoundedRectangle(x, y + 4.5f, 10.0f, 7.5f, 1.5f);
        }
        if (track().kind == ohm::Track::Kind::Audio) {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(12.0f));
            g.drawText("Audio" + theme::dot + "mic / import", 12, 30, 150, 22, juce::Justification::centredLeft);
        }
        const float level = session.engine.trackLevel(index);
        const float db = ohm::PeakMeter::toDb(level);
        const float frac = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
        g.setColour(theme::green.interpolatedWith(theme::red, frac * frac));
        g.fillRect(getWidth() - 5, static_cast<int>(getHeight() * (1.0f - frac)), 3, static_cast<int>(getHeight() * frac));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced(8, 4).withTrimmedLeft(2).withTrimmedRight(4);
        auto top = r.removeFromTop(24);
        soloButton.setBounds(top.removeFromRight(24).reduced(1));
        muteButton.setBounds(top.removeFromRight(24).reduced(1));
        armButton.setBounds(top.removeFromRight(24).reduced(1));
        name.setBounds(top.withTrimmedRight(16)); // room for the padlock
        r.removeFromTop(2);
        auto bottom = r.removeFromTop(22);
        volume.setBounds(bottom.removeFromRight(62).reduced(0, 3));
        bottom.removeFromRight(6);
        instrument.setBounds(bottom);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        session.select(index);
        if (e.mods.isPopupMenu()) {
            juce::PopupMenu m;
            m.addItem(1, "Rename");
            m.addItem(2, "Duplicate");
            m.addItem(4, "Move up", index > 0);
            m.addItem(5, "Move down", index + 1 < static_cast<int>(session.project.tracks.size()));
            {
                const auto& t = track();
                const bool melodic = t.kind == ohm::Track::Kind::Instrument && !t.notes.empty() && !session.instrumentFor(t).isDrum();
                juce::PopupMenu ens;
                const auto& styles = ohm::ensembleStyles();
                for (size_t i = 0; i < styles.size(); ++i)
                    ens.addItem(100 + static_cast<int>(i), juce::String(styles[i].name) + "   " + styles[i].description, melodic);
                m.addSubMenu("Generate Ensemble Part from this Melody", ens, melodic);
                m.addItem(6, "Lyrics... (sung by the vocal instruments)", melodic);
            }
            m.addSeparator();
            m.addItem(7, "Lock (AI Compose keeps this track)", true, track().locked);
            m.addItem(8, "New Variation of this Part (AI)", !ohm::trackRole(track()).empty() && !track().locked);
            m.addSeparator();
            m.addItem(3, "Delete track");
            m.showMenuAsync(juce::PopupMenu::Options(), [this, &s = session, track = index](int r) {
                if (r == 7) { s.setLocked(track, !s.project.tracks[static_cast<size_t>(track)].locked); return; }
                if (r == 8) { s.regeneratePart(track); return; }
                if (r >= 100 && r < 100 + static_cast<int>(ohm::ensembleStyles().size())) {
                    s.generateEnsemble(track, ohm::ensembleStyles()[static_cast<size_t>(r - 100)].style);
                    return;
                }
                if (r == 6) { editLyrics(s, track); return; }
                if (r == 1) name.showEditor();
                if (r == 2) session.duplicateTrack(index);
                if (r == 3) session.removeTrack(index);
                if (r == 4) session.moveTrack(index, -1);
                if (r == 5) session.moveTrack(index, +1);
            });
        }
    }

    void updateMeter() { repaint(getWidth() - 6, 0, 6, getHeight()); }

private:
    Session& session;
    int index;
    juce::Label name;
    juce::ComboBox instrument;
    std::string comboSignature;
    juce::TextButton muteButton{"M"}, soloButton{"S"}, armButton{"R"};
    juce::Slider volume;
};

// ------------------------------------------------------------------ rows

class TimelineView::Rows final : public juce::Component {
public:
    Rows(Session& s, TimelineView& v) : session(s), view(v) {}

    std::vector<std::unique_ptr<Header>> headers;

    void rebuild()
    {
        headers.clear();
        for (size_t i = 0; i < session.project.tracks.size(); ++i) {
            headers.push_back(std::make_unique<Header>(session, static_cast<int>(i)));
            addAndMakeVisible(*headers.back());
        }
        setSize(getWidth(), std::max(1, static_cast<int>(headers.size()) * kLaneHeight));
        resized();
        repaint();
    }

    void resized() override
    {
        for (size_t i = 0; i < headers.size(); ++i)
            headers[i]->setBounds(0, static_cast<int>(i) * kLaneHeight, kHeaderWidth, kLaneHeight);
    }

    float xAt(double beat) const { return view.xAtBeat(beat); }
    double beatAt(float x) const { return view.beatAtX(x); }

    // Wheel: Cmd/Ctrl zooms around the mouse, Shift or a sideways swipe scrolls
    // along the song, a plain wheel scrolls the tracks up and down.
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (view.wheel(e, w)) return;
        juce::Component::mouseWheelMove(e, w);
    }
    void mouseMagnify(const juce::MouseEvent& e, float scale) override { view.zoomBy(scale, view.beatAtX(static_cast<float>(e.x)), static_cast<float>(e.x)); }

    void paint(juce::Graphics& g) override
    {
        const auto& p = session.project;
        const float right = static_cast<float>(getWidth());
        g.setColour(theme::bg);
        g.fillRect(kHeaderWidth, 0, getWidth() - kHeaderWidth, getHeight());
        g.reduceClipRegion(kHeaderWidth, 0, getWidth() - kHeaderWidth, getHeight()); // scrolled-off parts stay out of the header column
        // Bar lines, and beat lines when zoomed in far enough to see them.
        const double ppb = view.pixelsPerBeat();
        const int firstBar = std::max(0, static_cast<int>(std::floor(view.leftBeat / 4.0)));
        const int lastBar = std::min(p.bars, static_cast<int>(std::ceil(view.beatAtX(right) / 4.0)) + 1);
        for (int bar = firstBar; bar <= lastBar; ++bar) {
            const float x = xAt(bar * 4.0);
            g.setColour(theme::line.withAlpha(bar % 4 == 0 ? 0.9f : 0.45f));
            g.drawVerticalLine(static_cast<int>(x), 0.0f, static_cast<float>(getHeight()));
            if (ppb >= 18.0 && bar < p.bars) {
                g.setColour(theme::line.withAlpha(0.2f));
                for (int beat = 1; beat < 4; ++beat) g.drawVerticalLine(static_cast<int>(xAt(bar * 4.0 + beat)), 0.0f, static_cast<float>(getHeight()));
            }
        }
        if (p.loop) {
            g.setColour(theme::brass.withAlpha(0.06f));
            g.fillRect(juce::Rectangle<float>(xAt(p.loopStart), 0, xAt(p.loopEnd) - xAt(p.loopStart), static_cast<float>(getHeight())));
        }
        for (size_t i = 0; i < p.tracks.size(); ++i) {
            const auto& t = p.tracks[i];
            const float y0 = static_cast<float>(i * kLaneHeight);
            const juce::Colour c = theme::fromHex(t.color);
            if (static_cast<int>(i) == session.selected) {
                g.setColour(theme::ink.withAlpha(0.03f));
                g.fillRect(juce::Rectangle<float>(kHeaderWidth, y0, right - kHeaderWidth, kLaneHeight));
            }
            g.setColour(theme::line);
            g.drawHorizontalLine(static_cast<int>(y0) + kLaneHeight - 1, kHeaderWidth, right);
            for (const auto& reg : t.regions) { // named regions: a box with a name tab
                const float x = xAt(reg.start), w = std::max(6.0f, xAt(reg.end()) - x);
                const juce::Rectangle<float> box(x + 0.5f, y0 + 1.5f, w - 1.0f, kLaneHeight - 4.0f);
                g.setColour(c.withAlpha(0.10f));
                g.fillRoundedRectangle(box, 4);
                g.setColour(c.withAlpha(0.7f));
                g.drawRoundedRectangle(box, 4, 1);
                const auto tab = box.withHeight(static_cast<float>(kRegionTab));
                g.setColour(c.withAlpha(0.45f));
                g.fillRoundedRectangle(tab, 3);
                g.setColour(theme::ink);
                g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
                g.drawText(theme::utf8(reg.name), tab.reduced(4, 0), juce::Justification::centredLeft, true);
            }
            if (t.kind == ohm::Track::Kind::Instrument && !t.notes.empty()) {
                int lo = t.notes.front().degree, hi = lo;
                for (const auto& n : t.notes) { lo = std::min(lo, n.degree); hi = std::max(hi, n.degree); }
                const float span = static_cast<float>(std::max(1, hi - lo));
                g.setColour(c.withAlpha(t.mute ? 0.3f : 0.9f));
                for (const auto& n : t.notes) {
                    const float x = xAt(n.start), w = std::max(2.0f, xAt(n.end()) - x - 1);
                    const float y = y0 + 6 + (1.0f - static_cast<float>(n.degree - lo) / span) * (kLaneHeight - 18);
                    g.fillRect(x, y, w, 4.0f);
                }
            }
            for (const auto& clip : t.clips) {
                const float x = xAt(clip.start), w = std::max(4.0f, xAt(clip.start + clip.length) - x);
                juce::Rectangle<float> box(x, y0 + 4, w, kLaneHeight - 9);
                g.setColour(c.withAlpha(0.18f));
                g.fillRoundedRectangle(box, 4);
                g.setColour(c.withAlpha(0.9f));
                g.drawRoundedRectangle(box, 4, 1);
                // Waveform; a comped clip shows each part from its own take.
                const double secondsPerPixel = (clip.length * 60.0 / p.bpm) / w;
                for (const auto& part : ohm::compPlays(clip, p.bpm)) {
                    const auto& file = part.file(clip);
                    const auto& peaks = session.overview(file);
                    auto it = session.pool.find(file);
                    if (peaks.empty() || it == session.pool.end() || !it->second) continue;
                    const double sr = it->second->sampleRate;
                    const float mid = box.getCentreY(), half = box.getHeight() * 0.45f;
                    const int px0 = std::max({0, static_cast<int>(xAt(clip.start + std::max(0.0, part.from)) - x), static_cast<int>(kHeaderWidth - x)});
                    const int px1 = std::min({static_cast<int>(w), static_cast<int>(xAt(clip.start + std::min(clip.length, part.to)) - x), static_cast<int>(right - x)});
                    for (int px = px0; px < px1; ++px) {
                        const double sec = part.offsetSeconds + (px * secondsPerPixel - part.from * 60.0 / p.bpm);
                        const size_t bin = static_cast<size_t>(std::max(0.0, sec) * sr / 256.0);
                        if (bin >= peaks.size()) break;
                        const float a = std::min(1.0f, peaks[bin] * static_cast<float>(clip.gain)) * half;
                        g.drawVerticalLine(static_cast<int>(x) + px, mid - a, mid + a + 1);
                    }
                }
                drawFades(g, clip, box, c);
                if (clip.isComped() || !clip.unedited.empty()) {
                    juce::String tag;
                    if (clip.isComped()) tag << static_cast<int>(clip.takes.size()) << " takes";
                    if (!clip.unedited.empty()) tag << (tag.isEmpty() ? "" : theme::dot) << "pitch edited";
                    g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
                    g.setColour(c.brighter(0.4f));
                    g.drawText(tag, box.reduced(6, 3), juce::Justification::topLeft, true);
                }
            }
        }
        if (session.hasRegion) { // the arrange selection
            const auto& r = session.region;
            const juce::Rectangle<float> box(xAt(r.from), static_cast<float>(r.firstTrack * kLaneHeight) + 1.0f, xAt(r.to) - xAt(r.from),
                                             static_cast<float>((r.lastTrack - r.firstTrack + 1) * kLaneHeight) - 2.0f);
            g.setColour(theme::ink.withAlpha(0.10f));
            g.fillRect(box);
            g.setColour(theme::ink.withAlpha(0.75f));
            g.drawRect(box, 1.5f);
        }
    }

    // Clicking a clip selects its range; dragging it moves it (Option/Alt copies),
    // across tracks too; its edges trim. Dragging over empty lanes selects a range
    // over one or more tracks; dragging inside the selection moves or copies it.
    // Right-click for the clip's vocal tools and the edit commands.
    enum class Mode { None, Select, Move, TrimLeft, TrimRight, FadeIn, FadeOut };

    // Fades: the faded part is shaded above the curve; a dot on the clip's top
    // edge marks each fade's end and drags to change it.
    void drawFades(juce::Graphics& g, const ohm::AudioClip& clip, juce::Rectangle<float> box, juce::Colour c) const
    {
        auto shade = [&](bool in) {
            const double len = in ? clip.fadeIn : clip.fadeOut;
            if (len <= 0.0) return;
            const float xa = in ? box.getX() : xAt(clip.start + clip.length - len), xb = in ? xAt(clip.start + len) : box.getRight();
            juce::Path curve, area;
            constexpr int steps = 24;
            for (int k = 0; k <= steps; ++k) {
                const double f = static_cast<double>(k) / steps;
                const float gain = static_cast<float>(in ? std::sin(1.5707963267948966 * f) : std::cos(1.5707963267948966 * f));
                const juce::Point<float> pt(xa + (xb - xa) * static_cast<float>(f), box.getBottom() - gain * box.getHeight());
                if (k == 0) { curve.startNewSubPath(pt); area.startNewSubPath(xa, box.getY()); }
                curve.lineTo(pt);
                area.lineTo(pt);
            }
            area.lineTo(xb, box.getY());
            area.closeSubPath();
            g.setColour(theme::bg.withAlpha(0.6f));
            g.fillPath(area);
            g.setColour(c.withAlpha(0.9f));
            g.strokePath(curve, juce::PathStrokeType(1.2f));
        };
        shade(true);
        shade(false);
        g.setColour(c.brighter(0.5f));
        for (const float hx : {fadeHandleX(clip, true), fadeHandleX(clip, false)})
            g.fillEllipse(hx - 3.5f, box.getY() + 1.5f, 7.0f, 7.0f);
    }
    float fadeHandleX(const ohm::AudioClip& clip, bool in) const
    {
        return in ? std::max(xAt(clip.start) + 4.0f, xAt(clip.start + clip.fadeIn))
                  : std::min(xAt(clip.start + clip.length) - 4.0f, xAt(clip.start + clip.length - clip.fadeOut));
    }
    // FadeIn / FadeOut when the point is on a fade handle (top strip of the clip).
    Mode fadeHandleAt(int track, int clip, juce::Point<int> pos) const
    {
        const auto& c = session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
        if (pos.y - track * kLaneHeight > 4 + 12) return Mode::None;
        const float x = static_cast<float>(pos.x);
        const float in = fadeHandleX(c, true), out = fadeHandleX(c, false);
        if (std::fabs(x - in) <= 7.0f && std::fabs(x - in) <= std::fabs(x - out)) return Mode::FadeIn;
        if (std::fabs(x - out) <= 7.0f) return Mode::FadeOut;
        return Mode::None;
    }

    int clipAt(int track, float x) const
    {
        if (track < 0 || track >= static_cast<int>(session.project.tracks.size())) return -1;
        const auto& clips = session.project.tracks[static_cast<size_t>(track)].clips;
        const double beat = beatAt(x);
        for (int c = static_cast<int>(clips.size()) - 1; c >= 0; --c) {
            const auto& clip = clips[static_cast<size_t>(c)];
            if (beat >= clip.start && beat <= clip.start + clip.length) return c;
        }
        return -1;
    }
    bool inRegion(int track, double beat) const
    {
        const auto& r = session.region;
        return session.hasRegion && track >= r.firstTrack && track <= r.lastTrack && beat >= r.from && beat <= r.to;
    }
    Mode edgeAt(int track, int clip, float x) const
    {
        const auto& c = session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
        const float x1 = xAt(c.start), x2 = xAt(c.start + c.length);
        const float grip = std::min(7.0f, (x2 - x1) / 4.0f);
        if (x - x1 <= grip) return Mode::TrimLeft;
        if (x2 - x <= grip) return Mode::TrimRight;
        return Mode::None;
    }
    void selectClip(int track, int clip)
    {
        const auto& c = session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
        session.setRegion({track, track, c.start, c.start + c.length});
    }
    int trackAtY(int y) const
    {
        return std::clamp(y / kLaneHeight, 0, std::max(0, static_cast<int>(session.project.tracks.size()) - 1));
    }
    // Selections and moves snap to beats; clip edges to the piano roll's grid.
    static double snapToBeat(double beat) { return std::max(0.0, ohm::snapBeat(beat, 1.0)); }
    double snap(double beat) const { return std::max(0.0, ohm::snapBeat(beat, session.grid > 0 ? session.grid : 0.25)); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        mode = Mode::None;
        dragged = false;
        session.arrangeFocused = true;
        const int track = e.y / kLaneHeight;
        if (track < 0 || track >= static_cast<int>(session.project.tracks.size())) { session.clearRegion(); return; }
        session.select(track);
        const double beat = beatAt(static_cast<float>(e.x));
        const int c = clipAt(track, static_cast<float>(e.x));
        const int named = regionTabAt(track, e.getPosition());
        if (named >= 0) {
            if (e.mods.isPopupMenu()) { regionMenu(track, named, beat); return; }
            session.selectNamedRegion(track, named);
            anchorTrack = track;
            anchorBeat = beat;
            mode = Mode::Move; // drag the tab to move the region with its notes (Alt copies)
            base = session.project;
            baseRegion = session.region;
            return;
        }
        if (e.mods.isPopupMenu()) {
            if (c >= 0) {
                if (!inRegion(track, beat)) selectClip(track, c);
                clipMenu(track, c, beat);
            } else {
                if (!inRegion(track, beat)) session.clearRegion();
                editMenu(session, nullptr, track, beat);
            }
            return;
        }
        anchorTrack = track;
        anchorBeat = beat;
        if (c >= 0) {
            const Mode fade = fadeHandleAt(track, c, e.getPosition());
            if (fade != Mode::None) {
                mode = fade;
                trimClip = c;
                selectClip(track, c);
                base = session.project;
                return;
            }
            const Mode edge = edgeAt(track, c, static_cast<float>(e.x));
            if (edge != Mode::None) {
                mode = edge;
                trimClip = c;
                selectClip(track, c);
                base = session.project;
                return;
            }
            if (!inRegion(track, beat)) selectClip(track, c);
            mode = Mode::Move;
        } else if (inRegion(track, beat)) {
            mode = Mode::Move;
        } else {
            mode = Mode::Select;
            return;
        }
        base = session.project;
        baseRegion = session.region;
    }
    // Double-click a clip: its takes when it has some, else the pitch editor.
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        const int track = e.y / kLaneHeight;
        if (const int named = regionTabAt(track, e.getPosition()); named >= 0) { renameRegion(track, named); return; }
        const int c = clipAt(track, static_cast<float>(e.x));
        if (c < 0) return;
        if (session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(c)].isComped()) vocaleditors::openTakes(session, track, c);
        else vocaleditors::openPitchEditor(session, track, c);
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (mode == Mode::None || (!dragged && e.getDistanceFromDragStart() < 4)) return;
        // Near an edge the song scrolls along with the drag.
        if (e.x > getWidth() - 16) view.scrollBy(view.visibleBeats() * 0.03);
        else if (e.x < kHeaderWidth + 16 && e.x >= kHeaderWidth - 40) view.scrollBy(-view.visibleBeats() * 0.03);
        const double beat = beatAt(static_cast<float>(e.x));
        const int track = trackAtY(e.y);
        if (mode == Mode::Select) {
            dragged = true;
            const double a = snapToBeat(std::min(anchorBeat, beat)), z = snapToBeat(std::max(anchorBeat, beat));
            if (z - a >= ohm::kMinRegionBeats) session.setRegion({std::min(anchorTrack, track), std::max(anchorTrack, track), a, z});
            return;
        }
        if (!dragged) { session.beginGesture(); dragged = true; }
        if (mode == Mode::Move) {
            const int dt = track - anchorTrack;
            const double db = snapToBeat(baseRegion.from + (beat - anchorBeat)) - baseRegion.from;
            const bool copy = e.mods.isAltDown();
            ohm::Selection next = baseRegion;
            session.edit([&](ohm::Project& p) { p = base; next = ohm::moveSelection(p, baseRegion, dt, db, copy); }, false);
            session.setRegion(next);
            session.select(next.firstTrack);
            return;
        }
        if (mode == Mode::FadeIn || mode == Mode::FadeOut) {
            const auto& o = base.tracks[static_cast<size_t>(anchorTrack)].clips[static_cast<size_t>(trimClip)];
            const double len = std::max(0.0, mode == Mode::FadeIn ? beat - o.start : o.start + o.length - beat);
            session.edit([&](ohm::Project& p) {
                p = base;
                auto& c = p.tracks[static_cast<size_t>(anchorTrack)].clips[static_cast<size_t>(trimClip)];
                if (mode == Mode::FadeIn) { c.fadeIn = len; c.fadeOut = std::min(c.fadeOut, c.length - std::min(len, c.length)); }
                else c.fadeOut = len;
                c.clampFades();
            }, false);
            return;
        }
        // Trim one edge of a clip.
        const auto& orig = base.tracks[static_cast<size_t>(anchorTrack)].clips[static_cast<size_t>(trimClip)];
        const double seconds = session.clipFileSeconds(orig);
        const double edge = snap(beat);
        ohm::AudioClip result;
        session.edit([&](ohm::Project& p) {
            p = base;
            auto& c = p.tracks[static_cast<size_t>(anchorTrack)].clips[static_cast<size_t>(trimClip)];
            if (mode == Mode::TrimLeft) ohm::trimClip(c, edge, orig.start + orig.length, p.bpm, seconds);
            else ohm::trimClip(c, orig.start, edge, p.bpm, seconds);
            result = c;
        }, false);
        session.setRegion({anchorTrack, anchorTrack, result.start, result.start + result.length});
    }
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (!dragged && (mode == Mode::Select || (mode == Mode::Move && clipAt(anchorTrack, static_cast<float>(e.x)) < 0))) {
            session.clearRegion();
            session.setPosition(ohm::snapBeat(anchorBeat, 1.0));
        }
        mode = Mode::None;
        dragged = false;
        base = {};
    }
    void mouseMove(const juce::MouseEvent& e) override
    {
        const int track = e.y / kLaneHeight;
        const int c = clipAt(track, static_cast<float>(e.x));
        if (c >= 0 && fadeHandleAt(track, c, e.getPosition()) != Mode::None) setMouseCursor(juce::MouseCursor::CrosshairCursor);
        else if (c >= 0 && edgeAt(track, c, static_cast<float>(e.x)) != Mode::None) setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        else if (c >= 0 || inRegion(track, beatAt(static_cast<float>(e.x)))) setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        else setMouseCursor(juce::MouseCursor::NormalCursor);
    }

private:
    static constexpr int kRegionTab = 13;
    int regionTabAt(int track, juce::Point<int> pos) const
    {
        if (track < 0 || track >= static_cast<int>(session.project.tracks.size())) return -1;
        const auto& t = session.project.tracks[static_cast<size_t>(track)];
        if (t.regions.empty() || pos.y - track * kLaneHeight > kRegionTab + 2) return -1;
        return ohm::regionAt(t, beatAt(static_cast<float>(pos.x)));
    }
    void renameRegion(int track, int index)
    {
        const juce::String id = session.project.tracks[static_cast<size_t>(track)].id;
        const juce::String old = theme::utf8(session.project.tracks[static_cast<size_t>(track)].regions[static_cast<size_t>(index)].name);
        askName("Rename Region", old, [this, id, index](const std::string& n) {
            const int t = session.project.indexOf(id.toStdString());
            if (t >= 0) session.renameRegion(t, index, n);
        });
    }
    void regionMenu(int track, int index, double beat)
    {
        session.selectNamedRegion(track, index);
        juce::PopupMenu m;
        m.addItem(1, "Rename Region...");
        m.addItem(2, "Remove the Name   (the notes stay)");
        m.addSeparator();
        addEditItems(m, session, true);
        m.showMenuAsync(juce::PopupMenu::Options(), [this, track, index, beat](int r) {
            if (r >= kEditBase) { runEditItem(session, r, track, beat); return; }
            if (track >= static_cast<int>(session.project.tracks.size()) || index >= static_cast<int>(session.project.tracks[static_cast<size_t>(track)].regions.size())) return;
            if (r == 1) renameRegion(track, index);
            if (r == 2) session.removeRegion(track, index);
        });
    }
    void clipMenu(int track, int c, double beat)
    {
        const auto& clip = session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(c)];
        juce::PopupMenu m;
        addEditItems(m, session, true);
        m.addSeparator();
        juce::PopupMenu fix;
        fix.addItem(10, "Natural   keeps vibrato and ornaments (luk, gregel, cengkok)");
        fix.addItem(11, "Medium");
        fix.addItem(12, "Hard Tune   the robotic effect");
        m.addSubMenu("Vocal Fix (in the song's scale)", fix);
        juce::PopupMenu harm;
        for (int k : {2, 4, -2, -3}) harm.addItem(20 + k, (k > 0 ? "+" : "") + juce::String(k) + " scale steps " + (k > 0 ? "above" : "below"));
        m.addSubMenu("Add Harmony", harm);
        m.addItem(30, "Double (second take)");
        juce::PopupMenu fades;
        fades.addItem(60, "Fade In (1 beat)");
        fades.addItem(61, "Fade Out (1 beat)");
        fades.addItem(62, "Fade In and Out (1 beat each)");
        fades.addItem(64, "Short Fades   only take the click off the edges");
        fades.addSeparator();
        fades.addItem(63, "Remove Fades", clip.fadeIn > 0 || clip.fadeOut > 0);
        m.addSubMenu("Fades   (or drag the dots on the clip's top corners)", fades);
        {
            const auto& clips = session.project.tracks[static_cast<size_t>(track)].clips;
            bool before = false, after = false;
            for (size_t k = 0; k < clips.size(); ++k) {
                if (static_cast<int>(k) == c) continue;
                const double end = clips[k].start + clips[k].length;
                before = before || (end >= clip.start - 1e-6 && clips[k].start < clip.start);
                after = after || (clips[k].start <= clip.start + clip.length + 1e-6 && clips[k].start > clip.start && end > clip.start + clip.length);
            }
            juce::PopupMenu xf;
            static const std::pair<double, const char*> lengths[] = {{0.25, "1/4 beat"}, {0.5, "1/2 beat"}, {1.0, "1 beat"}, {2.0, "2 beats"}};
            for (int k = 0; k < 4; ++k) xf.addItem(70 + k, juce::String("With the Clip Before   ") + lengths[k].second, before);
            xf.addSeparator();
            for (int k = 0; k < 4; ++k) xf.addItem(74 + k, juce::String("With the Clip After   ") + lengths[k].second, after);
            m.addSubMenu("Crossfade", xf, before || after);
        }
        m.addItem(42, "Pitch Editor...   move, straighten and reshape each note");
        juce::PopupMenu clean;
        clean.addItem(50, "Clean Up Vocal   all of the below in one go");
        clean.addSeparator();
        clean.addItem(51, "Noise Reduction");
        clean.addItem(52, "De-esser");
        clean.addItem(53, "Breath Reduction");
        clean.addItem(54, "Plosive Removal");
        clean.addItem(55, "Mouth Click Removal");
        m.addSubMenu("Clean Up", clean);
        m.addSeparator();
        const bool comped = clip.isComped();
        m.addItem(40, comped ? "Takes and Comping... (" + juce::String(clip.takes.size()) + " takes)" : juce::String("Takes and Comping..."), comped);
        m.addItem(41, "Best Takes   comp automatically", comped);
        m.addSeparator();
        m.addItem(2, "Capture Anything: Make an Instrument from this Recording");
        m.addSeparator();
        m.addItem(1, "Delete clip");
        m.showMenuAsync(juce::PopupMenu::Options(), [this, track, c, beat](int r) {
            if (r >= kEditBase) { runEditItem(session, r, track, beat); return; }
            if (track >= static_cast<int>(session.project.tracks.size()) || c >= static_cast<int>(session.project.tracks[static_cast<size_t>(track)].clips.size())) return;
            if (r == 1) { session.edit([&](ohm::Project& p) { auto& v = p.tracks[static_cast<size_t>(track)].clips; v.erase(v.begin() + c); }); session.clearRegion(); }
            if (r >= 70 && r <= 77) {
                static constexpr double beats[] = {0.25, 0.5, 1.0, 2.0};
                const auto& cl = session.project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(c)];
                const double at = r < 74 ? cl.start : cl.start + cl.length;
                if (session.crossfade(track, at, beats[(r - 70) % 4]) == 0.0)
                    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon).withTitle("Crossfade")
                                                     .withMessage("These clips have no recorded audio past the cut to overlap, so each fades at the cut instead.")
                                                     .withButton("OK"), nullptr);
                session.clearRegion();
                return;
            }
            if (r >= 60 && r <= 64) {
                session.edit([&](ohm::Project& p) {
                    auto& cl = p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(c)];
                    const double spb = 60.0 / std::max(1.0, p.bpm);
                    if (r == 60 || r == 62) cl.fadeIn = 1.0;
                    if (r == 61 || r == 62) cl.fadeOut = 1.0;
                    if (r == 63) cl.fadeIn = cl.fadeOut = 0.0;
                    if (r == 64) cl.fadeIn = cl.fadeOut = 0.01 / spb; // 10 ms
                    if (r == 62 && cl.length < 2.0) cl.fadeIn = cl.fadeOut = cl.length / 2.0;
                    cl.clampFades();
                });
                return;
            }
            juce::String err;
            bool ok = true;
            if (r == 2) { if (!session.captureFromClip(track, c, err)) captureFailed(err); return; }
            if (r >= 10 && r <= 12) ok = session.vocalFix(track, c, static_cast<Session::VocalFix>(r - 10), err);
            if (r >= 16 && r <= 24) ok = session.addHarmony(track, c, r - 20, err);
            if (r == 30) ok = session.doubleVocal(track, c, err);
            if (r == 40) vocaleditors::openTakes(session, track, c);
            if (r == 41) session.applyBestTakes(track, c);
            if (r == 42) vocaleditors::openPitchEditor(session, track, c);
            if (r >= 50 && r <= 55) {
                juce::String summary;
                ok = session.cleanUp(track, c, static_cast<Session::CleanUp>(r - 50), err, summary);
                if (ok && summary.isNotEmpty())
                    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
                                                     .withTitle("Clean Up").withMessage(summary).withButton("OK"), nullptr);
            }
            if (!ok && err.isNotEmpty())
                juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                                 .withTitle("Vocal").withMessage(err).withButton("OK"), nullptr);
        });
    }

    Session& session;
    TimelineView& view;
    Mode mode = Mode::None;
    bool dragged = false;
    int anchorTrack = 0, trimClip = -1;
    double anchorBeat = 0;
    ohm::Project base;          // the song when the drag started
    ohm::Selection baseRegion;  // the selection when the drag started
};

// ------------------------------------------------------------------ view

TimelineView::TimelineView(Session& s) : session(s)
{
    rows = std::make_unique<Rows>(session, *this);
    hScroll.setAutoHide(false);
    hScroll.addListener(this);
    addAndMakeVisible(hScroll);
    zoomSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    zoomSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    zoomSlider.setRange(1.0, kMaxZoom, 0.0);
    zoomSlider.setSkewFactorFromMidPoint(8.0);
    zoomSlider.setDoubleClickReturnValue(true, 1.0);
    zoomSlider.setWantsKeyboardFocus(false);
    zoomSlider.setTooltip("Zoom the tracks in and out (Cmd/Ctrl + mouse wheel, pinch, or Cmd/Ctrl + and -). Double-click to see the whole song.");
    zoomSlider.onValueChange = [this] {
        const double centre = leftBeat + visibleBeats() / 2.0;
        setZoom(zoomSlider.getValue(), centre, kHeaderWidth + static_cast<float>(laneWidth() / 2.0));
    };
    addAndMakeVisible(zoomSlider);
    zoomLabel.setText("Zoom", juce::dontSendNotification);
    zoomLabel.setFont(juce::FontOptions(11.0f));
    zoomLabel.setColour(juce::Label::textColourId, theme::mute);
    addAndMakeVisible(zoomLabel);
    viewport.setViewedComponent(rows.get(), false);
    viewport.setScrollBarsShown(true, false);
    viewport.setWantsKeyboardFocus(false);
    addAndMakeVisible(viewport);
    addAndMakeVisible(playhead);
    addInstrument.setWantsKeyboardFocus(false);
    addAudio.setWantsKeyboardFocus(false);
    addInstrument.onClick = [this] {
        widgets::showInstrumentMenu(&addInstrument, &session.project, [this](std::string id) { session.addInstrumentTrack(id); },
                                    [this] { newSampler(); }, [this] { captureFile(); });
    };
    addAudio.onClick = [this] { session.addAudioTrack(); };
    addInstrument.setTooltip("Add a software instrument track");
    addAudio.setTooltip("Add an audio track for microphone recording or imported audio");
    addAndMakeVisible(addInstrument);
    addAndMakeVisible(addAudio);
    session.addChangeListener(this);
    rebuild();
}

TimelineView::~TimelineView() { session.removeChangeListener(this); }

void TimelineView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    if (rows->headers.size() != session.project.tracks.size()) rebuild();
    else { for (auto& h : rows->headers) h->refresh(); rows->repaint(); }
    if (session.project.bars != knownBars) { knownBars = session.project.bars; clampScroll(); }
    repaint(0, 0, getWidth(), kRulerHeight);
}

void TimelineView::rebuild()
{
    rows->rebuild();
    resized();
}

void TimelineView::resized()
{
    auto r = getLocalBounds();
    auto ruler = r.removeFromTop(kRulerHeight);
    auto corner = ruler.removeFromLeft(kHeaderWidth).withTrimmedTop(kRulerHeight - 30).reduced(4, 2);
    addInstrument.setBounds(corner.removeFromLeft(corner.getWidth() / 2 + 14).reduced(1, 0));
    addAudio.setBounds(corner.reduced(1, 0));
    auto bottom = r.removeFromBottom(kScrollHeight);
    auto zoomArea = bottom.removeFromLeft(kHeaderWidth).reduced(6, 0);
    zoomLabel.setBounds(zoomArea.removeFromLeft(40));
    zoomSlider.setBounds(zoomArea);
    hScroll.setBounds(bottom.reduced(0, 2));
    viewport.setBounds(r);
    rows->setSize(viewport.getMaximumVisibleWidth(), std::max(r.getHeight() - 2, static_cast<int>(rows->headers.size()) * kLaneHeight));
    clampScroll();
    updatePlayhead();
}

// ---- zoom and scroll ----

double TimelineView::laneWidth() const { return std::max(1.0, static_cast<double>(rows->getWidth() - kHeaderWidth)); }

double TimelineView::pixelsPerBeat() const { return laneWidth() / std::max(1.0, session.project.lengthInBeats()) * zoom; }

double TimelineView::visibleBeats() const { return laneWidth() / pixelsPerBeat(); }

void TimelineView::clampScroll()
{
    const double len = session.project.lengthInBeats();
    zoom = juce::jlimit(1.0, kMaxZoom, zoom);
    leftBeat = juce::jlimit(0.0, std::max(0.0, len - visibleBeats()), leftBeat);
    hScroll.setRangeLimits(0.0, len, juce::dontSendNotification);
    hScroll.setCurrentRange(leftBeat, visibleBeats(), juce::dontSendNotification);
    hScroll.setSingleStepSize(1.0);
    zoomSlider.setValue(zoom, juce::dontSendNotification);
}

void TimelineView::setZoom(double newZoom, double anchorBeat, float anchorX)
{
    zoom = juce::jlimit(1.0, kMaxZoom, newZoom);
    leftBeat = anchorBeat - (anchorX - kHeaderWidth) / pixelsPerBeat();
    clampScroll();
    refreshView();
}

void TimelineView::zoomBy(double factor, double anchorBeat, float anchorX) { setZoom(zoom * factor, anchorBeat, anchorX); }

void TimelineView::scrollTo(double beat)
{
    const double before = leftBeat;
    leftBeat = beat;
    clampScroll();
    if (std::fabs(before - leftBeat) > 1e-9) refreshView();
}

void TimelineView::scrollBy(double beats) { scrollTo(leftBeat + beats); }

void TimelineView::refreshView()
{
    rows->repaint();
    repaint(0, 0, getWidth(), kRulerHeight);
    updatePlayhead();
}

void TimelineView::scrollBarMoved(juce::ScrollBar*, double newRangeStart) { scrollTo(newRangeStart); }

bool TimelineView::wheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
        const float delta = std::fabs(w.deltaY) > std::fabs(w.deltaX) ? w.deltaY : w.deltaX;
        if (std::fabs(delta) < 1e-6f) return true;
        const float x = static_cast<float>(e.getEventRelativeTo(this).x);
        zoomBy(std::pow(2.0, static_cast<double>(delta) * 2.0), beatAtX(x), x);
        return true;
    }
    const float sideways = e.mods.isShiftDown() ? (std::fabs(w.deltaX) > 0 ? w.deltaX : w.deltaY) : w.deltaX;
    if (std::fabs(sideways) < 1e-6f || zoom <= 1.0 + 1e-9) return std::fabs(w.deltaX) > std::fabs(w.deltaY);
    scrollBy(-static_cast<double>(sideways) * visibleBeats() * 0.5);
    return true;
}

void TimelineView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (!wheel(e, w)) juce::Component::mouseWheelMove(e, w);
}

void TimelineView::mouseMagnify(const juce::MouseEvent& e, float scale)
{
    zoomBy(scale, beatAtX(static_cast<float>(e.x)), static_cast<float>(e.x));
}

double TimelineView::beatAtX(float x) const
{
    return std::max(0.0, leftBeat + (x - kHeaderWidth) / pixelsPerBeat());
}

float TimelineView::xAtBeat(double beat) const
{
    return kHeaderWidth + static_cast<float>((beat - leftBeat) * pixelsPerBeat());
}

void TimelineView::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    const auto& p = session.project;
    juce::Rectangle<float> ruler(kHeaderWidth, 0, static_cast<float>(getWidth() - kHeaderWidth), kRulerHeight);
    g.setColour(theme::panel);
    g.fillRect(ruler);
    juce::Graphics::ScopedSaveState clipToRuler(g);
    g.reduceClipRegion(ruler.toNearestInt());
    if (p.loop) {
        g.setColour(theme::brass.withAlpha(0.35f));
        g.fillRect(juce::Rectangle<float>(xAtBeat(p.loopStart), 3, xAtBeat(p.loopEnd) - xAtBeat(p.loopStart), kBarRuler - 6));
    }
    g.setFont(juce::FontOptions(11.0f));
    // Bar numbers as far apart as the zoom allows; beat ticks (and 1.2, 1.3...) when zoomed in.
    const double ppb = pixelsPerBeat();
    int every = 1;
    while (every < 64 && every * 4.0 * ppb < 34.0) every *= 2;
    const int firstBar = std::max(0, static_cast<int>(std::floor(leftBeat / 4.0)));
    const int lastBar = std::min(p.bars - 1, static_cast<int>(std::ceil(beatAtX(static_cast<float>(getWidth())) / 4.0)));
    for (int bar = firstBar; bar <= lastBar; ++bar) {
        const float x = xAtBeat(bar * 4.0);
        g.setColour(theme::line);
        g.drawVerticalLine(static_cast<int>(x), bar % every == 0 ? 10.0f : 18.0f, static_cast<float>(kBarRuler));
        if (bar % every == 0) {
            g.setColour(theme::mute);
            g.drawText(juce::String(bar + 1), static_cast<int>(x) + 3, 2, 30, 14, juce::Justification::centredLeft);
        }
        if (ppb >= 18.0)
            for (int beat = 1; beat < 4; ++beat) {
                const float bx = xAtBeat(bar * 4.0 + beat);
                g.setColour(theme::line.withAlpha(0.6f));
                g.drawVerticalLine(static_cast<int>(bx), 19.0f, static_cast<float>(kBarRuler));
                if (ppb >= 48.0) {
                    g.setColour(theme::mute.withAlpha(0.6f));
                    g.drawText(juce::String(bar + 1) + "." + juce::String(beat + 1), static_cast<int>(bx) + 3, 4, 34, 12, juce::Justification::centredLeft);
                }
            }
    }
    // The arrangement strip: the song's sections.
    const float y0 = kBarRuler + 2, h = kRulerHeight - kBarRuler - 5;
    g.setColour(theme::line);
    g.drawHorizontalLine(kBarRuler, kHeaderWidth, static_cast<float>(getWidth()));
    if (p.sections.empty()) {
        g.setColour(theme::mute.withAlpha(0.6f));
        g.setFont(juce::FontOptions(11.0f));
        g.drawText("Sections appear here (AI Compose writes them)", juce::Rectangle<float>(kHeaderWidth + 6, y0, 400, h), juce::Justification::centredLeft);
    }
    static const juce::uint32 palette[] = {0xff4f8fe0, 0xffd9a944, 0xffe0773a, 0xff3aa6a0, 0xffa77bf3, 0xffe46aa8, 0xff3fd68c};
    std::vector<std::string> names;
    for (const auto& sec : p.sections) {
        auto it = std::find(names.begin(), names.end(), sec.name);
        const size_t ci = it == names.end() ? names.size() : static_cast<size_t>(it - names.begin());
        if (it == names.end()) names.push_back(sec.name);
        const juce::Colour c(palette[ci % 7]);
        const float x1 = xAtBeat(sec.start), x2 = xAtBeat(sec.end());
        const auto box = juce::Rectangle<float>(x1 + 1, y0, std::max(2.0f, x2 - x1 - 2), h);
        g.setColour(c.withAlpha(0.28f));
        g.fillRoundedRectangle(box, 3);
        g.setColour(c);
        g.fillRect(box.withWidth(3));
        g.setColour(theme::ink);
        g.setFont(juce::FontOptions(11.5f, juce::Font::bold));
        g.drawText(theme::utf8(sec.name), box.reduced(6, 0), juce::Justification::centredLeft, true);
    }
    g.setColour(theme::line);
    g.drawHorizontalLine(kRulerHeight - 1, 0, static_cast<float>(getWidth()));
}

int TimelineView::sectionAt(float x) const
{
    const double beat = beatAtX(x);
    const auto& secs = session.project.sections;
    for (size_t i = 0; i < secs.size(); ++i) if (beat >= secs[i].start && beat < secs[i].end()) return static_cast<int>(i);
    return -1;
}

void TimelineView::sectionMenu(int index)
{
    const auto& secs = session.project.sections;
    if (index < 0 || index >= static_cast<int>(secs.size())) return;
    const juce::String name = theme::utf8(secs[static_cast<size_t>(index)].name);
    ohm::ComposeRequest saved;
    const bool composed = ohm::savedRequest(session.project, saved);
    juce::PopupMenu m;
    m.addSectionHeader(name);
    m.addItem(1, "Regenerate " + name + " (new variation)", composed);
    m.addItem(2, "Loop " + name);
    m.addItem(3, "Rename...");
    m.addSeparator();
    m.addItem(4, "Remove Section Marker");
    m.showMenuAsync(juce::PopupMenu::Options(), [this, index, name](int r) {
        if (index >= static_cast<int>(session.project.sections.size())) return;
        const ohm::Section sec = session.project.sections[static_cast<size_t>(index)];
        if (r == 1) session.regenerateSection(index);
        if (r == 2) session.edit([&](ohm::Project& p) { p.loop = true; p.loopStart = sec.start; p.loopEnd = sec.end(); });
        if (r == 4) session.edit([&](ohm::Project& p) { p.sections.erase(p.sections.begin() + index); });
        if (r == 3) {
            auto* w = new juce::AlertWindow("Rename Section", "", juce::MessageBoxIconType::NoIcon);
            w->addTextEditor("name", name);
            w->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
            w->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            w->enterModalState(true, juce::ModalCallbackFunction::create([this, w, index](int ok) {
                const std::string text = w->getTextEditorContents("name").trim().substring(0, 40).toStdString();
                if (ok == 1 && !text.empty())
                    session.edit([&](ohm::Project& p) { if (index < static_cast<int>(p.sections.size())) p.sections[static_cast<size_t>(index)].name = text; });
            }), true);
        }
    });
}

void TimelineView::mouseDown(const juce::MouseEvent& e)
{
    draggingLoop = false;
    dragStartBeat = -1;
    if (e.y > kRulerHeight || e.x < kHeaderWidth) return;
    if (e.y > kBarRuler) { // the sections strip
        const int sec = sectionAt(static_cast<float>(e.x));
        if (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1) { sectionMenu(sec); return; }
        if (sec >= 0) session.setPosition(session.project.sections[static_cast<size_t>(sec)].start);
        return;
    }
    dragStartBeat = ohm::snapBeat(beatAtX(static_cast<float>(e.x)), 1.0);
}

void TimelineView::mouseDrag(const juce::MouseEvent& e)
{
    if (dragStartBeat < 0 || e.getDistanceFromDragStartX() == 0) return;
    const double b = ohm::snapBeat(beatAtX(static_cast<float>(e.x)), 1.0);
    const double a = std::min(dragStartBeat, b), z = std::max(dragStartBeat, b);
    if (z - a < 1.0) return;
    if (!draggingLoop) { session.beginGesture(); draggingLoop = true; }
    session.edit([&](ohm::Project& p) { p.loop = true; p.loopStart = a; p.loopEnd = z; }, false);
}

void TimelineView::mouseUp(const juce::MouseEvent&)
{
    if (dragStartBeat >= 0 && !draggingLoop) session.setPosition(dragStartBeat);
    dragStartBeat = -1;
}

void TimelineView::updatePlayhead()
{
    const double pos = session.engine.position();
    // While playing, the view turns the page when the playhead runs off it.
    if (session.engine.isPlaying() && zoom > 1.0 + 1e-9 && !hScroll.isMouseButtonDown()
        && (pos > leftBeat + visibleBeats() || pos < leftBeat))
        scrollTo(pos - visibleBeats() * 0.05);
    const float x = xAtBeat(pos);
    playhead.setVisible(x >= kHeaderWidth - 1 && x <= getWidth());
    playhead.setBounds(static_cast<int>(x), 0, 2, getHeight() - kScrollHeight);
    for (auto& h : rows->headers) h->updateMeter();
}

void TimelineView::captureFile()
{
    chooser = std::make_unique<juce::FileChooser>("Choose a recording of any object: a few hits with a little silence between them",
                                                  juce::File(), platform::patterns("*.wav;*.aif;*.aiff;*.flac;*.ogg"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
        const auto file = platform::pickedFile(fc);
        if (file == juce::File()) return;
        juce::String err;
        if (!session.captureFromFile(file, err)) captureFailed(err);
    });
}

void TimelineView::newSampler()
{
    chooser = std::make_unique<juce::FileChooser>("Choose the samples (name them with notes like C3 or F#4, and pp/mf/ff for layers)",
                                                  juce::File(), platform::patterns("*.wav;*.aif;*.aiff;*.flac;*.ogg"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                             | juce::FileBrowserComponent::canSelectMultipleItems,
                         [this](const juce::FileChooser& fc) {
        const auto files = platform::pickedFiles(fc);
        if (files.isEmpty()) return;
        juce::String err;
        if (!session.createSampler(files, err))
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                             .withTitle("Could not make the sampler").withMessage(err).withButton("OK"), nullptr);
    });
}

void TimelineView::showEditMenu(juce::Component* target) { editMenu(session, target, session.selected, -1.0); }

bool TimelineView::handleKey(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    if (mods.isCommandDown() && !mods.isAltDown()) { // zoom: Cmd/Ctrl + and -, Cmd/Ctrl 0 shows the whole song
        const float mid = kHeaderWidth + static_cast<float>(laneWidth() / 2.0);
        const double centre = leftBeat + visibleBeats() / 2.0;
        if (code == '=' || code == '+') { zoomBy(1.5, centre, mid); return true; }
        if (code == '-' || code == '_') { zoomBy(1.0 / 1.5, centre, mid); return true; }
        if (code == '0') { setZoom(1.0, 0.0, kHeaderWidth); return true; }
    }
    if (!session.arrangeFocused && !session.hasRegion) return false;
    const bool sel = session.hasRegion;
    if (!mods.isCommandDown()) {
        if (sel && (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)) { session.deleteRegion(); return true; }
        if (sel && code == juce::KeyPress::escapeKey) { session.clearRegion(); return true; }
        return false;
    }
    if (mods.isShiftDown() || mods.isAltDown()) return false;
    switch (juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(code))) {
        case 'X': if (!sel) return false; session.cutRegion(); return true;
        case 'C': if (!sel) return false; session.copyRegion(); return true;
        case 'V': if (!session.canPaste()) return false; session.pasteAtPlayhead(); return true;
        case 'D': if (!sel) return false; session.duplicateRegion(); return true;
        case 'T': session.splitAtPlayhead(); return true;
        case 'A': session.selectAll(); return true;
        default: return false;
    }
}
