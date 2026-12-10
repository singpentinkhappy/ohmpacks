#include "ohm/Project.h"

#include <algorithm>
#include <cmath>

namespace ohm {

const std::vector<std::string>& trackColours()
{
    static const std::vector<std::string> c = {"#4fa3ff", "#3fd68c", "#f5b83d", "#ff7a59", "#c58cff",
                                               "#2dd4bf", "#f472b6", "#a3e635", "#fb923c", "#7dd3fc"};
    return c;
}

int Project::indexOf(const std::string& trackId) const noexcept
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == trackId) return static_cast<int>(i);
    return -1;
}

std::string Project::newTrackId() const
{
    for (int n = static_cast<int>(tracks.size()) + 1;; ++n) {
        const std::string id = "t" + std::to_string(n);
        if (indexOf(id) < 0) return id;
    }
}

namespace {

const char* const kProjectKeys[] = {"format", "version", "title", "bpm", "key", "scale", "tuning", "bars", "master",
                                    "loop", "tracks", "samplers", "masterFx", "mods", "midi", "sections"};
const char* const kTrackKeys[] = {"id", "name", "kind", "inst", "vol", "pan", "rev", "oct", "mute", "solo",
                                  "lock", "amp", "arm", "color", "notes", "clips", "fx", "regions"};

Json fxToJson(const std::vector<FxSlot>& slots)
{
    Json fx = Json::array();
    for (const auto& slot : slots) {
        Json sj = Json::object();
        sj.set("type", slot.type);
        sj.set("on", slot.on);
        Json pj = Json::object();
        for (const auto& [k, v] : slot.params) pj.set(k, v);
        sj.set("p", std::move(pj));
        if (!slot.file.empty()) sj.set("file", slot.file);
        if (!slot.mods.empty()) {
            Json mj = Json::array();
            for (const auto& m : slot.mods) {
                Json o = Json::object();
                o.set("param", m.param);
                o.set("src", m.source);
                o.set("amt", m.amount);
                mj.push(std::move(o));
            }
            sj.set("mods", std::move(mj));
        }
        fx.push(std::move(sj));
    }
    return fx;
}

std::vector<FxSlot> fxFromJson(const Json& arr)
{
    std::vector<FxSlot> out;
    for (const auto& sj : arr.items()) {
        FxSlot slot;
        slot.type = sj["type"].string("");
        if (slot.type.empty() || slot.type.size() > 40) continue;
        slot.on = sj["on"].boolean(true);
        slot.file = sj["file"].string("");
        for (const auto& m : sj["p"].members())
            if (m.second.isNumber() && std::isfinite(m.second.number())) slot.params.emplace_back(m.first, m.second.number());
        for (const auto& mj : sj["mods"].items()) {
            FxMod m;
            m.param = mj["param"].string("");
            m.source = mj["src"].string("");
            const double a = mj["amt"].number(0.5);
            m.amount = std::isfinite(a) ? std::clamp(a, -1.0, 1.0) : 0.5;
            if (!m.param.empty() && !m.source.empty() && slot.mods.size() < 4) slot.mods.push_back(std::move(m));
        }
        if (out.size() < 16) out.push_back(std::move(slot));
    }
    return out;
}

template <size_t N>
bool known(const std::string& k, const char* const (&list)[N])
{
    return std::any_of(std::begin(list), std::end(list), [&](const char* s) { return k == s; });
}

double clampd(double v, double lo, double hi) { return std::isfinite(v) ? std::clamp(v, lo, hi) : lo; }

} // namespace

Json Project::toJsonValue() const
{
    Json p = Json::object();
    p.set("format", "ohm");
    p.set("version", kFormatVersion);
    p.set("title", title);
    p.set("bpm", bpm);
    p.set("key", key);
    p.set("scale", scale);
    if (scale == "custom" && customTuning.notesPerOctave() > 0) {
        Json t = Json::object();
        t.set("name", customTuning.name);
        Json cents = Json::array();
        for (double c : customTuning.cents) cents.push(Json(c));
        t.set("cents", std::move(cents));
        if (customTuning.period != 1200.0) t.set("period", customTuning.period);
        if (!customTuning.degreeNames.empty()) {
            Json names = Json::array();
            for (const auto& nm : customTuning.degreeNames) names.push(Json(nm));
            t.set("names", std::move(names));
        }
        p.set("tuning", std::move(t));
    }
    p.set("bars", bars);
    p.set("master", masterVolume);
    Json lp = Json::object();
    lp.set("on", loop);
    lp.set("start", loopStart);
    lp.set("end", loopEnd);
    p.set("loop", std::move(lp));
    for (const auto& m : extra.members()) p.set(m.first, m.second);

    Json ts = Json::array();
    for (const auto& t : tracks) {
        Json j = Json::object();
        j.set("id", t.id);
        j.set("name", t.name);
        j.set("kind", t.kind == Track::Kind::Audio ? "audio" : "inst");
        j.set("inst", t.instrument);
        j.set("vol", t.volume);
        j.set("pan", t.pan);
        j.set("rev", t.reverbSend);
        j.set("oct", t.octave);
        j.set("mute", t.mute);
        j.set("solo", t.solo);
        j.set("lock", t.locked);
        j.set("amp", t.ampRig);
        j.set("arm", t.armed);
        j.set("color", t.color);
        Json notes = Json::array();
        for (const auto& n : t.notes) {
            Json nj = Json::object();
            nj.set("t", n.start);
            nj.set("d", n.length);
            nj.set("deg", n.degree);
            nj.set("v", n.velocity);
            if (!n.lyric.empty()) nj.set("ly", n.lyric);
            notes.push(std::move(nj));
        }
        j.set("notes", std::move(notes));
        if (!t.regions.empty()) {
            Json regions = Json::array();
            for (const auto& r : t.regions) {
                Json rj = Json::object();
                rj.set("t", r.start);
                rj.set("len", r.length);
                rj.set("name", r.name);
                regions.push(std::move(rj));
            }
            j.set("regions", std::move(regions));
        }
        if (t.kind == Track::Kind::Audio || !t.clips.empty()) {
            Json clips = Json::array();
            for (const auto& c : t.clips) {
                Json cj = Json::object();
                cj.set("file", c.file);
                cj.set("t", c.start);
                cj.set("len", c.length);
                cj.set("off", c.offset);
                cj.set("gain", c.gain);
                if (c.fadeIn > 0.0) cj.set("fin", c.fadeIn);
                if (c.fadeOut > 0.0) cj.set("fout", c.fadeOut);
                if (!c.takes.empty()) {
                    Json takes = Json::array();
                    for (const auto& tk : c.takes) {
                        Json tj = Json::object();
                        tj.set("file", tk.file);
                        tj.set("off", tk.offset);
                        takes.push(std::move(tj));
                    }
                    cj.set("takes", std::move(takes));
                    Json comp = Json::array();
                    for (const auto& seg : c.comp) {
                        Json sj = Json::object();
                        sj.set("at", seg.at);
                        sj.set("take", seg.take);
                        comp.push(std::move(sj));
                    }
                    cj.set("comp", std::move(comp));
                }
                if (!c.unedited.empty()) {
                    cj.set("unedited", c.unedited);
                    Json edits = Json::array();
                    for (const auto& e : c.noteEdits) {
                        Json ej = Json::object();
                        ej.set("at", e.at);
                        ej.set("cents", e.shiftCents);
                        ej.set("flatten", e.flatten);
                        ej.set("vibrato", e.vibrato);
                        ej.set("db", e.gainDb);
                        if (!e.isTimingNeutral()) { ej.set("move", e.moveSeconds); ej.set("stretch", e.stretchSeconds); }
                        edits.push(std::move(ej));
                    }
                    cj.set("noteEdits", std::move(edits));
                    if (!c.voice.isNeutral()) {
                        Json vj = Json::object();
                        vj.set("formant", c.voice.formantSemitones);
                        vj.set("cents", c.voice.pitchCents);
                        cj.set("voice", std::move(vj));
                    }
                }
                clips.push(std::move(cj));
            }
            j.set("clips", std::move(clips));
        }
        if (!t.effects.empty()) j.set("fx", fxToJson(t.effects));
        for (const auto& m : t.extra.members()) j.set(m.first, m.second);
        ts.push(std::move(j));
    }
    p.set("tracks", std::move(ts));
    if (!samplers.empty()) {
        Json ss = Json::array();
        for (const auto& sd : samplers) {
            Json j = Json::object();
            j.set("id", sd.id);
            j.set("name", sd.name);
            j.set("attack", sd.attack);
            j.set("release", sd.release);
            j.set("oneShot", sd.oneShot);
            Json zs = Json::array();
            for (const auto& z : sd.zones) {
                Json zj = Json::object();
                zj.set("file", z.file);
                zj.set("root", z.rootKey);
                zj.set("lo", z.loKey);
                zj.set("hi", z.hiKey);
                zj.set("vlo", z.loVel);
                zj.set("vhi", z.hiVel);
                zj.set("gain", z.gain);
                zs.push(std::move(zj));
            }
            j.set("zones", std::move(zs));
            ss.push(std::move(j));
        }
        p.set("samplers", std::move(ss));
    }
    if (!masterEffects.empty()) p.set("masterFx", fxToJson(masterEffects));
    if (!modulators.empty()) {
        Json ms = Json::array();
        for (const auto& m : modulators) {
            Json j = Json::object();
            j.set("id", m.id);
            j.set("name", m.name);
            j.set("kind", m.kind == Modulator::Kind::Follower ? "follower" : "lfo");
            if (m.kind == Modulator::Kind::Lfo) {
                j.set("shape", m.shape);
                j.set("rate", m.rate);
                j.set("sync", m.sync);
            } else {
                j.set("src", m.source);
                j.set("att", m.attack);
                j.set("rel", m.release);
                j.set("floor", m.floor);
            }
            ms.push(std::move(j));
        }
        p.set("mods", std::move(ms));
    }
    if (!midiMap.empty()) {
        Json ms = Json::array();
        for (const auto& m : midiMap) {
            Json j = Json::object();
            j.set("cc", m.cc);
            j.set("ch", m.channel);
            j.set("track", m.track);
            j.set("slot", m.slot);
            j.set("param", m.param);
            ms.push(std::move(j));
        }
        p.set("midi", std::move(ms));
    }
    if (!sections.empty()) {
        Json ss = Json::array();
        for (const auto& sec : sections) {
            Json j = Json::object();
            j.set("name", sec.name);
            j.set("t", sec.start);
            j.set("d", sec.length);
            if (!sec.chords.empty()) {
                Json cs = Json::array();
                for (int c : sec.chords) cs.push(Json(c));
                j.set("chords", std::move(cs));
            }
            ss.push(std::move(j));
        }
        p.set("sections", std::move(ss));
    }
    return p;
}

std::string Project::newSamplerId() const
{
    for (int n = 1;; ++n) {
        const std::string id = "s" + std::to_string(n);
        if (std::none_of(samplers.begin(), samplers.end(), [&](const SamplerDef& d) { return d.id == id; })) return id;
    }
}

std::string Project::newModulatorId() const
{
    for (int n = 1;; ++n) {
        const std::string id = "m" + std::to_string(n);
        if (!findModulator(id)) return id;
    }
}

const Modulator* Project::findModulator(std::string_view id) const noexcept
{
    for (const auto& m : modulators)
        if (m.id == id) return &m;
    return nullptr;
}

const SamplerDef* Project::findSampler(std::string_view instrumentId) const noexcept
{
    if (instrumentId.substr(0, 8) != "sampler:") return nullptr;
    const std::string_view id = instrumentId.substr(8);
    for (const auto& d : samplers)
        if (d.id == id) return &d;
    return nullptr;
}

const Tuning& projectTuning(const Project& project)
{
    if (project.scale == "custom" && project.customTuning.notesPerOctave() > 0) return project.customTuning;
    const Tuning* t = findTuning(project.scale);
    return t ? *t : *findTuning("major");
}

bool Project::fromJson(std::string_view text, Project& out, std::string* error)
{
    Json root;
    if (!Json::parse(text, root, error)) return false;
    if (!root.isObject()) { if (error) *error = "not a JSON object"; return false; }
    if (root.has("format") && root["format"].string() != "ohm") { if (error) *error = "not an OHMPACKS project"; return false; }
    if (root["version"].integer(1) > kFormatVersion) { if (error) *error = "project was saved by a newer OHMPACKS"; return false; }

    Project p;
    p.title = root["title"].string("Untitled");
    p.bpm = clampd(root["bpm"].number(120.0), 20.0, 400.0);
    p.key = ((root["key"].integer(0) % 12) + 12) % 12;
    p.scale = root["scale"].string("major");
    if (p.scale == "custom") {
        const Json& tj = root["tuning"];
        Tuning t;
        t.id = "custom";
        t.name = tj["name"].string("Custom tuning");
        t.period = clampd(tj["period"].number(1200.0), 1.0, 9600.0);
        for (const auto& c : tj["cents"].items())
            if (c.isNumber() && std::isfinite(c.number()) && c.number() >= 0 && c.number() < t.period
                && (t.cents.empty() || c.number() > t.cents.back())) t.cents.push_back(c.number());
        if (t.cents.empty() || t.cents.front() != 0.0) t.cents.insert(t.cents.begin(), 0.0);
        for (const auto& nm : tj["names"].items()) t.degreeNames.push_back(nm.string(""));
        if (t.degreeNames.size() != t.cents.size()) t.degreeNames.clear();
        if (t.cents.size() > 64) t.cents.resize(64);
        p.customTuning = std::move(t);
    }
    p.bars = std::clamp(root["bars"].integer(8), 1, 999);
    p.masterVolume = clampd(root["master"].number(0.8), 0.0, 2.0);
    const Json& lp = root["loop"];
    p.loop = lp["on"].boolean(false);
    p.loopStart = clampd(lp["start"].number(0.0), 0.0, 1e6);
    p.loopEnd = clampd(lp["end"].number(p.lengthInBeats()), 0.0, 1e6);
    for (const auto& m : root.members())
        if (!known(m.first, kProjectKeys)) p.extra.set(m.first, m.second);

    for (const auto& sj : root["samplers"].items()) {
        SamplerDef d;
        d.id = sj["id"].string("");
        if (d.id.empty() || p.findSampler("sampler:" + d.id)) d.id = p.newSamplerId();
        d.name = sj["name"].string("Sampler");
        d.attack = clampd(sj["attack"].number(0.002), 0.0005, 5.0);
        d.release = clampd(sj["release"].number(0.25), 0.005, 10.0);
        d.oneShot = sj["oneShot"].boolean(false);
        for (const auto& zj : sj["zones"].items()) {
            SampleZone z;
            z.file = zj["file"].string("");
            if (z.file.empty()) continue;
            z.rootKey = clampd(zj["root"].number(60.0), 0.0, 127.0);
            z.loKey = std::clamp(zj["lo"].integer(0), 0, 127);
            z.hiKey = std::clamp(zj["hi"].integer(127), z.loKey, 127);
            z.loVel = std::clamp(zj["vlo"].integer(1), 1, 127);
            z.hiVel = std::clamp(zj["vhi"].integer(127), z.loVel, 127);
            z.gain = clampd(zj["gain"].number(1.0), 0.0, 4.0);
            d.zones.push_back(std::move(z));
        }
        p.samplers.push_back(std::move(d));
    }

    const auto& colours = trackColours();
    for (const auto& tj : root["tracks"].items()) {
        if (!tj.isObject()) continue;
        Track t;
        t.id = tj["id"].string("");
        if (t.id.empty() || p.indexOf(t.id) >= 0) t.id = p.newTrackId();
        t.kind = tj["kind"].string() == "audio" ? Track::Kind::Audio : Track::Kind::Instrument;
        t.instrument = tj["inst"].string(t.kind == Track::Kind::Audio ? "audio" : "piano");
        t.name = tj["name"].string(t.instrument);
        t.volume = clampd(tj["vol"].number(0.8), 0.0, 2.0);
        t.pan = clampd(tj["pan"].number(0.0), -1.0, 1.0);
        t.reverbSend = clampd(tj["rev"].number(0.2), 0.0, 1.0);
        t.octave = std::clamp(tj["oct"].integer(0), -4, 4);
        t.mute = tj["mute"].boolean();
        t.solo = tj["solo"].boolean();
        t.locked = tj["lock"].boolean();
        t.ampRig = tj["amp"].boolean();
        t.armed = tj["arm"].boolean();
        t.color = tj["color"].string(colours[p.tracks.size() % colours.size()]);
        for (const auto& nj : tj["notes"].items()) {
            Note n;
            if (nj.isArray()) { // compact [t, d, deg, v] form used by the AI composer
                const auto& a = nj.items();
                if (a.size() < 3) continue;
                n.start = a[0].number(); n.length = a[1].number(0.25); n.degree = a[2].integer();
                n.velocity = a.size() > 3 ? a[3].number(0.8) : 0.8;
            } else if (nj.isObject()) {
                n.start = nj["t"].number();
                n.length = nj["d"].number(0.25);
                n.degree = nj["deg"].integer();
                n.velocity = nj["v"].number(0.8);
                n.lyric = nj["ly"].string("");
            } else continue;
            n.start = clampd(n.start, 0.0, 1e6);
            n.length = clampd(n.length, 1.0 / 64.0, 1e4);
            n.velocity = clampd(n.velocity, 0.0, 1.0);
            n.degree = std::clamp(n.degree, -64, 64);
            t.notes.push_back(std::move(n));
        }
        for (const auto& rj : tj["regions"].items()) {
            NoteRegion r;
            r.start = clampd(rj["t"].number(), 0.0, 1e6);
            r.length = clampd(rj["len"].number(4.0), 1.0 / 64.0, 1e4);
            r.name = rj["name"].string("");
            t.regions.push_back(std::move(r));
        }
        for (const auto& cj : tj["clips"].items()) {
            AudioClip c;
            c.file = cj["file"].string("");
            if (c.file.empty()) continue;
            c.start = clampd(cj["t"].number(), 0.0, 1e6);
            c.length = clampd(cj["len"].number(4.0), 1.0 / 64.0, 1e6);
            c.offset = clampd(cj["off"].number(), 0.0, 1e6);
            c.gain = clampd(cj["gain"].number(1.0), 0.0, 4.0);
            c.fadeIn = clampd(cj["fin"].number(0.0), 0.0, 1e6);
            c.fadeOut = clampd(cj["fout"].number(0.0), 0.0, 1e6);
            c.clampFades();
            for (const auto& tj2 : cj["takes"].items()) {
                Take tk;
                tk.file = tj2["file"].string("");
                if (tk.file.empty()) continue;
                tk.offset = clampd(tj2["off"].number(), 0.0, 1e6);
                c.takes.push_back(std::move(tk));
            }
            for (const auto& sj : cj["comp"].items()) {
                CompSegment seg;
                seg.at = clampd(sj["at"].number(), 0.0, c.length);
                seg.take = sj["take"].integer();
                if (seg.take >= 0 && seg.take < static_cast<int>(c.takes.size())) c.comp.push_back(seg);
            }
            std::sort(c.comp.begin(), c.comp.end(), [](const CompSegment& a, const CompSegment& b) { return a.at < b.at; });
            if (c.takes.size() < 2 || c.comp.empty()) { c.takes.clear(); c.comp.clear(); }
            else c.comp.front().at = 0.0;
            c.unedited = cj["unedited"].string("");
            if (!c.unedited.empty())
                for (const auto& ej : cj["noteEdits"].items()) {
                    NoteEdit e;
                    e.at = clampd(ej["at"].number(), 0.0, 1e6);
                    e.shiftCents = clampd(ej["cents"].number(), -2400.0, 2400.0);
                    e.flatten = clampd(ej["flatten"].number(), 0.0, 1.0);
                    e.vibrato = clampd(ej["vibrato"].number(1.0), 0.0, 3.0);
                    e.gainDb = clampd(ej["db"].number(), -30.0, 12.0);
                    e.moveSeconds = clampd(ej["move"].number(), -10.0, 10.0);
                    e.stretchSeconds = clampd(ej["stretch"].number(), -10.0, 10.0);
                    c.noteEdits.push_back(e);
                }
            if (!c.unedited.empty()) {
                c.voice.formantSemitones = clampd(cj["voice"]["formant"].number(), -12.0, 12.0);
                c.voice.pitchCents = clampd(cj["voice"]["cents"].number(), -2400.0, 2400.0);
            }
            t.clips.push_back(std::move(c));
        }
        t.effects = fxFromJson(tj["fx"]);
        for (const auto& m : tj.members())
            if (!known(m.first, kTrackKeys)) t.extra.set(m.first, m.second);
        p.tracks.push_back(std::move(t));
    }
    p.masterEffects = fxFromJson(root["masterFx"]);
    for (const auto& mj : root["mods"].items()) {
        if (p.modulators.size() >= 8) break;
        Modulator m;
        m.id = mj["id"].string("");
        if (m.id.empty() || p.findModulator(m.id)) m.id = p.newModulatorId();
        m.kind = mj["kind"].string() == "follower" ? Modulator::Kind::Follower : Modulator::Kind::Lfo;
        m.name = mj["name"].string(m.kind == Modulator::Kind::Lfo ? "LFO" : "Follower");
        m.shape = std::clamp(mj["shape"].integer(0), 0, 6);
        m.rate = clampd(mj["rate"].number(1.0), 0.01, 40.0);
        m.sync = std::clamp(mj["sync"].integer(0), 0, 11);
        m.source = mj["src"].string("");
        m.attack = clampd(mj["att"].number(10.0), 0.1, 1000.0);
        m.release = clampd(mj["rel"].number(200.0), 5.0, 5000.0);
        m.floor = clampd(mj["floor"].number(-48.0), -90.0, -6.0);
        p.modulators.push_back(std::move(m));
    }
    for (const auto& mj : root["midi"].items()) {
        if (p.midiMap.size() >= 128) break;
        MidiMapping m;
        m.cc = std::clamp(mj["cc"].integer(1), 0, 127);
        m.channel = std::clamp(mj["ch"].integer(0), 0, 16);
        m.track = mj["track"].string("");
        m.slot = std::clamp(mj["slot"].integer(0), 0, 15);
        m.param = mj["param"].string("");
        if (!m.track.empty() && !m.param.empty()) p.midiMap.push_back(std::move(m));
    }
    for (const auto& sj : root["sections"].items()) {
        if (p.sections.size() >= 256) break;
        Section sec;
        sec.name = sj["name"].string("Section").substr(0, 40);
        sec.start = std::max(0.0, sj["t"].number(0.0));
        sec.length = clampd(sj["d"].number(16.0), 0.25, 4096.0);
        for (const auto& c : sj["chords"].items())
            if (c.isNumber() && sec.chords.size() < 1024) sec.chords.push_back(static_cast<int>(std::clamp(c.number(), -1000.0, 1000.0)));
        p.sections.push_back(std::move(sec));
    }
    out = std::move(p);
    return true;
}

} // namespace ohm
