#pragma once
// Region editing in the arrange view: a selection is a time range over one or
// more neighbouring tracks. It can be cut, copied, pasted, deleted, duplicated
// and moved (or copied) to another time and track. Audio clips can be split at
// a beat and trimmed at either edge; bars can be inserted or deleted, which
// moves everything after them (sections and the loop too).
//
// Instrument tracks keep their notes in one list, so a "region" of an
// instrument track is simply its notes inside the range: a note belongs to the
// range it starts in, and is shortened when a cut ends it early.

#include "ohm/Project.h"

#include <functional>
#include <vector>

namespace ohm {

// Shortest clip or note an edit leaves behind (beats).
constexpr double kMinRegionBeats = 1.0 / 64.0;
// Longest song the arrange view edits into (bars).
constexpr int kMaxBars = 512;

// One track's piece of a selection; times are beats from the selection start.
struct Region {
    Track::Kind kind = Track::Kind::Instrument;
    std::vector<Note> notes;
    std::vector<AudioClip> clips;
    std::vector<NoteRegion> regions;
    bool empty() const noexcept { return notes.empty() && clips.empty() && regions.empty(); }
};

// What Copy and Cut keep: one region per selected track, top to bottom.
struct Clipboard {
    double length = 0.0; // beats
    std::vector<Region> tracks;
    bool empty() const noexcept;
};

// A time range over the tracks firstTrack..lastTrack (inclusive).
struct Selection {
    int firstTrack = 0, lastTrack = 0;
    double from = 0.0, to = 0.0; // beats
    double length() const noexcept { return to - from; }
    bool valid(const Project& p) const noexcept;
};

// ---- audio clips ----
// Splits `clip` `at` beats from its start: `clip` keeps the left part and
// `right` receives the rest (file offsets, takes and the comp move along).
// Returns false (and changes nothing) when `at` is too close to an edge.
bool splitClip(AudioClip& clip, double at, double bpm, AudioClip& right);
// Moves the clip's edges to newStart and newEnd (beats on the timeline). The
// start cannot move earlier than the audio allows; when the clip's file is
// `fileSeconds` long the end cannot pass the end of the file (0 = no limit).
void trimClip(AudioClip& clip, double newStart, double newEnd, double bpm, double fileSeconds = 0.0);
// Splits every clip of the track that `beat` crosses. Returns how many were split.
int splitClipsAt(Track& track, double beat, double bpm);

// Crossfades the two clips of `track` that meet nearest `beat` (within a beat):
// each is lengthened into the other as far as its audio allows, for up to
// `beats` of overlap, and the overlap gets an equal-power crossfade (the left
// clip's fade-out, the right clip's fade-in). Clips that cannot be lengthened
// get fades of half the length each at the cut instead. Returns the overlap in
// beats (0 = faded without overlap), or -1 when no two clips meet there.
// `fileSeconds` gives the length of a clip's audio (0 = unknown, no limit).
double crossfadeAt(Track& track, double beat, double beats, double bpm, const std::function<double(const AudioClip&)>& fileSeconds);

// ---- named regions (instrument tracks) ----
// The region under `beat`, or -1.
int regionAt(const Track& track, double beat);
// Names [from, to) of the track: regions it overlaps are cut back to make room.
void nameRegion(Track& track, double from, double to, const std::string& name);
// Removes the regions starting inside [from, to) (the notes stay).
int removeRegions(Track& track, double from, double to);

// ---- one track ----
Region copyRange(const Track& track, double from, double to, double bpm);
// Removes what lies in [from, to): notes starting there, and the parts of clips
// inside it. Notes starting earlier that ring into the range are shortened.
void eraseRange(Track& track, double from, double to, double bpm);
// Replaces [at, at + length) with the region. Notes go only to instrument
// tracks and clips only to audio tracks.
void pasteRegion(Track& track, const Region& region, double length, double at, double bpm);

// ---- the song ----
Clipboard copySelection(const Project& project, const Selection& sel);
void deleteSelection(Project& project, const Selection& sel);
// Pastes from `firstTrack` down (regions past the last track are dropped) and
// lengthens the song when the paste ends after it. Returns the pasted selection.
Selection pasteClipboard(Project& project, const Clipboard& clip, int firstTrack, double at);
// Places a copy right after the selection; returns the new copy's selection.
Selection duplicateSelection(Project& project, const Selection& sel);
// Moves (or copies) the selection by whole tracks and beats; the moved part
// replaces what was at its destination. Returns the selection at its new place.
Selection moveSelection(Project& project, const Selection& sel, int trackDelta, double beatDelta, bool copy);
// Splits the audio clips of the selected tracks at `beat` (all tracks when sel is null).
int splitAt(Project& project, double beat, const Selection* sel = nullptr);
// Inserts empty beats at `at` on every track: what starts after moves later,
// clips crossing `at` are split, sections move or grow, the song gets longer.
void insertTime(Project& project, double at, double beats);
// Removes [from, to) from every track and closes the gap.
void deleteTime(Project& project, double from, double to);
// Makes the song long enough (whole bars) to hold everything on its tracks.
void fitBars(Project& project);

} // namespace ohm
