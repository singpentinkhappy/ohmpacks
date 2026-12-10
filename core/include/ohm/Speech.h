#pragma once
// Text-to-speech with the formant voice: text to words, syllables and phonemes
// (in any of the lyric languages), a speaking rhythm and an intonation that
// falls through a sentence, rises for a question and lifts the stressed
// syllables, then rendered offline into audio.

#include "ohm/Engine.h"
#include "ohm/Singing.h"

#include <string>
#include <string_view>
#include <vector>

namespace ohm {

enum class SpeechVoice : uint8_t { Man, Woman, Child, Elder };

struct SpeechSettings {
    Language language = Language::Indonesian;
    SpeechVoice voice = SpeechVoice::Woman;
    double rate = 1.0;        // 0.5 (slow) .. 2 (fast)
    double pitch = 0.0;       // semitones from the voice's own
    double expression = 1.0;  // 0 = monotone (robot), 1 = natural, 2 = lively
    double sampleRate = 48000.0;
};

const char* speechVoiceName(SpeechVoice v) noexcept;

// One sound of the planned speech.
struct SpeechSegment {
    Ph ph = Ph::None;      // None = a pause
    double start = 0, length = 0; // seconds
    double hz = 0;         // pitch at the middle of the segment (0 in pauses)
    bool stressed = false;
    int word = -1;         // index into SpeechPlan::words
};
struct SpeechPlan {
    std::vector<SpeechSegment> segments;
    std::vector<std::string> words; // as written
    double seconds = 0;
};

// The timing and pitch plan (also what the app shows as a word timeline).
SpeechPlan planSpeech(std::string_view text, const SpeechSettings& settings);
// The spoken audio (mono), peak at -3 dBFS. Empty text = empty audio.
AudioData speak(std::string_view text, const SpeechSettings& settings);

} // namespace ohm
