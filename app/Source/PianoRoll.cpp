#include "PianoRoll.h"

#include <cmath>

namespace {
constexpr int kKeysWidth = 64, kRowHeight = 18, kRuler = 20, kToolbar = 32;

struct RowLayout {
    bool drum = false;
    int lo = 0, hi = 0; // degree range, hi at the top
    int count() const { return hi - lo + 1; }
    int degreeAtRow(int row) const { return hi - row; }
    int rowOfDegree(int d) const { return hi - d; }
};

RowLayout layoutFor(Session& s)
{
    RowLayout L;
    const ohm::Track* t = s.selectedTrack();
    if (!t) return L;
    const auto& inst = ohm::instrumentOrDefault(t->instrument);
    if (inst.isDrum()) { L.drum = true; L.lo = 0; L.hi = static_cast<int>(inst.rows.size()) - 1; return L; }
    const int n = s.tuning().notesPerOctave();
    L.lo = -n; L.hi = 3 * n - 1;
    for (const auto& note : t->notes) { L.lo = std::min(L.lo, note.degree); L.hi = std::max(L.hi, note.degree); }
    return L;
}
} // namespace

// ------------------------------------------------------------------ grid

class PianoRoll::Grid final : public juce::Component {
public:
    Grid(Session& s, PianoRoll& o) : session(s), owner(o) {}

    double ppb = 48.0; // pixels per beat
    RowLayout rows;
    int viewTop = 0;   // for the sticky ruler

    float xAt(double beat) const { return static_cast<float>(beat * ppb); }
    double beatAt(float x) const { return std::max(0.0, x / ppb); }
    int rowAt(float y) const { return static_cast<int>(std::floor((y - kRuler) / kRowHeight)); }

    void paint(juce::Graphics& g) override
    {
        const auto clip = g.getClipBounds();
        g.fillAll(theme::bg);
        const ohm::Track* t = session.selectedTrack();
        const bool usable = t && t->kind == ohm::Track::Kind::Instrument;
        const int n = session.tuning().notesPerOctave();
        // Rows.
        for (int r = 0; r < rows.count(); ++r) {
            const int y = kRuler + r * kRowHeight;
            if (y + kRowHeight < clip.getY() || y > clip.getBottom()) continue;
            const int d = rows.degreeAtRow(r);
            const bool tonic = !rows.drum && ((d % n) + n) % n == 0;
            g.setColour(tonic ? theme::panel2 : (r % 2 ? theme::bg : theme::panel.withAlpha(0.55f)));
            g.fillRect(0, y, getWidth(), kRowHeight);
            g.setColour(theme::line.withAlpha(tonic ? 0.9f : 0.35f));
            g.drawHorizontalLine(y + kRowHeight - 1, 0.0f, static_cast<float>(getWidth()));
        }
        // Beat grid.
        const double length = session.project.lengthInBeats();
        const double step = session.grid > 0 ? session.grid : 0.25;
        for (double b = 0; b <= length + 1e-9; b += step) {
            const int x = static_cast<int>(xAt(b));
            if (x < clip.getX() - 1 || x > clip.getRight() + 1) continue;
            const bool bar = std::fmod(b, 4.0) < 1e-9, beat = std::fmod(b, 1.0) < 1e-9;
            g.setColour(theme::line.withAlpha(bar ? 1.0f : (beat ? 0.55f : 0.2f)));
            g.drawVerticalLine(x, kRuler, static_cast<float>(getHeight()));
        }
        if (session.project.loop) {
            g.setColour(theme::brass.withAlpha(0.05f));
            g.fillRect(juce::Rectangle<float>(xAt(session.project.loopStart), kRuler, xAt(session.project.loopEnd) - xAt(session.project.loopStart), static_cast<float>(getHeight())));
        }
        // Notes.
        if (usable) {
            const juce::Colour c = theme::fromHex(t->color);
            const auto& tun = session.tuning();
            for (size_t i = 0; i < t->notes.size(); ++i) {
                const auto& note = t->notes[i];
                const int r = rows.rowOfDegree(note.degree);
                const juce::Rectangle<float> box(xAt(note.start) + 0.5f, static_cast<float>(kRuler + r * kRowHeight + 1),
                                                 std::max(3.0f, xAt(note.end()) - xAt(note.start) - 1.0f), kRowHeight - 3.0f);
                if (!box.intersects(clip.toFloat())) continue;
                g.setColour(c.withAlpha(0.35f + 0.65f * static_cast<float>(note.velocity)));
                g.fillRoundedRectangle(box, 3.0f);
                g.setColour(static_cast<int>(i) == active ? theme::ink : c.brighter(0.4f));
                g.drawRoundedRectangle(box, 3.0f, 1.0f);
                if (box.getWidth() > 26) {
                    g.setColour(theme::bg.withAlpha(0.85f));
                    g.setFont(juce::FontOptions(10.5f));
                    const std::string label = !note.lyric.empty() ? note.lyric
                        : (rows.drum ? std::string() : ohm::stepName(tun, session.project.key, note.degree));
                    g.drawText(theme::utf8(label), box.reduced(4, 0), juce::Justification::centredLeft, true);
                }
            }
        } else {
            g.setColour(theme::mute);
            g.setFont(juce::FontOptions(15.0f));
            const auto vis = juce::Rectangle<int>(clip.getX(), viewTop + kRuler, owner.viewport.getViewWidth(), owner.viewport.getViewHeight() - kRuler);
            g.drawText(t ? "Audio track: press Rec to record from the microphone, or File > Import Audio." : "Add a track to start.",
                       vis, juce::Justification::centred);
        }
        // Sticky ruler.
        g.setColour(theme::panel);
        g.fillRect(clip.getX(), viewTop, clip.getWidth(), kRuler);
        g.setFont(juce::FontOptions(11.0f));
        for (int bar = 0; bar < session.project.bars; ++bar) {
            const int x = static_cast<int>(xAt(bar * 4.0));
            g.setColour(theme::line);
            g.drawVerticalLine(x, static_cast<float>(viewTop + 8), static_cast<float>(viewTop + kRuler));
            g.setColour(theme::mute);
            g.drawText(juce::String(bar + 1), x + 3, viewTop + 2, 30, 14, juce::Justification::centredLeft);
        }
    }

    int hitNote(const juce::MouseEvent& e, bool& nearEnd) const
    {
        const ohm::Track* t = session.selectedTrack();
        nearEnd = false;
        if (!t) return -1;
        const int row = rowAt(static_cast<float>(e.y));
        for (int i = static_cast<int>(t->notes.size()) - 1; i >= 0; --i) {
            const auto& n = t->notes[static_cast<size_t>(i)];
            if (rows.rowOfDegree(n.degree) != row) continue;
            const float x0 = xAt(n.start), x1 = xAt(n.end());
            if (e.x >= x0 && e.x <= x1) { nearEnd = e.x > x1 - std::min(8.0f, (x1 - x0) * 0.35f); return i; }
        }
        return -1;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        mode = Mode::None;
        ohm::Track* t = session.selectedTrack();
        if (e.y < viewTop + kRuler) { session.setPosition(ohm::snapBeat(beatAt(static_cast<float>(e.x)), 1.0)); return; }
        if (!t || t->kind != ohm::Track::Kind::Instrument) return;
        const int row = rowAt(static_cast<float>(e.y));
        if (row < 0 || row >= rows.count()) return;
        bool nearEnd = false;
        int idx = hitNote(e, nearEnd);
        const int track = session.selected;
        if (idx >= 0 && (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)) {
            session.edit([&](ohm::Project& p) { auto& v = p.tracks[static_cast<size_t>(track)].notes; v.erase(v.begin() + idx); });
            active = -1;
            return;
        }
        if (e.mods.isPopupMenu()) return;
        session.beginGesture();
        if (idx < 0) { // new note
            const double g = session.grid > 0 ? session.grid : 0.25;
            const double start = std::floor(beatAt(static_cast<float>(e.x)) / g) * g;
            ohm::Note n{start, std::max(g, lastLength), rows.degreeAtRow(row), lastVelocity, ""};
            session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].notes.push_back(n); }, false);
            idx = static_cast<int>(session.selectedTrack()->notes.size()) - 1;
            session.previewNote(track, n.degree, static_cast<float>(n.velocity));
        } else if (!nearEnd) session.previewNote(track, t->notes[static_cast<size_t>(idx)].degree, static_cast<float>(t->notes[static_cast<size_t>(idx)].velocity));
        active = idx;
        original = session.selectedTrack()->notes[static_cast<size_t>(idx)];
        mode = nearEnd ? Mode::Resize : Mode::Move;
        grabBeat = beatAt(static_cast<float>(e.x));
        grabRow = row;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (mode == Mode::None || active < 0) return;
        const int track = session.selected;
        const double g = session.grid;
        const double db = beatAt(static_cast<float>(e.x)) - grabBeat;
        ohm::Note n = original;
        if (mode == Mode::Move) {
            n.start = std::max(0.0, ohm::snapBeat(original.start + db, g));
            n.degree = juce::jlimit(rows.lo, rows.hi, original.degree - (rowAt(static_cast<float>(e.y)) - grabRow));
        } else {
            n.length = std::max(g > 0 ? g : 1.0 / 32.0, ohm::snapBeat(original.end() + db, g) - original.start);
        }
        const auto& cur = session.selectedTrack()->notes[static_cast<size_t>(active)];
        if (std::fabs(n.start - cur.start) < 1e-9 && n.degree == cur.degree && std::fabs(n.length - cur.length) < 1e-9) return;
        if (n.degree != cur.degree) session.previewNote(track, n.degree, static_cast<float>(n.velocity), 200);
        session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].notes[static_cast<size_t>(active)] = n; }, false);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (mode != Mode::None && active >= 0 && session.selectedTrack() && active < static_cast<int>(session.selectedTrack()->notes.size()))
            lastLength = session.selectedTrack()->notes[static_cast<size_t>(active)].length;
        mode = Mode::None;
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        bool nearEnd = false;
        const int idx = e.y > viewTop + kRuler ? hitNote(e, nearEnd) : -1;
        setMouseCursor(idx >= 0 ? (nearEnd ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                : juce::MouseCursor::NormalCursor);
    }

    int active = -1;

private:
    enum class Mode { None, Move, Resize };
    Session& session;
    PianoRoll& owner;
    Mode mode = Mode::None;
    ohm::Note original;
    double grabBeat = 0, lastLength = 1.0;
    double lastVelocity = 0.8;
    int grabRow = 0;
};

// ------------------------------------------------------------------ keys

class PianoRoll::Keys final : public juce::Component {
public:
    Keys(Session& s, Grid& g) : session(s), grid(g) {}
    int offset = 0;

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::panel);
        const ohm::Track* t = session.selectedTrack();
        const auto& inst = ohm::instrumentOrDefault(t ? t->instrument : "piano");
        const auto& tun = session.tuning();
        const int n = tun.notesPerOctave();
        g.setFont(juce::FontOptions(11.0f));
        for (int r = 0; r < grid.rows.count(); ++r) {
            const int y = kRuler + r * kRowHeight - offset;
            if (y + kRowHeight < kRuler || y > getHeight()) continue;
            const int d = grid.rows.degreeAtRow(r);
            const bool tonic = !grid.rows.drum && ((d % n) + n) % n == 0;
            g.setColour(tonic ? theme::brass.withAlpha(0.22f) : theme::panel2);
            g.fillRect(2, y + 1, getWidth() - 4, kRowHeight - 2);
            g.setColour(tonic ? theme::ink : theme::mute);
            const std::string label = grid.rows.drum ? inst.rows[static_cast<size_t>(d)].name : ohm::stepName(tun, session.project.key, d);
            g.drawText(theme::utf8(label), 6, y, getWidth() - 10, kRowHeight, juce::Justification::centredLeft);
        }
        g.setColour(theme::panel);
        g.fillRect(0, 0, getWidth(), kRuler);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        const int r = static_cast<int>(std::floor((e.y + offset - kRuler) / static_cast<float>(kRowHeight)));
        if (r >= 0 && r < grid.rows.count() && e.y > kRuler) session.previewNote(session.selected, grid.rows.degreeAtRow(r), 0.8f);
    }

private:
    Session& session;
    Grid& grid;
};

// ------------------------------------------------------------------ roll

PianoRoll::PianoRoll(Session& s) : session(s)
{
    grid = std::make_unique<Grid>(session, *this);
    keys = std::make_unique<Keys>(session, *grid);
    viewport.setViewedComponent(grid.get(), false);
    viewport.setScrollBarsShown(true, true);
    viewport.setWantsKeyboardFocus(false);
    viewport.onScroll = [this] {
        grid->viewTop = viewport.getViewPositionY();
        keys->offset = viewport.getViewPositionY();
        keys->repaint();
        grid->repaint();
        updatePlayhead();
    };
    addAndMakeVisible(viewport);
    addAndMakeVisible(*keys);
    addAndMakeVisible(playhead);

    title.setColour(juce::Label::textColourId, theme::ink);
    title.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    addAndMakeVisible(title);

    snapBox.addItem("Snap 1 beat", 1);
    snapBox.addItem("Snap 1/8", 2);
    snapBox.addItem("Snap 1/16", 3);
    snapBox.addItem("Snap 1/32", 4);
    snapBox.addItem("Snap 1/8 triplet", 5);
    snapBox.addItem("No snap", 6);
    snapBox.setSelectedId(3, juce::dontSendNotification);
    snapBox.setWantsKeyboardFocus(false);
    snapBox.onChange = [this] {
        const double values[] = {1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 0.0};
        session.grid = values[snapBox.getSelectedId() - 1];
        grid->repaint();
    };
    addAndMakeVisible(snapBox);

    zoom.setSliderStyle(juce::Slider::LinearHorizontal);
    zoom.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    zoom.setRange(12.0, 240.0, 1.0);
    zoom.setSkewFactorFromMidPoint(60.0);
    zoom.setValue(48.0, juce::dontSendNotification);
    zoom.setTooltip("Horizontal zoom");
    zoom.setWantsKeyboardFocus(false);
    zoom.onValueChange = [this] { grid->ppb = zoom.getValue(); layoutGrid(); };
    addAndMakeVisible(zoom);

    quantize.setTooltip("Snap every note start of this track to the grid");
    quantize.setWantsKeyboardFocus(false);
    quantize.onClick = [this] {
        if (!session.selectedTrack() || session.grid <= 0) return;
        const int t = session.selected;
        const double g = session.grid;
        session.edit([&](ohm::Project& p) { for (auto& n : p.tracks[static_cast<size_t>(t)].notes) n.start = std::max(0.0, ohm::snapBeat(n.start, g)); });
    };
    clear.setTooltip("Delete every note on this track");
    clear.setWantsKeyboardFocus(false);
    clear.onClick = [this] {
        if (!session.selectedTrack()) return;
        const int t = session.selected;
        session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(t)].notes.clear(); });
    };
    addAndMakeVisible(quantize);
    addAndMakeVisible(clear);

    session.addChangeListener(this);
    changeListenerCallback(nullptr);
}

PianoRoll::~PianoRoll() { session.removeChangeListener(this); }

void PianoRoll::changeListenerCallback(juce::ChangeBroadcaster*)
{
    const ohm::Track* t = session.selectedTrack();
    juce::String text = t ? theme::utf8(t->name) : juce::String("No track");
    if (t && t->kind == ohm::Track::Kind::Instrument) {
        const auto& inst = ohm::instrumentOrDefault(t->instrument);
        if (inst.name != t->name) text << "   " << theme::utf8(inst.name);
        text << theme::dot << theme::utf8(session.tuning().name) << " in " << ohm::keyName(session.project.key);
    }
    title.setText(text, juce::dontSendNotification);
    const auto before = grid->rows;
    grid->rows = layoutFor(session);
    if (before.lo != grid->rows.lo || before.hi != grid->rows.hi || before.drum != grid->rows.drum) layoutGrid();
    else { grid->setSize(std::max(viewport.getMaximumVisibleWidth(), static_cast<int>(session.project.lengthInBeats() * grid->ppb) + 2), grid->getHeight()); }
    grid->repaint();
    keys->repaint();
}

void PianoRoll::layoutGrid()
{
    const int h = kRuler + grid->rows.count() * kRowHeight;
    const int w = static_cast<int>(session.project.lengthInBeats() * grid->ppb) + 2;
    const bool first = grid->getHeight() == 0;
    grid->setSize(std::max(w, viewport.getMaximumVisibleWidth()), std::max(h, 40));
    if (first && !grid->rows.drum) { // start with the tonic octave in view
        const int tonicRow = grid->rows.rowOfDegree(0);
        viewport.setViewPosition(0, std::max(0, kRuler + tonicRow * kRowHeight - viewport.getViewHeight() + 4 * kRowHeight));
    }
    updatePlayhead();
}

void PianoRoll::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop(kToolbar).reduced(6, 3);
    clear.setBounds(bar.removeFromRight(64));
    bar.removeFromRight(4);
    quantize.setBounds(bar.removeFromRight(80));
    bar.removeFromRight(8);
    zoom.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(4);
    snapBox.setBounds(bar.removeFromRight(140));
    title.setBounds(bar);
    keys->setBounds(r.removeFromLeft(kKeysWidth));
    viewport.setBounds(r);
    layoutGrid();
}

void PianoRoll::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    g.setColour(theme::line);
    g.drawHorizontalLine(kToolbar - 1, 0, static_cast<float>(getWidth()));
}

void PianoRoll::updatePlayhead()
{
    const int x = viewport.getX() + static_cast<int>(grid->xAt(session.engine.position())) - viewport.getViewPositionX();
    const bool visible = x >= viewport.getX() && x < viewport.getRight();
    playhead.setVisible(visible);
    if (visible) playhead.setBounds(x, viewport.getY(), 2, viewport.getMaximumVisibleHeight());
}
