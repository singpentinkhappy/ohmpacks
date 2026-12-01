#pragma once
// Tuner: the pitch of a played string or a sung note, read as the nearest
// 12-TET note and as the nearest step of the song's scale (Pelog, Maqam...).

#include <string>
#include <vector>

namespace ohm {

// Fundamental in Hz (30 Hz to 1.5 kHz, YIN), 0 when the sound has no clear pitch.
// clarity: 0..1, how periodic the sound is.
double tunerPitch(const float* samples, size_t n, double sampleRate, double* clarity = nullptr);

struct TunerReading {
    double hz = 0;
    int midi = 0;            // nearest 12-TET note
    std::string note;        // "E2", "A#4"
    double cents = 0;        // from that note, -50..50
    double stepCents = 0;    // from the nearest scale step (steps empty = same as cents)
    int step = -1;           // index into steps, -1 = none
};
// steps: the song's scale in cents from A440 (scaleStepsCents in Vocal.h).
TunerReading readTuner(double hz, const std::vector<double>& steps = {});

} // namespace ohm
