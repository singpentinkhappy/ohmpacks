#include "ohm/Instruments.h"

#include "ohm/Engine.h" // AudioData
#include "ohm/SoundPacks.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace ohm {

namespace {

Instrument make(const char* cat, const char* id, const char* name, const char* desc, SoundEngine e, int oct = 0)
{
    Instrument i;
    i.category = cat; i.id = id; i.name = name; i.description = desc; i.engine = e; i.octave = oct;
    return i;
}

Instrument pluck(const char* cat, const char* id, const char* name, const char* desc, float b, float k, int oct = 0)
{
    auto i = make(cat, id, name, desc, SoundEngine::Pluck, oct);
    i.brightness = b; i.sustain = k;
    return i;
}

Instrument metal(const char* cat, const char* id, const char* name, const char* desc,
                 std::initializer_list<float> r, std::initializer_list<float> a,
                 float dec, float omb, float att = 0.002f, int oct = 0)
{
    auto i = make(cat, id, name, desc, SoundEngine::Metal, oct);
    i.partials = static_cast<int>(std::min<size_t>(4, r.size()));
    std::copy_n(r.begin(), i.partials, i.ratios.begin());
    std::copy_n(a.begin(), std::min<size_t>(static_cast<size_t>(i.partials), a.size()), i.amps.begin());
    i.decay = dec; i.ombak = omb; i.attack = att;
    return i;
}

// Physical model of a struck bar or kettle. ratios/amps: modes; decay: fundamental
// ring time (s); mallet: contact time in ms (hard horn ~0.5, padded ~3); damp: how
// quickly the player's hand stops it on release.
Instrument bar(const char* cat, const char* id, const char* name, const char* desc,
               std::vector<float> ratios, std::vector<float> amps, float decay, float ombak,
               float mallet, float damp, int oct = 0, float modeDamping = 0.5f)
{
    auto i = make(cat, id, name, desc, SoundEngine::Bar, oct);
    i.modeRatios = std::move(ratios); i.modeAmps = std::move(amps);
    i.decay = decay; i.ombak = ombak; i.mallet = mallet; i.damp = damp; i.modeDamping = modeDamping;
    return i;
}

Instrument gongModel(const char* cat, const char* id, const char* name, const char* desc,
                     std::vector<float> ratios, std::vector<float> amps, float decay, float ombak,
                     float mallet, float glide, float bloom, int oct)
{
    auto i = make(cat, id, name, desc, SoundEngine::Gong, oct);
    i.modeRatios = std::move(ratios); i.modeAmps = std::move(amps);
    i.decay = decay; i.ombak = ombak; i.mallet = mallet; i.damp = std::max(1.0f, decay * 0.4f);
    i.glide = glide; i.bloom = bloom; i.modeDamping = 0.35f;
    return i;
}

Instrument pipe(const char* cat, const char* id, const char* name, const char* desc, float breath, float jet, int oct = 0)
{
    auto i = make(cat, id, name, desc, SoundEngine::Pipe, oct);
    i.breath = breath; i.jet = jet; i.vibratoDepth = 0.006f; i.vibratoRate = 5.0f;
    return i;
}

Instrument withBody(Instrument i, float pos, float hz1, float hz2, float level)
{
    i.pluckPos = pos; i.bodyHz1 = hz1; i.bodyHz2 = hz2; i.bodyLevel = level;
    return i;
}

PercSound skin(PercSound p) { p.membrane = true; return p; }

Instrument voice(const char* id, const char* name, const char* desc, float fs, float vr, float vdep, int oct = 0)
{
    auto i = make("Vocals", id, name, desc, SoundEngine::Voice, oct);
    i.formantShift = fs; i.vibratoRate = vr; i.vibratoDepth = vdep;
    return i;
}

PercSound tone(const char* n, float hz, float drop, float dec, float noise = 0, float ndec = 0.03f, float nhz = 3000, float nq = 1)
{
    PercSound p;
    p.name = n; p.toneHz = hz; p.drop = drop; p.toneDecay = dec; p.toneLevel = 1;
    p.noiseLevel = noise; p.noiseDecay = ndec; p.noiseHz = nhz; p.noiseQ = nq;
    return p;
}

PercSound noise(const char* n, float level, float dec, float hz, float q, float toneHz = 0, float toneDec = 0.05f)
{
    PercSound p;
    p.name = n; p.toneHz = toneHz; p.toneDecay = toneDec; p.toneLevel = toneHz > 0 ? 0.5f : 0;
    p.noiseLevel = level; p.noiseDecay = dec; p.noiseHz = hz; p.noiseQ = q;
    return p;
}

Instrument drums(const char* cat, const char* id, const char* name, const char* desc, std::vector<PercSound> rows)
{
    auto i = make(cat, id, name, desc, SoundEngine::Drums);
    i.rows = std::move(rows);
    return i;
}


// ---- synth engine presets ------------------------------------------------
Instrument synth(const char* id, const char* name, const char* desc, SoundEngine e, SynthPatch p, int oct = 0)
{
    auto i = make("Synths", id, name, desc, e, oct);
    i.synth = std::move(p);
    return i;
}

// Source sounds for the granular presets, made here so they need no files.
std::shared_ptr<const AudioData> granularSource(int kind)
{
    constexpr double sr = 48000, pi2 = 6.283185307179586, f0 = 220.0;
    auto d = std::make_shared<AudioData>();
    d->sampleRate = sr;
    const size_t n = static_cast<size_t>(3.0 * sr);
    d->left.assign(n, 0.0f);
    float peak = 0;
    double gains[41] = {};
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        double x = 0;
        if (kind == 0) { // glass: inharmonic partials, slow shimmer
            const double r[] = {1, 2.01, 2.99, 4.2, 5.43, 6.8};
            const double a[] = {1, .5, .35, .25, .15, .1};
            for (int k = 0; k < 6; ++k)
                x += a[k] * (0.7 + 0.3 * std::sin(pi2 * (0.3 + 0.17 * k) * t)) * std::sin(pi2 * f0 * r[k] * t + k);
        } else { // voices: a sung tone moving through the vowels a, o, i, u
            if (i % 240 == 0) { // formant gains change slowly: once per 5 ms
                const double f1s[] = {800, 450, 280, 325, 800}, f2s[] = {1150, 800, 2250, 700, 1150};
                const double pos = t / 3.0 * 4.0;
                const int v = std::min(3, static_cast<int>(pos));
                const double fr = pos - v;
                const double F1 = f1s[v] + fr * (f1s[v + 1] - f1s[v]), F2 = f2s[v] + fr * (f2s[v + 1] - f2s[v]);
                for (int k = 1; k < 41; ++k) {
                    const double hz = k * f0;
                    auto pk = [&](double f, double g) { const double q = std::log2(hz / f) / 0.2; return g * std::exp(-q * q); };
                    gains[k] = (0.05 + pk(F1, 1.0) + pk(F2, 0.5) + pk(2700, 0.25)) / k;
                }
            }
            const double vt = t - 0.008 / (pi2 * 5.2) * std::cos(pi2 * 5.2 * t); // vibrato as integrated phase
            for (int k = 1; k < 41; ++k) x += gains[k] * std::sin(pi2 * f0 * k * vt);
        }
        const double env = std::min(1.0, t / 0.05) * std::min(1.0, (3.0 - t) / 0.1);
        d->left[i] = static_cast<float>(x * env);
        peak = std::max(peak, std::fabs(d->left[i]));
    }
    for (auto& s : d->left) s *= 0.8f / peak;
    return d;
}

Instrument granular(const char* id, const char* name, const char* desc, int source, SynthPatch p, int oct = 0)
{
    auto i = synth(id, name, desc, SoundEngine::Granular, std::move(p), oct);
    SamplerZone z;
    z.data = granularSource(source);
    z.rootHz = 220.0;
    i.zones.push_back(std::move(z));
    return i;
}

void addSynths(std::vector<Instrument>& v)
{
    using E = SoundEngine;
    { SynthPatch p; p.saw = 1; p.square = 0.4f; p.unison = 2; p.detune = 10; p.cutoff = 900; p.resonance = 1.2f; p.envAmount = 2.5f;
      p.fd = 0.35f; p.fs = 0.3f; p.a = 0.004f; p.d = 0.3f; p.s = 0.8f; p.r = 0.15f;
      v.push_back(synth("analog-lead", "Analog Lead", "Subtractive \xc2\xb7 two detuned oscillators", E::Analog, p)); }
    { SynthPatch p; p.saw = 1; p.unison = 3; p.detune = 12; p.cutoff = 500; p.resonance = 0.9f; p.envAmount = 2.8f;
      p.fa = 0.08f; p.fd = 0.6f; p.fs = 0.45f; p.a = 0.04f; p.d = 0.5f; p.s = 0.85f; p.r = 0.25f;
      v.push_back(synth("analog-brass", "Analog Brass", "Subtractive \xc2\xb7 swelling filter", E::Analog, p, -1)); }
    { SynthPatch p; p.saw = 1; p.unison = 3; p.detune = 18; p.cutoff = 1400; p.resonance = 0.7f; p.envAmount = 0.6f; p.keyTrack = 0.7f;
      p.fa = 0.6f; p.fd = 1.5f; p.fs = 0.7f; p.fr = 1.0f; p.a = 0.45f; p.d = 1.0f; p.s = 0.9f; p.r = 0.9f;
      v.push_back(synth("analog-strings", "Analog Strings", "Subtractive \xc2\xb7 wide ensemble", E::Analog, p, -1)); }
    { SynthPatch p; p.saw = 0.8f; p.square = 0.3f; p.sub = 0.8f; p.cutoff = 260; p.resonance = 2.2f; p.envAmount = 3.2f; p.keyTrack = 0.8f;
      p.fd = 0.22f; p.fs = 0.1f; p.a = 0.002f; p.d = 0.4f; p.s = 0.7f; p.r = 0.08f;
      v.push_back(synth("analog-bass", "Analog Bass", "Subtractive \xc2\xb7 resonant with sub", E::Analog, p, -2)); }
    { SynthPatch p; p.ratio = 1; p.index = 1.6f; p.indexSustain = 0.15f; p.indexDecay = 0.9f; p.ratio2 = 14; p.index2 = 0.9f; p.index2Decay = 0.03f;
      p.a = 0.001f; p.d = 3.0f; p.s = 0.0f; p.r = 0.35f;
      v.push_back(synth("fm-epiano", "FM Electric Piano", "FM \xc2\xb7 tine with a bright attack", E::FM, p)); }
    { SynthPatch p; p.ratio = 3.5f; p.index = 3.0f; p.indexSustain = 0.1f; p.indexDecay = 2.5f; p.a = 0.001f; p.d = 5.0f; p.s = 0.0f; p.r = 1.5f;
      v.push_back(synth("fm-bell", "FM Bell", "FM \xc2\xb7 inharmonic bell", E::FM, p, 1)); }
    { SynthPatch p; p.ratio = 1; p.index = 2.6f; p.indexSustain = 0.25f; p.indexDecay = 0.25f; p.feedback = 0.5f; p.a = 0.002f; p.d = 0.6f; p.s = 0.6f; p.r = 0.08f;
      v.push_back(synth("fm-bass", "FM Bass", "FM \xc2\xb7 punchy and round", E::FM, p, -2)); }
    { SynthPatch p; p.table = 1; p.position = 0.1f; p.positionEnv = 0.6f; p.positionDecay = 4.0f; p.lfoRate = 0.2f; p.lfoDepth = 0.15f;
      p.unison = 2; p.detune = 8; p.cutoff = 2500; p.envAmount = 0; p.a = 0.6f; p.d = 1.0f; p.s = 0.9f; p.r = 1.2f;
      v.push_back(synth("wt-pad", "Wavetable Pad", "Wavetable \xc2\xb7 slowly moving vowels", E::Wavetable, p, -1)); }
    { SynthPatch p; p.table = 2; p.position = 0.2f; p.positionEnv = 0.5f; p.positionDecay = 0.6f; p.lfoRate = 5.0f; p.lfoDepth = 0.05f;
      p.unison = 2; p.detune = 6; p.cutoff = 3000; p.envAmount = 1.0f; p.a = 0.005f; p.d = 0.4f; p.s = 0.75f; p.r = 0.2f;
      v.push_back(synth("wt-lead", "Wavetable Lead", "Wavetable \xc2\xb7 sweeping digital lead", E::Wavetable, p)); }
    { SynthPatch p; p.table = 0; p.position = 0.55f; p.positionEnv = 0.4f; p.positionDecay = 0.3f; p.cutoff = 600; p.resonance = 1.0f; p.envAmount = 3.0f;
      p.fd = 0.25f; p.fs = 0.0f; p.a = 0.001f; p.d = 0.8f; p.s = 0.0f; p.r = 0.2f;
      v.push_back(synth("wt-pluck", "Wavetable Pluck", "Wavetable \xc2\xb7 short and bright", E::Wavetable, p)); }
    { SynthPatch p; p.harmonics = {1, 0.9f, 0.6f, 0.7f, 0, 0.45f, 0, 0.5f, 0, 0, 0, 0.3f, 0, 0, 0, 0.25f}; p.a = 0.004f; p.d = 0.1f; p.s = 1.0f; p.r = 0.05f;
      v.push_back(synth("organ", "Drawbar Organ", "Additive \xc2\xb7 organ drawbars", E::Additive, p)); }
    { SynthPatch p; p.harmonics = {1, 0.5f, 0.33f, 0.25f, 0.2f, 0.16f, 0.14f, 0.12f, 0.1f, 0.09f, 0.08f, 0.07f};
      p.harmonicFade = 1.2f; p.ring = 4.0f; p.a = 0.002f; p.d = 4.0f; p.s = 0.0f; p.r = 0.6f;
      v.push_back(synth("add-keys", "Additive Keys", "Additive \xc2\xb7 upper harmonics fade first", E::Additive, p)); }
    { SynthPatch p; p.grainMs = 120; p.density = 40; p.spray = 0.3f; p.scan = 0.08f; p.a = 0.8f; p.d = 1.0f; p.s = 0.9f; p.r = 1.5f;
      v.push_back(granular("gran-texture", "Granular Texture", "Granular \xc2\xb7 shimmering glass cloud", 0, p)); }
    { SynthPatch p; p.grainMs = 90; p.density = 35; p.spray = 0.15f; p.scan = 0.25f; p.a = 0.5f; p.d = 1.0f; p.s = 0.9f; p.r = 1.0f;
      v.push_back(granular("gran-voices", "Granular Voices", "Granular \xc2\xb7 drifting sung vowels", 1, p, -1)); }
}

// Instruments that mostly come from sound packs (recorded); what is here is the
// synthesized stand-in used until the pack is installed.
void addMore(std::vector<Instrument>& v)
{
    using E = SoundEngine;
    auto in = [&](Instrument i, const char* cat) { i.category = cat; v.push_back(std::move(i)); };
    in(make("General", "upright-piano", "Upright Piano", "Home upright piano", E::Keys), "General");
    in(withBody(pluck("General", "nylon-guitar", "Nylon Guitar", "Classical guitar", 0.5f, 0.996f, -1), 0.15f, 100, 230, 0.4f), "General");
    in(withBody(pluck("General", "electric-bass", "Electric Bass", "Fingered electric bass", 0.45f, 0.998f, -2), 0.12f, 60, 140, 0.2f), "General");
    v.push_back(drums("General", "percussion", "Percussion", "Hand percussion: congas, bongos, shakers, bells",
        {noise("Tambourine", 0.7f, 0.25f, 7000, 1.5f), tone("Cowbell", 560, 1.0f, 0.35f, 0.1f, 0.05f, 2000, 3),
         noise("Vibraslap", 0.6f, 0.8f, 3000, 4.0f), skin(tone("Bongo High", 420, 1.05f, 0.12f)), skin(tone("Bongo Low", 300, 1.05f, 0.15f)),
         noise("Conga Mute", 0.6f, 0.04f, 1500, 2.0f, 330, 0.05f), skin(tone("Conga Open", 330, 1.05f, 0.3f)),
         skin(tone("Conga Low", 220, 1.05f, 0.35f)), tone("Agogo High", 900, 1.0f, 0.4f), tone("Agogo Low", 600, 1.0f, 0.45f),
         noise("Cabasa", 0.6f, 0.08f, 8000, 1.0f), noise("Maracas", 0.6f, 0.05f, 9000, 1.2f), noise("Guiro Short", 0.6f, 0.08f, 3500, 3.0f),
         noise("Guiro Long", 0.6f, 0.3f, 3500, 3.0f), tone("Claves", 2500, 1.0f, 0.06f), tone("Wood Block High", 1800, 1.0f, 0.05f),
         tone("Wood Block Low", 1200, 1.0f, 0.06f), tone("Triangle Mute", 4200, 1.0f, 0.1f), tone("Triangle Open", 4200, 1.0f, 1.5f)}));
    // Orchestra
    auto patch = [](float a, float r, float cutoff, float saw, float square, int unison, float detune) {
        SynthPatch p; p.a = a; p.d = 0.6f; p.s = 0.85f; p.r = r; p.cutoff = cutoff; p.resonance = 0.6f; p.envAmount = 0.6f;
        p.saw = saw; p.square = square; p.unison = unison; p.detune = detune; p.fa = a; p.fd = 0.8f; p.fs = 0.7f; p.fr = r;
        return p;
    };
    auto orch = [&](const char* id, const char* name, const char* desc, SynthPatch p, int oct) {
        auto i = synth(id, name, desc, E::Analog, std::move(p), oct);
        i.category = "Orchestra";
        v.push_back(std::move(i));
    };
    orch("strings", "String Section", "Violins and cellos together", patch(0.35f, 0.6f, 1800, 1, 0, 3, 14), 0);
    orch("cello-section", "Cello Section", "Cellos together", patch(0.3f, 0.5f, 1200, 1, 0, 3, 12), -1);
    orch("staccato-strings", "Staccato Strings", "Short bowed notes", patch(0.01f, 0.12f, 1600, 1, 0, 3, 12), -1);
    orch("violin", "Violin", "Solo violin", patch(0.12f, 0.3f, 2400, 1, 0, 1, 0), 0);
    orch("cello", "Cello", "Solo cello", patch(0.12f, 0.35f, 1500, 1, 0, 1, 0), -1);
    orch("contrabass", "Contrabass", "Orchestral double bass", patch(0.12f, 0.35f, 700, 1, 0, 1, 0), -2);
    orch("french-horn", "French Horn", "Warm orchestral horn", patch(0.08f, 0.3f, 700, 0.6f, 0.5f, 1, 0), -1);
    orch("trombone", "Trombone", "Tenor trombone", patch(0.05f, 0.25f, 1000, 1, 0.2f, 1, 0), -1);
    orch("tuba", "Tuba", "Low brass", patch(0.06f, 0.25f, 450, 0.6f, 0.6f, 1, 0), -2);
    orch("trumpet", "Trumpet", "Bright brass", patch(0.03f, 0.2f, 2200, 1, 0.1f, 1, 0), 0);
    orch("tenor-sax", "Tenor Saxophone", "Breathy jazz saxophone", patch(0.04f, 0.2f, 1600, 0.8f, 0.4f, 1, 0), -1);
    { auto i = pipe("Orchestra", "flute", "Flute", "Concert flute", 0.3f, 0.33f, 1); v.push_back(i); }
    { auto i = pipe("Orchestra", "clarinet", "Clarinet", "Woody reed", 0.15f, 0.4f, 0); v.push_back(i); }
    { auto i = pipe("Orchestra", "recorder", "Recorder", "Wooden recorder", 0.25f, 0.34f, 1); v.push_back(i); }
    in(withBody(pluck("Orchestra", "harp", "Harp", "Concert harp", 0.55f, 0.999f), 0.3f, 110, 250, 0.3f), "Orchestra");
    in(bar("Orchestra", "timpani", "Timpani", "Kettle drums", {1, 1.5f, 1.99f, 2.44f}, {1, .5f, .3f, .15f}, 2.5f, 0.0f, 3.0f, 0.4f, -2, 0.6f), "Orchestra");
    in(bar("Orchestra", "xylophone", "Xylophone", "Rosewood bars", {1, 3.0f, 6.0f}, {1, .3f, .1f}, 0.6f, 0.0f, 0.4f, 0.08f, 1, 1.0f), "Orchestra");
    in(bar("Orchestra", "tubular-bells", "Tubular Bells", "Orchestral chimes", {1, 2.76f, 5.4f, 8.9f}, {1, .5f, .3f, .15f}, 6.0f, 0.0f, 0.6f, 1.0f, 0, 0.3f), "Orchestra");
    // World
    { SynthPatch p; p.harmonics = {1, 0.8f, 0.7f, 0.5f, 0.45f, 0.3f, 0.25f, 0.2f, 0.15f, 0.1f}; p.a = 0.05f; p.d = 0.2f; p.s = 1.0f; p.r = 0.15f;
      auto i = synth("harmonium", "Harmonium", "Hand-pumped reed organ \xc2\xb7 India", E::Additive, p); i.category = "World"; v.push_back(i); }
    { auto i = pipe("World", "ocarina", "Ocarina", "Clay vessel flute \xc2\xb7 South America", 0.2f, 0.36f, 1); v.push_back(i); }
    orch("bagpipe", "Bagpipe", "Chanter with drones \xc2\xb7 Europe", patch(0.03f, 0.15f, 2600, 0.5f, 0.6f, 1, 0), 0);
    v.back().category = "World";
    orch("erhu", "Erhu", "Two-string bowed fiddle \xc2\xb7 China", patch(0.1f, 0.3f, 2800, 1, 0, 1, 0), 0);
    v.back().category = "World";
    { auto i = pipe("World", "daegeum", "Daegeum", "Large bamboo flute \xc2\xb7 Korea", 0.45f, 0.3f, 0); v.push_back(i); }
    in(bar("World", "steel-drum", "Steel Drum", "Tuned oil drum \xc2\xb7 Trinidad and Tobago", {1, 2.0f, 3.0f, 4.1f}, {1, .6f, .3f, .1f}, 1.2f, 0.0f, 0.5f, 0.15f, 0, 0.7f), "World");
    in(withBody(pluck("World", "banjo", "Banjo", "Bright drum-headed lute \xc2\xb7 North America", 0.9f, 0.993f, -1), 0.2f, 300, 700, 0.5f), "World");
    in(withBody(pluck("World", "ukulele", "Ukulele", "Small four-string guitar \xc2\xb7 Hawaii", 0.6f, 0.994f), 0.15f, 220, 450, 0.4f), "World");
    orch("harmonica", "Harmonica", "Diatonic mouth harp", patch(0.03f, 0.15f, 2200, 0.3f, 0.8f, 1, 0), 0);
    v.back().category = "World";
    in(withBody(pluck("World", "gayageum", "Gayageum", "Silk-string zither \xc2\xb7 Korea", 0.8f, 0.997f), 0.15f, 200, 450, 0.35f), "World");
    in(withBody(pluck("World", "baglama", "Baglama", "Long-neck lute (saz) \xc2\xb7 Turkey", 0.85f, 0.997f), 0.12f, 250, 600, 0.35f), "World");
    in(drums("Indonesia", "rebana", "Rebana", "Frame drum \xc2\xb7 Malay and Islamic music",
          {skin(tone("Dung", 110, 1.4f, 0.5f)), noise("Tak", 0.8f, 0.04f, 3000, 2.0f, 500, 0.04f), noise("Pak", 0.7f, 0.05f, 2200, 1.8f, 380, 0.05f),
           noise("Mute", 0.5f, 0.02f, 2500, 2.0f), noise("Bass Mute", 0.5f, 0.03f, 900, 1.5f, 200, 0.04f)}), "Indonesia");
}

std::vector<Instrument> build()
{
    std::vector<Instrument> v;
    // General
    v.push_back(make("General", "piano", "Grand Piano", "Acoustic concert piano", SoundEngine::Keys));
    v.push_back(make("General", "epiano", "Electric Piano", "Tine electric piano", SoundEngine::EPiano));
    v.push_back(make("General", "lead", "Synth Lead", "Bright saw lead", SoundEngine::Saw));
    v.push_back(make("General", "pad", "Warm Pad", "Slow analog pad", SoundEngine::Pad, -1));
    v.push_back(make("General", "bass", "Synth Bass", "Filtered saw bass", SoundEngine::Bass, -2));
    { auto g = pluck("General", "eguitar", "Electric Guitar", "Plays through the Amp Rig", 0.95f, 0.998f, -1); g.ampRig = true; v.push_back(g); }
    v.push_back(withBody(pluck("General", "aguitar", "Acoustic Guitar", "Steel-string acoustic", 0.7f, 0.997f, -1), 0.13f, 100, 220, 0.35f));
    v.push_back(drums("General", "drums", "Drum Kit", "Kick, snare, hats, clap, tom",
        {tone("Kick", 55, 3.0f, 0.35f, 0.15f, 0.01f, 4000), tone("Snare", 185, 1.3f, 0.12f, 0.8f, 0.17f, 3200, 0.8f),
         noise("Hat", 0.6f, 0.045f, 8500, 1.2f), noise("Open Hat", 0.55f, 0.32f, 8000, 1.0f),
         noise("Clap", 0.9f, 0.14f, 1500, 1.5f), tone("Tom", 110, 1.5f, 0.3f, 0.1f, 0.02f, 2000),
         // more rows (the recorded kit plays them; these are the synthesized fallbacks)
         tone("Low Tom", 75, 1.5f, 0.4f, 0.1f, 0.02f, 1500), noise("Crash", 0.7f, 1.6f, 6000, 0.6f),
         noise("Ride", 0.4f, 1.2f, 7000, 2.5f, 480, 0.6f), tone("Ride Bell", 620, 1.0f, 0.8f, 0.2f, 0.4f, 6000, 2),
         noise("Rim Click", 0.6f, 0.025f, 2200, 3.0f, 900, 0.03f), noise("Pedal Hat", 0.4f, 0.06f, 7500, 1.5f),
         tone("Cowbell", 560, 1.0f, 0.35f, 0.1f, 0.05f, 2000, 3), noise("Splash", 0.6f, 0.7f, 7000, 0.8f)}));
    addSynths(v);
    addMore(v);
    // Indonesia
    // Gamelan: physical models. Bars use measured-style free-bar mode ratios; kettles
    // (bonang, kenong, talempong) and gongs have their own, denser mode sets.
    v.push_back(bar("Indonesia", "saron", "Saron", "Metallophone \xc2\xb7 Javanese gamelan",
        {1, 2.71f, 2.76f, 5.4f, 8.93f}, {1, .25f, .3f, .22f, .08f}, 2.4f, 2.5f, 0.7f, 0.12f));
    v.push_back(bar("Indonesia", "peking", "Saron Peking", "High metallophone \xc2\xb7 Javanese gamelan",
        {1, 2.76f, 5.4f, 8.9f}, {1, .45f, .2f, .06f}, 1.7f, 3.0f, 0.5f, 0.1f, 1));
    v.push_back(bar("Indonesia", "bonang", "Bonang", "Kettle-gong row \xc2\xb7 Javanese gamelan",
        {1, 1.52f, 2.0f, 2.48f, 3.12f, 4.1f}, {1, .2f, .3f, .1f, .12f, .05f}, 1.6f, 1.5f, 1.2f, 0.2f, 1, 0.4f));
    { auto g = bar("Indonesia", "gender", "Gender", "Soft bronze keys \xc2\xb7 Javanese gamelan",
        {1, 2.76f, 5.1f, 8.4f}, {1, .2f, .06f, .02f}, 4.5f, 1.2f, 2.5f, 0.3f, 0, 0.7f); v.push_back(g); }
    v.push_back(bar("Indonesia", "kenong", "Kenong", "Large kettle gong \xc2\xb7 Javanese gamelan",
        {1, 1.48f, 2.02f, 2.7f, 3.4f}, {1, .3f, .22f, .1f, .05f}, 3.8f, 1.2f, 2.0f, 0.6f, 0, 0.35f));
    v.push_back(gongModel("Indonesia", "kempul", "Kempul", "Hanging gong \xc2\xb7 Javanese gamelan",
        {1, 1.42f, 2.1f, 2.9f, 3.6f, 4.5f}, {1, .4f, .3f, .15f, .08f, .04f}, 7.0f, 1.0f, 3.0f, 0.006f, 0.3f, -1));
    v.push_back(gongModel("Indonesia", "gong", "Gong Ageng", "Great gong \xc2\xb7 Javanese gamelan",
        {1, 1.5f, 2.04f, 2.9f, 3.48f, 4.12f, 5.2f}, {1, .3f, .4f, .15f, .08f, .05f, .03f}, 16.0f, 0.9f, 4.0f, 0.012f, 0.6f, -2));
    v.push_back(drums("Indonesia", "kendang", "Kendang", "Hand drums \xc2\xb7 Java and Sunda",
        {skin(tone("Dhah", 92, 1.6f, 0.45f, 0.1f, 0.02f, 1500)), noise("Tak", 0.8f, 0.035f, 2600, 2.0f, 420, 0.04f),
         skin(tone("Tung", 210, 1.15f, 0.3f)), noise("Ket", 0.5f, 0.03f, 3500, 2.0f, 520, 0.05f),
         skin(tone("Dlang", 150, 1.3f, 0.35f)), skin(tone("Lung", 120, 1.4f, 0.4f)), skin(tone("Tong", 180, 1.2f, 0.3f)),
         skin(tone("Dhung", 240, 1.1f, 0.25f))}));
    v.push_back(bar("Indonesia", "demung", "Demung", "Low saron \xc2\xb7 Javanese gamelan",
        {1, 2.71f, 2.76f, 5.4f}, {1, .22f, .25f, .15f}, 3.2f, 2.0f, 0.9f, 0.15f, -1));
    v.push_back(bar("Indonesia", "slenthem", "Slenthem", "Low bronze keys over tubes \xc2\xb7 Javanese gamelan",
        {1, 2.76f, 5.1f}, {1, .12f, .03f}, 6.0f, 0.9f, 3.0f, 0.4f, -1, 0.8f));
    v.push_back(bar("Indonesia", "gambang", "Gambang", "Wooden xylophone \xc2\xb7 Javanese gamelan",
        {1, 3.9f, 9.1f}, {1, .3f, .08f}, 0.45f, 0.0f, 0.6f, 0.08f, 0, 1.0f));
    v.push_back(drums("Indonesia", "kethuk", "Kethuk and Kempyang", "Small kettle gongs that mark the beat \xc2\xb7 Javanese gamelan",
        {tone("Kethuk", 290, 1.0f, 0.9f), tone("Kempyang", 1050, 1.0f, 0.7f), tone("Kethuk Damped", 290, 1.0f, 0.12f),
         tone("Kempyang Damped", 1050, 1.0f, 0.1f)}));
    v.push_back(pipe("Indonesia", "suling", "Suling", "Bamboo flute \xc2\xb7 Sunda and Java", 0.35f, 0.32f, 1));
    v.push_back(withBody(pluck("Indonesia", "kacapi", "Kacapi", "Zither \xc2\xb7 Sunda", 0.6f, 0.9965f), 0.18f, 180, 420, 0.35f));
    v.push_back(withBody(pluck("Indonesia", "kacapi-rincik", "Kacapi Rincik", "Small zither \xc2\xb7 Sunda", 0.7f, 0.996f), 0.15f, 320, 760, 0.3f));
    v.push_back(withBody(pluck("Indonesia", "sasando", "Sasando", "Palm-leaf tube harp \xc2\xb7 Rote, NTT", 0.5f, 0.9985f), 0.3f, 140, 300, 0.45f));
    // Sape': bright metal strings over a long hollow carved body (two low wood resonances).
    v.push_back(withBody(pluck("Indonesia", "sape", "Sape'", "Boat lute \xc2\xb7 Dayak, Kalimantan", 0.84f, 0.9986f), 0.13f, 245, 610, 0.24f));
    { auto a = metal("Indonesia", "angklung", "Angklung", "Shaken bamboo \xc2\xb7 Sunda", {1, 2, 4.1f}, {1, .6f, .15f}, 0.35f, 0.0f, 0.004f); a.engine = SoundEngine::Angklung; v.push_back(a); }
    // Kolintang and jegog: struck-bar models matched to recorded wooden and bamboo bars,
    // which are almost a pure fundamental (overtones 30 dB down) and ring for about a second.
    v.push_back(bar("Indonesia", "kolintang", "Kolintang", "Wooden xylophone \xc2\xb7 Minahasa",
        {1, 3.93f, 9.2f, 15.5f}, {1, .45f, .15f, .05f}, 1.1f, 0.0f, 0.55f, 0.12f, 0, 0.8f));
    v.push_back(metal("Indonesia", "talempong", "Talempong", "Small kettle gongs \xc2\xb7 Minangkabau", {1, 1.58f, 2.3f, 3.4f}, {1, .3f, .25f, .1f}, 1.3f, 2.0f, 0.002f, 1));
    v.push_back(bar("Indonesia", "jegog", "Jegog", "Giant bamboo tubes \xc2\xb7 Bali",
        {1, 2.95f, 5.2f, 7.6f}, {1, .06f, .02f, .008f}, 3.0f, 2.5f, 3.5f, 0.6f, -1, 1.0f));
    v.push_back(metal("Indonesia", "rindik", "Rindik", "Bamboo xylophone \xc2\xb7 Bali", {1, 3.1f, 6.2f}, {1, .25f, .06f}, 0.6f, 0.4f, 0.003f));
    // Tifa: one skin on a long hourglass body, played by hand: the open strokes ring with
    // the skin's modes and a short hand noise, the muted stroke is pressed down at once.
    v.push_back(drums("Indonesia", "tifa", "Tifa", "Hourglass drum \xc2\xb7 Papua and Maluku",
        {skin(tone("Low", 95, 1.25f, 0.6f, 0.15f, 0.02f, 1500, 1)), noise("Slap", 0.9f, 0.05f, 2400, 1.2f, 330, 0.07f),
         skin(tone("Mid", 190, 1.1f, 0.4f, 0.12f, 0.02f, 2500, 1)), noise("Rim", 0.5f, 0.03f, 4500, 2.0f, 800, 0.04f),
         skin(tone("Muted", 190, 1.05f, 0.09f, 0.25f, 0.02f, 2000, 1))}));
    // World
    v.push_back(pluck("World", "koto", "Koto", "13-string zither \xc2\xb7 Japan", 0.85f, 0.997f));
    v.push_back(pluck("World", "guzheng", "Guzheng", "Plucked zither \xc2\xb7 China", 0.8f, 0.998f));
    v.push_back(withBody(pluck("World", "oud", "Oud", "Fretless lute \xc2\xb7 Arabic", 0.55f, 0.996f, -1), 0.15f, 120, 280, 0.4f));
    v.push_back(pluck("World", "qanun", "Qanun", "Plucked zither \xc2\xb7 Arabic and Turkish", 0.9f, 0.997f));
    v.push_back(pluck("World", "sitar", "Sitar", "Buzzing lute \xc2\xb7 India", 0.95f, 0.999f, -1));
    v.push_back(pluck("World", "kora", "Kora", "Harp-lute \xc2\xb7 West Africa", 0.7f, 0.998f));
    v.push_back(pipe("World", "shakuhachi", "Shakuhachi", "Bamboo flute \xc2\xb7 Japan", 0.6f, 0.28f));
    v.push_back(pipe("World", "ney", "Ney", "Reed flute \xc2\xb7 Arabic and Turkish", 0.7f, 0.26f));
    v.push_back(pipe("World", "bansuri", "Bansuri", "Bamboo flute \xc2\xb7 India", 0.4f, 0.32f));
    v.push_back(drums("World", "darbuka", "Darbuka", "Goblet drum \xc2\xb7 Middle East",
        {skin(tone("Doum", 95, 1.4f, 0.4f)), noise("Tek", 0.8f, 0.05f, 4200, 2.0f, 1100, 0.05f), noise("Ka", 0.7f, 0.04f, 3000, 2.0f),
         skin(tone("Doum 2", 85, 1.5f, 0.5f)), noise("Tek 2", 0.7f, 0.06f, 3800, 2.0f, 1000, 0.05f), noise("Flick", 0.5f, 0.03f, 5000, 2.0f),
         noise("Scrape", 0.3f, 0.2f, 3000, 1.0f)}));
    v.push_back(drums("World", "tabla", "Tabla", "Drum pair \xc2\xb7 India",
        {skin(tone("Ge", 70, 1.8f, 0.6f)), tone("Na", 520, 1.0f, 0.35f, 0.3f, 0.02f, 3000, 2), tone("Tin", 400, 1.0f, 0.25f),
         noise("Ke", 0.6f, 0.03f, 2500, 1.5f), skin(tone("Ge Open", 65, 2.0f, 1.2f)), tone("Na Open", 520, 1.0f, 0.8f, 0.3f, 0.02f, 3000, 2),
         noise("Te", 0.5f, 0.03f, 3200, 1.5f), tone("Tas", 450, 0.9f, 0.5f), noise("Re", 0.5f, 0.04f, 2800, 1.5f),
         skin(tone("Dhe", 75, 1.6f, 0.4f)), skin(tone("Duggi", 60, 2.0f, 0.9f))}));
    v.push_back(metal("World", "kalimba", "Kalimba", "Thumb piano \xc2\xb7 Africa", {1, 5.9f, 12.1f}, {1, .15f, .04f}, 1.6f, 0.0f, 0.002f, 1));
    v.push_back(metal("World", "handpan", "Handpan", "Steel tongue drum", {1, 2, 3.01f}, {1, .3f, .15f}, 3.0f, 0.6f, 0.01f));
    // Found sound
    v.push_back(metal("Found Sound", "water", "Water Drops", "Drops into a bowl", {1, 2.3f}, {1, .2f}, 0.25f, 0.0f, 0.001f, 1));
    v.push_back(metal("Found Sound", "glass", "Glass Harp", "Rubbed wine glasses", {1, 2.01f, 3.02f}, {1, .2f, .05f}, 5.0f, 0.4f, 0.15f, 1));
    { auto w = make("Found Sound", "wind", "Wind", "Gusting wind", SoundEngine::Noise); w.q = 4; v.push_back(w); }
    { auto w = make("Found Sound", "whisper", "Whisper", "Breathy human whisper", SoundEngine::Noise); w.q = 3; v.push_back(w); }
    v.push_back(metal("Found Sound", "stone", "Stones", "Pebbles clicked together", {1, 2.6f, 4.3f}, {1, .6f, .4f}, 0.06f, 0.0f, 0.0005f, 1));
    v.push_back(metal("Found Sound", "bamboo", "Bamboo Tubes", "Stamped bamboo tubes", {1, 2.4f}, {1, .2f}, 0.5f, 0.0f, 0.002f, -1));
    v.push_back(metal("Found Sound", "plates", "Plates and Cups", "Struck kitchen ceramics", {1, 2.13f, 3.9f, 5.8f}, {1, .6f, .4f, .2f}, 0.6f, 0.0f, 0.001f, 1));
    v.push_back(metal("Found Sound", "bowl", "Singing Bowl", "Tibetan bowl, long ring", {1, 2.71f, 5.04f}, {1, .5f, .2f}, 8.0f, 1.5f, 0.03f));
    // Vocals (simple formant voice here; text-to-singing arrives in Phase 3)
    // Singing voices: lyrics on the notes are sung (Bahasa Indonesia spelling). Styles
    // differ in glide (luk), scoop, turns to the upper note (gregel, cengkok) and vibrato.
    auto sing = [&](Instrument i, float porta, float scoop, float gregel, int turns, float breath, int singers = 1) {
        i.portamento = porta; i.scoop = scoop; i.gregel = gregel; i.gregelTurns = turns; i.breath = breath; i.singers = singers;
        v.push_back(std::move(i));
    };
    sing(voice("vpopf", "Pop Vocal (female)", "Text to singing \xc2\xb7 Indonesian pop, bright", 1.17f, 5.5f, 0.010f), 0.07f, 35, 0, 1, 0.25f);
    sing(voice("vpopm", "Pop Vocal (male)", "Text to singing \xc2\xb7 Indonesian pop, warm", 1.0f, 5.2f, 0.009f, -1), 0.07f, 35, 0, 1, 0.22f);
    sing(voice("sinden", "Sinden", "Javanese gamelan voice \xc2\xb7 luk and gregel", 1.2f, 4.6f, 0.016f), 0.22f, 0, 0.75f, 1, 0.15f);
    sing(voice("vdangdut", "Dangdut Vocal", "Cengkok ornaments", 1.15f, 6.5f, 0.016f), 0.1f, 20, 0.6f, 2, 0.2f);
    sing(voice("mawwal", "Mawwal", "Arabic melismatic singing", 1.0f, 6.0f, 0.014f, -1), 0.15f, 15, 0.55f, 2, 0.15f);
    sing(voice("choir", "Choir", "Ensemble, three singers", 1.08f, 5.0f, 0.007f, -1), 0.05f, 20, 0, 1, 0.3f, 3);
    sing(voice("dalang", "Dalang Suluk", "Puppet-master chant, low male", 0.92f, 4.5f, 0.022f, -1), 0.2f, 0, 0.3f, 1, 0.2f);
    return v;
}

} // namespace

const std::vector<Instrument>& instrumentLibrary()
{
    static const std::vector<Instrument> lib = build();
    return lib;
}

const Instrument* synthesizedInstrument(std::string_view id)
{
    for (const auto& i : instrumentLibrary())
        if (i.id == id) return &i;
    return nullptr;
}

const Instrument* findInstrument(std::string_view id)
{
    const Instrument* synth = synthesizedInstrument(id);
    if (!synth) return nullptr;
    if (const Instrument* rec = SoundLibrary::get().instrument(id)) return rec;
    return synth;
}

const Instrument& instrumentOrDefault(std::string_view id)
{
    const Instrument* i = findInstrument(id);
    return i ? *i : *findInstrument(instrumentLibrary().front().id);
}

std::vector<std::string> instrumentCategories()
{
    std::vector<std::string> cats;
    for (const auto& i : instrumentLibrary())
        if (std::find(cats.begin(), cats.end(), i.category) == cats.end()) cats.push_back(i.category);
    return cats;
}

} // namespace ohm
