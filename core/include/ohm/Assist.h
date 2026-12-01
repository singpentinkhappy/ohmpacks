#pragma once
// Assistant (rule-based, offline): fixes and suggestions that keep the song
// editable. Everything here changes ordinary notes, track settings and effect
// slots, so the result can be undone, edited or removed like any other change.
//
//   Autocorrection: smart quantize that keeps the human feel, humanize, notes
//   that clash with the chords (and their fix), chord detection and
//   reharmonization ideas.
//   Mix assistant: gain staging by role (measured), low cuts, compression and
//   masking between parts.
//   Master assistant: a mastering chain that reaches a loudness target
//   (Spotify, Apple Music, YouTube, TikTok, CD, Club) with a true-peak ceiling.
//   Commands: plain-language edits in English or Indonesian, such as
//   "make the chorus louder", "add a gong on every 4th bar",
//   "ganti tangga nada ke pelog".

#include "ohm/Engine.h"
#include "ohm/Project.h"

#include <string>
#include <vector>

namespace ohm {

// ------------------------------------------------------------------ autocorrection

struct QuantizeOptions {
    double grid = 0.25;     // beats
    double strength = 0.7;  // 0..1: how far each note moves towards the grid
    double keep = 0.15;     // notes already this close (fraction of the grid) stay where they are
    double swing = 0.0;     // 0..1: moves the off-beat grid lines later
    bool lengths = false;   // also snap note ends
};
// Notes that start together (a chord or a flam inside 30 ms at 120 BPM) move together,
// so the spread inside a chord and the velocities are kept.
std::vector<Note> smartQuantize(const std::vector<Note>& notes, const QuantizeOptions& options);

// Small timing and velocity changes, with stronger downbeats. amount 0..1. Never
// moves a note before beat 0 and keeps the order of the notes.
std::vector<Note> humanize(const std::vector<Note>& notes, double amount, unsigned seed = 1);

// The chord in each bar: its root as a scale step, from the section's chords, or
// detected from the notes when the song has no sections.
struct ChordGuess {
    double start = 0, length = 4;
    int root = 0;           // scale step (0 .. notesPerOctave-1)
    std::string name;       // "Am", "F", "G7" (a step name for scales that are not 7 notes)
    double confidence = 0;  // 0..1
};
std::vector<ChordGuess> detectChords(const Project& project);
std::string chordName(const Project& project, int root);
// The chord tones of a root (triad by thirds for 7-note scales, else root + 2 + 3).
std::vector<int> chordTonesOf(int notesPerOctave, int root);

struct NoteIssue {
    int note = 0;           // index in the track's notes
    double at = 0;          // beat
    int degree = 0, suggestion = 0;
    std::string reason;     // "F clashes with C (bar 5)"
};
// Notes on strong beats or held for a beat or more that sit a semitone (or less)
// from a chord tone. Drum tracks have none.
std::vector<NoteIssue> findWrongNotes(const Project& project, int track);
int fixWrongNotes(Project& project, int track); // returns the number fixed

struct Reharm {
    int section = 0, bar = 0; // bar inside the section
    int from = 0, to = 0;     // roots (scale steps)
    std::string text;         // "Bar 3: Am instead of C (relative minor)"
};
// Substitutions for the chords of one section (7-note scales only).
std::vector<Reharm> reharmonize(const Project& project, int section);
// Changes the chord and moves the accompaniment's notes in that bar along with it.
void applyReharm(Project& project, const Reharm& r);

// ------------------------------------------------------------------ mix

// A part's job in the mix: drums, perc, bass, lead, vocal, keys, guitar, pad,
// pluck, balungan, drone, fx (or "audio" for an unnamed recording).
std::string mixRole(const Project& project, const Track& track);

struct MixAdvice {
    std::string track;      // track id
    std::string kind;       // "gain", "lowcut", "compress", "masking", "pan"
    std::string text;       // what and why, for the list
    double value = 0;       // the volume, cut frequency, pan or EQ frequency to apply
    std::vector<std::pair<std::string, double>> params; // effect settings (compress, masking)
};
struct MixReport {
    std::vector<MixAdvice> advice;
    std::vector<std::pair<std::string, double>> loudness; // track id -> LUFS of the solo part
};
// Renders each part on its own (up to `seconds` from the loudest section) and
// compares it with the level its role should sit at.
MixReport mixSuggestions(const Project& project, const AudioPool& pool = {}, const CustomInstruments* custom = nullptr,
                         double seconds = 12.0);
int applyMixAdvice(Project& project, const std::vector<MixAdvice>& advice); // returns how many applied

// ------------------------------------------------------------------ master

struct MasterTarget {
    std::string id, name;
    double lufs = -14, truePeak = -1;
};
// spotify, apple, youtube, tiktok, cd, club.
const std::vector<MasterTarget>& masterTargets();
const MasterTarget* findMasterTarget(std::string_view id) noexcept;

struct MasterResult {
    bool ok = false;
    double lufsBefore = -200, lufsAfter = -200, truePeakAfter = -200, gainDb = 0;
    std::vector<FxSlot> chain;
    std::string summary;
};
// Measures the song without its master chain, builds Tilt EQ (from the tonal
// balance), Multiband Compressor and Limiter, and searches the limiter gain until
// the integrated loudness is within 0.5 LU of the target. With `apply`, the chain
// replaces project.masterEffects and the master fader goes to 0 dB (it comes after
// the chain, so the measured loudness is what the song plays at).
MasterResult masterFor(Project& project, const std::string& targetId, const AudioPool& pool = {},
                       const CustomInstruments* custom = nullptr, bool apply = true);
// 4x oversampled peak (dBTP) of a stereo buffer.
double truePeakDb(const std::vector<float>& left, const std::vector<float>& right);

// ------------------------------------------------------------------ commands

struct CommandResult {
    bool ok = false;
    std::string message; // what was done, or why it was not understood
};
// Runs one or more commands (split by ";", "then", "lalu", "kemudian").
CommandResult runCommand(Project& project, const std::string& text, const AudioPool& pool = {},
                         const CustomInstruments* custom = nullptr);
const std::vector<std::string>& commandExamples();

// Moves a song to another scale, keeping each note at the nearest pitch when the
// number of notes per octave changes. False when the tuning does not exist.
bool changeScale(Project& project, const std::string& tuningId);

} // namespace ohm
