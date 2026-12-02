#include "ohm/Export.h"

#include "ohm/Assist.h"
#include "ohm/Editing.h"
#include "ohm/Instruments.h"
#include "ohm/Loudness.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace ohm {
namespace {

// ---- MIDI bytes
void put16(std::vector<uint8_t>& b, int v) { b.push_back(static_cast<uint8_t>((v >> 8) & 0xff)); b.push_back(static_cast<uint8_t>(v & 0xff)); }
void put32(std::vector<uint8_t>& b, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8) b.push_back(static_cast<uint8_t>((v >> s) & 0xff));
}
void putVar(std::vector<uint8_t>& b, uint32_t v)
{
    uint8_t tmp[5];
    int n = 0;
    tmp[n++] = static_cast<uint8_t>(v & 0x7f);
    while ((v >>= 7) != 0) tmp[n++] = static_cast<uint8_t>((v & 0x7f) | 0x80);
    while (n > 0) b.push_back(tmp[--n]);
}

struct Event {
    uint32_t tick;
    int order; // at the same tick: note-offs, then meta, then bends, then note-ons
    std::vector<uint8_t> data;
};

void metaText(std::vector<Event>& ev, uint8_t type, const std::string& text)
{
    Event e{0, 1, {0xff, type}};
    std::vector<uint8_t> len;
    putVar(len, static_cast<uint32_t>(text.size()));
    e.data.insert(e.data.end(), len.begin(), len.end());
    e.data.insert(e.data.end(), text.begin(), text.end());
    ev.push_back(e);
}

std::vector<uint8_t> chunk(std::vector<Event> ev)
{
    std::stable_sort(ev.begin(), ev.end(), [](const Event& a, const Event& b) { return a.tick != b.tick ? a.tick < b.tick : a.order < b.order; });
    std::vector<uint8_t> body;
    uint32_t last = 0;
    for (const auto& e : ev) {
        putVar(body, e.tick - last);
        last = e.tick;
        body.insert(body.end(), e.data.begin(), e.data.end());
    }
    putVar(body, 0);
    body.push_back(0xff);
    body.push_back(0x2f);
    body.push_back(0x00);
    std::vector<uint8_t> out{'M', 'T', 'r', 'k'};
    put32(out, static_cast<uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

void conductor(std::vector<Event>& ev, const Project& p)
{
    metaText(ev, 0x03, p.title);
    const uint32_t usPerQuarter = static_cast<uint32_t>(std::lround(60000000.0 / std::max(1.0, p.bpm)));
    ev.push_back({0, 1, {0xff, 0x51, 0x03, static_cast<uint8_t>((usPerQuarter >> 16) & 0xff), static_cast<uint8_t>((usPerQuarter >> 8) & 0xff),
                         static_cast<uint8_t>(usPerQuarter & 0xff)}});
    ev.push_back({0, 1, {0xff, 0x58, 0x04, 4, 2, 24, 8}}); // 4/4
    // Key signature for the 7-note western scales (sharps/flats count of the major key or its minor).
    const Tuning& t = projectTuning(p);
    if (t.notesPerOctave() == 7 && t.degreeNames.empty()) {
        static const int sf[12] = {0, -5, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5};
        const bool minor = t.cents.size() > 2 && t.cents[2] < 350;
        const int majorKey = minor ? (p.key + 3) % 12 : p.key;
        ev.push_back({0, 1, {0xff, 0x59, 0x02, static_cast<uint8_t>(static_cast<int8_t>(sf[majorKey])), static_cast<uint8_t>(minor ? 1 : 0)}});
    }
    for (const auto& s : p.sections) {
        Event e{static_cast<uint32_t>(std::lround(s.start * 480.0)), 1, {0xff, 0x06}};
        std::vector<uint8_t> len;
        putVar(len, static_cast<uint32_t>(s.name.size()));
        e.data.insert(e.data.end(), len.begin(), len.end());
        e.data.insert(e.data.end(), s.name.begin(), s.name.end());
        ev.push_back(e);
    }
}

bool monophonic(const Track& t)
{
    std::vector<Note> n = t.notes;
    std::sort(n.begin(), n.end(), [](const Note& a, const Note& b) { return a.start < b.start; });
    for (size_t i = 1; i < n.size(); ++i)
        if (n[i].start < n[i - 1].end() - 1e-6) return false;
    return true;
}

void trackEvents(std::vector<Event>& ev, const Project& p, const Track& t, int channel, const MidiExportOptions& o, const CustomInstruments* custom,
                 double tickScale)
{
    const Instrument& inst = trackInstrument(t, custom);
    const bool drum = inst.isDrum();
    const int ch = drum ? 9 : channel;
    // A General MIDI program as a hint for other apps.
    int program = 0;
    switch (inst.engine) {
    case SoundEngine::EPiano: program = 4; break;
    case SoundEngine::Bass: program = 38; break;
    case SoundEngine::Pad: program = 89; break;
    case SoundEngine::Pluck: program = inst.id.find("guitar") != std::string::npos ? 25 : 24; break;
    case SoundEngine::Bar:
    case SoundEngine::Metal: program = 11; break; // vibraphone
    case SoundEngine::Gong: program = 14; break;  // tubular bells
    case SoundEngine::Pipe:
    case SoundEngine::Flute: program = 73; break;
    case SoundEngine::Voice: program = 52; break;
    case SoundEngine::Angklung: program = 108; break; // kalimba
    case SoundEngine::Saw:
    case SoundEngine::Analog:
    case SoundEngine::FM:
    case SoundEngine::Wavetable: program = 81; break;
    default: program = 0;
    }
    if (!drum) ev.push_back({0, 2, {static_cast<uint8_t>(0xc0 | ch), static_cast<uint8_t>(program)}});
    if (!drum && o.pitchBend) ev.push_back({0, 2, {static_cast<uint8_t>(0xb0 | ch), 101, 0}}), ev.push_back({0, 2, {static_cast<uint8_t>(0xb0 | ch), 100, 0}}),
        ev.push_back({0, 2, {static_cast<uint8_t>(0xb0 | ch), 6, 2}}); // bend range: 2 semitones
    const bool bend = o.pitchBend && !drum && monophonic(t);
    for (const auto& n : t.notes) {
        if (n.length <= 0) continue;
        double cents = 0;
        int key = 0;
        if (drum) {
            const int row = std::clamp(n.degree, 0, std::max(0, static_cast<int>(inst.rows.size()) - 1));
            key = gmDrumNote(inst.rows.empty() ? std::string() : inst.rows[static_cast<size_t>(row)].name, row);
        } else {
            key = midiNoteFor(p, t, n.degree, &cents, custom);
        }
        if (key < 0 || key > 127) continue;
        const uint32_t on = static_cast<uint32_t>(std::lround(n.start * tickScale));
        uint32_t off = static_cast<uint32_t>(std::lround(n.end() * tickScale));
        if (off <= on) off = on + 1;
        const uint8_t vel = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(n.velocity * 127.0)), 1, 127));
        if (bend) {
            const int v = std::clamp(8192 + static_cast<int>(std::lround(cents / 200.0 * 8192.0)), 0, 16383);
            ev.push_back({on, 3, {static_cast<uint8_t>(0xe0 | ch), static_cast<uint8_t>(v & 0x7f), static_cast<uint8_t>((v >> 7) & 0x7f)}});
        }
        if (!n.lyric.empty()) {
            Event e{on, 3, {0xff, 0x05}};
            std::vector<uint8_t> len;
            putVar(len, static_cast<uint32_t>(n.lyric.size()));
            e.data.insert(e.data.end(), len.begin(), len.end());
            e.data.insert(e.data.end(), n.lyric.begin(), n.lyric.end());
            ev.push_back(e);
        }
        ev.push_back({on, 4, {static_cast<uint8_t>(0x90 | ch), static_cast<uint8_t>(key), vel}});
        ev.push_back({off, 0, {static_cast<uint8_t>(0x80 | ch), static_cast<uint8_t>(key), 0}});
    }
}

std::vector<uint8_t> header(int format, int tracks, int ppq)
{
    std::vector<uint8_t> h{'M', 'T', 'h', 'd'};
    put32(h, 6);
    put16(h, format);
    put16(h, tracks);
    put16(h, ppq);
    return h;
}

} // namespace

int gmDrumNote(const std::string& soundName, int row)
{
    std::string n;
    for (char c : soundName) n += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    auto has = [&](const char* w) { return n.find(w) != std::string::npos; };
    if (has("open")) return 46;
    if (has("kick") || has("bass drum") || has("808")) return 36;
    if (has("snare")) return 38;
    if (has("rim")) return 37;
    if (has("clap")) return 39;
    if (has("hat")) return 42;
    if (has("low tom") || has("floor")) return 41;
    if (has("tom")) return 45;
    if (has("crash")) return 49;
    if (has("ride")) return 51;
    if (has("shaker") || has("shak")) return 70;
    if (has("tamb")) return 54;
    if (has("cowbell")) return 56;
    // Hand drums: open and muted conga, high and low bongo, so the parts stay apart.
    static const int hand[] = {64, 63, 62, 61, 60, 66, 65, 67};
    return hand[std::abs(row) % 8];
}

int midiNoteFor(const Project& project, const Track& track, int degree, double* cents, const CustomInstruments* custom)
{
    (void) custom;
    const double f = noteFrequency(project, track, degree);
    const double exact = 69.0 + 12.0 * std::log2(std::max(1.0, f) / 440.0);
    const int key = static_cast<int>(std::lround(exact));
    if (cents) *cents = (exact - key) * 100.0;
    return key;
}

std::vector<uint8_t> midiFile(const Project& project, const MidiExportOptions& o, const CustomInstruments* custom)
{
    const double tickScale = o.ppq; // one beat = one quarter note
    std::vector<int> idx;
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (project.tracks[i].kind == Track::Kind::Instrument && !project.tracks[i].notes.empty()) idx.push_back(static_cast<int>(i));
    std::vector<uint8_t> out;
    if (o.type0) {
        out = header(0, 1, o.ppq);
        std::vector<Event> ev;
        conductor(ev, project);
        int ch = 0;
        for (int i : idx) {
            trackEvents(ev, project, project.tracks[static_cast<size_t>(i)], ch, o, custom, tickScale);
            ch = (ch + 1) % 16;
            if (ch == 9) ch = 10;
        }
        const auto c = chunk(ev);
        out.insert(out.end(), c.begin(), c.end());
        return out;
    }
    out = header(1, static_cast<int>(idx.size()) + 1, o.ppq);
    std::vector<Event> cond;
    conductor(cond, project);
    auto c = chunk(cond);
    out.insert(out.end(), c.begin(), c.end());
    int ch = 0;
    for (int i : idx) {
        std::vector<Event> ev;
        metaText(ev, 0x03, project.tracks[static_cast<size_t>(i)].name);
        trackEvents(ev, project, project.tracks[static_cast<size_t>(i)], ch, o, custom, tickScale);
        ch = (ch + 1) % 16;
        if (ch == 9) ch = 10;
        c = chunk(ev);
        out.insert(out.end(), c.begin(), c.end());
    }
    return out;
}

std::vector<uint8_t> midiFileForTrack(const Project& project, int track, const MidiExportOptions& o, const CustomInstruments* custom)
{
    Project one = project;
    one.tracks.clear();
    if (track >= 0 && track < static_cast<int>(project.tracks.size())) one.tracks.push_back(project.tracks[static_cast<size_t>(track)]);
    MidiExportOptions opt = o;
    opt.type0 = false;
    return midiFile(one, opt, custom);
}

// ------------------------------------------------------------------ audio

double songSeconds(const Project& project) { return project.lengthInBeats() * 60.0 / std::max(1.0, project.bpm) + 3.0; }

void renderSong(const Project& project, const AudioPool& pool, const CustomInstruments* custom, double sampleRate, std::vector<float>& left,
                std::vector<float>& right)
{
    auto song = compileSong(project, pool, custom, nullptr, sampleRate);
    song->loop = false;
    Engine::renderOffline(std::move(song), sampleRate, songSeconds(project), left, right);
}

std::vector<Stem> renderStems(const Project& project, const AudioPool& pool, const CustomInstruments* custom, double sampleRate, bool withEffects)
{
    std::vector<Stem> out;
    for (size_t i = 0; i < project.tracks.size(); ++i) {
        const Track& t = project.tracks[i];
        if (t.mute) continue; // muted parts are not in the mix either
        Project one = project;
        one.tracks = {t};
        one.tracks[0].solo = false;
        one.masterEffects.clear();
        one.loop = false;
        if (!withEffects) {
            one.tracks[0].effects.clear();
            one.tracks[0].reverbSend = 0;
        }
        Stem s;
        s.trackId = t.id;
        s.name = t.name;
        renderSong(one, pool, custom, sampleRate, s.left, s.right);
        out.push_back(std::move(s));
    }
    return out;
}

double normalizeLoudness(std::vector<float>& left, std::vector<float>& right, double sampleRate, double targetLufs, double ceilingDbtp)
{
    const double now = integratedLufs(left, right, sampleRate);
    if (now < -69) return 0;
    double gainDb = targetLufs - now;
    const double tp = truePeakDb(left, right);
    if (tp + gainDb > ceilingDbtp) gainDb = ceilingDbtp - tp;
    const float g = static_cast<float>(std::pow(10.0, gainDb / 20.0));
    for (auto& x : left) x *= g;
    for (auto& x : right) x *= g;
    return gainDb;
}

void addDither(std::vector<float>& left, std::vector<float>& right, int bits, unsigned seed)
{
    if (bits <= 0 || bits >= 32) return;
    const double lsb = 1.0 / static_cast<double>(1u << (bits - 1));
    uint32_t s = seed * 747796405u + 2891336453u;
    auto uni = [&]() { // 0..1
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return static_cast<double>(s) / 4294967296.0;
    };
    for (auto* ch : {&left, &right})
        for (auto& x : *ch) x = static_cast<float>(x + (uni() - uni()) * lsb);
}

// ------------------------------------------------------------------ notation

std::string kepatihanNotation(const Project& project, int track)
{
    const Tuning& t = projectTuning(project);
    if (t.degreeNames.empty() || track < 0 || track >= static_cast<int>(project.tracks.size())) return {};
    const Track& tr = project.tracks[static_cast<size_t>(track)];
    if (tr.kind != Track::Kind::Instrument || instrumentOrDefault(tr.instrument).isDrum()) return {};
    const int beats = static_cast<int>(std::ceil(project.lengthInBeats() - 1e-9));
    std::vector<std::string> cell(static_cast<size_t>(std::max(0, beats)), ".");
    for (const auto& n : tr.notes) {
        const int b = static_cast<int>(std::floor(n.start + 1e-6));
        if (b >= 0 && b < beats && cell[static_cast<size_t>(b)] == ".") cell[static_cast<size_t>(b)] = stepName(t, project.key, n.degree);
    }
    // Gong and kenong strokes from the song's colotomic tracks.
    std::vector<bool> gong(cell.size(), false), kenong(cell.size(), false);
    for (const auto& o : project.tracks) {
        const bool g = o.instrument == "gong" || o.instrument == "gongsuwukan", k = o.instrument == "kenong";
        if (!g && !k) continue;
        for (const auto& n : o.notes) {
            const int b = static_cast<int>(std::floor(n.start + 1e-6));
            if (b >= 0 && b < beats) (g ? gong : kenong)[static_cast<size_t>(b)] = true;
        }
    }
    std::string out = tr.name + " (" + t.name + ", " + std::string(keyName(project.key)) + ")\n";
    for (int b = 0; b < beats; ++b) {
        std::string c = cell[static_cast<size_t>(b)];
        if (kenong[static_cast<size_t>(b)]) c = "^" + c;
        if (gong[static_cast<size_t>(b)]) c = "(" + c + ")";
        out += c;
        if ((b + 1) % 16 == 0 || b + 1 == beats) out += "\n";
        else out += (b + 1) % 4 == 0 ? "   " : " ";
    }
    return out;
}

std::string safeFileName(const std::string& name)
{
    std::string s;
    bool dash = false;
    for (char c : name) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_') { s += c; dash = false; }
        else if (!dash && !s.empty()) { s += '-'; dash = true; }
    }
    while (!s.empty() && s.back() == '-') s.pop_back();
    return s.empty() ? "Track" : s.substr(0, 60);
}

std::string garageBandReadme(const Project& p, const std::vector<std::string>& stems, const std::vector<std::string>& midis)
{
    const Tuning& t = projectTuning(p);
    char bpm[32];
    std::snprintf(bpm, sizeof bpm, "%.2f", p.bpm);
    std::string s = p.title + "\n\nExported from OHMPACKS for GarageBand.\n\n";
    s += "Tempo: " + std::string(bpm) + " BPM\nTime signature: 4/4\nKey: " + keyName(p.key) + "\nScale / tuning: " + t.name + "\n";
    s += "Length: " + std::to_string(p.bars) + " bars\n\n";
    s += "How to use:\n1. In GarageBand, make an empty project and set its tempo to " + std::string(bpm) +
         " BPM and its key to " + keyName(p.key) + ".\n2. Drag the WAV files in Stems/ onto the tracks area at bar 1. They all start at bar 1 and "
         "line up.\n3. Drag the MIDI files in MIDI/ onto software instrument tracks to edit the notes there.\n\n";
    if (t.notesPerOctave() != 12 && !(t.notesPerOctave() == 7 && t.degreeNames.empty()))
        s += "Note: this song uses " + t.name + ". GarageBand plays MIDI in 12-tone equal temperament, so the MIDI files hold the nearest "
             "notes (one-voice parts carry pitch bends); the stems keep the real tuning.\n\n";
    if (!p.sections.empty()) {
        s += "Sections:\n";
        for (const auto& sec : p.sections)
            s += "  bar " + std::to_string(static_cast<int>(sec.start / 4.0) + 1) + "  " + sec.name + "\n";
        s += "\n";
    }
    s += "Stems:\n";
    for (const auto& f : stems) s += "  " + f + "\n";
    s += "\nMIDI:\n";
    for (const auto& f : midis) s += "  " + f + "\n";
    return s;
}

} // namespace ohm
