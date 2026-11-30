#pragma once
// Built-in instrument library. Ids match the web prototype so projects move
// between them. Traditional instruments keep their original names.

#include <array>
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
    Sampler    // the user's own audio files, pitched and layered
};

struct AudioData; // Engine.h

// A sampler zone ready for the audio thread.
struct SamplerZone {
    std::shared_ptr<const AudioData> data;
    double rootHz = 261.63;
    float loKey = 0, hiKey = 127;   // MIDI note range (fractional for microtonal tunings)
    int loVel = 1, hiVel = 127;
    float gain = 1;
};

// One percussion sound (a "row" of a drum instrument).
struct PercSound {
    std::string name;
    float toneHz = 0, drop = 1, toneDecay = 0.2f, toneLevel = 1; // body
    bool membrane = false; // body rings as a circular membrane (Bessel modes) instead of one sine
    float noiseLevel = 0, noiseDecay = 0.05f, noiseHz = 3000, noiseQ = 1; // snap
};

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
    // Drums
    std::vector<PercSound> rows;
    // Sampler
    std::vector<SamplerZone> zones;
    std::shared_ptr<std::atomic<uint32_t>> roundRobin; // shared counter for alternating zones
    bool oneShot = false;
    float release = 0.25f;

    bool isDrum() const noexcept { return engine == SoundEngine::Drums; }
};

const std::vector<Instrument>& instrumentLibrary();
const Instrument* findInstrument(std::string_view id);
const Instrument& instrumentOrDefault(std::string_view id); // falls back to piano
std::vector<std::string> instrumentCategories();

} // namespace ohm
