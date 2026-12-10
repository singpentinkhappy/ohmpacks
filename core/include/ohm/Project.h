#pragma once
// OHMPACKS project model (.ohm format v1, see docs/ohm-format.md).
// The same model is used by the web prototype, so projects move between them.

#include "ohm/Json.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ohm {

struct Note {
    double start = 0.0;    // beats
    double length = 0.25;  // beats
    int degree = 0;        // scale step (or drum row for drum instruments)
    double velocity = 0.8; // 0..1
    std::string lyric;     // optional syllable for vocal tracks

    double end() const noexcept { return start + length; }
};

// A piece of recorded or imported audio placed on an audio track.
// One recorded pass over a clip (take lanes). Its file lines up with the clip:
// `offset` seconds into the file is the clip's start.
struct Take {
    std::string file;
    double offset = 0.0;
};
// The comp: from `at` (beats from the clip start) up to the next segment, take `take` plays.
struct CompSegment {
    double at = 0.0;
    int take = 0;
};
// A note of the pitch editor, saved so the edits can be changed again later.
// `at` is the note's middle in seconds of the unedited audio.
struct NoteEdit {
    double at = 0.0;
    double shiftCents = 0.0; // move the note
    double flatten = 0.0;    // 0..1: remove the slow pitch drift inside the note
    double vibrato = 1.0;    // 0 = none, 1 = as sung, 2 = twice as deep
    double gainDb = 0.0;
    // Timing: the note starts `moveSeconds` later (negative = earlier), and its
    // end moves by `moveSeconds + stretchSeconds` (the note gets longer or shorter).
    double moveSeconds = 0.0;
    double stretchSeconds = 0.0;
    bool isPitchNeutral() const noexcept
    {
        return std::fabs(shiftCents) < 1e-6 && std::fabs(flatten) < 1e-6 && std::fabs(vibrato - 1.0) < 1e-6 && std::fabs(gainDb) < 1e-6;
    }
    bool isTimingNeutral() const noexcept { return std::fabs(moveSeconds) < 1e-6 && std::fabs(stretchSeconds) < 1e-6; }
    bool isNeutral() const noexcept { return isPitchNeutral() && isTimingNeutral(); }
};
// The voice of a whole pitch-edited clip: its formants (the vowel colour that
// says man, woman, child) moved apart from its pitch. Gender presets set both.
struct VoiceCharacter {
    double formantSemitones = 0.0; // -12..12: negative = darker, bigger; positive = brighter, smaller
    double pitchCents = 0.0;       // every note moved together
    bool isNeutral() const noexcept { return std::fabs(formantSemitones) < 1e-6 && std::fabs(pitchCents) < 1e-6; }
};

struct AudioClip {
    std::string file;      // path inside the .ohm container, e.g. "audio/rec-1.wav"
    double start = 0.0;    // beats on the timeline
    double length = 4.0;   // beats
    double offset = 0.0;   // seconds skipped at the start of the file
    double gain = 1.0;
    // Fades at the clip's edges, in beats (0 = none). Equal-power curves;
    // together they never exceed the clip's length.
    double fadeIn = 0.0, fadeOut = 0.0;
    // Take lanes: with two or more takes the comp decides what plays, and
    // file/offset follow the take of the first comp segment.
    std::vector<Take> takes;
    std::vector<CompSegment> comp;
    // Pitch editor: the audio before editing, and the edits (file is the result).
    std::string unedited;
    std::vector<NoteEdit> noteEdits;
    VoiceCharacter voice;
    bool isComped() const noexcept { return takes.size() >= 2 && !comp.empty(); }
    // Keeps the fades inside the clip (fade in wins when they overlap).
    void clampFades() noexcept
    {
        fadeIn = std::clamp(fadeIn, 0.0, length);
        fadeOut = std::clamp(fadeOut, 0.0, length - fadeIn);
    }
    // The fades' gain at `at` beats from the clip start.
    float fadeGain(double at) const noexcept
    {
        double g = 1.0;
        if (fadeIn > 0.0 && at < fadeIn) g *= std::sin(1.5707963267948966 * std::clamp(at / fadeIn, 0.0, 1.0));
        if (fadeOut > 0.0 && at > length - fadeOut) g *= std::cos(1.5707963267948966 * std::clamp((at - (length - fadeOut)) / fadeOut, 0.0, 1.0));
        return static_cast<float>(g);
    }
};

// One insert effect on a track: its catalog id ("overdrive", "amp", "delay"...),
// whether it is switched on, and its parameter values by id.
// A modulator moving an effect knob: `amount` is a fraction of the knob's
// range (-1..1); LFOs swing both ways around the knob, followers only up.
struct FxMod {
    std::string param;  // parameter id
    std::string source; // Modulator::id
    double amount = 0.5;
};

struct FxSlot {
    std::string type;
    bool on = true;
    std::vector<std::pair<std::string, double>> params;
    std::vector<FxMod> mods; // at most 4
    std::string file;        // IR Cabinet / Convolution Reverb: the user's impulse response ("ir/<name>.wav")
};

// LFO or envelope follower, shared by every effect in the song.
struct Modulator {
    enum class Kind { Lfo, Follower };
    std::string id;           // "m<n>"
    std::string name;         // "LFO 1", "Follower 1"
    Kind kind = Kind::Lfo;
    int shape = 0;            // LFO: lfoShapeNames() index
    double rate = 1.0;        // LFO: Hz when sync == 0
    int sync = 0;             // LFO: lfoSyncNames() index, 0 = free
    std::string source;       // Follower: the track id it listens to
    double attack = 10.0;     // Follower: ms
    double release = 200.0;   // Follower: ms
    double floor = -48.0;     // Follower: dB that reads as 0 (0 dBFS reads as 1)
};

// A MIDI controller (CC) turning an effect knob.
struct MidiMapping {
    int cc = 1;
    int channel = 0;          // 1..16, 0 = any
    std::string track;        // track id, or "master"
    int slot = 0;             // index in that chain
    std::string param;        // parameter id
};

// A part of the song on the arrangement strip (Intro, Verse, Chorus...).
// chords: the chord root of each bar as a scale step (empty = no chords).
struct Section {
    std::string name;
    double start = 0.0, length = 32.0; // beats
    std::vector<int> chords;
    double end() const noexcept { return start + length; }
};

// A named part of an instrument track ("Verse riff"), in beats. It holds the
// notes that start inside it; editing the region edits those notes.
struct NoteRegion {
    double start = 0.0, length = 4.0;
    std::string name;
    double end() const noexcept { return start + length; }
};

struct Track {
    enum class Kind { Instrument, Audio };
    Kind kind = Kind::Instrument;
    std::string id, name, instrument;
    std::vector<Note> notes;      // instrument tracks
    std::vector<AudioClip> clips; // audio tracks
    std::vector<NoteRegion> regions; // instrument tracks: named parts, in time order
    std::vector<FxSlot> effects;  // insert chain, played in order
    double volume = 0.8, pan = 0.0, reverbSend = 0.2;
    int octave = 0;
    bool mute = false, solo = false, locked = false, ampRig = false, armed = false;
    std::string color = "#4fa3ff";
    Json extra = Json::object(); // unknown fields, written back unchanged
};

// A sampler instrument made from the user's own audio files. Each zone is one
// file: the key it was recorded at (MIDI note number, fractional = cents), the
// key and velocity range it plays, and its level. Zones with the same ranges
// alternate (round robin). Tracks play it with instrument "sampler:<id>".
struct SampleZone {
    std::string file;              // audio pool key, stored inside the .ohm
    double rootKey = 60.0;
    int loKey = 0, hiKey = 127, loVel = 1, hiVel = 127;
    double gain = 1.0;
};
struct SamplerDef {
    std::string id, name;
    std::vector<SampleZone> zones;
    double attack = 0.002, release = 0.25; // seconds
    bool oneShot = false;                  // play to the end, ignoring note length (drums, hits)
    std::string instrumentId() const { return "sampler:" + id; }
};

struct Project {
    static constexpr int kFormatVersion = 1;
    std::string title = "Untitled";
    double bpm = 120.0;
    int key = 0;                 // 0 = C
    std::string scale = "major"; // Tuning id, or "custom" for customTuning
    Tuning customTuning;         // imported (Scala) or edited tuning, saved inside the project
    int bars = 8;                // 4/4
    double masterVolume = 0.8;
    bool loop = false;
    double loopStart = 0.0, loopEnd = 16.0; // beats
    std::vector<Track> tracks;
    std::vector<SamplerDef> samplers;
    std::vector<FxSlot> masterEffects;   // the master bus chain (mixing and mastering)
    std::vector<Modulator> modulators;   // at most 8
    std::vector<MidiMapping> midiMap;
    std::vector<Section> sections;       // the arrangement strip, in time order
    Json extra = Json::object(); // unknown fields (e.g. the prototype's "rig"), kept

    double lengthInBeats() const noexcept { return bars * 4.0; }
    int indexOf(const std::string& trackId) const noexcept;
    std::string newTrackId() const;  // unique "t<n>"
    std::string newSamplerId() const; // unique "s<n>"
    std::string newModulatorId() const; // unique "m<n>"
    const Modulator* findModulator(std::string_view id) const noexcept;
    const SamplerDef* findSampler(std::string_view instrumentId) const noexcept; // "sampler:<id>"

    Json toJsonValue() const;
    std::string toJson() const { return toJsonValue().dump(); }
    // Reads .ohm JSON (and *.ohm.json from the web prototype). On failure
    // returns false, fills error and leaves out unchanged.
    static bool fromJson(std::string_view text, Project& out, std::string* error = nullptr);
};

// The tuning a project plays in: its custom tuning when scale == "custom",
// otherwise the built-in tuning with that id (Major when unknown).
const Tuning& projectTuning(const Project& project);

// Default colours, same order as the prototype.
const std::vector<std::string>& trackColours();

} // namespace ohm
