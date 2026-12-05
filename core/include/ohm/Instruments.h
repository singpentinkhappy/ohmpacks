#pragma once
// Built-in instrument library. Ids match the web prototype so projects move
// between them. Traditional instruments keep their original names.

#include <array>
#include <cstdint>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

enum class SoundEngine {
    Keys,      // piano family (additive, harmonic partials)
    EPiano,    // tine electric piano
    Saw,       // synth lead
    Pad,       // detuned saws, slow envelope
    Bass,      // filtered saw + sub
    Pluck,     // Karplus-Strong string
    Metal,     // inharmonic partials with ombak beating (gamelan, bells, bowls)
    Angklung,  // shaken bamboo: octave partials with tremolo
    Flute,     // breathy sine with vibrato
    Voice,     // formant "aah" (full text-to-singing comes in Phase 3)
    Drums,     // synthesised percussion, one sound per row
    Noise,     // pitched filtered noise (wind, whisper)
    // Physical models (Phase 2)
    Bar,       // modal struck bar or kettle: mallet force pulse into tuned modes (saron, gender, bonang)
    Gong,      // modal gong: many modes, pitch glide, slow bloom of the fundamental, ombak
    Pipe,      // blown pipe waveguide with a jet (suling, bansuri, shakuhachi, ney)
    Sampler,   // the user's own audio files, pitched and layered
    // Synth engines (Phase 2c), shaped by Instrument::synth
    Analog,    // subtractive: saw / square / sub / noise, unison, resonant filter with its own envelope
    FM,        // two-operator FM with feedback and a second modulator, index envelope
    Wavetable, // band-limited wavetables, position moved by an envelope and an LFO, then the filter
    Additive,  // up to 16 harmonics, high ones can fade faster
    Granular   // short grains read from a sound (zones[0]), scanned and sprayed
};

struct AudioData; // Engine.h

// A sampler zone ready for the audio thread.
struct SamplerZone {
    std::shared_ptr<const AudioData> data;
    double rootHz = 261.63;
    float loKey = 0, hiKey = 127;   // MIDI note range (fractional for microtonal tunings)
    int loVel = 1, hiVel = 127;
    float gain = 1;
    int row = -1;                          // drums: the row this sample plays (-1 = pitched)
    int64_t loopStart = -1, loopEnd = -1;  // sustain loop in source frames (end exclusive), -1 = none
};

// One percussion sound (a "row" of a drum instrument).
struct PercSound {
    std::string name;
    float toneHz = 0, drop = 1, toneDecay = 0.2f, toneLevel = 1; // body
    bool membrane = false; // body rings as a circular membrane (Bessel modes) instead of one sine
    float noiseLevel = 0, noiseDecay = 0.05f, noiseHz = 3000, noiseQ = 1; // snap
};

// Parameters of the synth engines. Times in seconds, cutoff in Hz.
struct SynthPatch {
    float a = 0.005f, d = 0.3f, s = 0.7f, r = 0.2f;                 // amp envelope
    float cutoff = 1500, resonance = 0.8f, keyTrack = 0.5f;         // low-pass filter
    float envAmount = 2.0f;                                         // filter envelope depth, octaves
    float fa = 0.003f, fd = 0.4f, fs = 0.2f, fr = 0.3f;             // filter envelope
    float saw = 1, square = 0, sub = 0, noise = 0, pulseWidth = 0.5f; // Analog oscillators
    float detune = 0; int unison = 1;                               // cents between unison voices (1..3)
    float ratio = 1, index = 2, indexSustain = 0.3f, indexDecay = 0.6f, feedback = 0; // FM
    float ratio2 = 0, index2 = 0, index2Decay = 0.1f;
    int table = 0; float position = 0, positionEnv = 0, positionDecay = 1.0f, lfoRate = 0, lfoDepth = 0; // Wavetable
    std::vector<float> harmonics; float harmonicFade = 0, ring = 2.0f; // Additive (ring: decay of the fundamental when fading)
    float grainMs = 80, density = 30, spray = 0.1f, scan = 0.05f;   // Granular
    bool filter = true;                                             // Wavetable: run through the filter
};

// Built-in wavetables: 0 Classic (sine to pulse), 1 Vocal (vowels), 2 Digital (moving resonance).
struct Wavetables {
    static constexpr int kTables = 3, kFrames = 8, kLevels = 10, kLen = 2048;
    std::vector<float> data; // [table][frame][level][kLen + 1]
    const float* frame(int table, int f, int level) const noexcept
    {
        return data.data() + ((static_cast<size_t>(table) * kFrames + static_cast<size_t>(f)) * kLevels + static_cast<size_t>(level)) * (kLen + 1);
    }
};
const Wavetables& wavetables(); // built on first call; call before audio starts

struct Instrument {
    std::string id, name, category, description;
    SoundEngine engine = SoundEngine::Keys;
    int octave = 0;            // default octave offset
    bool ampRig = false;       // routed through the amp rig by default
    // Pluck
    float brightness = 0.7f, sustain = 0.997f;
    // Metal / Angklung: partial ratios, amplitudes, decay (s), ombak beat (Hz), attack (s)
    std::array<float, 4> ratios{1, 0, 0, 0}, amps{1, 0, 0, 0};
    int partials = 1;
    float decay = 1.0f, ombak = 0.0f, attack = 0.002f;
    // Physical models. Bar/Gong: mode ratios, levels and the mallet (contact time in
    // ms at full velocity; softer playing = longer contact = darker). damp = how fast
    // a player's hand stops the note on release (s). glide = pitch drop at the strike.
    // Pluck: pluckPos (0..0.5 along the string) and a body with two resonances.
    std::vector<float> modeRatios, modeAmps;
    float mallet = 1.0f, damp = 0.15f, glide = 0.0f, bloom = 0.0f, modeDamping = 0.5f;
    float pluckPos = 0.2f, bodyHz1 = 0, bodyHz2 = 0, bodyLevel = 0;
    // Pipe: jet ratio shapes the timbre (lower = breathier, more overblowing)
    float jet = 0.32f;
    // Flute / Voice / Noise
    float breath = 0.3f, vibratoRate = 5.0f, vibratoDepth = 0.0f, formantShift = 1.0f, q = 6.0f;
    // Singing voices (Voice engine): glide from the previous note (s), scoop into
    // notes without one (cents), gregel/cengkok turns to the upper neighbour (0..1)
    // and how many, and the number of singers (choir).
    float portamento = 0.07f, scoop = 30.0f, gregel = 0.0f;
    int gregelTurns = 1, singers = 1;
    // Drums
    std::vector<PercSound> rows;
    // Sampler
    std::vector<SamplerZone> zones;
    std::shared_ptr<std::atomic<uint32_t>> roundRobin; // shared counter for alternating zones
    bool oneShot = false;
    float release = 0.25f;
    // Recorded samples from a sound pack (SoundPacks.h) replace the synthesis. Rows or
    // notes the samples do not cover still play the instrument's own engine.
    bool sampled = false;
    float velTrack = 0.7f;     // how much velocity changes the level (0 = layers only)
    // Synth engines
    SynthPatch synth;

    bool isDrum() const noexcept { return engine == SoundEngine::Drums; }
};

// The built-in instruments as synthesized. findInstrument/instrumentOrDefault return
// the recorded version instead when an installed sound pack has samples for it.
const std::vector<Instrument>& instrumentLibrary();
const Instrument* findInstrument(std::string_view id);
const Instrument& instrumentOrDefault(std::string_view id); // falls back to piano
const Instrument* synthesizedInstrument(std::string_view id); // always the synthesized one
std::vector<std::string> instrumentCategories();

} // namespace ohm
