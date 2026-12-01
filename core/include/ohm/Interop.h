#pragma once
// Reading other apps' files and writing notation (JUCE-free):
//   MIDI import   a Standard MIDI File (type 0 or 1) becomes instrument tracks.
//                 Notes are snapped to the song's scale (pitch bends are read, so
//                 a pelog part exported by OHMPACKS comes back on the same steps).
//                 Channel 10 becomes a drum track (General MIDI notes to kit rows).
//   MusicXML      the song's melodic parts as a score (MuseScore, Sibelius,
//                 Dorico, Finale), on a 1/16 grid, notes across bar lines tied.
//                 Steps between the 12 notes keep their cents as a decimal <alter>.

#include "ohm/Project.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ohm {

struct MidiImport {
    std::vector<Track> tracks;      // new tracks (ids still to be set by the caller)
    std::vector<Section> sections;  // from marker events
    double bpm = 0;                 // first tempo, 0 when the file has none
    int bars = 0;                   // to fit the last note
    int notes = 0, skipped = 0;     // skipped: notes outside any track's reach
    std::string title;
};
// The tracks of a MIDI file, with notes as steps of `project`'s scale and key.
bool readMidiFile(const std::vector<uint8_t>& bytes, const Project& project, MidiImport& out, std::string& error);
// Adds the tracks (fresh ids and colours), lengthens the song to fit, takes the
// tempo when `useTempo`, and the sections when the song has none. Returns how many tracks.
int applyMidiImport(Project& project, const MidiImport& import, bool useTempo);
// The instrument a General MIDI program sounds like ("piano", "bass", "eguitar"...).
std::string instrumentForProgram(int program);

// MusicXML 4.0 (partwise) of the song's melodic instrument tracks. Empty when none.
std::string musicXml(const Project& project);

} // namespace ohm
