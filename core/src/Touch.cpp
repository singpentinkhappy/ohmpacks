#include "ohm/Touch.h"

#include "ohm/Assist.h"
#include "ohm/Editing.h"
#include "ohm/Instruments.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <cmath>

namespace ohm {
namespace {

int wrap(int d, int n) noexcept { return n <= 0 ? 0 : ((d % n) + n) % n; }

bool ringsFreely(const Instrument& inst) noexcept
{
    return inst.engine == SoundEngine::Bar || inst.engine == SoundEngine::Metal || inst.engine == SoundEngine::Gong ||
           inst.engine == SoundEngine::Angklung;
}

} // namespace

const char* touchKindName(TouchKind kind) noexcept
{
    switch (kind) {
    case TouchKind::Keys: return "Keys";
    case TouchKind::Bars: return "Bars";
    case TouchKind::Pads: return "Pads";
    case TouchKind::Strings: return "Strings";
    }
    return "Keys";
}

TouchLayout touchLayoutFor(const Project& project, const Track& track, int octaves)
{
    TouchLayout out;
    const Instrument& inst = instrumentOrDefault(track.instrument);
    if (inst.isDrum()) {
        out.kind = TouchKind::Pads;
        for (size_t i = 0; i < inst.rows.size(); ++i) {
            TouchPad p;
            p.label = inst.rows[i].name;
            p.degree = static_cast<int>(i);
            out.pads.push_back(p);
        }
        return out;
    }
    const Tuning& t = projectTuning(project);
    const int n = std::max(1, t.notesPerOctave());
    if (ringsFreely(inst)) {
        out.kind = TouchKind::Bars;
        out.ringsUntilDamped = inst.engine != SoundEngine::Angklung;
        out.rattles = inst.engine == SoundEngine::Angklung;
        octaves = 1; // one instrument's range: a saron or bonang has about an octave
    } else if (inst.engine == SoundEngine::Pluck) {
        out.kind = TouchKind::Strings;
    }
    const int count = n * std::max(1, octaves) + 1;
    for (int d = 0; d < count; ++d) {
        TouchPad p;
        p.degree = d;
        p.label = stepName(t, project.key, d);
        p.tonic = wrap(d, n) == 0;
        out.pads.push_back(p);
    }
    return out;
}

std::vector<TouchChord> chordStrip(const Project& project)
{
    std::vector<TouchChord> out;
    const Tuning& t = projectTuning(project);
    const int n = t.notesPerOctave();
    if (n <= 0) return out;
    // Diatonic chords in the order players reach for them: I IV V vi ii iii (7 notes),
    // or each step of the laras.
    std::vector<int> roots;
    if (n == 7 && t.degreeNames.empty()) roots = {0, 3, 4, 5, 1, 2};
    else for (int d = 0; d < n; ++d) roots.push_back(d);
    for (int r : roots) {
        TouchChord c;
        c.root = r;
        c.name = chordName(project, r);
        for (int d : chordTonesOf(n, r)) {
            int deg = d;
            if (deg < r) deg += n; // stacked upwards from the root
            c.degrees.push_back(deg);
        }
        std::sort(c.degrees.begin(), c.degrees.end());
        c.degrees.insert(c.degrees.begin(), r - n); // the root an octave down, for strums and bass
        c.degrees.push_back(r + n);
        out.push_back(c);
    }
    return out;
}

std::vector<StrumNote> strum(const TouchChord& chord, bool down, double speed, float velocity)
{
    std::vector<StrumNote> out;
    const double gap = 0.008 + (1.0 - std::clamp(speed, 0.0, 1.0)) * 0.035; // 8..43 ms between strings
    std::vector<int> d = chord.degrees;
    if (!down) std::reverse(d.begin(), d.end());
    for (size_t i = 0; i < d.size(); ++i) {
        // An up-strum is lighter and the last strings ring softer.
        const float v = std::clamp(velocity * (down ? 1.0f : 0.85f) * (1.0f - 0.04f * static_cast<float>(i)), 0.05f, 1.0f);
        out.push_back({d[i], gap * static_cast<double>(i), v});
    }
    return out;
}

// ------------------------------------------------------------------ Live Loops

int sceneCount(const Project& project) { return static_cast<int>(project.sections.size()); }

bool sceneTrackOn(const Project& project, int scene, const std::string& trackId)
{
    const Json& off = project.extra["liveloops"]["off"][std::to_string(scene)];
    for (const auto& id : off.items())
        if (id.string() == trackId) return false;
    return true;
}

void setSceneTrackOn(Project& project, int scene, const std::string& trackId, bool on)
{
    Json loops = project.extra["liveloops"];
    if (!loops.isObject()) loops = Json::object();
    Json off = loops["off"];
    if (!off.isObject()) off = Json::object();
    const std::string key = std::to_string(scene);
    Json list = Json::array();
    for (const auto& id : off[key].items())
        if (id.string() != trackId) list.push(id);
    if (!on) list.push(Json(trackId));
    off.set(key, list);
    loops.set("off", off);
    project.extra.set("liveloops", loops);
}

bool launchScene(Project& project, int scene)
{
    if (scene < 0 || scene >= sceneCount(project)) return false;
    const Section& s = project.sections[static_cast<size_t>(scene)];
    project.loop = true;
    project.loopStart = s.start;
    project.loopEnd = s.end();
    for (auto& t : project.tracks) t.mute = !sceneTrackOn(project, scene, t.id);
    Json loops = project.extra["liveloops"];
    if (!loops.isObject()) loops = Json::object();
    loops.set("scene", Json(scene));
    project.extra.set("liveloops", loops);
    return true;
}

int playingScene(const Project& project)
{
    if (!project.loop) return -1;
    for (size_t i = 0; i < project.sections.size(); ++i) {
        const Section& s = project.sections[i];
        if (std::fabs(s.start - project.loopStart) < 1e-6 && std::fabs(s.end() - project.loopEnd) < 1e-6) return static_cast<int>(i);
    }
    return -1;
}

float ShakeDetector::feed(double t, float x, float y, float z) noexcept
{
    // Gravity: the slow part of the signal (about 0.3 s); the hand's motion is what is left.
    if (!primed_) { gx_ = x; gy_ = y; gz_ = z; primed_ = true; lastTime_ = t; return 0.0f; }
    const double dt = std::clamp(t - lastTime_, 0.0, 0.1);
    lastTime_ = t;
    const double a = 1.0 - std::exp(-dt / 0.3);
    gx_ += a * (x - gx_);
    gy_ += a * (y - gy_);
    gz_ += a * (z - gz_);
    const double dx = x - gx_, dy = y - gy_, dz = z - gz_;
    const double motion = std::sqrt(dx * dx + dy * dy + dz * dz);
    // A stroke: the motion crosses 0.6 g; the next needs it to drop under 0.3 g and 60 ms to pass.
    if (armed_ && motion > 0.6 && t - lastStroke_ > 0.06) {
        armed_ = false;
        lastStroke_ = t;
        return static_cast<float>(std::clamp((motion - 0.6) / 0.8 + 0.15, 0.15, 1.0));
    }
    if (!armed_ && motion < 0.3) armed_ = true;
    return 0.0f;
}

} // namespace ohm

