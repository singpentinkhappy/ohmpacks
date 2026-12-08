#include "PianoRoll.h"

#include <cmath>

namespace {
constexpr int kKeysWidth = 64, kRowHeight = 18, kRuler = 20, kToolbar = 32, kVelocityLane = 56;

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
    const auto& inst = s.instrumentFor(*t);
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
                const bool sel = isSelected(static_cast<int>(i));
                g.setColour(sel ? theme::ink : c.brighter(0.4f));
                g.drawRoundedRectangle(box, 3.0f, sel ? 2.0f : 1.0f);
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
        paintOverlay(g);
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

    bool isSelected(int i) const { return std::find(selection.begin(), selection.end(), i) != selection.end(); }

    void captureOriginals()
    {
        originals.clear();
        const ohm::Track* t = session.selectedTrack();
        for (int i : selection)
            if (t && i < static_cast<int>(t->notes.size())) originals.emplace_back(i, t->notes[static_cast<size_t>(i)]);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        mode = Mode::None;
        session.arrangeFocused = false; // edit keys come here now
        session.clearRegion();
        ohm::Track* t = session.selectedTrack();
        if (e.y < viewTop + kRuler) { session.setPosition(ohm::snapBeat(beatAt(static_cast<float>(e.x)), 1.0)); return; }
        if (!t || t->kind != ohm::Track::Kind::Instrument) return;
        const int row = rowAt(static_cast<float>(e.y));
        if (row < 0 || row >= rows.count()) return;
        const int track = session.selected;

        if (drawMode && !rows.drum && !e.mods.isPopupMenu()) { // Draw Music: collect a freehand line
            stroke.clear();
            stroke.push_back(e.position);
            mode = Mode::Draw;
            return;
        }

        bool nearEnd = false;
        int idx = hitNote(e, nearEnd);
        if (idx >= 0 && (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)) {
            if (!isSelected(idx)) selection = {idx};
            deleteSelection();
            return;
        }
        if (e.mods.isPopupMenu()) return;
        if (idx >= 0 && e.mods.isShiftDown()) { // toggle in the selection
            if (isSelected(idx)) selection.erase(std::find(selection.begin(), selection.end(), idx));
            else selection.push_back(idx);
            repaint();
            return;
        }
        if (idx < 0 && (e.mods.isShiftDown() || e.mods.isCommandDown())) { // rubber band
            band = {e.position, e.position};
            mode = Mode::Band;
            return;
        }
        session.beginGesture();
        if (idx < 0) { // new note
            const double g = session.grid > 0 ? session.grid : 0.25;
            const double start = std::floor(beatAt(static_cast<float>(e.x)) / g) * g;
            ohm::Note n{start, std::max(g, lastLength), rows.degreeAtRow(row), lastVelocity, ""};
            session.edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].notes.push_back(n); }, false);
            idx = static_cast<int>(session.selectedTrack()->notes.size()) - 1;
            session.previewNote(track, n.degree, static_cast<float>(n.velocity));
            selection = {idx};
        } else {
            if (!isSelected(idx)) selection = {idx};
            if (!nearEnd) session.previewNote(track, t->notes[static_cast<size_t>(idx)].degree, static_cast<float>(t->notes[static_cast<size_t>(idx)].velocity));
        }
        anchor = idx;
        captureOriginals();
        mode = nearEnd ? Mode::Resize : Mode::Move;
        grabBeat = beatAt(static_cast<float>(e.x));
        grabRow = row;
        repaint();
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (mode == Mode::Draw) { stroke.push_back(e.position); repaint(); return; }
        if (mode == Mode::Band) { band.setEnd(e.position); repaint(); return; }
        if ((mode != Mode::Move && mode != Mode::Resize) || originals.empty()) return;
        const int track = session.selected;
        const double g = session.grid;
        const double db = beatAt(static_cast<float>(e.x)) - grabBeat;
        const ohm::Note* a = nullptr;
        for (const auto& o : originals) if (o.first == anchor) a = &o.second;
        if (!a) a = &originals.front().second;
        double dStart = 0, dLen = 0;
        int dDeg = 0;
        if (mode == Mode::Move) {
            dStart = std::max(0.0, ohm::snapBeat(a->start + db, g)) - a->start;
            for (const auto& o : originals) dStart = std::max(dStart, -o.second.start); // none before beat 0
            dDeg = -(rowAt(static_cast<float>(e.y)) - grabRow);
            for (const auto& o : originals) dDeg = juce::jlimit(rows.lo - o.second.degree, rows.hi - o.second.degree, dDeg);
        } else dLen = ohm::snapBeat(a->end() + db, g) - a->end();
        const double minLen = g > 0 ? g : 1.0 / 32.0;
        const auto& notes = session.selectedTrack()->notes;
        const auto& now = notes[static_cast<size_t>(originals.front().first)];
        const auto& o0 = originals.front().second;
        const double newStart = o0.start + dStart, newLen = std::max(minLen, o0.length + dLen);
        if (std::fabs(now.start - newStart) < 1e-9 && now.degree == o0.degree + dDeg && std::fabs(now.length - newLen) < 1e-9) return;
        if (mode == Mode::Move && now.degree != o0.degree + dDeg) session.previewNote(track, a->degree + dDeg, static_cast<float>(a->velocity), 200);
        session.edit([&](ohm::Project& p) {
            auto& v = p.tracks[static_cast<size_t>(track)].notes;
            for (const auto& [i, o] : originals) {
                if (i >= static_cast<int>(v.size())) continue;
                auto& n = v[static_cast<size_t>(i)];
                n.start = o.start + dStart;
                n.degree = o.degree + dDeg;
                n.length = std::max(minLen, o.length + dLen);
            }
        }, false);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        const ohm::Track* t = session.selectedTrack();
        if (mode == Mode::Band && t) {
            const auto r = juce::Rectangle<float>(band.getStart(), band.getEnd());
            selection.clear();
            for (size_t i = 0; i < t->notes.size(); ++i) {
                const auto& n = t->notes[i];
                const juce::Rectangle<float> box(xAt(n.start), static_cast<float>(kRuler + rows.rowOfDegree(n.degree) * kRowHeight), xAt(n.end()) - xAt(n.start), kRowHeight);
                if (box.intersects(r)) selection.push_back(static_cast<int>(i));
            }
        } else if (mode == Mode::Draw && t) applyStroke();
        else if ((mode == Mode::Move || mode == Mode::Resize) && t && anchor >= 0 && anchor < static_cast<int>(t->notes.size()))
            lastLength = t->notes[static_cast<size_t>(anchor)].length;
        mode = Mode::None;
        stroke.clear();
        repaint();
    }

    void applyStroke()
    {
        if (stroke.size() < 2) return;
        std::vector<ohm::StrokePoint> pts;
        double lo = 1e9, hi = -1e9;
        for (const auto& p : stroke) {
            const double beat = beatAt(p.x);
            const double rowF = (p.y - kRuler) / static_cast<double>(kRowHeight) - 0.5;
            pts.push_back({beat, rows.hi - rowF});
            lo = std::min(lo, beat);
            hi = std::max(hi, beat);
        }
        const double g = session.grid > 0 ? session.grid : 0.25;
        auto drawn = ohm::notesFromStroke(pts, g, rows.lo, rows.hi, lastVelocity);
        if (drawn.empty()) return;
        const double from = std::floor(lo / g) * g, to = std::ceil((hi + 1e-9) / g) * g;
        const int track = session.selected;
        session.edit([&](ohm::Project& p) {
            auto& v = p.tracks[static_cast<size_t>(track)].notes;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const ohm::Note& n) { return n.start >= from - 1e-9 && n.start < to - 1e-9; }), v.end());
            selection.clear();
            for (auto& n : drawn) { selection.push_back(static_cast<int>(v.size())); v.push_back(n); }
            p.bars = std::max(p.bars, static_cast<int>(std::ceil(to / 4.0)));
        });
        session.previewNote(track, drawn.front().degree, 0.8f);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        if (drawMode) { setMouseCursor(juce::MouseCursor::CrosshairCursor); return; }
        bool nearEnd = false;
        const int idx = e.y > viewTop + kRuler ? hitNote(e, nearEnd) : -1;
        setMouseCursor(idx >= 0 ? (nearEnd ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::DraggingHandCursor)
                                : juce::MouseCursor::NormalCursor);
    }

    // ---- selection commands (keyboard) ----
    void selectAll()
    {
        selection.clear();
        if (const ohm::Track* t = session.selectedTrack())
            for (size_t i = 0; i < t->notes.size(); ++i) selection.push_back(static_cast<int>(i));
        repaint();
    }

    void deleteSelection()
    {
        if (selection.empty() || !session.selectedTrack()) return;
        const int track = session.selected;
        auto sel = selection;
        std::sort(sel.rbegin(), sel.rend());
        session.edit([&](ohm::Project& p) {
            auto& v = p.tracks[static_cast<size_t>(track)].notes;
            for (int i : sel) if (i < static_cast<int>(v.size())) v.erase(v.begin() + i);
        });
        selection.clear();
    }

    void nudge(double dBeats, int dSteps)
    {
        if (selection.empty() || !session.selectedTrack()) return;
        const int track = session.selected;
        session.edit([&](ohm::Project& p) {
            auto& v = p.tracks[static_cast<size_t>(track)].notes;
            for (int i : selection)
                if (i < static_cast<int>(v.size())) {
                    auto& n = v[static_cast<size_t>(i)];
                    n.start = std::max(0.0, n.start + dBeats);
                    n.degree = juce::jlimit(rows.lo, rows.hi, n.degree + dSteps);
                }
        });
        if (dSteps != 0 && !selection.empty()) {
            const auto& n = session.selectedTrack()->notes[static_cast<size_t>(selection.front())];
            session.previewNote(track, n.degree, static_cast<float>(n.velocity), 200);
        }
    }

    std::vector<ohm::Note> copySelection() const
    {
        std::vector<ohm::Note> out;
        const ohm::Track* t = session.selectedTrack();
        if (!t) return out;
        for (int i : selection) if (i < static_cast<int>(t->notes.size())) out.push_back(t->notes[static_cast<size_t>(i)]);
        double first = 1e18;
        for (const auto& n : out) first = std::min(first, n.start);
        for (auto& n : out) n.start -= first; // relative to the first note
        return out;
    }

    void paste(const std::vector<ohm::Note>& notes, double at)
    {
        if (notes.empty() || !session.selectedTrack() || session.selectedTrack()->kind != ohm::Track::Kind::Instrument) return;
        const int track = session.selected;
        session.edit([&](ohm::Project& p) {
            auto& v = p.tracks[static_cast<size_t>(track)].notes;
            selection.clear();
            double end = 0;
            for (auto n : notes) { n.start += at; end = std::max(end, n.end()); selection.push_back(static_cast<int>(v.size())); v.push_back(n); }
            p.bars = std::max(p.bars, static_cast<int>(std::ceil(end / 4.0)));
        });
    }

    double selectionEnd() const
    {
        double end = 0;
        if (const ohm::Track* t = session.selectedTrack())
            for (int i : selection) if (i < static_cast<int>(t->notes.size())) end = std::max(end, t->notes[static_cast<size_t>(i)].end());
        return end;
    }

    void validateSelection()
    {
        const ohm::Track* t = session.selectedTrack();
        const std::string id = t ? t->id : std::string();
        if (id != selectionTrack) { selection.clear(); selectionTrack = id; }
        const int n = t ? static_cast<int>(t->notes.size()) : 0;
        selection.erase(std::remove_if(selection.begin(), selection.end(), [n](int i) { return i >= n; }), selection.end());
    }

    std::vector<int> selection;
    bool drawMode = false;
    double lastVelocity = 0.8;

private:
    enum class Mode { None, Move, Resize, Band, Draw };
    Session& session;
    PianoRoll& owner;
    Mode mode = Mode::None;
    std::vector<std::pair<int, ohm::Note>> originals;
    std::vector<juce::Point<float>> stroke;
    juce::Line<float> band;
    std::string selectionTrack;
    double grabBeat = 0, lastLength = 1.0;
    int grabRow = 0, anchor = -1;

public:
    void paintOverlay(juce::Graphics& g)
    {
        if (mode == Mode::Band) {
            const auto r = juce::Rectangle<float>(band.getStart(), band.getEnd());
            g.setColour(theme::brass.withAlpha(0.12f));
            g.fillRect(r);
            g.setColour(theme::brass);
            g.drawRect(r, 1.0f);
        }
        if (mode == Mode::Draw && stroke.size() > 1) {
            juce::Path path;
            path.startNewSubPath(stroke.front());
            for (size_t i = 1; i < stroke.size(); ++i) path.lineTo(stroke[i]);
            g.setColour(juce::Colour(0xfff0cf7a));
            g.strokePath(path, juce::PathStrokeType(3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
};

// ------------------------------------------------------------------ velocity lane

class PianoRoll::Velocity final : public juce::Component {
public:
    Velocity(Session& s, Grid& g, juce::Viewport& v) : session(s), grid(g), view(v) {}

    float noteX(const ohm::Note& n) const { return grid.xAt(n.start) - static_cast<float>(view.getViewPositionX()) + 3.0f; }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(theme::panel);
        g.setColour(theme::line);
        g.drawHorizontalLine(0, 0, static_cast<float>(getWidth()));
        const ohm::Track* t = session.selectedTrack();
        if (!t || t->kind != ohm::Track::Kind::Instrument) return;
        const juce::Colour c = theme::fromHex(t->color);
        const float h = static_cast<float>(getHeight() - 8);
        for (size_t i = 0; i < t->notes.size(); ++i) {
            const auto& n = t->notes[i];
            const float x = noteX(n);
            if (x < -4 || x > getWidth() + 4) continue;
            const float top = 4 + h * (1.0f - static_cast<float>(n.velocity));
            const bool sel = std::find(grid.selection.begin(), grid.selection.end(), static_cast<int>(i)) != grid.selection.end();
            g.setColour(sel ? theme::ink : c);
            g.fillRect(x - 1, top, 3.0f, 4 + h - top);
            g.fillEllipse(x - 3.5f, top - 3.5f, 7, 7);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override { session.beginGesture(); mouseDrag(e); }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        const ohm::Track* t = session.selectedTrack();
        if (!t || t->kind != ohm::Track::Kind::Instrument || t->notes.empty()) return;
        int best = -1;
        float bestDx = 8.0f;
        for (size_t i = 0; i < t->notes.size(); ++i) {
            const float dx = std::fabs(noteX(t->notes[i]) - static_cast<float>(e.x));
            if (dx < bestDx) { bestDx = dx; best = static_cast<int>(i); }
        }
        if (best < 0) return;
        const double v = juce::jlimit(0.05, 1.0, 1.0 - (e.y - 4.0) / (getHeight() - 8.0));
        const bool inSel = std::find(grid.selection.begin(), grid.selection.end(), best) != grid.selection.end();
        const auto targets = inSel ? grid.selection : std::vector<int>{best};
        const int track = session.selected;
        session.edit([&](ohm::Project& p) {
            auto& notes = p.tracks[static_cast<size_t>(track)].notes;
            for (int i : targets) if (i < static_cast<int>(notes.size())) notes[static_cast<size_t>(i)].velocity = v;
        }, false);
        grid.lastVelocity = v;
    }

private:
    Session& session;
    Grid& grid;
    juce::Viewport& view;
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
        const auto& inst = (t ? session.instrumentFor(*t) : ohm::instrumentOrDefault("piano"));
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
    velocity = std::make_unique<Velocity>(session, *grid, viewport);
    viewport.setViewedComponent(grid.get(), false);
    viewport.setScrollBarsShown(true, true);
    viewport.setWantsKeyboardFocus(false);
    viewport.onScroll = [this] {
        grid->viewTop = viewport.getViewPositionY();
        keys->offset = viewport.getViewPositionY();
        keys->repaint();
        grid->repaint();
        velocity->repaint();
        updatePlayhead();
    };
    addAndMakeVisible(viewport);
    addAndMakeVisible(*keys);
    addAndMakeVisible(*velocity);
    velocityLabel.setText("Velocity", juce::dontSendNotification);
    velocityLabel.setColour(juce::Label::textColourId, theme::mute);
    velocityLabel.setFont(juce::FontOptions(11.5f));
    velocityLabel.setJustificationType(juce::Justification::centredRight);
    addAndMakeVisible(velocityLabel);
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
    drawToggle.setTooltip("Draw a melody line with the mouse; it becomes notes on the grid");
    drawToggle.setClickingTogglesState(true);
    drawToggle.setWantsKeyboardFocus(false);
    drawToggle.onClick = [this] { grid->drawMode = drawToggle.getToggleState(); grid->repaint(); };
    widgets::styleToggle(drawToggle);
    addAndMakeVisible(drawToggle);

    session.addChangeListener(this);
    changeListenerCallback(nullptr);
}

PianoRoll::~PianoRoll() { session.removeChangeListener(this); }

void PianoRoll::changeListenerCallback(juce::ChangeBroadcaster*)
{
    const ohm::Track* t = session.selectedTrack();
    juce::String text = t ? theme::utf8(t->name) : juce::String("No track");
    if (t && t->kind == ohm::Track::Kind::Instrument) {
        const auto& inst = session.instrumentFor(*t);
        if (inst.name != t->name) text << "   " << theme::utf8(inst.name);
        text << theme::dot << theme::utf8(session.tuning().name) << " in " << ohm::keyName(session.project.key);
    }
    title.setText(text, juce::dontSendNotification);
    grid->validateSelection();
    drawToggle.setEnabled(t && t->kind == ohm::Track::Kind::Instrument && !session.instrumentFor(*t).isDrum());
    const auto before = grid->rows;
    grid->rows = layoutFor(session);
    if (before.lo != grid->rows.lo || before.hi != grid->rows.hi || before.drum != grid->rows.drum) layoutGrid();
    else { grid->setSize(std::max(viewport.getMaximumVisibleWidth(), static_cast<int>(session.project.lengthInBeats() * grid->ppb) + 2), grid->getHeight()); }
    grid->repaint();
    keys->repaint();
    velocity->repaint();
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
    bar.removeFromRight(4);
    drawToggle.setBounds(bar.removeFromRight(96));
    bar.removeFromRight(8);
    zoom.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(4);
    snapBox.setBounds(bar.removeFromRight(140));
    title.setBounds(bar);
    auto lane = r.removeFromBottom(kVelocityLane);
    velocityLabel.setBounds(lane.removeFromLeft(kKeysWidth).reduced(4, 0));
    velocity->setBounds(lane);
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

bool PianoRoll::handleKey(const juce::KeyPress& key)
{
    static std::vector<ohm::Note> clipboard; // shared by every piano roll, relative to the first note
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    const bool cmd = mods.isCommandDown();
    const double g = session.grid > 0 ? session.grid : 0.25;
    auto& sel = grid->selection;
    if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) {
        if (sel.empty()) return false;
        grid->deleteSelection();
        return true;
    }
    if (code == juce::KeyPress::escapeKey) {
        if (sel.empty()) return false;
        sel.clear();
        grid->repaint();
        velocity->repaint();
        return true;
    }
    if (cmd && !mods.isShiftDown()) {
        const auto c = juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(code));
        if (c == 'A') { grid->selectAll(); velocity->repaint(); return true; }
        if (c == 'C' && !sel.empty()) { clipboard = grid->copySelection(); return true; }
        if (c == 'X' && !sel.empty()) { clipboard = grid->copySelection(); grid->deleteSelection(); return true; }
        if (c == 'V' && !clipboard.empty()) {
            grid->paste(clipboard, std::max(0.0, ohm::snapBeat(session.engine.position(), g)));
            return true;
        }
        if (c == 'D' && !sel.empty()) {
            const auto copy = grid->copySelection();
            grid->paste(copy, ohm::snapBeat(grid->selectionEnd(), g));
            return true;
        }
    }
    if (sel.empty() || cmd) return false;
    const int octave = grid->rows.drum ? 1 : session.tuning().notesPerOctave();
    if (code == juce::KeyPress::upKey) { grid->nudge(0, mods.isShiftDown() ? octave : 1); return true; }
    if (code == juce::KeyPress::downKey) { grid->nudge(0, mods.isShiftDown() ? -octave : -1); return true; }
    if (code == juce::KeyPress::leftKey) { grid->nudge(-(mods.isShiftDown() ? 4.0 : g), 0); return true; }
    if (code == juce::KeyPress::rightKey) { grid->nudge(mods.isShiftDown() ? 4.0 : g, 0); return true; }
    return false;
}
