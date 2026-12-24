#pragma once
// Text side of the natural (neural) voices: the languages they read, numbers
// spelled out for the Indonesian family, sentences packed into chunks and
// characters in the form the voice model was trained on. No model here: the
// app runs it (app/Source/NaturalVoices).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

struct NaturalLanguage {
    const char* code;  // ISO 639-1, saved in the song
    const char* name;  // shown in the app
    const char* tag;   // what the model is told
    bool close;        // read with a neighbouring language's pronunciation
};
const std::vector<NaturalLanguage>& naturalLanguages();
const NaturalLanguage* findNaturalLanguage(std::string_view code) noexcept;

struct NaturalVoice {
    const char* id;    // "woman-1", saved in the song
    const char* name;  // "Woman 1"
    int index;         // its place in the model's voice file
};
const std::vector<NaturalVoice>& naturalVoices();
const NaturalVoice* findNaturalVoice(std::string_view id) noexcept;

// "Rp 15.000" -> "lima belas ribu rupiah" (Indonesian, Javanese, Sundanese and
// Malay; other languages are returned as they are: the model reads their numbers).
std::string spellNumbers(std::string_view text, std::string_view code);

// Cleaned text in pieces short enough for the model, cut between sentences
// where possible. Empty when there is nothing to say.
std::vector<std::string> naturalChunks(std::string_view text, std::string_view code);

// A chunk with its language tags as decomposed (NFKD) characters.
std::vector<uint16_t> naturalCharacters(std::string_view chunk, std::string_view code);

} // namespace ohm
