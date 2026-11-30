#pragma once
// Vocal clean-up: offline processors for a recorded voice. Each one changes
// only what it finds (a click, a pop, a breath, the noise floor, harsh "s"
// sounds) and leaves the rest of the take untouched.

#include "ohm/Engine.h"

namespace ohm {

// Low cut (12 dB/octave) for rumble and handling noise.
void highPass(AudioData& audio, double hz);

// Mouth clicks: very short broadband spikes; their highs are smoothed away. Returns how many.
int removeMouthClicks(AudioData& audio);

// Plosives ("p", "b" pops): sudden low-frequency bursts; the lows are faded out for a moment. Returns how many.
int removePlosives(AudioData& audio);

// De-esser: turns down only the 4.5 kHz+ band, only while it dominates. `maxReductionDb` is the most it takes away.
void deEss(AudioData& audio, double maxReductionDb = 8.0);

// Breath Reduction: finds breaths (unvoiced, soft, noisy, 120 ms to 1 s) and lowers them. Returns how many.
int reduceBreaths(AudioData& audio, double reductionDb = 12.0);

// Noise Reduction: learns the steady noise (hiss, hum, room) from the quietest
// moments and removes it from the whole take. amount 0..1. Returns the noise
// level it found, in dBFS (-120 when there is none).
double reduceNoise(AudioData& audio, double amount = 1.0);

struct CleanupReport {
    int clicks = 0, plosives = 0, breaths = 0;
    double noiseDb = -120.0;
};
// Clean Up Vocal: low cut, clicks, plosives, noise, de-esser and breaths in one go.
CleanupReport cleanUpVocal(AudioData& audio);

} // namespace ohm
