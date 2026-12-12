#pragma once
// Touch instruments and Live Loops (JUCE-free, used by the touch layouts).
//
// Touch instruments: what a track shows when played with fingers:
//   Keys     scale-locked keys (only the song's scale steps, so nothing is wrong)
//   Bars     gamelan, bells, metallophones: one bar per scale step; a bar rings
//            until a second finger damps it, like a player's hand
//   Pads     drums and hand drums (kendang, tabla, darbuka): one pad per sound
//   Strings  guitars and plucked strings: strum a chord from the chord strip
// The chord strip lists the song's chords (diatonic for 7-note scales, else the
// steps of the laras), with the notes to play for each one.
//
// Live Loops: the song's sections become scenes. Launching a scene loops that
// section; each track can be switched off per scene (stored in the song as
// extra["liveloops"], so a phone sketch opens the same on the desktop).

#include "ohm/Project.h"

#include <string>
#include <vector>

namespace ohm {

enum class TouchKind { Keys, Bars, Pads, Strings };

struct TouchPad {
    std::string label; // "C4", "5", "Kick", "Dung"
    int degree = 0;    // scale step (or drum row)
    bool tonic = false;
};

struct TouchLayout {
    TouchKind kind = TouchKind::Keys;
    std::vector<TouchPad> pads; // low to high (drum rows in kit order)
    bool ringsUntilDamped = false;
    bool rattles = false; // angklung: a held bar rattles (tremolo), shaking the device plays it
};

// Shaking the phone plays the held angklung bars. Feed it accelerometer
// readings (in g, any orientation, ~60 per second); a reading that completes a
// shake stroke returns its strength (0.15..1), others return 0.
class ShakeDetector {
public:
    float feed(double seconds, float x, float y, float z) noexcept;
    // True while strokes keep coming (the hand is shaking).
    bool shaking(double seconds) const noexcept { return seconds - lastStroke_ < 0.35; }
    void reset() noexcept { *this = {}; }
private:
    double gx_ = 0, gy_ = 0, gz_ = 0, lastTime_ = -1, lastStroke_ = -10;
    bool armed_ = true;
    bool primed_ = false;
};
// The time between rattles of a held angklung bar (a player's tremolo).
constexpr double kAngklungRattleSeconds = 0.085;

TouchLayout touchLayoutFor(const Project& project, const Track& track, int octaves = 2);
const char* touchKindName(TouchKind kind) noexcept; // "Keys", "Bars", "Pads", "Strings"

struct TouchChord {
    std::string name;          // "Am", or a step name for laras
    int root = 0;              // scale step
    std::vector<int> degrees;  // a voicing near the middle of the instrument
};
std::vector<TouchChord> chordStrip(const Project& project);

// A strum: the chord's notes spread in time (down = low to high). Seconds from the touch.
struct StrumNote { int degree; double delay; float velocity; };
std::vector<StrumNote> strum(const TouchChord& chord, bool down, double speed = 0.5, float velocity = 0.8f);

// ---- Live Loops
int sceneCount(const Project& project); // = sections
bool sceneTrackOn(const Project& project, int scene, const std::string& trackId);
void setSceneTrackOn(Project& project, int scene, const std::string& trackId, bool on);
// Loops the scene's section and mutes the tracks switched off in it. False if no such scene.
bool launchScene(Project& project, int scene);
// The scene playing at a beat (from the loop region), -1 when none.
int playingScene(const Project& project);

} // namespace ohm
