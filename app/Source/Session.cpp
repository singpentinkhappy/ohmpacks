#include "Session.h"

#include "ohm/Sync.h"

#include "Mp3Encoder.h"
#include "Theme.h"

#include "ohm/Capture.h"
#include "ohm/Cleanup.h"
#include "ohm/Assist.h"
#include "ohm/Export.h"
#include "ohm/Interop.h"
#include "ohm/Instruments.h"
#include "ohm/Singing.h"
#include "ohm/Takes.h"
#include "ohm/Vocal.h"

#include <algorithm>
#include <cmath>

namespace {
ohm::Project demoProject()
{
    // A short Pelog piece so the app makes sound the moment it opens.
    ohm::Project p;
    p.title = "Untitled";
    p.bpm = 92;
    p.key = 2;
    p.scale = "pelog";
    p.bars = 4;
    p.loopEnd = 16;
    ohm::Track saron;
    saron.id = "t1"; saron.name = "Saron"; saron.instrument = "saron"; saron.color = ohm::trackColours()[0];
    const int balungan[] = {2, 1, 2, 4, 2, 1, 0, 5, 4, 5, 4, 2, 1, 2, 1, 0};
    for (int i = 0; i < 16; ++i) saron.notes.push_back({static_cast<double>(i), 0.9, balungan[i], 0.85, ""});
    ohm::Track bonang;
    bonang.id = "t2"; bonang.name = "Bonang"; bonang.instrument = "bonang"; bonang.color = ohm::trackColours()[1]; bonang.volume = 0.55;
    for (int i = 0; i < 32; ++i) bonang.notes.push_back({i * 0.5 + 0.25, 0.4, balungan[(i / 2) % 16] + (i % 2 ? 2 : 0), 0.6, ""});
    ohm::Track gong;
    gong.id = "t3"; gong.name = "Gong Ageng"; gong.instrument = "gong"; gong.color = ohm::trackColours()[2];
    gong.notes.push_back({15.0, 1.0, 0, 0.9, ""});
    ohm::Track kendang;
    kendang.id = "t4"; kendang.name = "Kendang"; kendang.instrument = "kendang"; kendang.color = ohm::trackColours()[3]; kendang.volume = 0.7;
    const int kd[] = {0, 1, 2, 1, 0, 1, 3, 2};
    for (int i = 0; i < 32; ++i) kendang.notes.push_back({i * 0.5, 0.25, kd[i % 8], i % 4 == 0 ? 0.9 : 0.6, ""});
    p.tracks = {saron, bonang, gong, kendang};
    return p;
}
} // namespace

Session::Session()
{
    formats.registerBasicFormats();
    (void)ohm::wavetables(); // build the synth wavetables before any audio starts
    soundPacks.scan();       // recorded instruments and cabinets, found before the first song is built
    soundPacks.onInstrumentsLoaded = [this] { publish(); sendChangeMessage(); };
    project = demoProject();
    publish();
}

void Session::loadRecordedInstruments()
{
    std::vector<std::string> ids;
    for (const auto& t : project.tracks)
        if (t.kind == ohm::Track::Kind::Instrument && std::find(ids.begin(), ids.end(), t.instrument) == ids.end()) ids.push_back(t.instrument);
    soundPacks.loadNow(ids);
}

void Session::refreshCaptures()
{
    const auto& j = project.extra["captures"];
    std::string sig = j.isObject() ? j.dump() : std::string();
    if (sig == capturesShown) return;
    capturesShown = std::move(sig);
    std::map<std::string, std::shared_ptr<const ohm::CaptureModel>> lib;
    for (const auto& [name, mj] : j.members()) {
        auto m = std::make_shared<ohm::CaptureModel>();
        if (ohm::CaptureModel::fromJson(mj, *m)) { m->name = name; lib[name] = m; }
    }
    ohm::setCaptureLibrary(std::move(lib));
    fxCache.chains.clear(); // chains load their capture when built
}

void Session::publish()
{
    refreshCaptures();
    refreshCustomInstruments();
    engine.setSong(ohm::compileSong(project, pool, &custom, &fxCache, engine.sampleRate()));
}

void Session::edit(const std::function<void(ohm::Project&)>& change, bool recordUndo)
{
    if (recordUndo) history.push(project);
    const size_t trackCount = project.tracks.size();
    change(project);
    if (project.tracks.size() != trackCount) hasRegion = false; // the selected rows changed
    ++editVersion;
    selected = std::clamp(selected, 0, std::max(0, static_cast<int>(project.tracks.size()) - 1));
    dirty = true;
    checkRegion();
    publish();
    sendChangeMessage();
}

void Session::undo()
{
    if (history.undo(project)) { checkRegion(); ++editVersion; selected = std::clamp(selected, 0, std::max(0, static_cast<int>(project.tracks.size()) - 1)); dirty = true; publish(); sendChangeMessage(); }
}

void Session::redo()
{
    if (history.redo(project)) { checkRegion(); ++editVersion; selected = std::clamp(selected, 0, std::max(0, static_cast<int>(project.tracks.size()) - 1)); dirty = true; publish(); sendChangeMessage(); }
}

void Session::select(int index)
{
    if (index == selected || index < 0 || index >= static_cast<int>(project.tracks.size())) return;
    selected = index;
    sendChangeMessage();
}

const ohm::Tuning& Session::tuning() const
{
    return ohm::projectTuning(project);
}

ohm::Track* Session::selectedTrack()
{
    if (selected < 0 || selected >= static_cast<int>(project.tracks.size())) return nullptr;
    return &project.tracks[static_cast<size_t>(selected)];
}

void Session::addInstrumentTrack(const std::string& instrumentId)
{
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) return;
    const auto& inst = instrumentFor(instrumentId);
    edit([&](ohm::Project& p) {
        ohm::Track t;
        t.id = p.newTrackId();
        t.name = inst.name;
        t.instrument = inst.id;
        t.ampRig = inst.ampRig;
        t.effects = ohm::defaultChainFor(inst);
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        p.tracks.push_back(std::move(t));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
}

void Session::addAudioTrack()
{
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) return;
    edit([&](ohm::Project& p) {
        ohm::Track t;
        t.kind = ohm::Track::Kind::Audio;
        t.id = p.newTrackId();
        int n = 1;
        for (const auto& o : p.tracks) n += o.kind == ohm::Track::Kind::Audio ? 1 : 0;
        t.name = "Audio " + std::to_string(n);
        t.instrument = "audio";
        t.armed = true;
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        p.tracks.push_back(std::move(t));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
}

void Session::removeTrack(int index)
{
    if (index < 0 || index >= static_cast<int>(project.tracks.size())) return;
    edit([&](ohm::Project& p) { p.tracks.erase(p.tracks.begin() + index); });
}

void Session::duplicateTrack(int index)
{
    if (index < 0 || index >= static_cast<int>(project.tracks.size()) || project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) return;
    edit([&](ohm::Project& p) {
        ohm::Track t = p.tracks[static_cast<size_t>(index)];
        t.id = p.newTrackId();
        t.name += " copy";
        p.tracks.insert(p.tracks.begin() + index + 1, std::move(t));
    });
    select(index + 1);
}

// ------------------------------------------------------------------ region editing

void Session::setRegion(const ohm::Selection& sel)
{
    hasRegion = sel.valid(project);
    if (hasRegion) region = sel;
    arrangeFocused = true;
    sendChangeMessage();
}

void Session::clearRegion()
{
    if (!hasRegion) return;
    hasRegion = false;
    sendChangeMessage();
}

void Session::copyRegion()
{
    checkRegion();
    if (hasRegion) clipboard = ohm::copySelection(project, region);
}

void Session::cutRegion()
{
    checkRegion();
    if (!hasRegion) return;
    clipboard = ohm::copySelection(project, region);
    const auto sel = region;
    edit([&](ohm::Project& p) { ohm::deleteSelection(p, sel); });
}

void Session::deleteRegion()
{
    checkRegion();
    if (!hasRegion) return;
    const auto sel = region;
    edit([&](ohm::Project& p) { ohm::deleteSelection(p, sel); });
}

void Session::duplicateRegion()
{
    checkRegion();
    if (!hasRegion) return;
    ohm::Selection next = region;
    const auto sel = region;
    edit([&](ohm::Project& p) { next = ohm::duplicateSelection(p, sel); });
    setRegion(next);
}

void Session::pasteAt(int track, double beat)
{
    if (clipboard.empty() || project.tracks.empty()) return;
    ohm::Selection next;
    edit([&](ohm::Project& p) { next = ohm::pasteClipboard(p, clipboard, track, beat); });
    setRegion(next);
}

int Session::splitAtPlayhead()
{
    checkRegion();
    const double beat = engine.position();
    ohm::Project probe = project;
    const ohm::Selection* sel = hasRegion ? &region : nullptr;
    if (ohm::splitAt(probe, beat, sel) == 0) return 0;
    int count = 0;
    edit([&](ohm::Project& p) { count = ohm::splitAt(p, beat, sel); });
    return count;
}

int Session::splitRegionEdges()
{
    checkRegion();
    if (!hasRegion) return 0;
    const auto sel = region;
    ohm::Project probe = project;
    if (ohm::splitAt(probe, sel.from, &sel) + ohm::splitAt(probe, sel.to, &sel) == 0) return 0;
    int count = 0;
    edit([&](ohm::Project& p) { count = ohm::splitAt(p, sel.from, &sel) + ohm::splitAt(p, sel.to, &sel); });
    return count;
}

void Session::insertSpace(double at, double beats)
{
    edit([&](ohm::Project& p) { ohm::insertTime(p, at, beats); });
}

void Session::deleteRegionTime()
{
    checkRegion();
    if (!hasRegion) return;
    const auto sel = region;
    edit([&](ohm::Project& p) { ohm::deleteTime(p, sel.from, sel.to); });
    clearRegion();
}

void Session::selectAll()
{
    if (project.tracks.empty()) return;
    setRegion({0, static_cast<int>(project.tracks.size()) - 1, 0.0, project.lengthInBeats()});
}

void Session::loopRegion()
{
    checkRegion();
    if (!hasRegion) return;
    const auto sel = region;
    edit([&](ohm::Project& p) { p.loop = true; p.loopStart = sel.from; p.loopEnd = sel.to; });
}

double Session::crossfade(int track, double beat, double beats)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return -1.0;
    ohm::Track copy = project.tracks[static_cast<size_t>(track)];
    const double overlap = ohm::crossfadeAt(copy, beat, beats, project.bpm, [this](const ohm::AudioClip& c) { return clipFileSeconds(c); });
    if (overlap < 0) return overlap;
    edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)] = copy; });
    return overlap;
}

bool Session::selectionHasInstrumentTrack() const
{
    if (!hasRegion) return false;
    for (int t = region.firstTrack; t <= region.lastTrack && t < static_cast<int>(project.tracks.size()); ++t)
        if (t >= 0 && project.tracks[static_cast<size_t>(t)].kind == ohm::Track::Kind::Instrument) return true;
    return false;
}

void Session::nameSelection(const std::string& name)
{
    checkRegion();
    if (!selectionHasInstrumentTrack()) return;
    const auto sel = region;
    edit([&](ohm::Project& p) {
        for (int t = sel.firstTrack; t <= sel.lastTrack; ++t)
            if (p.tracks[static_cast<size_t>(t)].kind == ohm::Track::Kind::Instrument) ohm::nameRegion(p.tracks[static_cast<size_t>(t)], sel.from, sel.to, name);
    });
}

void Session::renameRegion(int track, int index, const std::string& name)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    if (index < 0 || index >= static_cast<int>(project.tracks[static_cast<size_t>(track)].regions.size())) return;
    edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].regions[static_cast<size_t>(index)].name = name; });
}

void Session::removeRegion(int track, int index)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    if (index < 0 || index >= static_cast<int>(project.tracks[static_cast<size_t>(track)].regions.size())) return;
    edit([&](ohm::Project& p) { auto& v = p.tracks[static_cast<size_t>(track)].regions; v.erase(v.begin() + index); });
}

void Session::selectNamedRegion(int track, int index)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    const auto& v = project.tracks[static_cast<size_t>(track)].regions;
    if (index < 0 || index >= static_cast<int>(v.size())) return;
    setRegion({track, track, v[static_cast<size_t>(index)].start, v[static_cast<size_t>(index)].end()});
}

double Session::clipFileSeconds(const ohm::AudioClip& clip) const
{
    if (clip.isComped()) return 0.0; // takes differ in length
    const auto it = pool.find(clip.file);
    return it != pool.end() && it->second ? it->second->seconds() : 0.0;
}

uint32_t Session::liveNoteOn(int track, int degree, float velocity)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return 0;
    const auto& t = project.tracks[static_cast<size_t>(track)];
    if (t.kind != ohm::Track::Kind::Instrument) return 0;
    const auto& inst = instrumentFor(t);
    const uint32_t tag = nextTag++;
    if (nextTag == 0) nextTag = 1;
    engine.noteOn(track, &inst, ohm::noteFrequency(project, t, degree), velocity, degree, tag);
    return tag;
}

void Session::previewNote(int track, int degree, float velocity, int milliseconds)
{
    const uint32_t tag = liveNoteOn(track, degree, velocity);
    if (tag == 0) return;
    juce::Timer::callAfterDelay(milliseconds, [this, tag, flag = alive] { if (*flag) engine.noteOff(tag); });
}

void Session::togglePlay()
{
    if (engine.isPlaying()) {
        if (recordingAudio) stopAudioRecording();
        engine.stop();
    } else {
        if (engine.position() >= project.lengthInBeats() - 0.01) engine.setPosition(project.loop ? project.loopStart : 0.0);
        engine.play();
    }
    sendChangeMessage();
}

void Session::stopAndRewind()
{
    if (recordingAudio) stopAudioRecording();
    engine.stop();
    engine.setPosition(0.0);
    sendChangeMessage();
}

// ---------------------------------------------------------------- recording

bool Session::startAudioRecording(juce::String& whyNot)
{
    // Record into the selected audio track, or else the first record-armed one.
    int target = -1;
    if (const ohm::Track* t = selectedTrack(); t && t->kind == ohm::Track::Kind::Audio) target = selected;
    for (size_t i = 0; target < 0 && i < project.tracks.size(); ++i)
        if (project.tracks[i].kind == ohm::Track::Kind::Audio && project.tracks[i].armed) target = static_cast<int>(i);
    if (target < 0) { whyNot = "Add an audio track (+ Audio) or select one to record into."; return false; }
    take.clear();
    take.reserve(static_cast<size_t>(engine.sampleRate() * 60));
    engine.recordRing().drain([](float) {}); // discard anything stale
    recordingTrack = target;
    recordingAudio = true;
    engine.setRecording(true, beginCountIn());
    engine.play();
    sendChangeMessage();
    return true;
}

double Session::beginCountIn()
{
    const double from = std::max(0.0, engine.position());
    if (countIn && !engine.isPlaying()) engine.setPosition(from - 4.0); // one bar of clicks first
    return from;
}

void Session::moveTrack(int index, int delta)
{
    const int to = index + delta;
    if (index < 0 || to < 0 || index >= static_cast<int>(project.tracks.size()) || to >= static_cast<int>(project.tracks.size())) return;
    edit([&](ohm::Project& p) { std::swap(p.tracks[static_cast<size_t>(index)], p.tracks[static_cast<size_t>(to)]); });
    hasRegion = false;
    selected = to;
    sendChangeMessage();
}

void Session::pollRecording()
{
    engine.collectGarbage();
    if (!recordingAudio) return;
    engine.recordRing().drain([this](float s) { take.push_back(s); });
}

void Session::stopAudioRecording()
{
    if (!recordingAudio) return;
    engine.setRecording(false);
    recordingAudio = false;
    pollRecording();
    engine.recordRing().drain([this](float s) { take.push_back(s); });
    const double startBeat = engine.recordingStartBeat();
    const double sr = engine.sampleRate();
    if (take.size() < static_cast<size_t>(sr * 0.05) || !engine.hasRecordingStarted() || recordingTrack < 0
        || recordingTrack >= static_cast<int>(project.tracks.size())) { take.clear(); sendChangeMessage(); return; }

    std::vector<float> stream = std::move(take);
    take.clear();
    const double latency = std::clamp(inputLatencySeconds, 0.0, 0.5);
    const int trackIndex = recordingTrack;
    const double spb = 60.0 / project.bpm;
    auto slice = [&](size_t from, size_t to) {
        auto d = std::make_shared<ohm::AudioData>();
        d->sampleRate = sr;
        to = std::min(to, stream.size());
        if (from < to) d->left.assign(stream.begin() + static_cast<long>(from), stream.begin() + static_cast<long>(to));
        return d;
    };
    // Loop recording: every pass around the loop becomes a take of the loop's clip.
    const double loopLen = project.loopEnd - project.loopStart;
    const double from = std::max(0.0, startBeat);
    const bool looped = project.loop && loopLen > 0.5 && from >= project.loopStart - 1e-6 && from < project.loopEnd
                        && static_cast<double>(stream.size()) / sr - latency > (project.loopEnd - from) * spb + 0.5 * loopLen * spb;
    edit([&](ohm::Project& p) {
        if (!looped) { placeRecording(p, trackIndex, slice(0, stream.size()), from, latency); return; }
        // Pass 1 starts where recording started; it is padded so all passes line up at the loop start.
        double pos = 0; // seconds into the stream (without the latency)
        double passBeat = from;
        while (true) {
            const double len = (project.loopEnd - passBeat) * spb;
            const double have = static_cast<double>(stream.size()) / sr - latency - pos;
            if (have < std::min(len, 0.5 * loopLen * spb)) break; // a short tail after the last wrap
            auto d = slice(static_cast<size_t>(pos * sr), static_cast<size_t>((pos + len + latency) * sr));
            const size_t pad = static_cast<size_t>((passBeat - project.loopStart) * spb * sr);
            d->left.insert(d->left.begin(), pad, 0.0f);
            placeRecording(p, trackIndex, d, project.loopStart, latency);
            pos += len;
            passBeat = project.loopStart;
        }
    });
}

void Session::placeRecording(ohm::Project& p, int trackIndex, std::shared_ptr<ohm::AudioData> data, double beat, double latency)
{
    const double spb = 60.0 / p.bpm;
    auto& clips = p.tracks[static_cast<size_t>(trackIndex)].clips;
    const double seconds = std::max(0.01, data->seconds() - latency);
    const double end = beat + seconds / spb;
    // Recorded over a clip (by more than half a beat): it becomes that clip's newest take.
    int over = -1;
    double most = 0.5;
    for (size_t i = 0; i < clips.size(); ++i) {
        const double overlap = std::min(end, clips[i].start + clips[i].length) - std::max(beat, clips[i].start);
        if (overlap > most) { most = overlap; over = static_cast<int>(i); }
    }
    if (over < 0) {
        const std::string name = uniqueAudioName("rec");
        pool[name] = data;
        ohm::AudioClip c;
        c.file = name;
        c.start = beat;
        c.offset = latency; // line the take up with what the performer heard
        c.length = seconds / spb;
        clips.push_back(c);
        p.bars = std::max(p.bars, static_cast<int>(std::ceil((c.start + c.length) / 4.0)));
        return;
    }
    auto& c = clips[static_cast<size_t>(over)];
    double offset = latency + (c.start - beat) * spb;
    if (offset < 0) { // started after the clip: silence until the take comes in
        data->left.insert(data->left.begin(), static_cast<size_t>(-offset * data->sampleRate), 0.0f);
        offset = 0;
    }
    const std::string name = uniqueAudioName("take");
    pool[name] = data;
    ohm::addTake(c, {name, offset});
    c.length = std::max(c.length, end - c.start);
    p.bars = std::max(p.bars, static_cast<int>(std::ceil((c.start + c.length) / 4.0)));
}

void Session::addRecording(int track, std::shared_ptr<ohm::AudioData> data, double beat, double latency)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size()) || !data || data->frames() == 0) return;
    edit([&](ohm::Project& p) { placeRecording(p, track, std::move(data), std::max(0.0, beat), latency); });
}

void Session::swipeTake(int track, int clip, double fromBeat, double toBeat, int takeIndex)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    if (clip < 0 || clip >= static_cast<int>(project.tracks[static_cast<size_t>(track)].clips.size())) return;
    edit([&](ohm::Project& p) { ohm::swipeComp(p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)], fromBeat, toBeat, takeIndex); });
}

void Session::removeTake(int track, int clip, int takeIndex)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    if (clip < 0 || clip >= static_cast<int>(project.tracks[static_cast<size_t>(track)].clips.size())) return;
    edit([&](ohm::Project& p) { ohm::removeTake(p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)], takeIndex); });
}

bool Session::applyBestTakes(int track, int clip)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    if (clip < 0 || clip >= static_cast<int>(project.tracks[static_cast<size_t>(track)].clips.size())) return false;
    const auto& c = project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
    if (!c.isComped()) return false;
    const auto comp = ohm::bestTakes(c, pool, project.bpm, ohm::scaleStepsCents(ohm::projectTuning(project), project.key));
    if (comp.empty()) return false;
    edit([&](ohm::Project& p) {
        auto& target = p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
        target.comp = comp;
        ohm::syncCompHead(target);
    });
    return true;
}

std::string Session::uniqueAudioName(const juce::String& stem) const
{
    for (int n = 1;; ++n) {
        const std::string name = ("audio/" + stem + "-" + juce::String(n) + ".wav").toStdString();
        if (pool.find(name) == pool.end()) return name;
    }
}

const std::vector<float>& Session::overview(const std::string& name)
{
    auto it = overviews.find(name);
    if (it != overviews.end()) return it->second;
    std::vector<float> peaks;
    auto p = pool.find(name);
    if (p != pool.end() && p->second) {
        const auto& d = *p->second;
        const size_t bins = (d.frames() + 255) / 256;
        peaks.resize(bins, 0.0f);
        for (size_t i = 0; i < d.frames(); ++i) {
            float v = std::fabs(d.left[i]);
            if (d.right.size() == d.frames()) v = std::max(v, std::fabs(d.right[i]));
            peaks[i / 256] = std::max(peaks[i / 256], v);
        }
    }
    return overviews[name] = std::move(peaks);
}

// ---------------------------------------------------------------- files

void Session::newProject()
{
    engine.stop();
    engine.allNotesOff();
    project = ohm::Project{};
    project.title = "Untitled";
    pool.clear();
    overviews.clear();
    history.clear();
    hasRegion = false;
    file = juce::File();
    dirty = false;
    selected = 0;
    engine.setPosition(0.0);
    addInstrumentTrack("piano");
    history.clear();
    hasRegion = false;
    dirty = false;
    sendChangeMessage();
}

juce::String Session::displayName() const
{
    return (file == juce::File() ? juce::String("Untitled") : file.getFileNameWithoutExtension()) + (dirty ? " *" : "");
}

std::shared_ptr<ohm::AudioData> Session::readAudio(juce::InputStream* stream, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(std::unique_ptr<juce::InputStream>(stream)));
    if (!reader) { error = "Unsupported or damaged audio file."; return nullptr; }
    const auto frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, 48000LL * 60 * 30));
    juce::AudioBuffer<float> buf(static_cast<int>(std::min<unsigned>(2, reader->numChannels)), frames);
    reader->read(&buf, 0, frames, 0, true, buf.getNumChannels() > 1);
    auto d = std::make_shared<ohm::AudioData>();
    d->sampleRate = reader->sampleRate;
    d->left.assign(buf.getReadPointer(0), buf.getReadPointer(0) + frames);
    if (buf.getNumChannels() > 1) d->right.assign(buf.getReadPointer(1), buf.getReadPointer(1) + frames);
    return d;
}

static bool writeWav(juce::OutputStream* out, double sr, const float* l, const float* r, size_t frames, int bits)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(out, sr, r ? 2u : 1u, bits, {}, 0));
    if (!w) { delete out; return false; }
    const float* chans[2] = {l, r};
    return w->writeFromFloatArrays(chans, r ? 2 : 1, static_cast<int>(frames));
}

bool Session::save(const juce::File& target, juce::String& error)
{
    if (!writeOhm(target, error)) return false;
    file = target;
    fileTime = target.getLastModificationTime();
    fileSize = target.getSize();
    dirty = false;
    autosaveFile().deleteFile(); // the real file is newer now
    sendChangeMessage();
    return true;
}

bool Session::changedOnDisk() const
{
    return file.existsAsFile() && (file.getLastModificationTime() != fileTime || file.getSize() != fileSize);
}

juce::File Session::saveKeepingOthers(const juce::String& device, juce::String& error)
{
    juce::File target = file;
    if (changedOnDisk()) {
        target = file.getSiblingFile(juce::String(ohm::conflictCopyName(file.getFileName().toStdString(), device.toStdString())));
        if (target.exists()) target = target.getNonexistentSibling(false);
    }
    return save(target, error) ? target : juce::File();
}

juce::File Session::autosaveFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("OHMPACKS").getChildFile("autosave.ohm");
}

void Session::autosave()
{
    if (!dirty || autosavedVersion == editVersion) return;
    juce::String err;
    const auto f = autosaveFile();
    f.getParentDirectory().createDirectory();
    if (writeOhm(f, err)) autosavedVersion = editVersion;
}

bool Session::recoverAutosave(juce::String& error)
{
    const auto f = autosaveFile();
    if (!load(f, error)) return false;
    file = juce::File();
    dirty = true; // still needs a real save
    sendChangeMessage();
    return true;
}

bool Session::writeOhm(const juce::File& target, juce::String& error)
{
    // .ohm = zip container: project.json + audio/*.wav
    juce::ZipFile::Builder zip;
    const std::string json = project.toJson();
    zip.addEntry(new juce::MemoryInputStream(json.data(), json.size(), true), 6, "project.json", juce::Time::getCurrentTime());
    for (const auto& name : referencedAudio(project)) {
            auto it = pool.find(name);
            if (it == pool.end() || !it->second) continue;
            const auto& d = *it->second;
            juce::MemoryBlock block;
            if (!writeWav(new juce::MemoryOutputStream(block, false), d.sampleRate, d.left.data(),
                          d.right.size() == d.frames() ? d.right.data() : nullptr, d.frames(), 24)) {
                error = "Could not encode " + theme::utf8(name);
                return false;
            }
            zip.addEntry(new juce::MemoryInputStream(block, true), 0, theme::utf8(name), juce::Time::getCurrentTime());
        }
    juce::TemporaryFile tmp(target);
    {
        juce::FileOutputStream out(tmp.getFile());
        if (!out.openedOk() || !zip.writeToStream(out, nullptr)) { error = "Could not write " + target.getFullPathName(); return false; }
    }
    if (!tmp.overwriteTargetFileWithTemporary()) { error = "Could not replace " + target.getFullPathName(); return false; }
    return true;
}

bool Session::load(const juce::File& source, juce::String& error)
{
    juce::MemoryBlock bytes;
    if (!source.loadFileAsData(bytes)) { error = "Could not read " + source.getFullPathName(); return false; }
    const bool isZip = bytes.getSize() > 4 && static_cast<const char*>(bytes.getData())[0] == 'P' && static_cast<const char*>(bytes.getData())[1] == 'K';
    ohm::Project p;
    ohm::AudioPool newPool;
    std::string err;
    if (isZip) {
        juce::ZipFile zip(new juce::MemoryInputStream(bytes, false), true);
        const int idx = zip.getIndexOfFileName("project.json");
        if (idx < 0) { error = "This .ohm file has no project.json."; return false; }
        std::unique_ptr<juce::InputStream> js(zip.createStreamForEntry(idx));
        if (!js) { error = "Could not open project.json."; return false; }
        const std::string text = js->readEntireStreamAsString().toStdString();
        if (!ohm::Project::fromJson(text, p, &err)) { error = theme::utf8(err); return false; }
        for (const auto& name : referencedAudio(p)) {
            const int e = zip.getIndexOfFileName(theme::utf8(name));
            if (e < 0) continue;
            juce::String why;
            if (auto d = readAudio(zip.createStreamForEntry(e), why)) newPool[name] = d;
        }
    } else {
        if (!ohm::Project::fromJson(bytes.toString().toStdString(), p, &err)) { error = theme::utf8(err); return false; }
        for (const auto& name : referencedAudio(p)) { // plain JSON: audio files sit next to it
            const juce::File f = source.getParentDirectory().getChildFile(theme::utf8(name));
            juce::String why;
            if (f.existsAsFile())
                if (auto d = readAudio(f.createInputStream().release(), why)) newPool[name] = d;
        }
    }
    engine.stop();
    engine.allNotesOff();
    project = std::move(p);
    pool = std::move(newPool);
    overviews.clear();
    history.clear();
    hasRegion = false;
    selected = 0;
    file = source.hasFileExtension("ohm") ? source : juce::File();
    fileTime = source.getLastModificationTime();
    fileSize = source.getSize();
    dirty = false;
    engine.setPosition(0.0);
    publish();
    sendChangeMessage();
    return true;
}

// ------------------------------------------------------------------ export

namespace {
bool writeAudioFile(const juce::File& target, const juce::String& format, double sr, int bits, const std::vector<float>& l,
                    const std::vector<float>& r, juce::String& error, const juce::String& title = {}, int kbps = 320)
{
    if (format == "mp3") {
        mp3::Options mo;
        mo.title = title;
        mo.kbps = kbps;
        return mp3::encode(target, sr, l, r, mo, error);
    }
    std::unique_ptr<juce::AudioFormat> fmt;
    if (format == "aiff") fmt = std::make_unique<juce::AiffAudioFormat>();
    else if (format == "flac") fmt = std::make_unique<juce::FlacAudioFormat>(), bits = std::min(bits, 24);
    else if (format == "ogg") fmt = std::make_unique<juce::OggVorbisAudioFormat>(), bits = 16;
    else fmt = std::make_unique<juce::WavAudioFormat>();
    target.deleteFile();
    auto out = target.createOutputStream();
    if (!out) { error = "Could not write " + target.getFullPathName(); return false; }
    const int quality = format == "ogg" ? 8 : 0; // about 256 kbps
    std::unique_ptr<juce::AudioFormatWriter> w(fmt->createWriterFor(out.get(), sr, 2u, bits, {}, quality));
    if (!w) { error = fmt->getFormatName() + " cannot write " + juce::String(sr / 1000.0, 1) + " kHz " + juce::String(bits) + "-bit."; return false; }
    out.release(); // the writer owns it now
    const float* chans[2] = {l.data(), r.data()};
    if (!w->writeFromFloatArrays(chans, 2, static_cast<int>(l.size()))) { error = "Encoding failed for " + target.getFileName(); return false; }
    return true;
}

bool writeBytes(const juce::File& target, const void* data, size_t size, juce::String& error)
{
    target.deleteFile();
    if (!target.replaceWithData(data, size)) { error = "Could not write " + target.getFullPathName(); return false; }
    return true;
}
} // namespace

juce::String Session::exportExtension(const ExportOptions& o)
{
    switch (o.kind) {
    case ExportKind::Mixdown: return "." + (o.format == "aiff" ? juce::String("aif") : o.format);
    case ExportKind::Midi: return ".mid";
    case ExportKind::Kepatihan: return ".txt";
    case ExportKind::MusicXml: return ".musicxml";
    case ExportKind::Stems:
    case ExportKind::GarageBand: return {};
    }
    return {};
}

bool Session::hasScore() const { return !ohm::musicXml(project).empty(); }

bool Session::hasKepatihan() const
{
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (!ohm::kepatihanNotation(project, static_cast<int>(i)).empty()) return true;
    return false;
}

bool Session::exportSong(const juce::File& target, const ExportOptions& o, juce::String& error, juce::Array<juce::File>* written)
{
    loadRecordedInstruments(); // an export never falls back to the synthesized sound
    refreshCustomInstruments();
    const juce::String ext = o.format == "aiff" ? ".aif" : "." + o.format;
    const bool fixedPoint = o.format != "ogg" && o.format != "mp3" && o.bits < 32;
    auto finish = [&](std::vector<float>& l, std::vector<float>& r, double sr, bool master) {
        if (master && !o.loudness.empty())
            if (const auto* t = ohm::findMasterTarget(o.loudness)) ohm::normalizeLoudness(l, r, sr, t->lufs, t->truePeak);
        if (o.dither && fixedPoint) ohm::addDither(l, r, o.format == "flac" ? std::min(o.bits, 24) : o.bits);
    };
    auto note = [&](const juce::File& f) { if (written) written->add(f); };

    switch (o.kind) {
    case ExportKind::Mixdown: {
        std::vector<float> l, r;
        ohm::renderSong(project, pool, &custom, o.sampleRate, l, r);
        finish(l, r, o.sampleRate, true);
        if (!writeAudioFile(target, o.format, o.sampleRate, o.bits, l, r, error, theme::utf8(project.title), o.mp3Kbps)) return false;
        note(target);
        return true;
    }
    case ExportKind::Midi: {
        ohm::MidiExportOptions mo;
        mo.type0 = o.midiOneTrack;
        const auto bytes = ohm::midiFile(project, mo, &custom);
        if (!writeBytes(target, bytes.data(), bytes.size(), error)) return false;
        note(target);
        return true;
    }
    case ExportKind::MusicXml: {
        const std::string xml = ohm::musicXml(project);
        if (xml.empty()) { error = "There are no melodic tracks with notes for a score (drums are left out)."; return false; }
        if (!writeBytes(target, xml.data(), xml.size(), error)) return false;
        note(target);
        return true;
    }
    case ExportKind::Kepatihan: {
        std::string text = project.title + "\n" + std::to_string(static_cast<int>(std::lround(project.bpm))) + " BPM\n\n";
        bool any = false;
        for (size_t i = 0; i < project.tracks.size(); ++i) {
            const std::string k = ohm::kepatihanNotation(project, static_cast<int>(i));
            if (k.empty()) continue;
            text += k + "\n";
            any = true;
        }
        if (!any) { error = "Kepatihan notation needs a song in pelog or slendro with a melodic part."; return false; }
        if (!writeBytes(target, text.data(), text.size(), error)) return false;
        note(target);
        return true;
    }
    case ExportKind::Stems:
    case ExportKind::GarageBand: {
        const bool gb = o.kind == ExportKind::GarageBand;
        if (!target.createDirectory()) { error = "Could not make the folder " + target.getFullPathName(); return false; }
        // GarageBand opens 44.1 or 48 kHz, 16 or 24-bit WAV best.
        const double sr = gb ? (o.sampleRate > 47000 ? 48000.0 : 44100.0) : o.sampleRate;
        const juce::String fmt = gb ? juce::String("wav") : o.format;
        const juce::String sext = gb ? juce::String(".wav") : ext;
        const int bits = gb ? 24 : o.bits;
        const juce::File stemDir = gb ? target.getChildFile("Stems") : target;
        if (!stemDir.createDirectory()) { error = "Could not make the folder " + stemDir.getFullPathName(); return false; }
        auto stems = ohm::renderStems(project, pool, &custom, sr, o.stemEffects);
        if (stems.empty()) { error = "There are no tracks to export (muted tracks are left out)."; return false; }
        std::vector<std::string> stemNames, midiNames;
        int n = 1;
        for (auto& st : stems) {
            const juce::String name = juce::String(n++).paddedLeft('0', 2) + " " + theme::utf8(ohm::safeFileName(st.name)) + sext;
            if (o.dither && (gb || fixedPoint)) ohm::addDither(st.left, st.right, std::min(bits, 24), static_cast<unsigned>(n));
            const juce::File f = stemDir.getChildFile(name);
            if (!writeAudioFile(f, fmt, sr, bits, st.left, st.right, error, theme::utf8(st.name), o.mp3Kbps)) return false;
            note(f);
            stemNames.push_back((gb ? "Stems/" : "") + name.toStdString());
        }
        if (!gb) return true;
        // The mix, the MIDI of each instrument track, and a readme.
        {
            std::vector<float> l, r;
            ohm::renderSong(project, pool, &custom, sr, l, r);
            if (!o.loudness.empty())
                if (const auto* t = ohm::findMasterTarget(o.loudness)) ohm::normalizeLoudness(l, r, sr, t->lufs, t->truePeak);
            if (o.dither) ohm::addDither(l, r, 24);
            const juce::File f = target.getChildFile("Mix.wav");
            if (!writeAudioFile(f, "wav", sr, 24, l, r, error)) return false;
            note(f);
        }
        const juce::File midiDir = target.getChildFile("MIDI");
        n = 1;
        for (size_t i = 0; i < project.tracks.size(); ++i) {
            const auto& t = project.tracks[i];
            if (t.kind != ohm::Track::Kind::Instrument || t.notes.empty()) continue;
            if (!midiDir.createDirectory()) { error = "Could not make the folder " + midiDir.getFullPathName(); return false; }
            const auto bytes = ohm::midiFileForTrack(project, static_cast<int>(i), {}, &custom);
            const juce::String name = juce::String(n++).paddedLeft('0', 2) + " " + theme::utf8(ohm::safeFileName(t.name)) + ".mid";
            const juce::File f = midiDir.getChildFile(name);
            if (!writeBytes(f, bytes.data(), bytes.size(), error)) return false;
            note(f);
            midiNames.push_back("MIDI/" + name.toStdString());
        }
        const std::string readme = ohm::garageBandReadme(project, stemNames, midiNames);
        const juce::File rf = target.getChildFile("README.txt");
        if (!writeBytes(rf, readme.data(), readme.size(), error)) return false;
        note(rf);
        if (hasKepatihan()) {
            ExportOptions k = o;
            k.kind = ExportKind::Kepatihan;
            if (!exportSong(target.getChildFile("Kepatihan.txt"), k, error, written)) return false;
        }
        return true;
    }
    }
    return false;
}

bool Session::exportWav(const juce::File& target, juce::String& error)
{
    const double sr = 48000.0;
    const double seconds = project.lengthInBeats() * 60.0 / project.bpm + 3.0; // + reverb/decay tail
    std::vector<float> l, r;
    loadRecordedInstruments();
    refreshCustomInstruments();
    auto song = ohm::compileSong(project, pool, &custom, nullptr, sr); // fresh effects at the export rate
    song->loop = false;
    ohm::Engine::renderOffline(std::move(song), sr, seconds, l, r);
    target.deleteFile();
    auto out = target.createOutputStream();
    if (!out) { error = "Could not write " + target.getFullPathName(); return false; }
    if (!writeWav(out.release(), sr, l.data(), r.data(), l.size(), 24)) { error = "WAV encoding failed."; return false; }
    return true;
}

int Session::addCaptureTestTrack()
{
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) return -1;
    auto audio = std::make_shared<ohm::AudioData>();
    audio->sampleRate = 48000.0;
    audio->left = ohm::captureTestSignal(audio->sampleRate);
    const std::string key = uniqueAudioName("capture-test");
    pool[key] = audio;
    edit([&](ohm::Project& p) {
        ohm::Track t;
        t.kind = ohm::Track::Kind::Audio;
        t.id = p.newTrackId();
        t.name = "Capture Test Signal";
        t.instrument = "audio";
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        ohm::AudioClip c;
        c.file = key;
        c.start = 0;
        c.length = audio->seconds() * p.bpm / 60.0;
        t.clips.push_back(c);
        p.tracks.push_back(std::move(t));
        p.bars = std::max(p.bars, static_cast<int>(std::ceil(c.length / 4.0)));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    return selected;
}

bool Session::trackAudioMono(int track, std::vector<float>& out, double& sampleRate, juce::String& error) const
{
    out.clear();
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    const auto& t = project.tracks[static_cast<size_t>(track)];
    if (t.kind != ohm::Track::Kind::Audio || t.clips.empty()) { error = "Pick an audio track with a recording."; return false; }
    const double spb = 60.0 / project.bpm;
    sampleRate = 0;
    for (const auto& c : t.clips) {
        const auto it = pool.find(c.file);
        if (it != pool.end() && it->second) { sampleRate = it->second->sampleRate; break; }
    }
    if (sampleRate <= 0) { error = "The audio of this track is missing."; return false; }
    double end = 0;
    for (const auto& c : t.clips) end = std::max(end, (c.start + c.length) * spb);
    out.assign(static_cast<size_t>(end * sampleRate) + 1, 0.0f);
    for (const auto& c : t.clips) {
        const auto it = pool.find(c.file);
        if (it == pool.end() || !it->second) continue;
        const auto& a = *it->second;
        const bool stereo = a.right.size() == a.left.size();
        const size_t from = static_cast<size_t>(c.start * spb * sampleRate), len = static_cast<size_t>(c.length * spb * sampleRate);
        for (size_t i = 0; i < len && from + i < out.size(); ++i) {
            const double pos = (c.offset + static_cast<double>(i) / sampleRate) * a.sampleRate;
            const size_t k = static_cast<size_t>(pos);
            if (k + 1 >= a.frames()) break;
            const float fr = static_cast<float>(pos - static_cast<double>(k));
            float v = a.left[k] + fr * (a.left[k + 1] - a.left[k]);
            if (stereo) v = 0.5f * (v + a.right[k] + fr * (a.right[k + 1] - a.right[k]));
            out[from + i] += v * static_cast<float>(c.gain);
        }
    }
    return true;
}

bool Session::captureSources(int dryTrack, int ampTrack, std::vector<float>& dry, std::vector<float>& amp, double& sampleRate,
                             juce::String& error) const
{
    if (dryTrack == ampTrack) { error = "Pick two different tracks: the dry guitar and the amp."; return false; }
    double srA = 0, srB = 0;
    if (!trackAudioMono(dryTrack, dry, srA, error) || !trackAudioMono(ampTrack, amp, srB, error)) return false;
    if (std::fabs(srA - srB) > 1.0) { error = "The two recordings have different sample rates."; return false; }
    sampleRate = srA;
    // Line them up: the amp's recording arrives late (its latency). Keep 16 samples in hand for the model's filter.
    const int lag = std::max(0, ohm::captureLatency(dry, amp, static_cast<int>(0.1 * sampleRate)) - 16);
    if (lag > 0 && static_cast<size_t>(lag) < amp.size()) amp.erase(amp.begin(), amp.begin() + lag);
    const size_t n = std::min({dry.size(), amp.size(), static_cast<size_t>(60.0 * sampleRate)});
    dry.resize(n);
    amp.resize(n);
    if (n < static_cast<size_t>(5.0 * sampleRate)) { error = "The recordings need to play together for at least 5 seconds (30 or more is best)."; return false; }
    return true;
}

std::vector<std::string> Session::captureNames() const
{
    std::vector<std::string> names;
    for (const auto& [name, j] : project.extra["captures"].members()) names.push_back(name);
    return names;
}

std::string Session::storeCapture(ohm::CaptureModel model, int track)
{
    if (!model.valid()) return {};
    std::string base = model.name.empty() ? std::string("My Amp") : model.name, name = base;
    const auto& existing = project.extra["captures"];
    for (int n = 2; existing.has(name); ++n) name = base + " " + std::to_string(n);
    model.name = name;
    edit([&](ohm::Project& p) {
        ohm::Json all = p.extra["captures"].isObject() ? p.extra["captures"] : ohm::Json::object();
        all.set(name, model.toJson());
        p.extra.set("captures", std::move(all));
        if (track >= 0 && track < static_cast<int>(p.tracks.size())) {
            auto slot = ohm::makeFxSlot("ampcapture");
            slot.file = name;
            p.tracks[static_cast<size_t>(track)].effects.push_back(std::move(slot));
        }
    });
    return name;
}

bool Session::importImpulse(const juce::File& source, const std::string& target, int slot, juce::String& error)
{
    const auto* fx = effectsOf(project, target);
    if (!fx || slot < 0 || slot >= static_cast<int>(fx->size())) { error = "That effect is gone."; return false; }
    const std::string type = (*fx)[static_cast<size_t>(slot)].type;
    if (type != "ircab" && type != "convreverb") { error = "Only IR Cabinet and Convolution Reverb load impulse responses."; return false; }
    auto d = readAudio(source.createInputStream().release(), error);
    if (!d) return false;
    if (d->seconds() > 10.0) { error = "Impulse responses can be at most 10 seconds long."; return false; }
    const juce::String stem = source.getFileNameWithoutExtension().retainCharacters(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_").substring(0, 40).toLowerCase();
    std::string name;
    for (int n = 1;; ++n) {
        name = ("ir/" + (stem.isEmpty() ? juce::String("ir") : stem) + "-" + juce::String(n) + ".wav").toStdString();
        if (pool.find(name) == pool.end()) break;
    }
    pool[name] = d;
    edit([&](ohm::Project& p) {
        auto* chain = effectsOf(p, target);
        if (!chain || slot >= static_cast<int>(chain->size())) return;
        auto& s = (*chain)[static_cast<size_t>(slot)];
        s.file = name;
        const char* choice = s.type == "ircab" ? "model" : "space";
        const double user = s.type == "ircab" ? static_cast<double>(ohm::kIrCabUser) : static_cast<double>(ohm::reverbSpaces().size() - 1);
        bool found = false;
        for (auto& [k, v] : s.params) if (k == choice) { v = user; found = true; }
        if (!found) s.params.emplace_back(choice, user);
    });
    return true;
}

bool Session::importMidi(const juce::File& source, juce::String& error, juce::String* report)
{
    juce::MemoryBlock mb;
    if (!source.loadFileAsData(mb)) { error = "Could not read " + source.getFullPathName(); return false; }
    const auto* bytes = static_cast<const uint8_t*>(mb.getData());
    const std::vector<uint8_t> data(bytes, bytes + mb.getSize());
    ohm::MidiImport im;
    std::string why;
    if (!ohm::readMidiFile(data, project, im, why)) { error = theme::utf8(why); return false; }
    const int room = ohm::Engine::kMaxTracks - static_cast<int>(project.tracks.size());
    if (room <= 0) { error = "The song already has the most tracks OHMPACKS plays."; return false; }
    if (static_cast<int>(im.tracks.size()) > room) im.tracks.resize(static_cast<size_t>(room));
    bool empty = true;
    for (const auto& t : project.tracks) empty = empty && t.notes.empty() && t.clips.empty();
    const size_t first = project.tracks.size();
    edit([&](ohm::Project& p) {
        ohm::applyMidiImport(p, im, empty);
        for (size_t i = first; i < p.tracks.size(); ++i) {
            const auto& inst = instrumentFor(p.tracks[i].instrument);
            p.tracks[i].ampRig = inst.ampRig;
            p.tracks[i].effects = ohm::defaultChainFor(inst);
        }
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    if (report)
        *report = juce::String(im.tracks.size()) + (im.tracks.size() == 1 ? " track, " : " tracks, ") + juce::String(im.notes) + " notes" +
                  (empty && im.bpm > 0 ? ", " + juce::String(im.bpm, 0) + " BPM" : juce::String()) +
                  (im.skipped > 0 ? " (" + juce::String(im.skipped) + " drum notes with no matching sound left out)" : juce::String());
    return true;
}

bool Session::importAudioTracks(const juce::Array<juce::File>& sources, juce::String& error)
{
    struct In { std::string name, file; double beats; };
    std::vector<In> ins;
    for (const auto& f : sources) {
        if (static_cast<int>(project.tracks.size() + ins.size()) >= ohm::Engine::kMaxTracks) break;
        juce::String why;
        auto d = readAudio(f.createInputStream().release(), why);
        if (!d) { error = f.getFileName() + ": " + why; return false; }
        const std::string key = uniqueAudioName(f.getFileNameWithoutExtension().retainCharacters(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_").substring(0, 40).toLowerCase());
        pool[key] = d;
        // "03 Saron.wav" -> "Saron"
        juce::String name = f.getFileNameWithoutExtension().replaceCharacter('-', ' ').replaceCharacter('_', ' ').trim();
        if (name.initialSectionContainingOnly("0123456789").isNotEmpty()) name = name.fromFirstOccurrenceOf(" ", false, false).trim();
        ins.push_back({(name.isEmpty() ? f.getFileNameWithoutExtension() : name).toStdString(), key, d->seconds() * project.bpm / 60.0});
    }
    if (ins.empty()) { error = "No audio files to import."; return false; }
    edit([&](ohm::Project& p) {
        for (const auto& in : ins) {
            ohm::Track t;
            t.kind = ohm::Track::Kind::Audio;
            t.id = p.newTrackId();
            t.name = in.name;
            t.instrument = "audio";
            t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
            ohm::AudioClip c;
            c.file = in.file;
            c.start = 0;
            c.length = in.beats;
            t.clips.push_back(c);
            p.tracks.push_back(std::move(t));
            p.bars = std::max(p.bars, static_cast<int>(std::ceil(in.beats / 4.0)));
        }
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    return true;
}

bool Session::importAudio(const juce::File& source, juce::String& error)
{
    ohm::Track* t = selectedTrack();
    if (!t || t->kind != ohm::Track::Kind::Audio) { error = "Select an audio track first (+ Audio)."; return false; }
    auto d = readAudio(source.createInputStream().release(), error);
    if (!d) return false;
    const std::string name = uniqueAudioName(source.getFileNameWithoutExtension().retainCharacters(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_").substring(0, 40).toLowerCase());
    pool[name] = d;
    const double at = engine.position();
    const int index = selected;
    edit([&](ohm::Project& p) {
        ohm::AudioClip c;
        c.file = name;
        c.start = at;
        c.length = d->seconds() * p.bpm / 60.0;
        p.tracks[static_cast<size_t>(index)].clips.push_back(c);
        p.bars = std::max(p.bars, static_cast<int>(std::ceil((c.start + c.length) / 4.0)));
    });
    return true;
}

// ------------------------------------------------------------------ samplers

std::vector<std::string> Session::referencedAudio(const ohm::Project& p)
{
    std::vector<std::string> names;
    auto add = [&](const std::string& n) { if (!n.empty() && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n); };
    for (const auto& t : p.tracks)
        for (const auto& c : t.clips) {
            add(c.file);
            for (const auto& take : c.takes) add(take.file);
            add(c.unedited);
        }
    for (const auto& d : p.samplers)
        for (const auto& z : d.zones) add(z.file);
    for (const auto& t : p.tracks) // impulse responses
        for (const auto& slot : t.effects) add(slot.file);
    for (const auto& slot : p.masterEffects) add(slot.file);
    return names;
}

void Session::refreshCustomInstruments()
{
    ohm::Json sig = ohm::Json::array();
    for (const auto& d : project.samplers) {
        ohm::Project one;
        one.samplers = {d};
        sig.push(one.toJsonValue()["samplers"]);
    }
    std::string text = sig.dump();
    for (const auto& name : referencedAudio(project)) { // a reloaded file changes the instrument too
        auto it = pool.find(name);
        text += "|" + name + "@" + std::to_string(reinterpret_cast<uintptr_t>(it == pool.end() ? nullptr : it->second.get()));
    }
    if (text == customSignature) return;
    customSignature = text;
    for (auto& [id, inst] : custom) retiredInstruments.push_back(inst);
    custom = ohm::buildCustomInstruments(project, pool);
}

const ohm::Instrument& Session::instrumentFor(const std::string& instrumentId) const
{
    auto it = custom.find(instrumentId);
    return it != custom.end() && it->second ? *it->second : ohm::instrumentOrDefault(instrumentId);
}

namespace {
// "C4", "F#3", "Bb2", "c-1" -> MIDI note; plain "60" too. -1 when the name has none.
int noteFromName(const juce::String& stem)
{
    juce::StringArray tokens;
    tokens.addTokens(stem.replaceCharacters("_.()[]", "      "), " -", "");
    for (int i = tokens.size(); --i >= 0;) {
        const juce::String tk = tokens[i];
        static const int pcs[] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
        if (tk.length() >= 2 && juce::CharacterFunctions::isLetter(tk[0])) {
            const juce::juce_wchar l = juce::CharacterFunctions::toUpperCase(tk[0]);
            if (l < 'A' || l > 'G') continue;
            int pc = pcs[l - 'A'], at = 1;
            if (tk[1] == '#' || tk[1] == 's') { ++pc; ++at; }
            else if (tk[1] == 'b' && tk.length() > 2) { --pc; ++at; }
            const juce::String oct = tk.substring(at);
            if (oct.isEmpty() || oct.retainCharacters("-0123456789") != oct) continue;
            const int note = 12 * (oct.getIntValue() + 1) + pc;
            if (note >= 0 && note <= 127) return note;
        }
        if (tk.containsOnly("0123456789") && tk.length() <= 3 && tk.getIntValue() <= 127 && i > 0) return tk.getIntValue();
    }
    return -1;
}

// Dynamic marking or "v1".."v8" in the name -> loudness rank (higher = louder), -1 if none.
int layerFromName(const juce::String& stem)
{
    juce::StringArray tokens;
    tokens.addTokens(stem.toLowerCase().replaceCharacters("_.()[]", "      "), " -", "");
    static const char* marks[] = {"ppp", "pp", "p", "mp", "mf", "f", "ff", "fff"};
    for (const auto& tk : tokens) {
        for (int m = 0; m < 8; ++m) if (tk == marks[m]) return m;
        if ((tk.startsWith("v") || tk.startsWith("vel")) && tk.trimCharactersAtStart("vel").containsOnly("0123456789") && tk.length() > 1)
            return 8 + tk.trimCharactersAtStart("vel").getIntValue();
    }
    return -1;
}
} // namespace

bool Session::createSampler(const juce::Array<juce::File>& files, juce::String& error)
{
    if (files.isEmpty()) { error = "Choose one or more audio files."; return false; }
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) { error = "This song already has the most tracks OHMPACKS can play."; return false; }
    struct Item { std::string file; int note, layer; };
    std::vector<Item> items;
    int unnamed = 0;
    for (const auto& f : files) {
        juce::String why;
        auto d = readAudio(f.createInputStream().release(), why);
        if (!d) { error = f.getFileName() + ": " + why; return false; }
        const juce::String stem = f.getFileNameWithoutExtension();
        std::string name;
        for (int n = 1;; ++n) {
            name = ("samples/" + stem.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_#")
                    .substring(0, 40) + "-" + juce::String(n) + ".wav").toStdString();
            if (pool.find(name) == pool.end()) break;
        }
        pool[name] = d;
        const int note = noteFromName(stem);
        items.push_back({name, note >= 0 ? note : -1 - unnamed++, layerFromName(stem)});
    }
    // Files without a note name: one file plays everywhere from middle C; several are
    // laid out one per key from middle C upwards.
    for (auto& it : items)
        if (it.note < 0) it.note = items.size() == 1 ? 60 : std::min(127, 60 + (-1 - it.note));

    ohm::SamplerDef def;
    def.id = project.newSamplerId();
    def.name = files.size() == 1 ? files[0].getFileNameWithoutExtension().toStdString()
                                 : files[0].getParentDirectory().getFileName().toStdString();
    if (def.name.empty()) def.name = "Sampler";
    std::vector<int> roots;
    for (const auto& it : items) if (std::find(roots.begin(), roots.end(), it.note) == roots.end()) roots.push_back(it.note);
    std::sort(roots.begin(), roots.end());
    const bool spread = unnamed == 0 || items.size() == 1;
    for (const auto& it : items) {
        ohm::SampleZone z;
        z.file = it.file;
        z.rootKey = it.note;
        const auto r = std::find(roots.begin(), roots.end(), it.note) - roots.begin();
        if (spread) { // each root covers up to halfway to its neighbours
            z.loKey = r == 0 ? 0 : (roots[static_cast<size_t>(r - 1)] + it.note) / 2 + 1;
            z.hiKey = r + 1 == static_cast<long>(roots.size()) ? 127 : (it.note + roots[static_cast<size_t>(r + 1)]) / 2;
        } else z.loKey = z.hiKey = it.note;
        // Velocity layers among files that share this root.
        std::vector<int> layers;
        for (const auto& o : items)
            if (o.note == it.note && std::find(layers.begin(), layers.end(), o.layer) == layers.end()) layers.push_back(o.layer);
        std::sort(layers.begin(), layers.end());
        if (layers.size() > 1) {
            const auto li = std::find(layers.begin(), layers.end(), it.layer) - layers.begin();
            const int n = static_cast<int>(layers.size());
            z.loVel = 1 + static_cast<int>(127 * li / n);
            z.hiVel = static_cast<int>(127 * (li + 1) / n);
        }
        def.zones.push_back(z);
    }
    const std::string instId = def.instrumentId();
    const std::string trackName = def.name;
    edit([&](ohm::Project& p) {
        p.samplers.push_back(def);
        ohm::Track t;
        t.id = p.newTrackId();
        t.name = trackName;
        t.instrument = instId;
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        p.tracks.push_back(std::move(t));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    return true;
}

bool Session::captureFromClip(int track, int clip, juce::String& error)
{
    ClipSource audio;
    if (!clipSource(track, clip, audio, error)) return false;
    const auto c = project.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
    // Only the part of the recording the clip shows.
    const ohm::AudioData& src = *audio.audio;
    const size_t from = std::min(src.frames(), static_cast<size_t>(std::max(0.0, audio.offset) * src.sampleRate));
    const size_t len = std::min(src.frames() - from, static_cast<size_t>(c.length * 60.0 / project.bpm * src.sampleRate));
    ohm::AudioData part;
    part.sampleRate = src.sampleRate;
    part.left.assign(src.left.begin() + static_cast<long>(from), src.left.begin() + static_cast<long>(from + len));
    if (src.right.size() == src.frames())
        part.right.assign(src.right.begin() + static_cast<long>(from), src.right.begin() + static_cast<long>(from + len));
    for (auto& x : part.left) x *= static_cast<float>(c.gain);
    for (auto& x : part.right) x *= static_cast<float>(c.gain);
    return captureFromAudio(part, "Capture " + project.tracks[static_cast<size_t>(track)].name, error);
}

bool Session::captureFromFile(const juce::File& source, juce::String& error)
{
    auto d = readAudio(source.createInputStream().release(), error);
    if (!d) return false;
    return captureFromAudio(*d, "Capture " + source.getFileNameWithoutExtension().toStdString(), error);
}

bool Session::captureFromAudio(const ohm::AudioData& rec, const std::string& name, juce::String& error)
{
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) { error = "This song already has the most tracks OHMPACKS can play."; return false; }
    const auto plan = ohm::planCapture(rec);
    if (plan.zones.empty()) { error = "No sounds were found in this recording. Record a few clear hits with a little silence between them."; return false; }
    ohm::SamplerDef def;
    def.id = project.newSamplerId();
    def.name = name;
    def.oneShot = !plan.pitched;
    def.attack = plan.attack;
    def.release = plan.release;
    for (size_t i = 0; i < plan.zones.size(); ++i) {
        std::string zoneFile;
        for (int n = 1;; ++n) {
            zoneFile = "samples/capture-" + def.id + "-" + std::to_string(n) + ".wav";
            if (pool.find(zoneFile) == pool.end()) break;
        }
        pool[zoneFile] = std::make_shared<ohm::AudioData>(ohm::sliceHit(rec, plan.hits[i]));
        auto z = plan.zones[i];
        z.file = zoneFile;
        def.zones.push_back(z);
    }
    const std::string instId = def.instrumentId();
    edit([&](ohm::Project& p) {
        p.samplers.push_back(def);
        ohm::Track t;
        t.id = p.newTrackId();
        t.name = name;
        t.instrument = instId;
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        p.tracks.push_back(std::move(t));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    return true;
}

namespace {
std::string freshPoolName(const ohm::AudioPool& pool, const std::string& from, const std::string& tag)
{
    std::string stem = from;
    if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.erase(dot);
    if (const auto slash = stem.rfind('/'); slash != std::string::npos) stem.erase(0, slash + 1);
    for (int n = 1;; ++n) {
        const std::string name = "audio/" + stem.substr(0, 40) + "-" + tag + "-" + std::to_string(n) + ".wav";
        if (pool.find(name) == pool.end()) return name;
    }
}

// The clip now plays `file` from `offset` seconds: takes, comp and pitch edits are baked in.
void useAudio(ohm::AudioClip& c, const std::string& file, double offset)
{
    c.file = file;
    c.offset = offset;
    c.takes.clear();
    c.comp.clear();
    c.unedited.clear();
    c.noteEdits.clear();
    c.voice = {};
}
} // namespace

bool Session::clipSource(int track, int clip, ClipSource& out, juce::String& error)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    const auto& clips = project.tracks[static_cast<size_t>(track)].clips;
    if (clip < 0 || clip >= static_cast<int>(clips.size())) return false;
    const auto& c = clips[static_cast<size_t>(clip)];
    if (c.isComped()) { // the comp as one recording, from the clip start
        auto rendered = std::make_shared<ohm::AudioData>(ohm::renderClip(c, pool, project.bpm));
        if (rendered->frames() == 0) { error = "The audio of this clip is missing."; return false; }
        out.name = freshPoolName(pool, c.file, "comp");
        pool[out.name] = rendered;
        out.audio = rendered;
        out.offset = 0.0;
        return true;
    }
    const auto it = pool.find(c.file);
    if (it == pool.end() || !it->second) { error = "The audio of this clip is missing."; return false; }
    out.audio = it->second;
    out.offset = c.offset;
    out.name = c.file;
    return true;
}

bool Session::vocalFix(int track, int clip, VocalFix style, juce::String& error)
{
    ClipSource src;
    if (!clipSource(track, clip, src, error)) return false;
    const auto tr = ohm::trackPitch(*src.audio);
    const auto steps = ohm::scaleStepsCents(ohm::projectTuning(project), project.key);
    const double speed = style == VocalFix::Natural ? 0.15 : style == VocalFix::Medium ? 0.05 : 0.0;
    const auto fixed = ohm::shiftPitch(*src.audio, tr, ohm::correctionRatios(tr, steps, {speed, 1.0}));
    const std::string name = freshPoolName(pool, src.name, "fix");
    pool[name] = std::make_shared<ohm::AudioData>(fixed); // the original stays in the pool for undo
    edit([&](ohm::Project& p) { useAudio(p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)], name, src.offset); });
    return true;
}

bool Session::addHarmony(int track, int clip, int scaleSteps, juce::String& error)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) { error = "This song already has the most tracks OHMPACKS can play."; return false; }
    ClipSource audio;
    if (!clipSource(track, clip, audio, error)) return false;
    const auto& src = project.tracks[static_cast<size_t>(track)];
    auto c = src.clips[static_cast<size_t>(clip)];
    const auto tr = ohm::trackPitch(*audio.audio);
    const auto steps = ohm::scaleStepsCents(ohm::projectTuning(project), project.key);
    const auto harm = ohm::shiftPitch(*audio.audio, tr, ohm::harmonyRatios(tr, steps, scaleSteps));
    const std::string name = freshPoolName(pool, audio.name, "harmony");
    useAudio(c, name, audio.offset);
    pool[name] = std::make_shared<ohm::AudioData>(harm);
    const std::string trackName = src.name + (scaleSteps > 0 ? " Harmony +" : " Harmony ") + std::to_string(scaleSteps);
    const double pan = std::clamp(src.pan + (scaleSteps > 0 ? 0.35 : -0.35), -1.0, 1.0);
    edit([&](ohm::Project& p) {
        ohm::Track t = p.tracks[static_cast<size_t>(track)];
        t.id = p.newTrackId();
        t.name = trackName;
        t.clips = {c};
        t.volume *= 0.7;
        t.pan = pan;
        t.armed = false;
        t.mute = t.solo = false;
        t.color = ohm::trackColours()[(p.tracks.size()) % ohm::trackColours().size()];
        p.tracks.insert(p.tracks.begin() + track + 1, std::move(t));
    });
    select(track + 1);
    return true;
}

bool Session::doubleVocal(int track, int clip, juce::String& error)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) { error = "This song already has the most tracks OHMPACKS can play."; return false; }
    ClipSource audio;
    if (!clipSource(track, clip, audio, error)) return false;
    const auto& src = project.tracks[static_cast<size_t>(track)];
    auto c = src.clips[static_cast<size_t>(clip)];
    const auto tr = ohm::trackPitch(*audio.audio);
    auto dbl = ohm::shiftPitch(*audio.audio, tr, ohm::doubleRatios(tr, static_cast<unsigned>(project.tracks.size())));
    // A second take is never exactly in time: about 20 ms late.
    const size_t lag = static_cast<size_t>(0.02 * dbl.sampleRate);
    dbl.left.insert(dbl.left.begin(), lag, 0.0f);
    dbl.left.resize(dbl.left.size() - lag);
    if (!dbl.right.empty()) { dbl.right.insert(dbl.right.begin(), lag, 0.0f); dbl.right.resize(dbl.right.size() - lag); }
    const std::string name = freshPoolName(pool, audio.name, "double");
    pool[name] = std::make_shared<ohm::AudioData>(std::move(dbl));
    useAudio(c, name, audio.offset);
    const std::string trackName = src.name + " Double";
    const double pan = src.pan > 0 ? -0.6 : 0.6;
    edit([&](ohm::Project& p) {
        ohm::Track t = p.tracks[static_cast<size_t>(track)];
        t.id = p.newTrackId();
        t.name = trackName;
        t.clips = {c};
        t.volume *= 0.75;
        t.pan = pan;
        t.armed = false;
        t.mute = t.solo = false;
        t.color = ohm::trackColours()[(p.tracks.size()) % ohm::trackColours().size()];
        p.tracks.insert(p.tracks.begin() + track + 1, std::move(t));
    });
    select(track + 1);
    return true;
}

ohm::Language Session::lyricsLanguage(int track) const
{
    ohm::Language l = ohm::Language::Indonesian;
    if (track >= 0 && track < static_cast<int>(project.tracks.size()))
        ohm::languageFromCode(project.tracks[static_cast<size_t>(track)].extra["lyricsLanguage"].string(), l);
    return l;
}

bool Session::addSpeech(const std::string& text, const ohm::SpeechSettings& settings, juce::String& error)
{
    auto st = settings;
    st.sampleRate = 48000.0;
    ohm::Json sp = ohm::Json::object();
    sp.set("language", ohm::languageCode(st.language));
    sp.set("voice", ohm::speechVoiceName(st.voice));
    sp.set("rate", st.rate);
    sp.set("pitch", st.pitch);
    sp.set("expression", st.expression);
    return addSpeechAudio(text, std::make_shared<ohm::AudioData>(ohm::speak(text, st)), ohm::speechVoiceName(st.voice), std::move(sp), error);
}

bool Session::addSpeechAudio(const std::string& text, std::shared_ptr<const ohm::AudioData> audio, const std::string& voiceName,
                             ohm::Json details, juce::String& error)
{
    if (project.tracks.size() >= static_cast<size_t>(ohm::Engine::kMaxTracks)) { error = "This song already has the most tracks OHMPACKS can play."; return false; }
    if (!audio || audio->frames() == 0) { error = "There are no words to speak."; return false; }
    const std::string key = uniqueAudioName("speech");
    pool[key] = audio;
    const double at = engine.position();
    details.set("text", text);
    edit([&](ohm::Project& p) {
        ohm::Track t;
        t.kind = ohm::Track::Kind::Audio;
        t.id = p.newTrackId();
        t.name = "Speech (" + voiceName + ")";
        t.instrument = "audio";
        t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
        t.extra.set("speech", details);
        ohm::AudioClip c;
        c.file = key;
        c.start = at;
        c.length = audio->seconds() * p.bpm / 60.0;
        t.clips.push_back(c);
        p.tracks.push_back(std::move(t));
        p.bars = std::max(p.bars, static_cast<int>(std::ceil((c.start + c.length) / 4.0)));
    });
    select(static_cast<int>(project.tracks.size()) - 1);
    return true;
}

void Session::setLyrics(int track, const std::string& text, ohm::Language language)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    const auto syllables = ohm::syllabify(text, language);
    edit([&](ohm::Project& p) {
        p.tracks[static_cast<size_t>(track)].extra.set("lyricsLanguage", ohm::languageCode(language));
        auto& notes = p.tracks[static_cast<size_t>(track)].notes;
        std::vector<size_t> order(notes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return notes[a].start < notes[b].start; });
        for (size_t k = 0; k < order.size(); ++k) notes[order[k]].lyric = k < syllables.size() ? syllables[k] : std::string();
    });
}

void Session::compose(const ohm::ComposeRequest& request)
{
    edit([&](ohm::Project& p) { ohm::applyComposition(p, request); });
    selected = project.tracks.empty() ? -1 : 0;
    engine.setPosition(0.0);
}

bool Session::regenerateSection(int section)
{
    ohm::Project copy = project;
    if (!ohm::regenerateSection(copy, section)) return false;
    edit([&](ohm::Project& p) { p = std::move(copy); });
    return true;
}

bool Session::regeneratePart(int track)
{
    ohm::Project copy = project;
    if (!ohm::regeneratePart(copy, track)) return false;
    edit([&](ohm::Project& p) { p = std::move(copy); });
    return true;
}

void Session::setLocked(int track, bool locked)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return;
    edit([&](ohm::Project& p) { p.tracks[static_cast<size_t>(track)].locked = locked; });
}

void Session::generateEnsemble(int source, ohm::EnsembleStyle style)
{
    if (source < 0 || source >= static_cast<int>(project.tracks.size())) return;
    const auto& src = project.tracks[static_cast<size_t>(source)];
    if (src.kind != ohm::Track::Kind::Instrument || src.notes.empty()) return;
    auto parts = ohm::generateEnsemble(src.notes, style, tuning().notesPerOctave());
    if (parts.empty()) return;
    const size_t room = static_cast<size_t>(ohm::Engine::kMaxTracks) - std::min(project.tracks.size(), static_cast<size_t>(ohm::Engine::kMaxTracks));
    if (parts.size() > room) parts.resize(room);
    if (parts.empty()) return;
    // Parts are written relative to the melody's octave: keep the source track's octave
    // shift so the result lines up when the balungan was moved up or down.
    const int octave = src.octave;
    edit([&](ohm::Project& p) {
        int at = source + 1;
        for (auto& part : parts) {
            ohm::Track t;
            t.id = p.newTrackId();
            t.name = part.name;
            t.instrument = part.instrument;
            t.pan = part.pan;
            t.octave = octave;
            t.notes = std::move(part.notes);
            t.color = ohm::trackColours()[p.tracks.size() % ohm::trackColours().size()];
            double end = 0;
            for (const auto& n : t.notes) end = std::max(end, n.end());
            p.bars = std::max(p.bars, static_cast<int>(std::ceil(end / 4.0)));
            p.tracks.insert(p.tracks.begin() + at++, std::move(t));
        }
    });
    select(source + 1);
}

bool Session::cleanUp(int track, int clip, CleanUp what, juce::String& error, juce::String& summary)
{
    ClipSource src;
    if (!clipSource(track, clip, src, error)) return false;
    auto out = std::make_shared<ohm::AudioData>(*src.audio);
    auto plural = [](int n, const char* one, const char* many) { return juce::String(n) + " " + (n == 1 ? one : many); };
    const char* tag = "clean";
    switch (what) {
    case CleanUp::All: {
        const auto r = ohm::cleanUpVocal(*out);
        summary = "Removed " + plural(r.clicks, "mouth click", "mouth clicks") + " and " + plural(r.plosives, "plosive", "plosives")
                + ", lowered " + plural(r.breaths, "breath", "breaths")
                + (r.noiseDb > -110 ? ", reduced noise at " + juce::String(r.noiseDb, 0) + " dB, and softened the S sounds."
                                    : ", and softened the S sounds. No steady noise was found.");
        break;
    }
    case CleanUp::NoiseReduction: {
        const double db = ohm::reduceNoise(*out, 1.0);
        summary = db > -110 ? "Reduced the noise (it was at " + juce::String(db, 0) + " dB)." : "No steady noise was found.";
        tag = "denoise";
        break;
    }
    case CleanUp::DeEsser:
        ohm::deEss(*out, 8.0);
        summary = "Softened the S sounds.";
        tag = "deess";
        break;
    case CleanUp::BreathReduction: {
        const int n = ohm::reduceBreaths(*out, 12.0);
        summary = n ? "Lowered " + plural(n, "breath", "breaths") + " by 12 dB." : "No breaths were found.";
        tag = "breath";
        break;
    }
    case CleanUp::PlosiveRemoval: {
        const int n = ohm::removePlosives(*out);
        summary = n ? "Removed " + plural(n, "plosive", "plosives") + "." : "No plosives were found.";
        tag = "plosive";
        break;
    }
    case CleanUp::MouthClickRemoval: {
        const int n = ohm::removeMouthClicks(*out);
        summary = n ? "Removed " + plural(n, "mouth click", "mouth clicks") + "." : "No mouth clicks were found.";
        tag = "declick";
        break;
    }
    }
    const std::string name = freshPoolName(pool, src.name, tag);
    pool[name] = out;
    edit([&](ohm::Project& p) { useAudio(p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)], name, src.offset); });
    return true;
}

bool Session::beginPitchEdit(int track, int clip, PitchEdit& out, juce::String& error)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    const auto& clips = project.tracks[static_cast<size_t>(track)].clips;
    if (clip < 0 || clip >= static_cast<int>(clips.size())) return false;
    const auto& c = clips[static_cast<size_t>(clip)];
    if (!c.unedited.empty() && !c.isComped()) { // edited before: start again from the unedited audio
        const auto it = pool.find(c.unedited);
        if (it != pool.end() && it->second) {
            out.source = c.unedited;
            out.audio = it->second;
            out.offset = c.offset;
        }
    }
    if (!out.audio) {
        ClipSource src;
        if (!clipSource(track, clip, src, error)) return false;
        out.source = src.name;
        out.audio = src.audio;
        out.offset = src.offset;
    }
    out.seconds = c.length * 60.0 / project.bpm;
    out.pitch = ohm::trackPitch(*out.audio);
    out.notes = ohm::detectNotes(out.pitch);
    out.edits = ohm::matchNoteEdits(out.pitch, out.notes, c.unedited.empty() ? std::vector<ohm::NoteEdit>{} : c.noteEdits);
    out.voice = c.unedited.empty() ? ohm::VoiceCharacter {} : c.voice;
    if (out.notes.empty()) { error = "No sung notes were found in this clip."; return false; }
    return true;
}

ohm::AudioData Session::renderPitchEdit(const PitchEdit& pe)
{
    if (!pe.audio) return {};
    const auto curves = ohm::noteEditCurves(pe.pitch, pe.notes, pe.edits);
    auto ratios = curves.ratios;
    const float voiceRatio = static_cast<float>(std::exp2(pe.voice.pitchCents / 1200.0));
    for (auto& r : ratios) r *= voiceRatio;
    // Levels first, on the recording's own timeline; then pitch, formants and timing in one pass.
    ohm::AudioData leveled = *pe.audio;
    ohm::applyFrameGains(leveled, pe.pitch, curves.gains);
    const auto warp = ohm::timeWarpFromEdits(pe.pitch, pe.notes, pe.edits, static_cast<double>(pe.audio->frames()) / pe.audio->sampleRate);
    return ohm::transformVoice(leveled, pe.pitch, ratios, pe.voice.formantSemitones, warp);
}

bool Session::applyPitchEdit(int track, int clip, const PitchEdit& pe, juce::String& error)
{
    if (track < 0 || track >= static_cast<int>(project.tracks.size()) || !pe.audio) return false;
    if (clip < 0 || clip >= static_cast<int>(project.tracks[static_cast<size_t>(track)].clips.size())) return false;
    std::vector<ohm::NoteEdit> kept;
    for (const auto& e : pe.edits) if (!e.isNeutral()) kept.push_back(e);
    std::string name = pe.source;
    const bool changed = !kept.empty() || !pe.voice.isNeutral();
    if (changed) {
        auto out = std::make_shared<ohm::AudioData>(renderPitchEdit(pe));
        if (out->frames() == 0) { error = "The pitch editor could not render this clip."; return false; }
        name = freshPoolName(pool, pe.source, "notes");
        pool[name] = out;
    }
    edit([&](ohm::Project& p) {
        auto& c = p.tracks[static_cast<size_t>(track)].clips[static_cast<size_t>(clip)];
        useAudio(c, name, pe.offset);
        if (changed) { c.unedited = pe.source; c.noteEdits = kept; c.voice = pe.voice; }
    });
    return true;
}

std::vector<int> Session::guideTracks(int track, int clip) const
{
    std::vector<int> out;
    if (track < 0 || track >= static_cast<int>(project.tracks.size())) return out;
    const auto& clips = project.tracks[static_cast<size_t>(track)].clips;
    if (clip < 0 || clip >= static_cast<int>(clips.size())) return out;
    const auto& c = clips[static_cast<size_t>(clip)];
    for (size_t t = 0; t < project.tracks.size(); ++t) {
        if (static_cast<int>(t) == track || project.tracks[t].kind != ohm::Track::Kind::Audio) continue;
        for (const auto& g : project.tracks[t].clips)
            if (g.start < c.start + c.length && g.start + g.length > c.start) { out.push_back(static_cast<int>(t)); break; }
    }
    return out;
}

bool Session::guideAudio(int track, int clip, int guideTrack, const PitchEdit& pe, ohm::AudioData& out, juce::String& error)
{
    if (!pe.audio || track < 0 || track >= static_cast<int>(project.tracks.size())) return false;
    if (guideTrack < 0 || guideTrack >= static_cast<int>(project.tracks.size()) || guideTrack == track) return false;
    const auto& clips = project.tracks[static_cast<size_t>(track)].clips;
    if (clip < 0 || clip >= static_cast<int>(clips.size())) return false;
    const double spb = 60.0 / project.bpm;
    const double clipSong = clips[static_cast<size_t>(clip)].start * spb; // song seconds where pe.offset plays
    out = {};
    out.sampleRate = pe.audio->sampleRate;
    out.left.assign(pe.audio->frames(), 0.0f);
    bool any = false;
    const auto& guideClips = project.tracks[static_cast<size_t>(guideTrack)].clips;
    for (size_t g = 0; g < guideClips.size(); ++g) {
        ClipSource src;
        if (!clipSource(guideTrack, static_cast<int>(g), src, error) || !src.audio || src.audio->frames() == 0) continue;
        const auto& gc = guideClips[g];
        const double gStart = gc.start * spb, gEnd = (gc.start + gc.length) * spb;
        const auto& ga = *src.audio;
        const bool stereo = ga.right.size() == ga.left.size();
        for (size_t i = 0; i < out.left.size(); ++i) {
            const double song = clipSong + static_cast<double>(i) / out.sampleRate - pe.offset;
            if (song < gStart || song >= gEnd) continue;
            const double pos = (src.offset + song - gStart) * ga.sampleRate;
            const size_t k = static_cast<size_t>(pos);
            if (pos < 0 || k + 1 >= ga.frames()) continue;
            const float fr = static_cast<float>(pos - static_cast<double>(k));
            float v = ga.left[k] + fr * (ga.left[k + 1] - ga.left[k]);
            if (stereo) v = 0.5f * (v + ga.right[k] + fr * (ga.right[k + 1] - ga.right[k]));
            out.left[i] += v * static_cast<float>(gc.gain);
            any = true;
        }
    }
    if (!any) { error = "That track plays nothing under this clip."; return false; }
    error.clear();
    return true;
}

// ------------------------------------------------------------------ effects, modulators, MIDI learn

std::vector<ohm::FxSlot>* Session::effectsOf(ohm::Project& p, const std::string& target)
{
    if (target == "master") return &p.masterEffects;
    const int t = p.indexOf(target);
    return t >= 0 ? &p.tracks[static_cast<size_t>(t)].effects : nullptr;
}

const std::vector<ohm::FxSlot>* Session::effectsOf(const ohm::Project& p, const std::string& target)
{
    return effectsOf(const_cast<ohm::Project&>(p), target);
}

std::string Session::addModulator(ohm::Modulator::Kind kind)
{
    if (project.modulators.size() >= static_cast<size_t>(ohm::kMaxModulators)) return {};
    ohm::Modulator m;
    m.id = project.newModulatorId();
    m.kind = kind;
    int n = 1;
    for (const auto& o : project.modulators) if (o.kind == kind) ++n;
    m.name = (kind == ohm::Modulator::Kind::Lfo ? "LFO " : "Follower ") + std::to_string(n);
    if (kind == ohm::Modulator::Kind::Lfo) { m.sync = 5; m.rate = 1.0; } // 1/4 note sine
    else if (!project.tracks.empty()) m.source = project.tracks.front().id; // usually the drums or the lead
    edit([&](ohm::Project& p) { p.modulators.push_back(m); });
    return m.id;
}

void Session::removeModulator(const std::string& id)
{
    edit([&](ohm::Project& p) {
        p.modulators.erase(std::remove_if(p.modulators.begin(), p.modulators.end(), [&](const ohm::Modulator& m) { return m.id == id; }),
                           p.modulators.end());
        auto strip = [&](std::vector<ohm::FxSlot>& chain) {
            for (auto& s : chain)
                s.mods.erase(std::remove_if(s.mods.begin(), s.mods.end(), [&](const ohm::FxMod& m) { return m.source == id; }), s.mods.end());
        };
        strip(p.masterEffects);
        for (auto& t : p.tracks) strip(t.effects);
    });
}

int Session::midiCcFor(const KnobRef& knob) const
{
    for (const auto& m : project.midiMap)
        if (m.track == knob.target && m.slot == knob.slot && m.param == knob.param) return m.cc;
    return -1;
}

void Session::forgetMidi(const KnobRef& knob)
{
    edit([&](ohm::Project& p) {
        p.midiMap.erase(std::remove_if(p.midiMap.begin(), p.midiMap.end(), [&](const ohm::MidiMapping& m) {
                            return m.track == knob.target && m.slot == knob.slot && m.param == knob.param;
                        }),
                        p.midiMap.end());
    });
}

void Session::midiController(int channel, int cc, int value)
{
    if (learningActive) {
        learningActive = false;
        const KnobRef k = learning;
        edit([&](ohm::Project& p) {
            p.midiMap.erase(std::remove_if(p.midiMap.begin(), p.midiMap.end(), [&](const ohm::MidiMapping& m) {
                                return (m.track == k.target && m.slot == k.slot && m.param == k.param) || (m.cc == cc && (m.channel == 0 || m.channel == channel));
                            }),
                            p.midiMap.end());
            p.midiMap.push_back({cc, channel, k.target, k.slot, k.param});
        });
        return;
    }
    bool any = false;
    for (const auto& m : project.midiMap) any = any || (m.cc == cc && (m.channel == 0 || m.channel == channel));
    if (!any) return;
    const double x = std::clamp(value / 127.0, 0.0, 1.0);
    edit([&](ohm::Project& p) {
        for (const auto& m : p.midiMap) {
            if (m.cc != cc || (m.channel != 0 && m.channel != channel)) continue;
            auto* chain = effectsOf(p, m.track);
            if (!chain || m.slot < 0 || m.slot >= static_cast<int>(chain->size())) continue;
            auto& slot = (*chain)[static_cast<size_t>(m.slot)];
            const ohm::FxInfo* info = ohm::findFx(slot.type);
            const int pi = info ? info->paramIndex(m.param) : -1;
            if (pi < 0) continue;
            const auto& pinfo = info->params[static_cast<size_t>(pi)];
            double v = pinfo.isLog() ? pinfo.min * std::pow(static_cast<double>(pinfo.max) / pinfo.min, x) : pinfo.min + (pinfo.max - pinfo.min) * x;
            if (pinfo.isChoice()) v = std::round(v);
            bool found = false;
            for (auto& [k, val] : slot.params) if (k == m.param) { val = v; found = true; }
            if (!found) slot.params.emplace_back(m.param, v);
        }
    }, false); // like moving the knob by hand: no undo step per message
}
