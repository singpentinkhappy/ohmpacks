#pragma once
// Capture Anything: turn a recording of any object (a glass, a pot, a stone, a
// voice) into a playable instrument. The recording is cut into separate hits,
// silence is trimmed, each hit's pitch is detected, and the hits become sampler
// zones: different pitches spread across the keyboard, the same pitch played
// louder and softer becomes velocity layers, and repeats alternate (round robin).

#include "ohm/Engine.h"
#include "ohm/Project.h"

#include <vector>

namespace ohm {

struct CapturedHit {
    size_t start = 0, length = 0; // frames in the recording, silence trimmed
    double pitchHz = 0;           // 0 = no clear pitch (noisy or percussive)
    float peak = 0;
};

// Separate hits: a hit starts when the level jumps well above the background and
// ends when it falls back for a while (or the next hit starts).
std::vector<CapturedHit> findHits(const AudioData& recording);

// Fundamental frequency (YIN) of x, 40 Hz to 2 kHz; 0 when there is no clear pitch.
double detectPitch(const float* x, size_t n, double sampleRate);

struct CapturePlan {
    std::vector<CapturedHit> hits;  // the hits that are used, one zone each
    std::vector<SampleZone> zones;  // zones[i] plays hits[i]; file is left empty for the caller
    bool pitched = false;           // false: unpitched sounds, played as one-shots from middle C
    double attack = 0.002, release = 0.3;
};
CapturePlan planCapture(const AudioData& recording);

// One hit as its own sound, with short fades so it starts and ends cleanly.
AudioData sliceHit(const AudioData& recording, const CapturedHit& hit);

} // namespace ohm
