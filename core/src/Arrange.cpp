#include "ohm/Arrange.h"
#include "ohm/Takes.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {

constexpr double kEps = 1e-9;

double secondsPerBeat(double bpm) { return 60.0 / std::max(1.0, bpm); }

void mergeSegments(std::vector<CompSegment>& comp)
{
    std::vector<CompSegment> out;
    for (const auto& s : comp) {
        if (!out.empty() && (out.back().take == s.take || std::fabs(out.back().at - s.at) < kEps)) {
            if (std::fabs(out.back().at - s.at) < kEps) out.back().take = s.take;
            continue;
        }
        out.push_back(s);
    }
    comp = std::move(out);
}

// The comp of a clip whose start moved `delta` beats later (negative = earlier).
void shiftComp(AudioClip& clip, double delta)
{
    if (!clip.isComped()) return;
    std::vector<CompSegment> next{{0.0, takeAt(clip, std::max(0.0, delta))}};
    for (const auto& s : clip.comp)
        if (s.at - delta > kEps) next.push_back({s.at - delta, s.take});
    mergeSegments(next);
    clip.comp = std::move(next);
}

void dropCompAfter(AudioClip& clip, double length)
{
    if (!clip.isComped()) return;
    auto& c = clip.comp;
    c.erase(std::remove_if(c.begin() + 1, c.end(), [&](const CompSegment& s) { return s.at >= length - kEps; }), c.end());
}

double clipEnd(const AudioClip& c) { return c.start + c.length; }

void sortTrack(Track& t)
{
    std::stable_sort(t.notes.begin(), t.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    std::stable_sort(t.clips.begin(), t.clips.end(), [](const AudioClip& a, const AudioClip& b) { return a.start < b.start; });
    std::stable_sort(t.regions.begin(), t.regions.end(), [](const NoteRegion& a, const NoteRegion& b) { return a.start < b.start; });
}

void growBars(Project& p, double endBeat)
{
    const int need = static_cast<int>(std::ceil(endBeat / 4.0 - kEps));
    p.bars = std::clamp(std::max(p.bars, need), 1, kMaxBars);
}

} // namespace

bool Clipboard::empty() const noexcept
{
    for (const auto& r : tracks) if (!r.empty()) return false;
    return true;
}

bool Selection::valid(const Project& p) const noexcept
{
    return firstTrack >= 0 && firstTrack <= lastTrack && lastTrack < static_cast<int>(p.tracks.size())
        && from >= 0.0 && to - from >= kMinRegionBeats;
}

// ------------------------------------------------------------------ clips

bool splitClip(AudioClip& clip, double at, double bpm, AudioClip& right)
{
    if (at < kMinRegionBeats || at > clip.length - kMinRegionBeats) return false;
    const double seconds = at * secondsPerBeat(bpm);
    right = clip;
    right.start = clip.start + at;
    right.length = clip.length - at;
    right.offset += seconds;
    for (auto& t : right.takes) t.offset += seconds;
    shiftComp(right, at);
    syncCompHead(right);

    right.fadeIn = 0.0; // the cut plays straight through
    right.clampFades();
    clip.length = at;
    clip.fadeOut = 0.0;
    clip.clampFades();
    dropCompAfter(clip, at);
    syncCompHead(clip);
    return true;
}

void trimClip(AudioClip& clip, double newStart, double newEnd, double bpm, double fileSeconds)
{
    const double spb = secondsPerBeat(bpm);
    const double end = clipEnd(clip);
    // How far the start may move earlier: no file may start before its beginning.
    double earliest = clip.offset;
    for (const auto& t : clip.takes) earliest = std::min(earliest, t.offset);
    double delta = std::max(0.0, newStart) - clip.start;
    delta = std::max(delta, -earliest / spb);
    delta = std::max(delta, -clip.start);
    delta = std::min(delta, clip.length - kMinRegionBeats);
    if (std::fabs(delta) > kEps) {
        clip.start += delta;
        clip.offset += delta * spb;
        for (auto& t : clip.takes) t.offset += delta * spb;
        clip.length = end - clip.start;
        shiftComp(clip, delta);
        syncCompHead(clip);
    }
    double length = std::max(kMinRegionBeats, newEnd - clip.start);
    if (fileSeconds > 0.0) length = std::min(length, std::max(kMinRegionBeats, (fileSeconds - clip.offset) / spb));
    clip.length = length;
    clip.clampFades();
    dropCompAfter(clip, length);
}

int splitClipsAt(Track& track, double beat, double bpm)
{
    int count = 0;
    for (size_t i = 0; i < track.clips.size(); ++i) {
        auto& c = track.clips[i];
        if (beat <= c.start + kEps || beat >= clipEnd(c) - kEps) continue;
        AudioClip right;
        if (!splitClip(c, beat - c.start, bpm, right)) continue;
        track.clips.insert(track.clips.begin() + static_cast<long>(i) + 1, std::move(right));
        ++i;
        ++count;
    }
    return count;
}

// ------------------------------------------------------------------ one track

Region copyRange(const Track& track, double from, double to, double bpm)
{
    Region r;
    r.kind = track.kind;
    for (const auto& n : track.notes) {
        if (n.start < from - kEps || n.start >= to - kEps) continue;
        Note c = n;
        c.start = std::max(0.0, n.start - from);
        c.length = std::max(kMinRegionBeats, std::min(n.length, to - n.start));
        r.notes.push_back(std::move(c));
    }
    for (const auto& reg : track.regions) {
        if (reg.start >= to - kEps || reg.end() <= from + kEps) continue;
        NoteRegion c = reg;
        c.start = std::max(from, reg.start) - from;
        c.length = std::min(to, reg.end()) - std::max(from, reg.start);
        if (c.length >= kMinRegionBeats) r.regions.push_back(std::move(c));
    }
    for (const auto& clip : track.clips) {
        if (clip.start >= to - kEps || clipEnd(clip) <= from + kEps) continue;
        AudioClip c = clip;
        trimClip(c, std::max(from, clip.start), std::min(to, clipEnd(clip)), bpm);
        c.start -= from;
        if (c.length >= kMinRegionBeats) r.clips.push_back(std::move(c));
    }
    return r;
}

void eraseRange(Track& track, double from, double to, double bpm)
{
    if (to - from < kEps) return;
    std::vector<Note> notes;
    for (auto n : track.notes) {
        if (n.start >= from - kEps && n.start < to - kEps) continue;
        if (n.start < from && n.end() > from) n.length = std::max(kMinRegionBeats, from - n.start);
        notes.push_back(std::move(n));
    }
    track.notes = std::move(notes);

    std::vector<NoteRegion> regions;
    for (const auto& reg : track.regions) {
        if (reg.start >= to - kEps || reg.end() <= from + kEps) { regions.push_back(reg); continue; }
        if (reg.start < from - kMinRegionBeats) { NoteRegion left = reg; left.length = from - reg.start; regions.push_back(std::move(left)); }
        if (reg.end() > to + kMinRegionBeats) { NoteRegion right = reg; right.start = to; right.length = reg.end() - to; regions.push_back(std::move(right)); }
    }
    track.regions = std::move(regions);

    std::vector<AudioClip> clips;
    for (const auto& clip : track.clips) {
        const double end = clipEnd(clip);
        if (clip.start >= to - kEps || end <= from + kEps) { clips.push_back(clip); continue; }
        if (clip.start < from - kMinRegionBeats) {
            AudioClip left = clip;
            trimClip(left, clip.start, from, bpm);
            clips.push_back(std::move(left));
        }
        if (end > to + kMinRegionBeats) {
            AudioClip right = clip;
            trimClip(right, to, end, bpm);
            clips.push_back(std::move(right));
        }
    }
    track.clips = std::move(clips);
}

void pasteRegion(Track& track, const Region& region, double length, double at, double bpm)
{
    eraseRange(track, at, at + length, bpm);
    if (track.kind == Track::Kind::Instrument) {
        for (auto n : region.notes) { n.start += at; track.notes.push_back(std::move(n)); }
        for (auto g : region.regions) { g.start += at; track.regions.push_back(std::move(g)); }
    } else
        for (auto c : region.clips) { c.start += at; track.clips.push_back(std::move(c)); }
    sortTrack(track);
}

// ------------------------------------------------------------------ the song

Clipboard copySelection(const Project& project, const Selection& sel)
{
    Clipboard cb;
    if (!sel.valid(project)) return cb;
    cb.length = sel.length();
    for (int t = sel.firstTrack; t <= sel.lastTrack; ++t)
        cb.tracks.push_back(copyRange(project.tracks[static_cast<size_t>(t)], sel.from, sel.to, project.bpm));
    return cb;
}

void deleteSelection(Project& project, const Selection& sel)
{
    if (!sel.valid(project)) return;
    for (int t = sel.firstTrack; t <= sel.lastTrack; ++t)
        eraseRange(project.tracks[static_cast<size_t>(t)], sel.from, sel.to, project.bpm);
}

Selection pasteClipboard(Project& project, const Clipboard& clip, int firstTrack, double at)
{
    Selection out;
    const int count = static_cast<int>(project.tracks.size());
    if (clip.tracks.empty() || clip.length < kMinRegionBeats || count == 0) return out;
    firstTrack = std::clamp(firstTrack, 0, count - 1);
    at = std::max(0.0, at);
    // Keep the paste inside the longest song the view edits.
    if (at + clip.length > kMaxBars * 4.0) at = std::max(0.0, kMaxBars * 4.0 - clip.length);
    int last = firstTrack;
    for (size_t i = 0; i < clip.tracks.size(); ++i) {
        const int t = firstTrack + static_cast<int>(i);
        if (t >= count) break;
        pasteRegion(project.tracks[static_cast<size_t>(t)], clip.tracks[i], clip.length, at, project.bpm);
        last = t;
    }
    growBars(project, at + clip.length);
    return {firstTrack, last, at, at + clip.length};
}

Selection duplicateSelection(Project& project, const Selection& sel)
{
    if (!sel.valid(project)) return sel;
    return pasteClipboard(project, copySelection(project, sel), sel.firstTrack, sel.to);
}

Selection moveSelection(Project& project, const Selection& sel, int trackDelta, double beatDelta, bool copy)
{
    if (!sel.valid(project)) return sel;
    const int count = static_cast<int>(project.tracks.size());
    const int height = sel.lastTrack - sel.firstTrack + 1;
    int first = std::clamp(sel.firstTrack + trackDelta, 0, count - height);
    // Audio only lands on audio tracks and notes on instrument tracks: when the
    // destination does not match, the selection stays on its own tracks.
    const Clipboard cb = copySelection(project, sel);
    for (int i = 0; i < height; ++i)
        if (!cb.tracks[static_cast<size_t>(i)].empty()
            && project.tracks[static_cast<size_t>(first + i)].kind != cb.tracks[static_cast<size_t>(i)].kind) {
            first = sel.firstTrack;
            break;
        }
    const double at = std::max(0.0, sel.from + beatDelta);
    if (first == sel.firstTrack && std::fabs(at - sel.from) < kEps) return sel;
    if (!copy) deleteSelection(project, sel);
    return pasteClipboard(project, cb, first, at);
}

int splitAt(Project& project, double beat, const Selection* sel)
{
    int count = 0;
    const int n = static_cast<int>(project.tracks.size());
    const int a = sel ? std::max(0, sel->firstTrack) : 0, z = sel ? std::min(n - 1, sel->lastTrack) : n - 1;
    for (int t = a; t <= z; ++t) count += splitClipsAt(project.tracks[static_cast<size_t>(t)], beat, project.bpm);
    return count;
}

void insertTime(Project& project, double at, double beats)
{
    if (beats < kMinRegionBeats) return;
    at = std::max(0.0, at);
    for (auto& t : project.tracks) {
        splitClipsAt(t, at, project.bpm);
        for (auto& n : t.notes) if (n.start >= at - kEps) n.start += beats;
        for (auto& c : t.clips) if (c.start >= at - kEps) c.start += beats;
        for (auto& g : t.regions) {
            if (g.start >= at - kEps) g.start += beats;
            else if (g.end() > at + kEps) g.length += beats; // the space goes inside the region
        }
    }
    const int barsAdded = static_cast<int>(std::lround(beats / 4.0));
    for (auto& s : project.sections) {
        if (s.start >= at - kEps) { s.start += beats; continue; }
        if (s.end() <= at + kEps) continue;
        s.length += beats; // the bars go inside this section
        if (!s.chords.empty() && barsAdded > 0) {
            const size_t bar = std::min(s.chords.size(), static_cast<size_t>(std::max(0.0, (at - s.start) / 4.0)));
            const int chord = s.chords[bar > 0 ? bar - 1 : 0];
            s.chords.insert(s.chords.begin() + static_cast<long>(bar), static_cast<size_t>(barsAdded), chord);
        }
    }
    if (project.loopStart >= at - kEps) project.loopStart += beats;
    if (project.loopEnd > at + kEps) project.loopEnd += beats;
    project.bars = std::clamp(project.bars + static_cast<int>(std::ceil(beats / 4.0 - kEps)), 1, kMaxBars);
}

void deleteTime(Project& project, double from, double to)
{
    from = std::max(0.0, from);
    const double len = to - from;
    if (len < kMinRegionBeats) return;
    for (auto& t : project.tracks) {
        eraseRange(t, from, to, project.bpm);
        for (auto& n : t.notes) if (n.start >= to - kEps) n.start -= len;
        for (auto& c : t.clips) if (c.start >= to - kEps) c.start = std::max(0.0, c.start - len);
        for (auto& g : t.regions) if (g.start >= to - kEps) g.start = std::max(0.0, g.start - len);
        // A region on both sides of the gap: eraseRange left two parts; join them again.
        sortTrack(t);
        for (size_t i = 0; i + 1 < t.regions.size(); ++i)
            if (t.regions[i].name == t.regions[i + 1].name && std::fabs(t.regions[i].end() - from) < kEps && std::fabs(t.regions[i + 1].start - from) < kEps) {
                t.regions[i].length += t.regions[i + 1].length;
                t.regions.erase(t.regions.begin() + static_cast<long>(i + 1));
            }
    }
    const auto map = [&](double b) { return b <= from ? b : (b >= to ? b - len : from); };
    std::vector<Section> sections;
    for (auto s : project.sections) {
        const double a = map(s.start), z = map(s.end());
        if (z - a < kMinRegionBeats) continue;
        const int barsGone = static_cast<int>(std::lround((s.length - (z - a)) / 4.0));
        if (!s.chords.empty() && barsGone > 0) {
            const size_t bar = std::min(s.chords.size(), static_cast<size_t>(std::max(0.0, (from - s.start) / 4.0)));
            const size_t gone = std::min(s.chords.size() - bar, static_cast<size_t>(barsGone));
            s.chords.erase(s.chords.begin() + static_cast<long>(bar), s.chords.begin() + static_cast<long>(bar + gone));
        }
        s.start = a;
        s.length = z - a;
        sections.push_back(std::move(s));
    }
    project.sections = std::move(sections);
    project.loopStart = map(project.loopStart);
    project.loopEnd = map(project.loopEnd);
    if (project.loopEnd - project.loopStart < 1.0) { project.loop = false; project.loopEnd = project.loopStart + 4.0; }
    project.bars = std::clamp(static_cast<int>(std::ceil((project.bars * 4.0 - len) / 4.0 - kEps)), 1, kMaxBars);
}

void fitBars(Project& project)
{
    double end = 0.0;
    for (const auto& t : project.tracks) {
        for (const auto& n : t.notes) end = std::max(end, n.end());
        for (const auto& c : t.clips) end = std::max(end, clipEnd(c));
        for (const auto& g : t.regions) end = std::max(end, g.end());
    }
    growBars(project, end);
}

// ------------------------------------------------------------------ crossfades and named regions

double crossfadeAt(Track& track, double beat, double beats, double bpm, const std::function<double(const AudioClip&)>& fileSeconds)
{
    sortTrack(track);
    // The pair whose meeting point (the end of one, the start of a later one) is nearest `beat`.
    int left = -1, right = -1;
    double best = 1.0 + kEps;
    for (size_t i = 0; i < track.clips.size(); ++i)
        for (size_t j = 0; j < track.clips.size(); ++j) {
            if (i == j) continue;
            const AudioClip& a = track.clips[i];
            const AudioClip& b = track.clips[j];
            if (b.start <= a.start + kEps) continue;
            const double aEnd = clipEnd(a);
            if (b.start > aEnd + kEps || clipEnd(b) <= aEnd + kEps) continue; // must touch or overlap, b ends later
            const double meet = 0.5 * (aEnd + b.start);
            if (std::fabs(meet - beat) < best) { best = std::fabs(meet - beat); left = static_cast<int>(i); right = static_cast<int>(j); }
        }
    if (left < 0) return -1.0;
    AudioClip& a = track.clips[static_cast<size_t>(left)];
    AudioClip& b = track.clips[static_cast<size_t>(right)];
    const double meet = 0.5 * (clipEnd(a) + b.start);
    const double half = std::max(kMinRegionBeats, beats) / 2.0;
    const double aSeconds = fileSeconds ? fileSeconds(a) : 0.0, bSeconds = fileSeconds ? fileSeconds(b) : 0.0;
    // Lengthen each into the other, never past the other clip's far end.
    const double aEnd = std::min(meet + half, clipEnd(b) - kMinRegionBeats);
    const double bStart = std::max(meet - half, a.start + kMinRegionBeats);
    trimClip(a, a.start, std::max(clipEnd(a), aEnd), bpm, aSeconds);
    trimClip(b, std::min(b.start, bStart), clipEnd(b), bpm, bSeconds);
    const double overlap = clipEnd(a) - b.start;
    if (overlap >= kMinRegionBeats) {
        a.fadeOut = overlap;
        b.fadeIn = overlap;
    } else { // no audio to overlap with: fade both sides of the cut
        a.fadeOut = std::min(half, a.length);
        b.fadeIn = std::min(half, b.length);
    }
    a.clampFades();
    b.clampFades();
    return overlap >= kMinRegionBeats ? overlap : 0.0;
}

int regionAt(const Track& track, double beat)
{
    for (int i = static_cast<int>(track.regions.size()) - 1; i >= 0; --i) {
        const auto& g = track.regions[static_cast<size_t>(i)];
        if (beat >= g.start - kEps && beat < g.end() - kEps) return i;
    }
    return -1;
}

void nameRegion(Track& track, double from, double to, const std::string& name)
{
    if (to - from < kMinRegionBeats) return;
    std::vector<NoteRegion> regions;
    for (const auto& g : track.regions) {
        if (g.start >= to - kEps || g.end() <= from + kEps) { regions.push_back(g); continue; }
        if (g.start < from - kMinRegionBeats) { NoteRegion l = g; l.length = from - g.start; regions.push_back(std::move(l)); }
        if (g.end() > to + kMinRegionBeats) { NoteRegion r = g; r.start = to; r.length = g.end() - to; regions.push_back(std::move(r)); }
    }
    regions.push_back({from, to - from, name});
    track.regions = std::move(regions);
    sortTrack(track);
}

int removeRegions(Track& track, double from, double to)
{
    const auto before = track.regions.size();
    track.regions.erase(std::remove_if(track.regions.begin(), track.regions.end(),
                                       [&](const NoteRegion& g) { return g.start >= from - kEps && g.start < to - kEps; }),
                        track.regions.end());
    return static_cast<int>(before - track.regions.size());
}

} // namespace ohm
