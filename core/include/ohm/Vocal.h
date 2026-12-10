#pragma once
// Vocal Fix: pitch tracking and correction of a sung recording, aware of the
// song's tuning. Correction pulls each note towards the nearest step of the
// song's scale (Pelog, Slendro, Maqam... not only 12-TET). The retune speed
// decides what survives: slow speeds fix the note centre but keep vibrato and
// ornaments such as luk, gregel and cengkok; speed 0 is the hard-tune effect.
// Harmony and doubling use the same pitch shifter (TD-PSOLA), which keeps the
// timing and the formants of the voice.

#include "ohm/Engine.h"
#include "ohm/Tuning.h"

#include <algorithm>
#include <vector>

namespace ohm {

struct PitchTrack {
    double hopSeconds = 0.005;
    std::vector<float> hz; // per frame; 0 = unvoiced (breath, consonant, silence)
    size_t frameAt(double seconds) const noexcept
    {
        const double f = seconds / hopSeconds;
        return hz.empty() ? 0 : std::min(hz.size() - 1, static_cast<size_t>(f < 0 ? 0 : f));
    }
};

// Sung pitch over time, 70 Hz to 1 kHz.
PitchTrack trackPitch(const AudioData& audio);

// Every step of a tuning (with the song's key) as cents from A4 = 440 Hz, ascending.
std::vector<double> scaleStepsCents(const Tuning& tuning, int keySemitones);

struct VocalFixSettings {
    double speed = 0.15;  // seconds the correction takes to follow; 0 = hard tune
    double amount = 1.0;  // 0..1
};

// Pitch ratio per frame that moves the voice to the scale.
std::vector<float> correctionRatios(const PitchTrack& track, const std::vector<double>& steps, const VocalFixSettings& s);

// Pitch ratio per frame for a harmony voice `steps` scale steps above (or below,
// negative) the sung note. The sung ornaments are kept in the harmony.
std::vector<float> harmonyRatios(const PitchTrack& track, const std::vector<double>& steps, int scaleSteps);

// Pitch ratio per frame for a doubled take: a few cents of slow drift.
std::vector<float> doubleRatios(const PitchTrack& track, unsigned seed);

// ---- Pitch editor: the sung line as notes ("blobs") that can be moved and reshaped.

struct VocalNote {
    size_t begin = 0, end = 0; // frames of the pitch track, end exclusive
    double cents = 0;          // the note's centre, cents from A4 = 440 Hz
    double seconds(const PitchTrack& t) const noexcept { return 0.5 * static_cast<double>(begin + end) * t.hopSeconds; }
};
// Splits the voiced parts of a pitch track into notes. Vibrato, scoops and short
// ornaments stay inside their note; a new note starts where the pitch settles
// somewhere else for 40 ms or more.
std::vector<VocalNote> detectNotes(const PitchTrack& track);

// The edit of each note (same order as `notes`); a saved edit belongs to the
// note whose time range holds its `at`.
std::vector<NoteEdit> matchNoteEdits(const PitchTrack& track, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& saved);

// Pitch ratio and gain (linear) per frame that perform the edits.
struct NoteEditCurves { std::vector<float> ratios, gains; };
NoteEditCurves noteEditCurves(const PitchTrack& track, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& edits);

// Multiplies the audio by a gain per pitch-track frame, interpolated between frames.
void applyFrameGains(AudioData& audio, const PitchTrack& track, const std::vector<float>& gains);

// Shift the pitch of `audio` frame by frame (ratios from the functions above),
// keeping its length and timing. Unvoiced parts pass through unchanged.
AudioData shiftPitch(const AudioData& audio, const PitchTrack& track, const std::vector<float>& ratios);

// ---- Timing and formants.

// A time map from the edited audio back to the recording: straight lines
// between points (edited seconds, recorded seconds), both rising.
struct TimeWarp {
    std::vector<std::pair<double, double>> points;
    bool isIdentity() const noexcept;
    double toInput(double outputSeconds) const noexcept;  // where the recording is at this edited time
    double toOutput(double inputSeconds) const noexcept;  // where this recorded moment ends up
};

// The warp that performs the notes' timing edits (moveSeconds, stretchSeconds)
// over `totalSeconds` of audio: the start and the end stay put, the notes move
// and stretch, and the gaps between them give or take the time. Edits that
// would make a note cross its neighbour are cut short.
TimeWarp timeWarpFromEdits(const PitchTrack& track, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& edits,
                           double totalSeconds);

// Everything at once: pitch ratios per frame, a formant shift (semitones;
// each pitch period is resampled, so the vowel colour moves while the pitch
// stays) and a time warp. Output length = the warp's length (the input's when
// the warp is empty).
AudioData transformVoice(const AudioData& audio, const PitchTrack& track, const std::vector<float>& ratios,
                         double formantSemitones, const TimeWarp& warp);

// Lines the notes up with a guide vocal (the lead to double, a reference
// take): timing edits (moveSeconds, stretchSeconds) on `edits`, pitch fields
// untouched. `guide` plays on the same timeline as `audio` (sample 0 at 0 s).
// Only the notes listed in `which` move (all when empty); `strength` 0..1
// says how far; no note moves more than `maxShiftSeconds`.
std::vector<NoteEdit> alignToGuide(const AudioData& audio, const PitchTrack& track, const std::vector<VocalNote>& notes,
                                   std::vector<NoteEdit> edits, const AudioData& guide, const std::vector<int>& which = {},
                                   double strength = 1.0, double maxShiftSeconds = 0.5);

// Gender and character presets for the voice: formants and pitch together.
struct VoicePreset { const char* name; const char* description; VoiceCharacter voice; };
const std::vector<VoicePreset>& voicePresets();

} // namespace ohm
