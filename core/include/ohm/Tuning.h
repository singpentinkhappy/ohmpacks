#pragma once
// OHMPACKS tuning engine.
// Notes in OHMPACKS are stored as SCALE STEPS (degrees), not semitones.
// A Tuning turns (degree, key, octave offset) into a frequency, so a whole
// song can be re-tuned from Major to Pelog or Maqam without editing notes.

#include <string>
#include <string_view>
#include <vector>

namespace ohm {

struct Tuning {
    std::string id;                 // stable id used in .ohm files, e.g. "pelog"
    std::string name;               // display name, original names kept ("Pelog (Jawa)")
    std::vector<double> cents;      // one octave, ascending, first entry 0
    std::vector<std::string> degreeNames; // optional (e.g. Kepatihan numbers 1 2 3 5 6)
    double period = 1200.0;         // repeat interval in cents (1200 = octave; 1901.96 = tritave)

    int notesPerOctave() const noexcept { return static_cast<int>(cents.size()); }

    // Frequency in Hz for a scale degree. keySemitones shifts the tonic
    // (0 = C), octave adds whole octaves (instrument or track offset).
    // Tonic of octave 0 is C4 = 261.6256 Hz shifted by key.
    double frequency(int degree, int keySemitones = 0, int octave = 0) const noexcept;

    // Nearest 12-TET MIDI note for exports such as MIDI/GarageBand.
    int nearestMidiNote(int degree, int keySemitones = 0, int octave = 0) const noexcept;
};

// Built-in library: major, minor, harmonic, dorian, penta, pelog, slendro,
// hijaz, rast, bhairav, hirajoshi.
const std::vector<Tuning>& builtInTunings();
const Tuning* findTuning(std::string_view id);

// Parse a Scala (.scl) file body into a Tuning. Returns false on bad input.
bool parseScala(std::string_view sclText, Tuning& out);

} // namespace ohm
