#pragma once
// OHMPACKS project model (.ohm format v1, see docs/ohm-format.md).
// The same model is used by the web prototype, so projects move between them.

#include <string>
#include <vector>

namespace ohm {

struct Note {
    double start = 0.0;    // beats
    double length = 0.25;  // beats
    int degree = 0;        // scale step (or drum row for drum instruments)
    double velocity = 0.8; // 0..1
    std::string lyric;     // optional syllable for vocal tracks
};

struct Track {
    std::string id, name, instrument;
    std::vector<Note> notes;
    double volume = 0.8, pan = 0.0, reverbSend = 0.2;
    int octave = 0;
    bool mute = false, solo = false, locked = false, ampRig = false;
    std::string color = "#4fa3ff";
};

struct Project {
    static constexpr int kFormatVersion = 1;
    double bpm = 120.0;
    int key = 0;                // 0 = C
    std::string scale = "major";// Tuning id
    int bars = 8;               // 4/4
    double masterVolume = 0.8;
    std::vector<Track> tracks;

    double lengthInBeats() const noexcept { return bars * 4.0; }
    std::string toJson() const;  // writes the .ohm JSON manifest
};

std::string escapeJson(const std::string& s);

} // namespace ohm
