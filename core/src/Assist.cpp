#include "ohm/Assist.h"

#include "ohm/Composer.h"
#include "ohm/Editing.h"
#include "ohm/Effects.h"
#include "ohm/Instruments.h"
#include "ohm/Loudness.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <numeric>
#include <set>

namespace ohm {
namespace {

constexpr double kPi = 3.14159265358979323846;

int wrap(int d, int n) noexcept { return n <= 0 ? 0 : ((d % n) + n) % n; }
int floorDiv(int d, int n) noexcept { return n <= 0 ? 0 : (d >= 0 ? d / n : -((-d + n - 1) / n)); }
double clampd(double v, double lo, double hi) noexcept { return std::max(lo, std::min(hi, v)); }
double dbToGain(double db) noexcept { return std::pow(10.0, db / 20.0); }
double gainToDb(double g) noexcept { return g > 1e-10 ? 20.0 * std::log10(g) : -200.0; }

std::string fmt(const char* f, double a)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}

std::string lower(std::string s)
{
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// Absolute cents of a scale step (octaves included).
double centsOf(const Tuning& t, int degree)
{
    const int n = t.notesPerOctave();
    if (n == 0) return 0;
    return floorDiv(degree, n) * t.period + t.cents[static_cast<size_t>(wrap(degree, n))];
}

// Western-style harmony by thirds: 7-note scales that are not gamelan laras.
bool triadic(const Tuning& t)
{
    if (t.notesPerOctave() != 7 || !t.degreeNames.empty()) return false;
    for (int i = 1; i < 7; ++i)
        if (t.cents[static_cast<size_t>(i)] - t.cents[static_cast<size_t>(i - 1)] < 80) return false;
    return true;
}

// Distance in cents between two pitch classes, folded into one period.
double pcDistance(const Tuning& t, int a, int b)
{
    double d = std::fmod(std::fabs(centsOf(t, a) - centsOf(t, b)), t.period);
    return std::min(d, t.period - d);
}

void setParam(FxSlot& slot, const std::string& id, double value)
{
    for (auto& p : slot.params)
        if (p.first == id) { p.second = value; return; }
    slot.params.emplace_back(id, value);
}

FxSlot* findSlot(std::vector<FxSlot>& chain, const std::string& type)
{
    for (auto& s : chain)
        if (s.type == type) return &s;
    return nullptr;
}
const FxSlot* findSlot(const std::vector<FxSlot>& chain, const std::string& type)
{
    for (auto& s : chain)
        if (s.type == type) return &s;
    return nullptr;
}

bool isAccompaniment(const std::string& role)
{
    return role == "keys" || role == "pad" || role == "guitar" || role == "pluck" || role == "bass" || role == "brass";
}

// Section index at a beat, -1 outside.
int sectionAt(const Project& p, double beat)
{
    for (size_t i = 0; i < p.sections.size(); ++i)
        if (beat >= p.sections[i].start - 1e-9 && beat < p.sections[i].end() - 1e-9) return static_cast<int>(i);
    return -1;
}

} // namespace

// ================================================================== autocorrection

std::vector<Note> smartQuantize(const std::vector<Note>& notes, const QuantizeOptions& o)
{
    std::vector<Note> out = notes;
    if (notes.empty() || o.grid <= 0) return out;
    const double strength = clampd(o.strength, 0, 1);
    // The grid line nearest to a beat, with swing moving every second line later.
    auto target = [&](double beat) {
        const double cell = std::floor(beat / o.grid);
        double best = beat, bestDist = 1e9;
        for (double c = cell - 1; c <= cell + 2; c += 1) {
            double line = c * o.grid;
            const long long ci = static_cast<long long>(std::llround(c));
            if (ci % 2 != 0) line += clampd(o.swing, 0, 1) * o.grid / 3.0;
            if (std::fabs(line - beat) < bestDist) { bestDist = std::fabs(line - beat); best = line; }
        }
        return std::max(0.0, best);
    };
    // Group notes that start together (within 1/16 of a beat) so chords move as one.
    std::vector<size_t> order(notes.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return notes[a].start < notes[b].start; });
    size_t i = 0;
    while (i < order.size()) {
        size_t j = i + 1;
        while (j < order.size() && notes[order[j]].start - notes[order[i]].start < 0.0625) ++j;
        const double anchor = notes[order[i]].start;
        const double line = target(anchor);
        const double off = line - anchor;
        const double move = std::fabs(off) <= o.keep * o.grid ? 0.0 : off * strength;
        for (size_t k = i; k < j; ++k) {
            Note& n = out[order[k]];
            const double oldEnd = n.end();
            n.start = std::max(0.0, n.start + move);
            if (o.lengths) {
                const double endLine = target(oldEnd);
                const double newEnd = oldEnd + (endLine - oldEnd) * strength;
                n.length = std::max(o.grid * 0.25, newEnd - n.start);
            }
        }
        i = j;
    }
    return out;
}

std::vector<Note> humanize(const std::vector<Note>& notes, double amount, unsigned seed)
{
    std::vector<Note> out = notes;
    amount = clampd(amount, 0, 1);
    unsigned s = seed * 2654435761u + 12345u;
    auto rnd = [&]() { // -1..1
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<double>(s % 20001u) / 10000.0 - 1.0;
    };
    for (auto& n : out) {
        const double beatPos = n.start - std::floor(n.start + 1e-9);
        const bool downbeat = std::fabs(std::fmod(n.start + 1e-9, 4.0)) < 0.01;
        const bool onBeat = beatPos < 0.01;
        double t = rnd() * 0.025 * amount; // up to ~12 ms at 120 BPM
        n.start = std::max(0.0, n.start + t);
        double v = n.velocity * (1.0 + rnd() * 0.12 * amount);
        if (downbeat) v *= 1.0 + 0.08 * amount;
        else if (!onBeat) v *= 1.0 - 0.06 * amount;
        n.velocity = clampd(v, 0.05, 1.0);
        n.length = std::max(0.02, n.length * (1.0 + rnd() * 0.05 * amount));
    }
    return out;
}

std::vector<int> chordTonesOf(int n, int root)
{
    if (n == 7) return {wrap(root, n), wrap(root + 2, n), wrap(root + 4, n)};
    if (n <= 0) return {};
    return {wrap(root, n), wrap(root + 2, n), wrap(root + 3, n)};
}

std::string chordName(const Project& project, int root)
{
    const Tuning& t = projectTuning(project);
    const int n = t.notesPerOctave();
    if (!triadic(t)) return stepName(t, project.key, wrap(root, std::max(1, n)));
    const double base = centsOf(t, root);
    const double third = centsOf(t, root + 2) - base, fifth = centsOf(t, root + 4) - base;
    const int semis = static_cast<int>(std::lround(std::fmod(base, t.period) / 100.0)) + project.key;
    std::string name = keyName(wrap(semis, 12));
    if (fifth < 650) name += "dim";
    else if (third < 350) name += "m";
    return name;
}

std::vector<ChordGuess> detectChords(const Project& project)
{
    std::vector<ChordGuess> out;
    const Tuning& t = projectTuning(project);
    const int n = t.notesPerOctave();
    if (n == 0) return out;
    bool fromSections = false;
    for (const auto& s : project.sections)
        if (!s.chords.empty()) fromSections = true;
    if (fromSections) {
        for (const auto& s : project.sections)
            for (size_t b = 0; b < s.chords.size(); ++b) {
                ChordGuess g;
                g.start = s.start + 4.0 * static_cast<double>(b);
                g.length = std::min(4.0, s.end() - g.start);
                g.root = wrap(s.chords[b], n);
                g.name = chordName(project, g.root);
                g.confidence = 1.0;
                out.push_back(g);
            }
        return out;
    }
    int prev = 0;
    for (int bar = 0; bar < project.bars; ++bar) {
        const double a = bar * 4.0, b = a + 4.0;
        std::vector<double> w(static_cast<size_t>(n), 0.0);
        double total = 0;
        for (const auto& tr : project.tracks) {
            if (tr.kind != Track::Kind::Instrument || tr.mute) continue;
            if (instrumentOrDefault(tr.instrument).isDrum()) continue;
            const std::string role = mixRole(project, tr);
            if (role == "drone" || role == "fx") continue;
            const double roleWeight = role == "bass" ? 2.0 : 1.0;
            for (const auto& note : tr.notes) {
                const double ov = std::min(b, note.end()) - std::max(a, note.start);
                if (ov <= 0) continue;
                const bool strong = std::fabs(note.start - std::round(note.start)) < 0.02;
                const double wt = ov * note.velocity * roleWeight * (strong ? 1.3 : 1.0);
                w[static_cast<size_t>(wrap(note.degree, n))] += wt;
                total += wt;
            }
        }
        ChordGuess g;
        g.start = a;
        g.length = 4;
        if (total <= 0) {
            g.root = prev;
            g.confidence = 0;
        } else {
            double best = -1e9;
            for (int r = 0; r < n; ++r) {
                const auto tones = chordTonesOf(n, r);
                double sc = 1.25 * w[static_cast<size_t>(tones[0])] + w[static_cast<size_t>(tones[1])] + 0.9 * w[static_cast<size_t>(tones[2])];
                if (triadic(t) && t.cents[static_cast<size_t>(wrap(r + 4, n))] - t.cents[static_cast<size_t>(r)] + (r + 4 >= n ? t.period : 0) < 650)
                    sc *= 0.8; // diminished chords only when clearly there
                if (sc > best) { best = sc; g.root = r; }
            }
            double inChord = 0;
            for (int d : chordTonesOf(n, g.root)) inChord += w[static_cast<size_t>(d)];
            g.confidence = clampd(inChord / total, 0, 1);
        }
        g.name = chordName(project, g.root);
        prev = g.root;
        out.push_back(g);
    }
    return out;
}

std::vector<NoteIssue> findWrongNotes(const Project& project, int track)
{
    std::vector<NoteIssue> out;
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return out;
    const Track& tr = project.tracks[static_cast<size_t>(track)];
    const Tuning& t = projectTuning(project);
    const int n = t.notesPerOctave();
    if (!triadic(t) || tr.kind != Track::Kind::Instrument || instrumentOrDefault(tr.instrument).isDrum()) return out;
    const std::string role = mixRole(project, tr);
    if (role == "drone" || role == "fx" || role == "perc" || role == "drums") return out;
    const auto chords = detectChords(project);
    for (size_t i = 0; i < tr.notes.size(); ++i) {
        const Note& note = tr.notes[i];
        const bool strong = std::fabs(note.start - std::round(note.start)) < 0.02;
        if (!strong && note.length < 0.99) continue; // passing notes are fine
        const ChordGuess* g = nullptr;
        for (const auto& c : chords)
            if (note.start >= c.start - 1e-9 && note.start < c.start + c.length - 1e-9) { g = &c; break; }
        if (!g || g->confidence < 0.45) continue;
        const auto tones = chordTonesOf(n, g->root);
        const int pc = wrap(note.degree, n);
        if (std::find(tones.begin(), tones.end(), pc) != tones.end()) continue;
        if (pc == wrap(g->root + 6, n)) continue; // the seventh: colour
        double nearest = 1e9;
        for (int d : tones) nearest = std::min(nearest, pcDistance(t, pc, d));
        if (nearest > 150) continue; // a whole tone from the chord: colour, not a clash
        // The nearest chord tone, moving as little as possible.
        int best = note.degree;
        double bestCents = 1e9;
        for (int dd = -2; dd <= 2; ++dd) {
            const int cand = note.degree + dd;
            if (std::find(tones.begin(), tones.end(), wrap(cand, n)) == tones.end()) continue;
            const double c = std::fabs(centsOf(t, cand) - centsOf(t, note.degree));
            if (c < bestCents - 1e-6) { bestCents = c; best = cand; }
        }
        NoteIssue is;
        is.note = static_cast<int>(i);
        is.at = note.start;
        is.degree = note.degree;
        is.suggestion = best;
        is.reason = stepName(t, project.key, note.degree) + " clashes with " + g->name + " (bar " +
                    std::to_string(static_cast<int>(note.start / 4.0) + 1) + "), " + stepName(t, project.key, best) + " fits";
        out.push_back(is);
    }
    return out;
}

int fixWrongNotes(Project& project, int track)
{
    const auto issues = findWrongNotes(project, track);
    for (const auto& is : issues) project.tracks[static_cast<size_t>(track)].notes[static_cast<size_t>(is.note)].degree = is.suggestion;
    return static_cast<int>(issues.size());
}

std::vector<Reharm> reharmonize(const Project& project, int section)
{
    std::vector<Reharm> out;
    const Tuning& t = projectTuning(project);
    const int n = t.notesPerOctave();
    if (!triadic(t) || section < 0 || section >= static_cast<int>(project.sections.size())) return out;
    const Section& s = project.sections[static_cast<size_t>(section)];
    auto isDim = [&](int r) { return centsOf(t, r + 4) - centsOf(t, r) < 650; };
    std::set<int> seen;
    for (size_t b = 0; b < s.chords.size() && out.size() < 4; ++b) {
        const int from = wrap(s.chords[b], n);
        if (!seen.insert(from).second) continue;
        // Chords a third apart share two notes: the safest substitutions.
        const int down = wrap(from + 5, n), up = wrap(from + 2, n);
        Reharm r;
        r.section = section;
        r.bar = static_cast<int>(b);
        r.from = from;
        const std::string barText = "Bar " + std::to_string(b + 1) + ": ";
        if (!isDim(down)) {
            r.to = down;
            r.text = barText + chordName(project, down) + " instead of " + chordName(project, from) + " (shares two notes, softer)";
            out.push_back(r);
        } else if (!isDim(up)) {
            r.to = up;
            r.text = barText + chordName(project, up) + " instead of " + chordName(project, from) + " (shares two notes, brighter)";
            out.push_back(r);
        }
    }
    // A cadence that does not land: the last chord on the vi instead of the I.
    if (!s.chords.empty() && wrap(s.chords.back(), n) == 0 && s.chords.size() >= 2 && wrap(s.chords[s.chords.size() - 2], n) == 4) {
        Reharm r;
        r.section = section;
        r.bar = static_cast<int>(s.chords.size()) - 1;
        r.from = 0;
        r.to = 5;
        r.text = "Bar " + std::to_string(r.bar + 1) + ": " + chordName(project, 5) + " instead of " + chordName(project, 0) +
                 " (deceptive cadence, keeps the song moving)";
        out.push_back(r);
    }
    return out;
}

void applyReharm(Project& project, const Reharm& r)
{
    if (r.section < 0 || r.section >= static_cast<int>(project.sections.size())) return;
    Section& s = project.sections[static_cast<size_t>(r.section)];
    if (r.bar < 0 || r.bar >= static_cast<int>(s.chords.size())) return;
    const int n = projectTuning(project).notesPerOctave();
    s.chords[static_cast<size_t>(r.bar)] = r.to;
    int delta = wrap(r.to - r.from, n);
    if (delta > n / 2) delta -= n;
    const double a = s.start + 4.0 * r.bar, b = std::min(s.end(), a + 4.0);
    for (auto& tr : project.tracks) {
        if (tr.kind != Track::Kind::Instrument || tr.locked || instrumentOrDefault(tr.instrument).isDrum()) continue;
        if (!isAccompaniment(mixRole(project, tr))) continue;
        for (auto& note : tr.notes)
            if (note.start >= a - 1e-9 && note.start < b - 1e-9) note.degree += delta;
    }
}

// ================================================================== mix

std::string mixRole(const Project& project, const Track& track)
{
    (void) project;
    const std::string r = trackRole(track);
    if (r == "drums" || r == "perc" || r == "bass" || r == "keys" || r == "pad" || r == "guitar" || r == "pluck" || r == "balungan" ||
        r == "drone" || r == "fx" || r == "lead" || r == "brass")
        return r;
    if (!r.empty()) return r == "melody" ? "lead" : "gamelan";
    const std::string name = lower(track.name);
    auto has = [&](const char* w) { return name.find(w) != std::string::npos; };
    if (track.kind == Track::Kind::Audio) {
        if (has("vox") || has("vocal") || has("vokal") || has("voice") || has("sing")) return "vocal";
        if (has("guitar") || has("gitar")) return "guitar";
        if (has("bass")) return "bass";
        if (has("drum") || has("kick") || has("snare")) return "drums";
        return "audio";
    }
    const Instrument& inst = instrumentOrDefault(track.instrument);
    const std::string id = lower(inst.id);
    if (inst.isDrum()) return id.find("kit") != std::string::npos || id.find("drum") != std::string::npos || id.find("808") != std::string::npos ? "drums" : "perc";
    switch (inst.engine) {
    case SoundEngine::Voice: return "vocal";
    case SoundEngine::Bass: return "bass";
    case SoundEngine::Pad: return "pad";
    case SoundEngine::Keys:
    case SoundEngine::EPiano:
    case SoundEngine::Additive: return "keys";
    case SoundEngine::Pluck: return id.find("guitar") != std::string::npos || id.find("gitar") != std::string::npos ? "guitar" : "pluck";
    case SoundEngine::Metal:
    case SoundEngine::Bar:
    case SoundEngine::Gong:
    case SoundEngine::Angklung: return "gamelan";
    case SoundEngine::Noise:
    case SoundEngine::Granular: return "fx";
    default: break;
    }
    if (id.find("bass") != std::string::npos) return "bass";
    return "lead";
}

namespace {

double roleTarget(const std::string& role)
{
    static const std::map<std::string, double> t{{"drums", -21}, {"perc", -24}, {"bass", -27}, {"lead", -20}, {"vocal", -18},
                                                 {"keys", -24}, {"guitar", -23}, {"pad", -28}, {"pluck", -25}, {"balungan", -21},
                                                 {"gamelan", -23}, {"drone", -30}, {"fx", -30}, {"brass", -23}, {"audio", -22}};
    auto it = t.find(role);
    return it == t.end() ? -23 : it->second;
}

int rolePriority(const std::string& role)
{
    static const std::map<std::string, int> p{{"vocal", 10}, {"lead", 9}, {"bass", 8}, {"drums", 8}, {"balungan", 6}, {"guitar", 6},
                                              {"brass", 5}, {"keys", 5}, {"gamelan", 5}, {"audio", 5}, {"pluck", 4}, {"perc", 4},
                                              {"pad", 3}, {"drone", 2}, {"fx", 1}};
    auto it = p.find(role);
    return it == p.end() ? 4 : it->second;
}

// A copy of the project with one track, starting at `from` beats.
Project soloWindow(const Project& p, size_t track, double from)
{
    Project q = p;
    q.tracks = {p.tracks[track]};
    Track& t = q.tracks[0];
    t.mute = false;
    t.solo = false;
    q.masterEffects.clear();
    q.loop = false;
    std::vector<Note> notes;
    for (auto n : t.notes) {
        if (n.end() <= from) continue;
        if (n.start < from) { n.length -= from - n.start; n.start = from; }
        n.start -= from;
        notes.push_back(n);
    }
    t.notes = std::move(notes);
    const double spb = 60.0 / p.bpm;
    std::vector<AudioClip> clips;
    for (auto c : t.clips) {
        if (c.start + c.length <= from) continue;
        if (c.start < from) { c.offset += (from - c.start) * spb; c.length -= from - c.start; c.start = from; }
        c.start -= from;
        clips.push_back(c);
    }
    t.clips = std::move(clips);
    return q;
}

} // namespace

MixReport mixSuggestions(const Project& project, const AudioPool& pool, const CustomInstruments* custom, double seconds)
{
    MixReport rep;
    const Tuning& tun = projectTuning(project);
    // The loudest stretch: the longest Chorus or Drop, else the start.
    double from = 0;
    for (const auto& s : project.sections) {
        const std::string nm = lower(s.name);
        if (nm.find("chorus") != std::string::npos || nm.find("drop") != std::string::npos || nm.find("gongan b") != std::string::npos) {
            from = s.start;
            break;
        }
    }
    const double sr = 44100.0;
    struct Info { size_t index; std::string role; double lufs = -200, peak = -200, rms = -200, lowHz = 0, medHz = 0; double a = 1e9, b = -1e9; };
    std::vector<Info> infos;
    for (size_t i = 0; i < project.tracks.size(); ++i) {
        const Track& tr = project.tracks[i];
        Info in;
        in.index = i;
        in.role = mixRole(project, tr);
        Project q = soloWindow(project, i, from);
        std::vector<float> L, R;
        Engine::renderOffline(compileSong(q, pool, custom, nullptr, sr), sr, seconds, L, R);
        in.lufs = integratedLufs(L, R, sr);
        double pk = 0, sum = 0;
        for (size_t k = 0; k < L.size(); ++k) {
            pk = std::max(pk, static_cast<double>(std::max(std::fabs(L[k]), std::fabs(R[k]))));
            sum += 0.5 * (static_cast<double>(L[k]) * L[k] + static_cast<double>(R[k]) * R[k]);
        }
        in.peak = gainToDb(pk);
        in.rms = L.empty() ? -200 : gainToDb(std::sqrt(sum / static_cast<double>(L.size())));
        if (tr.kind == Track::Kind::Instrument && !trackInstrument(tr, custom).isDrum() && !tr.notes.empty()) {
            std::vector<double> f;
            for (const auto& n : tr.notes) {
                f.push_back(noteFrequency(project, tr, n.degree));
                in.a = std::min(in.a, n.start);
                in.b = std::max(in.b, n.end());
            }
            std::sort(f.begin(), f.end());
            in.lowHz = f.front();
            in.medHz = f[f.size() / 2];
        }
        (void) tun;
        rep.loudness.emplace_back(tr.id, in.lufs);
        infos.push_back(in);
    }

    // Only the balance between the parts changes: the median part keeps its level.
    std::vector<double> offs;
    for (const auto& in : infos)
        if (in.lufs > -70) offs.push_back(in.lufs - roleTarget(in.role));
    std::sort(offs.begin(), offs.end());
    const double anchor = offs.empty() ? 0.0 : offs[offs.size() / 2];
    for (const auto& in : infos) {
        const Track& tr = project.tracks[in.index];
        const std::string who = tr.name.empty() ? tr.id : tr.name;
        // Gain staging.
        if (in.lufs > -70) {
            const double aim = roleTarget(in.role) + anchor;
            const double delta = aim - in.lufs;
            if (std::fabs(delta) > 2.0) {
                MixAdvice a;
                a.track = tr.id;
                a.kind = "gain";
                a.value = clampd(tr.volume * dbToGain(delta), 0.02, 2.0);
                a.text = who + ": " + fmt("%.1f", std::fabs(delta)) + (delta > 0 ? " dB too quiet" : " dB too loud") + " for a " + in.role +
                         " part next to the others (" + fmt("%.1f", in.lufs) + " LUFS, aim " + fmt("%.1f", aim) + "). Volume " + fmt("%.2f", tr.volume) + " to " +
                         fmt("%.2f", a.value);
                rep.advice.push_back(a);
            }
        }
        // Low cut: room for the bass and the kick.
        const bool lowPart = in.role == "bass" || in.role == "drums" || in.role == "drone" || in.role == "perc";
        if (!lowPart && in.lufs > -70) {
            double cut = 0;
            if (in.lowHz * 0.75 >= 55) cut = clampd(std::round(in.lowHz * 0.75 / 5.0) * 5.0, 60, 200);
            else if (in.role == "vocal") cut = 90;
            else if (in.role == "guitar") cut = 80;
            const FxSlot* eq = findSlot(tr.effects, "eq");
            const double have = eq ? fxParam(*eq, "lowcut") : 20.0;
            if (cut >= 40 && have < cut - 10) {
                MixAdvice a;
                a.track = tr.id;
                a.kind = "lowcut";
                a.value = cut;
                a.text = who + ": low cut at " + fmt("%.0f", cut) + " Hz" +
                         (in.lowHz > 0 ? " (its lowest note is " + fmt("%.0f", in.lowHz) + " Hz)" : std::string()) +
                         " leaves room for the bass and kick";
                rep.advice.push_back(a);
            }
        }
        // Compression: a wide gap between peaks and the average level.
        const bool wantsComp = in.role == "vocal" || in.role == "bass" || in.role == "lead" || in.role == "audio" || in.role == "guitar";
        if (wantsComp && in.lufs > -70 && in.peak - in.rms > 15 && !findSlot(tr.effects, "compressor")) {
            MixAdvice a;
            a.track = tr.id;
            a.kind = "compress";
            a.value = clampd(std::round(in.rms + 8), -40, -6);
            const double ratio = in.role == "bass" ? 4 : 3;
            a.params = {{"threshold", a.value}, {"ratio", ratio}, {"attack", in.role == "bass" ? 20.0 : 8.0}, {"release", 120}, {"makeup", 3}};
            a.text = who + ": peaks are " + fmt("%.0f", in.peak - in.rms) + " dB above the average, a compressor (" + fmt("%.0f", ratio) +
                     ":1 at " + fmt("%.0f", a.value) + " dB) keeps it steady";
            rep.advice.push_back(a);
        }
    }

    // Masking: two pitched parts in the same range at the same time.
    std::set<std::string> panned;
    for (size_t i = 0; i < infos.size(); ++i)
        for (size_t j = i + 1; j < infos.size(); ++j) {
            const Info& x = infos[i];
            const Info& y = infos[j];
            if (x.medHz <= 0 || y.medHz <= 0 || x.lufs < -70 || y.lufs < -70) continue;
            if (x.role == "bass" && y.role == "bass") continue;
            const double overlap = std::min(x.b, y.b) - std::max(x.a, y.a);
            if (overlap < 0.3 * std::min(x.b - x.a, y.b - y.a)) continue;
            if (std::fabs(std::log2(x.medHz / y.medHz)) > 0.5) continue;
            const Info& keep = rolePriority(x.role) >= rolePriority(y.role) ? x : y;
            const Info& give = &keep == &x ? y : x;
            const Track& kt = project.tracks[keep.index];
            const Track& gt = project.tracks[give.index];
            const std::string kn = kt.name.empty() ? kt.id : kt.name, gn = gt.name.empty() ? gt.id : gt.name;
            MixAdvice a;
            a.track = gt.id;
            a.kind = "masking";
            a.value = clampd(std::round(keep.medHz * 2.0 / 10.0) * 10.0, 200, 5000); // the keeper's presence (2nd harmonic)
            a.params = {{"midfreq", a.value}, {"mid", -3}};
            a.text = gn + " and " + kn + " play in the same range: a 3 dB dip at " + fmt("%.0f", a.value) + " Hz on " + gn + " lets " + kn +
                     " through";
            rep.advice.push_back(a);
            if (std::fabs(gt.pan) < 0.1 && std::fabs(kt.pan) < 0.1 && panned.insert(gt.id).second) {
                MixAdvice p;
                p.track = gt.id;
                p.kind = "pan";
                p.value = panned.size() % 2 == 1 ? -0.35 : 0.35;
                p.text = gn + ": pan " + (p.value < 0 ? "left" : "right") + " a little, away from " + kn;
                rep.advice.push_back(p);
            }
        }
    return rep;
}

int applyMixAdvice(Project& project, const std::vector<MixAdvice>& advice)
{
    int applied = 0;
    for (const auto& a : advice) {
        const int i = project.indexOf(a.track);
        if (i < 0) continue;
        Track& t = project.tracks[static_cast<size_t>(i)];
        auto eqSlot = [&]() -> FxSlot& {
            if (FxSlot* s = findSlot(t.effects, "eq")) return *s;
            t.effects.insert(t.effects.begin(), makeFxSlot("eq"));
            return t.effects.front();
        };
        if (a.kind == "gain") t.volume = clampd(a.value, 0.0, 2.0);
        else if (a.kind == "pan") t.pan = clampd(a.value, -1, 1);
        else if (a.kind == "lowcut") setParam(eqSlot(), "lowcut", a.value);
        else if (a.kind == "masking") {
            FxSlot& eq = eqSlot();
            for (const auto& p : a.params) setParam(eq, p.first, p.second);
        } else if (a.kind == "compress") {
            if (findSlot(t.effects, "compressor")) continue;
            FxSlot c = makeFxSlot("compressor");
            for (const auto& p : a.params) setParam(c, p.first, p.second);
            auto pos = t.effects.begin();
            while (pos != t.effects.end() && pos->type == "eq") ++pos;
            t.effects.insert(pos, c);
        } else continue;
        ++applied;
    }
    return applied;
}

// ================================================================== master

const std::vector<MasterTarget>& masterTargets()
{
    static const std::vector<MasterTarget> v{{"spotify", "Spotify", -14, -1},  {"apple", "Apple Music", -16, -1},
                                             {"youtube", "YouTube", -14, -1},  {"tiktok", "TikTok / Reels", -13, -1},
                                             {"cd", "CD / Download", -10, -0.3}, {"club", "Club / DJ", -8, -0.3}};
    return v;
}

const MasterTarget* findMasterTarget(std::string_view id) noexcept
{
    for (const auto& t : masterTargets())
        if (t.id == id) return &t;
    return nullptr;
}

double truePeakDb(const std::vector<float>& left, const std::vector<float>& right)
{
    // 4x oversampling with a Hann-windowed sinc, 16 taps per phase.
    static const auto coeffs = [] {
        std::array<std::array<double, 16>, 3> c{};
        for (int p = 1; p <= 3; ++p) {
            const double frac = p / 4.0;
            double sum = 0;
            for (int k = -7; k <= 8; ++k) {
                const double x = frac - k;
                const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
                const double w = std::fabs(x) < 8 ? 0.5 * (1 + std::cos(kPi * x / 8.0)) : 0.0;
                c[static_cast<size_t>(p - 1)][static_cast<size_t>(k + 7)] = sinc * w;
                sum += sinc * w;
            }
            for (auto& v : c[static_cast<size_t>(p - 1)]) v /= sum;
        }
        return c;
    }();
    double peak = 0;
    for (const auto* ch : {&left, &right}) {
        const auto& x = *ch;
        const long long n = static_cast<long long>(x.size());
        for (long long i = 0; i < n; ++i) {
            peak = std::max(peak, static_cast<double>(std::fabs(x[static_cast<size_t>(i)])));
            for (size_t p = 0; p < 3; ++p) {
                double y = 0;
                for (long long k = -7; k <= 8; ++k) {
                    const long long j = i + k;
                    if (j >= 0 && j < n) y += x[static_cast<size_t>(j)] * coeffs[p][static_cast<size_t>(k + 7)];
                }
                peak = std::max(peak, std::fabs(y));
            }
        }
    }
    return gainToDb(peak);
}

MasterResult masterFor(Project& project, const std::string& targetId, const AudioPool& pool, const CustomInstruments* custom, bool apply)
{
    MasterResult res;
    const MasterTarget* target = findMasterTarget(targetId);
    if (!target) { res.summary = "Unknown target \"" + targetId + "\""; return res; }
    const double sr = 44100.0;
    Project dry = project;
    dry.masterEffects.clear();
    dry.masterVolume = 1.0; // the master fader comes after the chain: it goes to unity (0 dB)
    dry.loop = false;
    const double seconds = project.lengthInBeats() * 60.0 / std::max(1.0, project.bpm) + 1.5;
    std::vector<float> L, R;
    Engine::renderOffline(compileSong(dry, pool, custom, nullptr, sr), sr, seconds, L, R);
    res.lufsBefore = integratedLufs(L, R, sr);
    if (res.lufsBefore < -69) { res.summary = "The song is silent: nothing to master"; return res; }

    // Tonal balance: lows (< 150 Hz) against highs (> 4 kHz), one-pole filters on the mid signal.
    double lo = 0, hi = 0, all = 0, zl = 0, zh = 0;
    const double al = 1.0 - std::exp(-2.0 * kPi * 150.0 / sr), ah = 1.0 - std::exp(-2.0 * kPi * 4000.0 / sr);
    for (size_t i = 0; i < L.size(); ++i) {
        const double m = 0.5 * (static_cast<double>(L[i]) + R[i]);
        zl += al * (m - zl);
        zh += ah * (m - zh);
        lo += zl * zl;
        hi += (m - zh) * (m - zh);
        all += m * m;
    }
    const double balance = gainToDb(std::sqrt(lo / std::max(1e-20, all))) - gainToDb(std::sqrt(hi / std::max(1e-20, all)));
    // A typical finished mix sits around 14 dB more low than high energy by this measure.
    const double tilt = clampd(std::round((balance - 14.0) * 0.2 * 10.0) / 10.0, -1.5, 1.5);

    std::vector<FxSlot> chain;
    if (res.lufsBefore > target->lufs + 1.0) {
        FxSlot u = makeFxSlot("utility");
        setParam(u, "gain", clampd(std::round((target->lufs - res.lufsBefore - 2.0) * 10.0) / 10.0, -24, 0));
        chain.push_back(u);
    }
    FxSlot tiltSlot = makeFxSlot("tilteq");
    setParam(tiltSlot, "tilt", tilt);
    setParam(tiltSlot, "center", 1000);
    chain.push_back(tiltSlot);
    const bool loud = target->lufs > -11;
    FxSlot mb = makeFxSlot("multiband");
    const double thr = clampd(std::round(std::min(res.lufsBefore, target->lufs) + 2.0), -40, -6);
    setParam(mb, "lowthr", thr);
    setParam(mb, "midthr", thr);
    setParam(mb, "highthr", thr - 2);
    setParam(mb, "ratio", loud ? 3.0 : 2.0);
    setParam(mb, "makeup", 0);
    chain.push_back(mb);
    FxSlot lim = makeFxSlot("limiter");
    double ceiling = target->truePeak - 0.4;
    setParam(lim, "ceiling", ceiling);
    setParam(lim, "release", loud ? 60 : 120);
    chain.push_back(lim);
    const size_t limIndex = chain.size() - 1;

    auto measure = [&](double gain, double ceil, double& lufs, double& tp) {
        chain[limIndex].params.clear();
        chain[limIndex] = makeFxSlot("limiter");
        setParam(chain[limIndex], "gain", gain);
        setParam(chain[limIndex], "ceiling", ceil);
        setParam(chain[limIndex], "release", loud ? 60 : 120);
        std::vector<float> l = L, r = R;
        FxChain fx(chain, sr, &pool);
        processOffline(fx, l, r);
        lufs = integratedLufs(l, r, sr);
        tp = truePeakDb(l, r);
    };
    double gain = clampd(target->lufs - res.lufsBefore, 0, 24);
    if (chain.front().type == "utility") gain = clampd(target->lufs - (res.lufsBefore + fxParam(chain.front(), "gain")), 0, 24);
    double lufs = -200, tp = -200, prevGain = 0, prevLufs = 0;
    for (int it = 0; it < 10; ++it) {
        measure(gain, ceiling, lufs, tp);
        const double err = target->lufs - lufs;
        if (std::fabs(err) < 0.3) break;
        // Secant step: the limiter gives back less than 1 dB per dB of gain when it works hard.
        double slope = 1.0;
        if (it > 0 && std::fabs(gain - prevGain) > 0.05) slope = clampd((lufs - prevLufs) / (gain - prevGain), 0.15, 1.0);
        const double next = clampd(gain + err / slope, 0, 24);
        if (std::fabs(next - gain) < 0.05) break; // at a limit
        prevGain = gain;
        prevLufs = lufs;
        gain = next;
    }
    if (tp > target->truePeak + 0.05) { // inter-sample peaks: a lower ceiling
        ceiling -= tp - target->truePeak + 0.1;
        measure(gain, ceiling, lufs, tp);
    }
    res.ok = true;
    res.lufsAfter = lufs;
    res.truePeakAfter = tp;
    res.gainDb = gain;
    res.chain = chain;
    res.summary = target->name + ": " + fmt("%.1f", res.lufsBefore) + " to " + fmt("%.1f", lufs) + " LUFS (target " +
                  fmt("%.0f", target->lufs) + "), true peak " + fmt("%.1f", tp) + " dBTP. Limiter +" + fmt("%.1f", gain) + " dB, tilt " +
                  fmt("%+.1f", tilt) + " dB";
    if (std::fabs(lufs - target->lufs) > 1.0)
        res.summary += lufs < target->lufs ? ". The mix is too quiet to reach the target cleanly; turn up the parts first"
                                           : ". Still above the target";
    if (apply) {
        project.masterEffects = chain;
        project.masterVolume = 1.0;
    }
    return res;
}

// ================================================================== scale

bool changeScale(Project& project, const std::string& tuningId)
{
    const Tuning* to = findTuning(tuningId);
    if (!to || to->notesPerOctave() == 0) return false;
    const Tuning from = projectTuning(project);
    const int nf = from.notesPerOctave(), nt = to->notesPerOctave();
    project.scale = to->id;
    if (nf == nt || nf == 0) return true;
    auto map = [&](int degree) {
        const double c = centsOf(from, degree);
        const int oct = static_cast<int>(std::floor(c / to->period));
        const double rem = c - oct * to->period;
        int best = 0;
        double bestD = 1e9;
        for (int k = 0; k <= nt; ++k) {
            const double ck = k == nt ? to->period : to->cents[static_cast<size_t>(k)];
            if (std::fabs(ck - rem) < bestD) { bestD = std::fabs(ck - rem); best = k; }
        }
        return oct * nt + best;
    };
    for (auto& tr : project.tracks) {
        if (tr.kind != Track::Kind::Instrument || instrumentOrDefault(tr.instrument).isDrum()) continue;
        for (auto& n : tr.notes) n.degree = map(n.degree);
    }
    for (auto& s : project.sections)
        for (auto& c : s.chords) c = wrap(map(c), nt);
    return true;
}

// ================================================================== commands

namespace {

std::vector<std::string> words(const std::string& text)
{
    std::vector<std::string> w;
    std::string cur;
    for (char ch : lower(text)) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u) || ch == '#' || ch == '-' || ch == '.' || u >= 0x80) cur += ch;
        else if (!cur.empty()) { w.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) w.push_back(cur);
    for (auto& s : w)
        while (!s.empty() && (s.back() == '.' || s.back() == '-')) s.pop_back();
    w.erase(std::remove(w.begin(), w.end(), std::string()), w.end());
    return w;
}

bool hasWord(const std::vector<std::string>& w, std::initializer_list<const char*> any)
{
    for (const auto& x : w)
        for (const char* a : any)
            if (x == a) return true;
    return false;
}

bool hasPhrase(const std::string& text, std::initializer_list<const char*> any)
{
    const std::string t = " " + lower(text) + " ";
    for (const char* a : any)
        if (t.find(std::string(" ") + a + " ") != std::string::npos || t.find(std::string(" ") + a) != std::string::npos) return true;
    return false;
}

// The first number in the words ("4", "4th", "-2", "dua"), or `fallback`.
double numberIn(const std::vector<std::string>& w, double fallback, bool* found = nullptr)
{
    static const std::map<std::string, double> named{{"one", 1},   {"satu", 1},  {"two", 2},  {"dua", 2},    {"three", 3},  {"tiga", 3},
                                                     {"four", 4},  {"empat", 4}, {"five", 5}, {"lima", 5},   {"six", 6},    {"enam", 6},
                                                     {"eight", 8}, {"delapan", 8}, {"other", 2}, {"second", 2}, {"third", 3}, {"fourth", 4},
                                                     {"twelve", 12}, {"sixteen", 16}};
    for (const auto& x : w) {
        size_t i = 0;
        const bool neg = !x.empty() && x[0] == '-';
        if (neg) i = 1;
        if (i < x.size() && std::isdigit(static_cast<unsigned char>(x[i]))) {
            double v = 0, scale = 0;
            for (; i < x.size(); ++i) {
                const char ch = x[i];
                if (std::isdigit(static_cast<unsigned char>(ch))) {
                    if (scale > 0) { v += (ch - '0') * scale; scale /= 10; }
                    else v = v * 10 + (ch - '0');
                } else if (ch == '.' && scale <= 0) scale = 0.1;
                else break;
            }
            if (found) *found = true;
            return neg ? -v : v;
        }
        auto it = named.find(x);
        if (it != named.end()) { if (found) *found = true; return it->second; }
    }
    if (found) *found = false;
    return fallback;
}

// Section names a word refers to (Indonesian names included).
std::string sectionWord(const std::string& w)
{
    if (w == "reff" || w == "ref" || w == "refrain" || w == "reffrain" || w == "chorus" || w == "korus") return "chorus";
    if (w == "bait" || w == "verse" || w == "verses") return "verse";
    if (w == "jembatan" || w == "bridge") return "bridge";
    if (w == "pembuka" || w == "intro") return "intro";
    if (w == "penutup" || w == "outro" || w == "ending") return "outro";
    if (w == "drop" || w == "build" || w == "break" || w == "interlude" || w == "buka" || w == "suwuk" || w == "gongan") return w;
    return {};
}

std::vector<int> findSections(const Project& p, const std::vector<std::string>& w)
{
    std::vector<int> out;
    for (const auto& x : w) {
        const std::string s = sectionWord(x);
        if (s.empty()) continue;
        for (size_t i = 0; i < p.sections.size(); ++i)
            if (lower(p.sections[i].name).find(s) != std::string::npos) out.push_back(static_cast<int>(i));
        if (!out.empty()) break;
    }
    return out;
}

// Tracks a command names: "drums", "bass", "vokal", a track's name or its instrument.
std::vector<int> findTracks(const Project& p, const std::vector<std::string>& w, std::string* matched = nullptr)
{
    std::vector<int> out;
    if (hasWord(w, {"all", "everything", "semua", "seluruh"})) {
        for (size_t i = 0; i < p.tracks.size(); ++i) out.push_back(static_cast<int>(i));
        if (matched) *matched = "all tracks";
        return out;
    }
    static const std::map<std::string, std::vector<std::string>> roles{
        {"drum", {"drums", "perc"}}, {"drums", {"drums", "perc"}}, {"drummer", {"drums"}}, {"kick", {"drums"}}, {"beat", {"drums"}},
        {"perc", {"perc"}},  {"percussion", {"perc"}}, {"perkusi", {"perc"}},
        {"bass", {"bass"}},  {"bas", {"bass"}}, {"bassist", {"bass"}},
        {"vocal", {"vocal"}}, {"vocals", {"vocal"}}, {"vokal", {"vocal"}}, {"voice", {"vocal"}}, {"singer", {"vocal"}}, {"penyanyi", {"vocal"}},
        {"lead", {"lead", "vocal"}}, {"melody", {"lead", "vocal"}}, {"melodi", {"lead", "vocal"}},
        {"keys", {"keys"}}, {"keyboard", {"keys"}}, {"chords", {"keys", "pad", "guitar"}}, {"akord", {"keys", "pad", "guitar"}},
        {"guitar", {"guitar"}}, {"guitars", {"guitar"}}, {"gitar", {"guitar"}},
        {"pad", {"pad"}}, {"pads", {"pad"}}, {"gamelan", {"gamelan", "balungan"}}, {"balungan", {"balungan"}}, {"drone", {"drone"}}};
    for (const auto& x : w) {
        auto it = roles.find(x);
        if (it == roles.end()) continue;
        for (size_t i = 0; i < p.tracks.size(); ++i) {
            const std::string r = mixRole(p, p.tracks[i]);
            if (std::find(it->second.begin(), it->second.end(), r) != it->second.end()) out.push_back(static_cast<int>(i));
        }
        if (!out.empty()) { if (matched) *matched = x; return out; }
    }
    for (const auto& x : w) {
        if (x.size() < 3) continue;
        for (size_t i = 0; i < p.tracks.size(); ++i) {
            const Track& t = p.tracks[i];
            const Instrument* inst = findInstrument(t.instrument);
            if (lower(t.name).find(x) != std::string::npos || lower(t.instrument) == x || (inst && lower(inst->name).find(x) != std::string::npos))
                out.push_back(static_cast<int>(i));
        }
        if (!out.empty()) { if (matched) *matched = x; return out; }
    }
    return out;
}

std::string trackList(const Project& p, const std::vector<int>& idx)
{
    std::string s;
    for (size_t i = 0; i < idx.size() && i < 4; ++i) {
        if (i) s += ", ";
        s += p.tracks[static_cast<size_t>(idx[i])].name;
    }
    if (idx.size() > 4) s += " and " + std::to_string(idx.size() - 4) + " more";
    return s;
}

int noteIndex(const std::string& w)
{
    static const std::map<std::string, int> m{{"c", 0},  {"c#", 1}, {"db", 1}, {"d", 2},   {"d#", 3}, {"eb", 3}, {"e", 4},   {"f", 5},
                                              {"f#", 6}, {"gb", 6}, {"g", 7}, {"g#", 8},  {"ab", 8}, {"a", 9},  {"a#", 10}, {"bb", 10},
                                              {"b", 11}, {"do", 0}, {"re", 2}, {"mi", 4}, {"fa", 5}, {"sol", 7}, {"la", 9},  {"si", 11}};
    auto it = m.find(w);
    return it == m.end() ? -1 : it->second;
}

const Tuning* tuningIn(const std::vector<std::string>& w)
{
    for (const auto& x : w) {
        if (x.size() < 4) continue;
        if (const Tuning* t = findTuning(x)) return t;
        for (const auto& t : builtInTunings())
            if (lower(t.name).find(x) == 0) return &t;
    }
    if (hasWord(w, {"mayor"})) return findTuning("major");
    if (hasWord(w, {"pentatonik", "pentatonis"})) return findTuning("penta");
    return nullptr;
}

const FxInfo* effectIn(const std::vector<std::string>& w)
{
    for (const auto& x : w) {
        if (x.size() < 3) continue;
        if (const FxInfo* f = findFx(x)) return f;
        for (const auto& f : fxCatalog())
            if (lower(f.name) == x || (x.size() >= 4 && lower(f.name).find(x) == 0)) return &f;
    }
    return nullptr;
}

const Instrument* instrumentIn(const std::vector<std::string>& w)
{
    for (const auto& x : w) {
        if (x.size() < 3) continue;
        if (const Instrument* i = findInstrument(x)) return i;
    }
    for (const auto& x : w) {
        if (x.size() < 4) continue;
        for (const auto& i : instrumentLibrary())
            if (lower(i.name).find(x) != std::string::npos) return &i;
    }
    return nullptr;
}

CommandResult runOne(Project& p, const std::string& text, const AudioPool& pool, const CustomInstruments* custom)
{
    CommandResult r;
    const auto w = words(text);
    if (w.empty()) { r.message = "Nothing to do"; return r; }
    const std::string t = " " + lower(text) + " ";
    bool hasNum = false;
    const double num = numberIn(w, 0, &hasNum);
    auto done = [&](const std::string& m) { r.ok = true; r.message = m; return r; };

    // ---- master and mix
    if (hasWord(w, {"master", "mastering", "masterkan"})) {
        std::string target = "spotify";
        for (const auto& mt : masterTargets())
            for (const auto& x : w)
                if (x == mt.id || lower(mt.name).find(x) == 0) target = mt.id;
        if (hasWord(w, {"klub", "dj"})) target = "club";
        const MasterResult m = masterFor(p, target, pool, custom, true);
        r.ok = m.ok;
        r.message = m.summary;
        return r;
    }
    if ((hasWord(w, {"mix", "mixing", "balance", "seimbangkan"}) && !hasWord(w, {"reverb"})) || hasPhrase(t, {"auto mix", "automix"})) {
        const MixReport rep = mixSuggestions(p, pool, custom);
        const int n = applyMixAdvice(p, rep.advice);
        return done(n == 0 ? "The mix already sits well: nothing to change" : "Mix: applied " + std::to_string(n) + " suggestions");
    }

    // ---- tempo
    if (hasWord(w, {"tempo", "bpm", "speed", "kecepatan"}) && hasNum) {
        p.bpm = clampd(num, 30, 300);
        return done("Tempo set to " + fmt("%.0f", p.bpm) + " BPM");
    }
    if (hasWord(w, {"faster", "percepat"}) || hasPhrase(t, {"lebih cepat", "speed up"})) {
        p.bpm = clampd(std::round(p.bpm * 1.1), 30, 300);
        return done("Tempo up to " + fmt("%.0f", p.bpm) + " BPM");
    }
    if (hasWord(w, {"slower", "perlambat"}) || hasPhrase(t, {"lebih lambat", "slow down"})) {
        p.bpm = clampd(std::round(p.bpm / 1.1), 30, 300);
        return done("Tempo down to " + fmt("%.0f", p.bpm) + " BPM");
    }

    // ---- scale and key
    const bool changeWord = hasWord(w, {"change", "switch", "set", "use", "make", "ganti", "ubah", "pakai", "gunakan", "jadikan", "to", "ke"});
    const bool scaleWord = hasWord(w, {"scale", "laras", "mode", "tangga", "skala", "maqam", "raga"});
    const bool keyWord = hasWord(w, {"key", "kunci", "dasar", "tonic"});
    if (hasWord(w, {"transpose", "transpos", "naikkan", "turunkan", "transposisi"}) && !keyWord) {
        int semis = static_cast<int>(std::lround(num));
        if (!hasNum) semis = 1;
        if (hasWord(w, {"down", "turunkan", "turun", "bawah"}) && semis > 0) semis = -semis;
        if (hasWord(w, {"octave", "oktaf"})) semis *= 12;
        if (std::abs(semis) >= 12) {
            const int oct = semis / 12;
            for (auto& tr : p.tracks)
                if (tr.kind == Track::Kind::Instrument && !instrumentOrDefault(tr.instrument).isDrum()) tr.octave += oct;
            semis -= oct * 12;
        }
        p.key = wrap(p.key + semis, 12);
        return done("Transposed: the song is now in " + std::string(keyName(p.key)));
    }
    if (keyWord) {
        int key = -1;
        bool after = false;
        for (const auto& x : w) {
            if (x == "key" || x == "kunci" || x == "dasar" || x == "to" || x == "ke") after = true;
            else if (after && noteIndex(x) >= 0) { key = noteIndex(x); break; }
        }
        if (key >= 0) {
            p.key = key;
            std::string msg = "Key set to " + std::string(keyName(key));
            if (const Tuning* tu = tuningIn(w)) {
                if (changeScale(p, tu->id)) msg += " " + tu->name;
            }
            return done(msg);
        }
    }
    if (const Tuning* tu = tuningIn(w); tu && (scaleWord || changeWord)) {
        if (changeScale(p, tu->id)) return done("Scale changed to " + tu->name);
    }

    // ---- mute and solo
    if (hasWord(w, {"unmute", "nyalakan", "hidupkan", "bunyikan"})) {
        auto idx = findTracks(p, w);
        if (idx.empty()) for (size_t i = 0; i < p.tracks.size(); ++i) idx.push_back(static_cast<int>(i));
        for (int i : idx) p.tracks[static_cast<size_t>(i)].mute = false;
        return done("Unmuted " + trackList(p, idx));
    }
    if (hasWord(w, {"unsolo"}) || hasPhrase(t, {"clear solo", "hapus solo"})) {
        for (auto& tr : p.tracks) tr.solo = false;
        return done("Solo cleared");
    }
    if (hasWord(w, {"mute", "bisukan", "matikan", "diamkan"})) {
        const auto idx = findTracks(p, w);
        if (idx.empty()) { r.message = "Which part should be muted?"; return r; }
        for (int i : idx) p.tracks[static_cast<size_t>(i)].mute = true;
        return done("Muted " + trackList(p, idx));
    }
    if (hasWord(w, {"solo"})) {
        const auto idx = findTracks(p, w);
        if (idx.empty()) { r.message = "Which part should be soloed?"; return r; }
        for (auto& tr : p.tracks) tr.solo = false;
        for (int i : idx) p.tracks[static_cast<size_t>(i)].solo = true;
        return done("Solo on " + trackList(p, idx));
    }

    // ---- louder and quieter
    const bool louder = hasWord(w, {"louder", "keraskan", "kencangkan", "boost", "raise"}) || hasPhrase(t, {"lebih keras", "lebih kencang", "turn up", "naikkan volume"});
    const bool quieter = hasWord(w, {"quieter", "softer", "pelankan", "kecilkan", "lower"}) ||
                         hasPhrase(t, {"lebih pelan", "lebih lembut", "lebih kecil", "turn down", "turunkan volume"});
    if (louder || quieter) {
        bool dbFound = false;
        double db = 3.0;
        for (size_t i = 0; i < w.size(); ++i)
            if ((w[i] == "db" || w[i].find("db") != std::string::npos) && hasNum) { db = std::fabs(num); dbFound = true; }
        (void) dbFound;
        if (quieter) db = -db;
        const double f = dbToGain(db);
        const auto secs = findSections(p, w);
        for (const auto& x : w)
            if (secs.empty() && !sectionWord(x).empty()) {
                r.message = "This song has no " + sectionWord(x) + " section";
                return r;
            }
        if (!secs.empty()) {
            // Velocities inside those sections; when the notes are already at full
            // velocity, the rest of the song comes down instead and the master goes up.
            double maxVel = 0;
            for (const auto& tr : p.tracks)
                for (const auto& n : tr.notes)
                    for (int s : secs)
                        if (n.start >= p.sections[static_cast<size_t>(s)].start - 1e-9 && n.start < p.sections[static_cast<size_t>(s)].end() - 1e-9)
                            maxVel = std::max(maxVel, n.velocity);
            double inF = f, outF = 1.0;
            if (f > 1.0 && maxVel > 0 && maxVel * f > 1.0) {
                inF = 1.0 / maxVel;
                outF = inF / f;
                p.masterVolume = clampd(p.masterVolume / outF, 0, 2);
            }
            int changed = 0;
            for (auto& tr : p.tracks) {
                if (tr.kind != Track::Kind::Instrument) continue;
                for (auto& n : tr.notes) {
                    const int s = sectionAt(p, n.start);
                    const bool in = std::find(secs.begin(), secs.end(), s) != secs.end();
                    n.velocity = clampd(n.velocity * (in ? inF : outF), 0.02, 1.0);
                    if (in) ++changed;
                }
                for (auto& c : tr.clips) {
                    const int s = sectionAt(p, c.start);
                    if (std::find(secs.begin(), secs.end(), s) != secs.end()) c.gain = clampd(c.gain * f, 0, 4);
                }
            }
            return done("Every " + p.sections[static_cast<size_t>(secs[0])].name + fmt(" is %+.0f dB", db) + " (" + std::to_string(changed) + " notes)");
        }
        const auto idx = findTracks(p, w);
        if (!idx.empty()) {
            for (int i : idx) p.tracks[static_cast<size_t>(i)].volume = clampd(p.tracks[static_cast<size_t>(i)].volume * f, 0, 2);
            return done(trackList(p, idx) + fmt(" %+.0f dB", db));
        }
        p.masterVolume = clampd(p.masterVolume * f, 0, 2);
        return done(fmt("Master %+.0f dB", db));
    }

    // ---- loop a section
    if (hasWord(w, {"loop", "ulang", "ulangi"})) {
        const auto secs = findSections(p, w);
        if (!secs.empty()) {
            const Section& s = p.sections[static_cast<size_t>(secs[0])];
            p.loop = true;
            p.loopStart = s.start;
            p.loopEnd = s.end();
            return done("Looping " + s.name);
        }
    }

    // ---- autocorrection
    const bool quantize = hasWord(w, {"quantize", "quantise", "kuantisasi", "rapikan", "tighten"});
    const bool human = hasWord(w, {"humanize", "humanise", "manusiawi", "humanis", "loosen"});
    if (quantize || human) {
        auto idx = findTracks(p, w);
        if (idx.empty())
            for (size_t i = 0; i < p.tracks.size(); ++i)
                if (p.tracks[i].kind == Track::Kind::Instrument) idx.push_back(static_cast<int>(i));
        for (int i : idx) {
            auto& tr = p.tracks[static_cast<size_t>(i)];
            if (quantize) {
                QuantizeOptions o;
                if (hasWord(w, {"hard", "100", "keras", "full"})) { o.strength = 1.0; o.keep = 0; }
                tr.notes = smartQuantize(tr.notes, o);
            } else {
                tr.notes = humanize(tr.notes, 0.6, static_cast<unsigned>(i + 1));
            }
        }
        return done(std::string(quantize ? "Quantized " : "Humanized ") + trackList(p, idx));
    }
    if (hasPhrase(t, {"wrong note", "nada salah", "fix notes", "fix the notes", "perbaiki nada", "salah nada"})) {
        int fixed = 0;
        for (size_t i = 0; i < p.tracks.size(); ++i)
            if (!p.tracks[i].locked) fixed += fixWrongNotes(p, static_cast<int>(i));
        return done(fixed == 0 ? "No notes clash with the chords" : "Fixed " + std::to_string(fixed) + " notes that clashed with the chords");
    }

    // ---- add an effect or an instrument
    if (hasWord(w, {"add", "tambah", "tambahkan", "kasih", "beri", "put", "taruh", "insert", "pasang"})) {
        if (const FxInfo* fx = effectIn(w)) {
            std::vector<std::string> rest;
            for (const auto& x : w)
                if (lower(fx->name).find(x) == std::string::npos && x != fx->id) rest.push_back(x);
            auto idx = findTracks(p, rest);
            if (!idx.empty()) {
                for (int i : idx) p.tracks[static_cast<size_t>(i)].effects.push_back(makeFxSlot(fx->id));
                return done("Added " + fx->name + " to " + trackList(p, idx));
            }
            if (hasWord(w, {"master", "song", "lagu"})) {
                p.masterEffects.push_back(makeFxSlot(fx->id));
                return done("Added " + fx->name + " to the master");
            }
        }
        if (const Instrument* inst = instrumentIn(w)) {
            int every = 1;
            bool found = false;
            const double n = numberIn(w, 1, &found);
            if (found) every = std::max(1, static_cast<int>(std::lround(n)));
            if (hasWord(w, {"other"})) every = 2;
            int ti = -1;
            for (size_t i = 0; i < p.tracks.size(); ++i)
                if (p.tracks[i].instrument == inst->id && !p.tracks[i].locked) { ti = static_cast<int>(i); break; }
            if (ti < 0) {
                Track tr;
                tr.id = p.newTrackId();
                tr.name = inst->name;
                tr.instrument = inst->id;
                tr.color = trackColours()[p.tracks.size() % trackColours().size()];
                tr.effects = defaultChainFor(*inst);
                p.tracks.push_back(tr);
                ti = static_cast<int>(p.tracks.size()) - 1;
            }
            Track& tr = p.tracks[static_cast<size_t>(ti)];
            int added = 0;
            for (int bar = every; bar <= p.bars; bar += every) {
                const double at = (bar - 1) * 4.0;
                bool exists = false;
                for (const auto& note : tr.notes)
                    if (std::fabs(note.start - at) < 1e-6 && note.degree == 0) exists = true;
                if (exists) continue;
                Note note;
                note.start = at;
                note.length = inst->isDrum() ? 0.5 : std::min(4.0, p.lengthInBeats() - at);
                note.degree = 0;
                note.velocity = 0.85;
                tr.notes.push_back(note);
                ++added;
            }
            std::sort(tr.notes.begin(), tr.notes.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
            return done("Added " + std::to_string(added) + " " + inst->name + " notes, " +
                        (every == 1 ? std::string("one every bar") : "on every " + std::to_string(every) + (every == 2 ? "nd" : every == 3 ? "rd" : "th") + " bar"));
        }
    }

    std::string shown = text;
    while (!shown.empty() && shown.front() == ' ') shown.erase(shown.begin());
    while (!shown.empty() && shown.back() == ' ') shown.pop_back();
    r.message = "Not understood: \"" + shown + "\". Try: " + commandExamples().front();
    return r;
}

} // namespace

CommandResult runCommand(Project& project, const std::string& text, const AudioPool& pool, const CustomInstruments* custom)
{
    // Split into clauses.
    std::vector<std::string> parts;
    std::string cur;
    const auto w = std::string(" ") + text + " ";
    std::string low = lower(w);
    size_t i = 0;
    while (i < w.size()) {
        size_t cut = std::string::npos, skip = 0;
        for (const char* sep : {";", "\n", " then ", " lalu ", " kemudian ", " terus "}) {
            const size_t len = std::char_traits<char>::length(sep);
            if (low.compare(i, len, sep) == 0) { cut = i; skip = len; break; }
        }
        if (cut != std::string::npos) {
            parts.push_back(cur);
            cur.clear();
            i += skip;
            continue;
        }
        cur += w[i++];
    }
    parts.push_back(cur);
    CommandResult all;
    for (auto& part : parts) {
        if (words(part).empty()) continue;
        const CommandResult r = runOne(project, part, pool, custom);
        all.ok = all.ok || r.ok;
        if (!all.message.empty()) all.message += ". ";
        all.message += r.message;
    }
    if (all.message.empty()) all.message = "Nothing to do";
    return all;
}

const std::vector<std::string>& commandExamples()
{
    static const std::vector<std::string> v{"make the chorus louder",
                                            "add a gong on every 4th bar",
                                            "change the scale to pelog",
                                            "tempo 128",
                                            "transpose up 2",
                                            "mute the drums",
                                            "add delay to the lead",
                                            "quantize the bass",
                                            "fix wrong notes",
                                            "master for spotify",
                                            "reff lebih keras",
                                            "ganti tangga nada ke slendro",
                                            "tambah gong setiap 4 bar",
                                            "bisukan drum lalu tempo 100"};
    return v;
}

} // namespace ohm
