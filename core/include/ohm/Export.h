#pragma once
// Export helpers that do not need JUCE: Standard MIDI Files, stems, loudness
// normalisation, dither, Kepatihan notation for gamelan, and the readme of the
// "Export for GarageBand" package. The app writes the audio files (WAV, AIFF,
// FLAC, OGG) with JUCE's encoders.

#include "ohm/Engine.h"
#include "ohm/Project.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ohm {

// ------------------------------------------------------------------ MIDI

struct MidiExportOptions {
    bool type0 = false;       // one track with every part (channels kept apart) instead of one track per part
    bool pitchBend = true;    // microtonal steps (pelog, maqam...): a pitch bend before each note of a one-voice part
    int ppq = 480;            // ticks per quarter note
};
// A Standard MIDI File of the song (tempo, time signature, track names, notes).
// Instrument tracks only; drum tracks go to channel 10 with General MIDI drum notes.
std::vector<uint8_t> midiFile(const Project& project, const MidiExportOptions& options = {}, const CustomInstruments* custom = nullptr);
// One track (for the GarageBand package).
std::vector<uint8_t> midiFileForTrack(const Project& project, int track, const MidiExportOptions& options = {},
                                      const CustomInstruments* custom = nullptr);
// The General MIDI drum note for a drum sound, by its name ("Kick" 36, "Snare" 38...).
int gmDrumNote(const std::string& soundName, int row);
// The MIDI note and the remaining cents (-50..50) of a step on a track.
int midiNoteFor(const Project& project, const Track& track, int degree, double* cents = nullptr, const CustomInstruments* custom = nullptr);

// ------------------------------------------------------------------ audio

struct Stem {
    std::string trackId, name;
    std::vector<float> left, right;
};
// Every track on its own (with its effects and reverb send, without the master
// chain), all the same length from bar 1, so they line up when dropped in at 0.
std::vector<Stem> renderStems(const Project& project, const AudioPool& pool, const CustomInstruments* custom, double sampleRate,
                              bool withEffects = true);
// The whole song, as playback would sound (master chain included), plus a tail.
void renderSong(const Project& project, const AudioPool& pool, const CustomInstruments* custom, double sampleRate,
                std::vector<float>& left, std::vector<float>& right);
double songSeconds(const Project& project); // the length plus a 3 s tail

// Gain to an integrated loudness, kept under a true-peak ceiling (no limiting:
// if the peak would pass the ceiling the gain stops there). Returns the gain in dB.
double normalizeLoudness(std::vector<float>& left, std::vector<float>& right, double sampleRate, double targetLufs, double ceilingDbtp = -1.0);
// TPDF dither of one LSB at `bits` (16 or 24), before the encoder rounds the samples.
void addDither(std::vector<float>& left, std::vector<float>& right, int bits, unsigned seed = 1);

// ------------------------------------------------------------------ notation and packages

// Kepatihan (cipher) notation of a gamelan part: one line per gongan of 16 beats,
// gatra of 4 beats, "." for a held or empty beat, ' and , for the high and low
// octaves; gong strokes in ( ), kenong with ^ (from the song's gong and kenong tracks).
// Empty when the song's tuning has no Kepatihan names (not pelog or slendro).
std::string kepatihanNotation(const Project& project, int track);
// Tempo, key, scale, sections and the files, for the GarageBand folder.
std::string garageBandReadme(const Project& project, const std::vector<std::string>& stemFiles, const std::vector<std::string>& midiFiles);
// A file-name-safe version of a track name ("Saron (Balungan)" -> "Saron-Balungan").
std::string safeFileName(const std::string& name);

} // namespace ohm
