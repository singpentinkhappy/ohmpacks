#pragma once
// Ensemble player: turns a balungan (the core melody of a gamelan piece) into
// the interlocking parts other instruments play around it. These are simplified,
// rule-based versions of real practice, meant as a starting point to edit:
//   Peking        saron peking doubling each note (nacah rangkep)
//   Bonang        bonang barung pipilan: each pair of notes played x y x y, twice as fast
//   Imbal         two parts on alternate sixteenths that interlock into one line
//   Kotekan       Balinese polos + sangsih, alternate sixteenths moving to the next note
//   Colotomy      kenong / kempul / gong punctuation in a lancaran-style 16-beat cycle
// Pitches are scale steps of the song's tuning, like every other note.

#include "ohm/Project.h"

#include <string>
#include <vector>

namespace ohm {

enum class EnsembleStyle { Peking, Bonang, Imbal, Kotekan, Colotomy };

struct EnsemblePart {
    std::string name, instrument;
    double pan = 0.0;
    std::vector<Note> notes;
};

struct EnsembleStyleInfo { EnsembleStyle style; const char* name; const char* description; };
const std::vector<EnsembleStyleInfo>& ensembleStyles();

// balungan: the melody (any order; overlapping notes use the highest). Each note
// lasts until the next one starts. notesPerOctave: of the song's tuning.
std::vector<EnsemblePart> generateEnsemble(const std::vector<Note>& balungan, EnsembleStyle style, int notesPerOctave);

} // namespace ohm
