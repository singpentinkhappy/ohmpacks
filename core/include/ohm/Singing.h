#pragma once
// Text-to-singing: lyrics to syllables to phonemes, for the singing voices.
// Spelling rules follow Bahasa Indonesia, which also reads Javanese, Sundanese,
// Balinese, Minang, Batak and Malay lyrics written in Latin letters well
// (é/è for the open e, plain e for the pepet schwa; dh/th read as d/t).

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

enum class Ph : uint8_t {
    None = 0,
    A, I, U, E, O, Schwa,                 // vowels (E = é)
    W, Y,                                 // glides
    M, N, Ng, Ny,                         // nasals
    L, R,                                 // liquids (R is trilled)
    S, Sy, H, F, Z, Kh,                   // fricatives
    P, B, T, D, K, G, C, J, Glottal       // stops (C = "c" as in "cinta", J = "j")
};

bool isVowel(Ph p) noexcept;
bool isVoiced(Ph p) noexcept;

// One sung syllable as phonemes, small and fixed-size so the audio thread can copy it.
struct Syllable {
    std::array<Ph, 8> ph{};
    uint8_t count = 0;
    bool melisma = false; // "-": hold the previous vowel, no new consonant
};

// "sa", "yang", "ku", "-" ... to phonemes. Empty = "a".
Syllable phonemize(std::string_view syllable);

// Split lyrics into sung syllables: "Indonesia tanah airku" -> In do ne si a ta nah a ir ku.
// Hyphens inside words split too ("in-do-ne-sia"); "_" or "-" alone is a melisma.
std::vector<std::string> syllabify(std::string_view lyrics);

// Formants (Hz) of a phoneme for a voice with formant scale 1 (adult male), and
// how strongly it is voiced and noisy.
struct PhonemeSound {
    float f1, f2, f3, b1, b2, b3;
    float voice;      // 0..1 glottal source level
    float noise;      // 0..1 frication / burst level
    float noiseHz, noiseQ;
    float ms;         // typical length of a consonant
};
const PhonemeSound& phonemeSound(Ph p) noexcept;

} // namespace ohm
