#pragma once
// MP3 export through LAME (libmp3lame, LGPL). LAME is a separate shared library
// that ships next to the app (libmp3lame.dll / .dylib / .so, mp3lame.framework on
// iPhone and iPad, lib/<abi>/libmp3lame.so in the Android APK) and is loaded on
// first use, so anyone can swap in their own build of it. Without the library the
// MP3 choice is simply not offered.

#include <juce_core/juce_core.h>

#include <vector>

namespace mp3 {

// True when libmp3lame was found and has every function OHMPACKS needs.
bool available();
// The loaded library's file and LAME version ("3.100"), for the about box and credits.
juce::String libraryPath();
juce::String version();

// MP3 runs at 32, 44.1 or 48 kHz: higher rates are resampled by LAME to these.
int outputRate(double sampleRate);

struct Options {
    int kbps = 320;          // constant bit rate
    juce::String title;      // ID3v2 title (left out when empty)
    juce::String artist;
};

// Encodes stereo float audio (-1..1) to an MP3 file with a LAME/Xing tag, so
// players show the right length and play it back gaplessly.
bool encode(const juce::File& target, double sampleRate, const std::vector<float>& left, const std::vector<float>& right,
            const Options& options, juce::String& error);

} // namespace mp3
