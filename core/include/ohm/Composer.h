#pragma once
// AI Composer (rule-based, offline): writes a whole, editable arrangement from a
// prompt such as "dangdut koplo 140 bpm sedih, suling lead". Every instrument
// is its own track of ordinary notes, and the song gets sections (Intro, Verse,
// Chorus...). Session players (Drummer, Bassist, Keys, Guitar, Kendang,
// Gamelan ensemble, Tabla, Darbuka...) follow the chords and the genre's rules:
// gamelan pieces get a balungan with its elaborations and colotomy, Balinese
// pieces kotekan, Indian pieces a drone and teental, Arabic pieces maqsum.
//
// Hybrid: tracks the user locked are kept, and the composer only writes the
// other parts (in the song's tempo, key and scale). Regenerate a single section
// or a single part for a new variation.

#include "ohm/Project.h"

#include <string>
#include <vector>

namespace ohm {

struct ComposerGenre {
    std::string id, name, description;
    double bpm = 110;
    std::string scale, sadScale; // tuning ids; sadScale for sad or dark moods
    int bars = 32;               // default length
};
const std::vector<ComposerGenre>& composerGenres();
const ComposerGenre* findComposerGenre(std::string_view id) noexcept;

const std::vector<std::string>& composerMoods(); // Happy, Sad, Calm, Energetic, Dark, Romantic

struct ComposeRequest {
    std::string prompt;          // what the user typed (kept with the song)
    std::string genre = "pop";
    std::string mood = "Happy";
    double bpm = 0;              // 0 = the genre's tempo
    int key = -1;                // -1 = the genre's key (C)
    std::string scale;           // empty = from genre and mood
    int bars = 0;                // 0 = the genre's length
    double energy = 0.6;         // 0..1: how busy and loud
    double complexity = 0.5;     // 0..1: fills, syncopation, passing notes
    double swing = 0.0;          // 0..1: delays the off-beat eighths / sixteenths
    std::vector<std::string> lead; // instrument ids asked for in the prompt (the first leads)
    unsigned seed = 1;
};

// Reads genre, mood, tempo, key, scale, length and instruments from free text
// (English and Indonesian words: "sedih", "santai", "semangat"...). Unknown
// words are ignored; what the text does not say keeps `base`'s value.
ComposeRequest parsePrompt(const std::string& text, const ComposeRequest& base = {});
// "Dangdut Koplo, 140 BPM, A minor, Sad, 32 bars, lead: suling".
std::string describeRequest(const ComposeRequest& r);

// A part's role, so that a regenerated or hybrid song knows which part is which.
// Stored in Track::extra["ai"] = {"role": "...", "var": n}.
std::string trackRole(const Track& t); // empty for tracks the composer did not write

struct Arrangement {
    double bpm = 120;
    int key = 0;
    std::string scale = "major";
    int bars = 32;
    std::vector<Section> sections;
    std::vector<Track> tracks;  // new tracks, ids empty (the project assigns them)
};

// The whole song. skipRoles: parts that already exist (locked) and are not written.
Arrangement composeSong(const ComposeRequest& request, const std::vector<std::string>& skipRoles = {});

// Writes the arrangement into the project: tempo, key, scale, length and sections;
// unlocked instrument tracks are replaced, locked tracks and audio tracks stay. The request is saved in project.extra["ai"].
// With locked tracks the song keeps its tempo, key and scale so they still fit.
void applyComposition(Project& project, const ComposeRequest& request);

// New notes for one section (index into project.sections) on every unlocked
// composer track, with a fresh variation. False if there is no saved request.
bool regenerateSection(Project& project, int section);
// A new variation of one composer track (all sections). False if it is not one.
bool regeneratePart(Project& project, int trackIndex);

// The saved request of a composed song (project.extra["ai"]); false if none.
bool savedRequest(const Project& project, ComposeRequest& out);

} // namespace ohm
