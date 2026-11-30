#pragma once
// Built-in instrument library. Ids match the web prototype so projects move
// between them. Traditional instruments keep their original names.

#include <array>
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
    Noise      // pitched filtered noise (wind, whisper)
};

// One percussion sound (a "row" of a drum instrument).
struct PercSound {
    std::string name;
    float toneHz = 0, drop = 1, toneDecay = 0.2f, toneLevel = 1; // body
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
    // Flute / Voice / Noise
    float breath = 0.3f, vibratoRate = 5.0f, vibratoDepth = 0.0f, formantShift = 1.0f, q = 6.0f;
    // Drums
    std::vector<PercSound> rows;

    bool isDrum() const noexcept { return engine == SoundEngine::Drums; }
};

const std::vector<Instrument>& instrumentLibrary();
const Instrument* findInstrument(std::string_view id);
const Instrument& instrumentOrDefault(std::string_view id); // falls back to piano
std::vector<std::string> instrumentCategories();

} // namespace ohm
