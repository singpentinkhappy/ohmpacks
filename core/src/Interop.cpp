#include "ohm/Interop.h"

#include "ohm/Editing.h"
#include "ohm/Engine.h"
#include "ohm/Export.h"
#include "ohm/Instruments.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace ohm {
namespace {

struct Reader {
    const std::vector<uint8_t>& b;
    size_t i = 0, end = 0;
    bool ok = true;
    uint8_t byte()
    {
        if (i >= end) { ok = false; return 0; }
        return b[i++];
    }
    uint32_t var()
    {
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) {
            const uint8_t c = byte();
            v = (v << 7) | (c & 0x7f);
            if (!(c & 0x80)) return v;
        }
        ok = false;
        return v;
    }
};

uint32_t be(const std::vector<uint8_t>& b, size_t at, int n)
{
    uint32_t v = 0;
    for (int k = 0; k < n; ++k) v = (v << 8) | b[at + static_cast<size_t>(k)];
    return v;
}

// The scale step nearest to a pitch given in (fractional) MIDI notes.
int stepNear(const Tuning& t, int key, int octave, double midi)
{
    const int n = t.notesPerOctave();
    if (n == 0) return 0;
    const double target = 440.0 * std::pow(2.0, (midi - 69.0) / 12.0);
    int best = 0;
    double bestDiff = 1e9;
    for (int d = -6 * n; d <= 6 * n; ++d) {
        const double diff = std::fabs(std::log2(t.frequency(d, key, octave) / target));
        if (diff < bestDiff - 1e-12) { bestDiff = diff; best = d; }
    }
    return best;
}

std::string lower(std::string s)
{
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// An instrument named like the track ("Saron", "Kendang 10", "Gong Ageng"), so a song
// exported by OHMPACKS comes back with its own instruments. Nullptr when none.
const Instrument* instrumentNamed(const std::string& trackName, bool drums)
{
    const std::string n = lower(trackName);
    const Instrument* best = nullptr;
    for (const auto& inst : instrumentLibrary()) {
        if (inst.isDrum() != drums) continue;
        const std::string a = lower(inst.name), b = lower(inst.id);
        if (n == a || n == b) return &inst;
        // the name followed by a channel number or more words
        if (!best && n.size() > a.size() && n.compare(0, a.size(), a) == 0 && n[a.size()] == ' ') best = &inst;
    }
    return best;
}

struct RawNote { double start, end; int key, vel; double bendCents; std::string lyric; };
struct Part { std::string name; int program = -1; bool drums = false; std::vector<RawNote> notes; };

} // namespace

std::string instrumentForProgram(int p)
{
    if (p < 0) return "piano";
    if (p <= 3) return "piano";
    if (p <= 7) return "epiano";
    if (p <= 15) return p == 14 ? "gong" : "saron"; // chromatic percussion: bells, mallets
    if (p <= 23) return "organ";
    if (p <= 26) return "aguitar";
    if (p <= 31) return "eguitar";
    if (p <= 39) return "bass";
    if (p <= 51) return "pad";                   // strings and ensembles
    if (p <= 54) return "choir";
    if (p <= 55) return "pad";
    if (p <= 71) return "lead";                  // brass and reeds
    if (p <= 79) return p == 77 ? "shakuhachi" : "suling";
    if (p <= 87) return "lead";
    if (p <= 95) return "pad";
    if (p == 104) return "sitar";
    if (p == 107) return "koto";
    if (p == 108) return "kalimba";
    if (p >= 105 && p <= 111) return "aguitar";
    return "pad";
}

bool readMidiFile(const std::vector<uint8_t>& b, const Project& project, MidiImport& out, std::string& error)
{
    out = {};
    if (b.size() < 14 || be(b, 0, 4) != 0x4d546864u) { error = "This is not a MIDI file."; return false; }
    const int format = static_cast<int>(be(b, 8, 2));
    const int count = static_cast<int>(be(b, 10, 2));
    const int division = static_cast<int>(be(b, 12, 2));
    if (division & 0x8000) { error = "MIDI files timed in SMPTE frames are not supported; save it with beats (PPQ)."; return false; }
    if (format > 1) { error = "MIDI type 2 (separate patterns) is not supported."; return false; }
    const double ppq = std::max(1, division);
    size_t at = 8 + be(b, 4, 4);
    std::vector<Part> parts;
    for (int tr = 0; tr < count && at + 8 <= b.size(); ++tr) {
        const uint32_t len = be(b, at + 4, 4);
        if (be(b, at, 4) != 0x4d54726bu) { at += 8 + len; --tr; continue; } // unknown chunk
        Reader r{b, at + 8, std::min(b.size(), at + 8 + len)};
        at += 8 + len;
        std::string trackName;
        std::map<int, Part> byChannel; // per channel in this track
        std::map<int, int> programs;
        std::map<int, double> bend;              // channel -> cents
        std::map<std::pair<int, int>, std::vector<size_t>> open; // (channel, key) -> open notes
        std::string pendingLyric;
        uint32_t tick = 0;
        uint8_t status = 0;
        while (r.ok && r.i < r.end) {
            tick += r.var();
            uint8_t c = r.byte();
            if (c == 0xff) {
                const uint8_t type = r.byte();
                const uint32_t l = r.var();
                std::string text;
                std::vector<uint8_t> data;
                for (uint32_t k = 0; k < l && r.ok; ++k) data.push_back(r.byte());
                text.assign(data.begin(), data.end());
                if (type == 0x03) {
                    if (format == 1 && tr == 0 && out.title.empty()) out.title = text;
                    trackName = text;
                } else if (type == 0x51 && l == 3 && out.bpm <= 0) {
                    const double us = (data[0] << 16) | (data[1] << 8) | data[2];
                    if (us > 0) out.bpm = std::round(60000000.0 / us * 100.0) / 100.0;
                } else if (type == 0x06 && !text.empty()) {
                    out.sections.push_back({text, tick / ppq, 0, {}});
                } else if (type == 0x05) {
                    pendingLyric = text;
                } else if (type == 0x2f) {
                    break;
                }
                continue;
            }
            if (c == 0xf0 || c == 0xf7) { const uint32_t l = r.var(); for (uint32_t k = 0; k < l; ++k) r.byte(); continue; }
            uint8_t d1;
            if (c & 0x80) { status = c; d1 = r.byte(); }
            else d1 = c; // running status
            const int ch = status & 0x0f, hi = status & 0xf0;
            if (hi == 0xc0) { programs[ch] = d1; continue; }
            if (hi == 0xd0) continue;
            const uint8_t d2 = r.byte();
            if (hi == 0xe0) { bend[ch] = (((d2 << 7) | d1) - 8192) / 8192.0 * 200.0; continue; }
            auto& part = byChannel[ch];
            part.drums = ch == 9;
            if (hi == 0x90 && d2 > 0) {
                part.notes.push_back({tick / ppq, -1, d1, d2, bend[ch], pendingLyric});
                pendingLyric.clear();
                open[{ch, d1}].push_back(part.notes.size() - 1);
            } else if (hi == 0x80 || (hi == 0x90 && d2 == 0)) {
                auto& o = open[{ch, d1}];
                if (!o.empty()) { part.notes[o.front()].end = tick / ppq; o.erase(o.begin()); }
            }
        }
        for (auto& [ch, part] : byChannel) {
            for (auto& n : part.notes) if (n.end < 0) n.end = n.start + 0.25; // never released
            if (part.notes.empty()) continue;
            part.program = programs.count(ch) ? programs[ch] : -1;
            part.name = !trackName.empty() ? trackName : part.drums ? std::string("Drums") : "MIDI " + std::to_string(ch + 1);
            if (byChannel.size() > 1 && !trackName.empty()) part.name += " " + std::to_string(ch + 1);
            parts.push_back(std::move(part));
        }
    }
    if (parts.empty()) { error = "The MIDI file has no notes."; return false; }

    const Tuning& t = projectTuning(project);
    double last = 0;
    for (const auto& part : parts) {
        Track tr;
        tr.kind = Track::Kind::Instrument;
        tr.name = part.name;
        if (const Instrument* named = instrumentNamed(part.name, part.drums)) tr.instrument = named->id;
        else tr.instrument = part.drums ? "drums" : instrumentForProgram(part.program);
        const Instrument& inst = instrumentOrDefault(tr.instrument);
        if (inst.id != tr.instrument) tr.instrument = part.drums ? "drums" : "piano";
        const Instrument& use = instrumentOrDefault(tr.instrument);
        for (const auto& rn : part.notes) {
            Note n;
            n.start = rn.start;
            n.length = std::max(1.0 / 64.0, rn.end - rn.start);
            n.velocity = std::clamp(rn.vel / 127.0, 0.05, 1.0);
            n.lyric = rn.lyric;
            if (part.drums) {
                int row = -1;
                for (size_t k = 0; k < use.rows.size(); ++k)
                    if (gmDrumNote(use.rows[k].name, static_cast<int>(k)) == rn.key) { row = static_cast<int>(k); break; }
                if (row < 0) { ++out.skipped; continue; }
                n.degree = row;
            } else {
                n.degree = stepNear(t, project.key, use.octave, rn.key + rn.bendCents / 100.0);
            }
            tr.notes.push_back(n);
            last = std::max(last, n.end());
            ++out.notes;
        }
        std::sort(tr.notes.begin(), tr.notes.end(), [](const Note& a, const Note& c) { return a.start < c.start; });
        if (!tr.notes.empty()) out.tracks.push_back(std::move(tr));
    }
    std::sort(out.sections.begin(), out.sections.end(), [](const Section& a, const Section& c) { return a.start < c.start; });
    out.bars = std::max(1, static_cast<int>(std::ceil(last / 4.0 - 1e-9)));
    for (size_t k = 0; k < out.sections.size(); ++k) {
        const double end = k + 1 < out.sections.size() ? out.sections[k + 1].start : out.bars * 4.0;
        out.sections[k].length = std::max(0.0, end - out.sections[k].start);
    }
    out.sections.erase(std::remove_if(out.sections.begin(), out.sections.end(), [](const Section& s) { return s.length <= 0; }), out.sections.end());
    if (out.tracks.empty()) { error = "None of the MIDI notes fit a track (drum notes OHMPACKS has no sound for)."; return false; }
    return true;
}

int applyMidiImport(Project& project, const MidiImport& im, bool useTempo)
{
    const auto& colours = trackColours();
    for (auto tr : im.tracks) {
        tr.id = project.newTrackId();
        tr.color = colours[project.tracks.size() % colours.size()];
        project.tracks.push_back(std::move(tr));
    }
    if (useTempo && im.bpm > 0) project.bpm = std::clamp(im.bpm, 20.0, 400.0);
    project.bars = std::max(project.bars, std::min(im.bars, 512));
    if (project.sections.empty()) project.sections = im.sections;
    return static_cast<int>(im.tracks.size());
}

// ------------------------------------------------------------------ MusicXML

namespace {

std::string esc(const std::string& s)
{
    std::string o;
    for (char c : s) {
        switch (c) {
        case '&': o += "&amp;"; break;
        case '<': o += "&lt;"; break;
        case '>': o += "&gt;"; break;
        case '"': o += "&quot;"; break;
        default: o += c;
        }
    }
    return o;
}

// A duration in 16ths written as one note type (with a dot), or 0 if it needs a tie.
const char* typeOf(int d, bool& dot)
{
    dot = false;
    switch (d) {
    case 1: return "16th";
    case 2: return "eighth";
    case 3: dot = true; return "eighth";
    case 4: return "quarter";
    case 6: dot = true; return "quarter";
    case 8: return "half";
    case 12: dot = true; return "half";
    case 16: return "whole";
    default: return nullptr;
    }
}

// Split a duration into writable pieces, longest first.
std::vector<int> pieces(int d)
{
    static const int sizes[] = {16, 12, 8, 6, 4, 3, 2, 1};
    std::vector<int> out;
    while (d > 0)
        for (int s : sizes)
            if (s <= d) { out.push_back(s); d -= s; break; }
    return out;
}

struct Chord { int start, len; std::vector<double> midi; std::string lyric; };

void pitchXml(std::string& x, double midi, bool flats)
{
    static const char* sharpStep[12] = {"C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B"};
    static const int sharpAlt[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    static const char* flatStep[12] = {"C", "D", "D", "E", "E", "F", "G", "G", "A", "A", "B", "B"};
    static const int flatAlt[12] = {0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0};
    const int key = static_cast<int>(std::lround(midi));
    const double cents = (midi - key) * 100.0;
    const int pc = ((key % 12) + 12) % 12;
    const int octave = key / 12 - 1;
    double alter = (flats ? flatAlt[pc] : sharpAlt[pc]) + std::round(cents) / 100.0;
    x += "<pitch><step>";
    x += flats ? flatStep[pc] : sharpStep[pc];
    x += "</step>";
    if (std::fabs(alter) > 0.004) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%g", std::round(alter * 100.0) / 100.0);
        x += "<alter>" + std::string(buf) + "</alter>";
    }
    x += "<octave>" + std::to_string(octave) + "</octave></pitch>";
}

} // namespace

std::string musicXml(const Project& p)
{
    const Tuning& t = projectTuning(p);
    // Key signature for western 7-note scales.
    int fifths = 0;
    bool minor = false;
    if (t.notesPerOctave() == 7 && t.degreeNames.empty()) {
        static const int sf[12] = {0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5};
        minor = t.cents.size() > 2 && t.cents[2] < 350;
        fifths = sf[minor ? (p.key + 3) % 12 : p.key];
    }
    const bool flats = fifths < 0;
    std::vector<int> idx;
    for (size_t i = 0; i < p.tracks.size(); ++i) {
        const Track& tr = p.tracks[i];
        if (tr.kind == Track::Kind::Instrument && !tr.notes.empty() && !trackInstrument(tr, nullptr).isDrum()) idx.push_back(static_cast<int>(i));
    }
    if (idx.empty()) return {};
    const int bars = std::max(1, p.bars);
    std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
                    "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
                    "<score-partwise version=\"4.0\">\n";
    x += "<work><work-title>" + esc(p.title) + "</work-title></work>\n";
    x += "<identification><encoding><software>OHMPACKS</software></encoding>";
    if (!(t.notesPerOctave() == 7 && t.degreeNames.empty()) && t.notesPerOctave() != 12)
        x += "<miscellaneous><miscellaneous-field name=\"tuning\">" + esc(t.name) + "</miscellaneous-field></miscellaneous>";
    x += "</identification>\n<part-list>\n";
    for (size_t k = 0; k < idx.size(); ++k)
        x += "<score-part id=\"P" + std::to_string(k + 1) + "\"><part-name>" + esc(p.tracks[static_cast<size_t>(idx[k])].name) + "</part-name></score-part>\n";
    x += "</part-list>\n";
    for (size_t k = 0; k < idx.size(); ++k) {
        const Track& tr = p.tracks[static_cast<size_t>(idx[k])];
        // Notes to the 1/16 grid, grouped into chords; a later chord cuts the one before.
        std::map<int, Chord> at;
        for (const auto& n : tr.notes) {
            const int s = static_cast<int>(std::lround(n.start * 4.0));
            const int l = std::max(1, static_cast<int>(std::lround(n.length * 4.0)));
            if (s < 0 || s >= bars * 16) continue;
            auto& c = at[s];
            c.start = s;
            c.len = std::max(c.len, l);
            const double hz = noteFrequency(p, tr, n.degree);
            c.midi.push_back(69.0 + 12.0 * std::log2(std::max(1.0, hz) / 440.0));
            if (c.lyric.empty()) c.lyric = n.lyric;
        }
        std::vector<Chord> chords;
        for (auto& [s, c] : at) {
            std::sort(c.midi.begin(), c.midi.end());
            c.midi.erase(std::unique(c.midi.begin(), c.midi.end(), [](double a, double b) { return std::fabs(a - b) < 0.01; }), c.midi.end());
            chords.push_back(c);
        }
        for (size_t i = 0; i + 1 < chords.size(); ++i) chords[i].len = std::min(chords[i].len, chords[i + 1].start - chords[i].start);
        for (auto& c : chords) c.len = std::min(c.len, bars * 16 - c.start);
        // The lowest notes decide the clef.
        double sum = 0;
        int cnt = 0;
        for (const auto& c : chords) for (double m : c.midi) { sum += m; ++cnt; }
        const bool bass = cnt > 0 && sum / cnt < 55;

        x += "<part id=\"P" + std::to_string(k + 1) + "\">\n";
        size_t ci = 0;
        int pos = 0; // in 16ths
        // A chord that carries over a bar line: what is left of it.
        Chord carry{};
        bool carrying = false;
        for (int m = 0; m < bars; ++m) {
            x += "<measure number=\"" + std::to_string(m + 1) + "\">";
            if (m == 0) {
                x += "<attributes><divisions>4</divisions><key><fifths>" + std::to_string(fifths) + "</fifths><mode>" + (minor ? "minor" : "major") +
                     "</mode></key><time><beats>4</beats><beat-type>4</beat-type></time><clef><sign>" + (bass ? "F" : "G") + "</sign><line>" +
                     (bass ? "4" : "2") + "</line></clef></attributes>";
                char bpm[32];
                std::snprintf(bpm, sizeof bpm, "%g", std::round(p.bpm * 100.0) / 100.0);
                if (k == 0) x += "<direction placement=\"above\"><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>" + std::string(bpm) +
                                 "</per-minute></metronome></direction-type><sound tempo=\"" + bpm + "\"/></direction>";
            }
            if (k == 0)
                for (const auto& s : p.sections)
                    if (static_cast<int>(std::lround(s.start * 4.0)) == m * 16)
                        x += "<direction placement=\"above\"><direction-type><rehearsal>" + esc(s.name) + "</rehearsal></direction-type></direction>";
            const int barEnd = (m + 1) * 16;
            auto emit = [&](const std::vector<double>& midi, int dur, bool tieStart, bool tieStop, const std::string& lyric) {
                // A duration that is not one note type is written as tied pieces.
                const auto ps = pieces(dur);
                for (size_t q = 0; q < ps.size(); ++q) {
                    const bool tStop = tieStop || q > 0, tStart = tieStart || q + 1 < ps.size();
                    bool dot = false;
                    const char* type = typeOf(ps[q], dot);
                    for (size_t v = 0; v < (midi.empty() ? 1 : midi.size()); ++v) {
                        x += "<note>";
                        if (v > 0) x += "<chord/>";
                        if (midi.empty()) x += "<rest/>";
                        else pitchXml(x, midi[v], flats);
                        x += "<duration>" + std::to_string(ps[q]) + "</duration>";
                        if (!midi.empty()) {
                            if (tStop) x += "<tie type=\"stop\"/>";
                            if (tStart) x += "<tie type=\"start\"/>";
                        }
                        x += "<voice>1</voice><type>" + std::string(type) + "</type>";
                        if (dot) x += "<dot/>";
                        if (!midi.empty() && (tStop || tStart)) {
                            x += "<notations>";
                            if (tStop) x += "<tied type=\"stop\"/>";
                            if (tStart) x += "<tied type=\"start\"/>";
                            x += "</notations>";
                        }
                        if (v == 0 && q == 0 && !tieStop && !lyric.empty()) x += "<lyric><text>" + esc(lyric) + "</text></lyric>";
                        x += "</note>";
                    }
                }
            };
            if (carrying) {
                const int d = std::min(carry.len, barEnd - pos);
                carry.len -= d;
                emit(carry.midi, d, carry.len > 0, true, {});
                pos += d;
                carrying = carry.len > 0;
            }
            while (pos < barEnd) {
                if (ci < chords.size() && chords[ci].start < barEnd) {
                    Chord c = chords[ci++];
                    if (c.start > pos) { emit({}, c.start - pos, false, false, {}); pos = c.start; }
                    if (c.len <= 0) continue;
                    const int d = std::min(c.len, barEnd - pos);
                    emit(c.midi, d, c.len > d, false, c.lyric);
                    pos += d;
                    if (c.len > d) { carry = c; carry.len = c.len - d; carrying = true; }
                } else {
                    emit({}, barEnd - pos, false, false, {});
                    pos = barEnd;
                }
            }
            if (m + 1 == bars) x += "<barline location=\"right\"><bar-style>light-heavy</bar-style></barline>";
            x += "</measure>\n";
        }
        x += "</part>\n";
    }
    x += "</score-partwise>\n";
    return x;
}

} // namespace ohm
