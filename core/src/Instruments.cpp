#include "ohm/Instruments.h"

#include <algorithm>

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
         noise("Clap", 0.9f, 0.14f, 1500, 1.5f), tone("Tom", 110, 1.5f, 0.3f, 0.1f, 0.02f, 2000)}));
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
         skin(tone("Tung", 210, 1.15f, 0.3f)), noise("Ket", 0.5f, 0.03f, 3500, 2.0f, 520, 0.05f)}));
    v.push_back(pipe("Indonesia", "suling", "Suling", "Bamboo flute \xc2\xb7 Sunda and Java", 0.35f, 0.32f, 1));
    v.push_back(withBody(pluck("Indonesia", "kacapi", "Kacapi", "Zither \xc2\xb7 Sunda", 0.6f, 0.9965f), 0.18f, 180, 420, 0.35f));
    v.push_back(withBody(pluck("Indonesia", "sasando", "Sasando", "Palm-leaf tube harp \xc2\xb7 Rote, NTT", 0.5f, 0.9985f), 0.3f, 140, 300, 0.45f));
    v.push_back(withBody(pluck("Indonesia", "sape", "Sape'", "Boat lute \xc2\xb7 Dayak, Kalimantan", 0.8f, 0.998f), 0.12f, 210, 520, 0.3f));
    { auto a = metal("Indonesia", "angklung", "Angklung", "Shaken bamboo \xc2\xb7 Sunda", {1, 2, 4.1f}, {1, .6f, .15f}, 0.35f, 0.0f, 0.004f); a.engine = SoundEngine::Angklung; v.push_back(a); }
    v.push_back(metal("Indonesia", "kolintang", "Kolintang", "Wooden xylophone \xc2\xb7 Minahasa", {1, 3.93f, 9.2f}, {1, .3f, .08f}, 0.5f, 0.0f));
    v.push_back(metal("Indonesia", "talempong", "Talempong", "Small kettle gongs \xc2\xb7 Minangkabau", {1, 1.58f, 2.3f, 3.4f}, {1, .3f, .25f, .1f}, 1.3f, 2.0f, 0.002f, 1));
    v.push_back(metal("Indonesia", "jegog", "Jegog", "Giant bamboo tubes \xc2\xb7 Bali", {1, 2.9f, 5.8f}, {1, .2f, .05f}, 1.4f, 1.5f, 0.004f, -1));
    v.push_back(drums("Indonesia", "tifa", "Tifa", "Hourglass drum \xc2\xb7 Papua and Maluku",
        {skin(tone("Low", 80, 1.4f, 0.45f)), noise("Slap", 0.8f, 0.06f, 1800, 1.5f, 300, 0.06f), skin(tone("Mid", 160, 1.2f, 0.25f)),
         noise("Rim", 0.4f, 0.03f, 4000, 2.0f, 700, 0.04f)}));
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
        {skin(tone("Doum", 95, 1.4f, 0.4f)), noise("Tek", 0.8f, 0.05f, 4200, 2.0f, 1100, 0.05f), noise("Ka", 0.7f, 0.04f, 3000, 2.0f)}));
    v.push_back(drums("World", "tabla", "Tabla", "Drum pair \xc2\xb7 India",
        {skin(tone("Ge", 70, 1.8f, 0.6f)), tone("Na", 520, 1.0f, 0.35f, 0.3f, 0.02f, 3000, 2), tone("Tin", 400, 1.0f, 0.25f),
         noise("Ke", 0.6f, 0.03f, 2500, 1.5f)}));
    v.push_back(metal("World", "kalimba", "Kalimba", "Thumb piano \xc2\xb7 Africa", {1, 5.9f, 12.1f}, {1, .15f, .04f}, 1.6f, 0.0f, 0.002f, 1));
    v.push_back(metal("World", "handpan", "Handpan", "Steel tongue drum", {1, 2, 3.01f}, {1, .3f, .15f}, 3.0f, 0.6f, 0.01f));
    // Found sound
    v.push_back(metal("Found Sound", "water", "Water Drops", "Drops into a bowl", {1, 2.3f}, {1, .2f}, 0.25f, 0.0f, 0.001f, 1));
    v.push_back(metal("Found Sound", "glass", "Glass Harp", "Rubbed wine glasses", {1, 2.01f, 3.02f}, {1, .2f, .05f}, 5.0f, 0.4f, 0.15f, 1));
    { auto w = make("Found Sound", "wind", "Wind", "Wind through bamboo", SoundEngine::Noise); w.q = 4; v.push_back(w); }
    { auto w = make("Found Sound", "whisper", "Whisper", "Breathy human whisper", SoundEngine::Noise); w.q = 3; v.push_back(w); }
    v.push_back(metal("Found Sound", "stone", "Stones", "Pebbles clicked together", {1, 2.6f, 4.3f}, {1, .6f, .4f}, 0.06f, 0.0f, 0.0005f, 1));
    v.push_back(metal("Found Sound", "bamboo", "Bamboo Tubes", "Stamped bamboo tubes", {1, 2.4f}, {1, .2f}, 0.5f, 0.0f, 0.002f, -1));
    v.push_back(metal("Found Sound", "plates", "Plates and Cups", "Struck kitchen ceramics", {1, 2.13f, 3.9f, 5.8f}, {1, .6f, .4f, .2f}, 0.6f, 0.0f, 0.001f, 1));
    v.push_back(metal("Found Sound", "bowl", "Singing Bowl", "Tibetan bowl, long ring", {1, 2.71f, 5.04f}, {1, .5f, .2f}, 8.0f, 1.5f, 0.03f));
    // Vocals (simple formant voice here; text-to-singing arrives in Phase 3)
    v.push_back(voice("vpopf", "Pop Vocal (female)", "Text to singing, bright", 1.17f, 5.5f, 0.012f));
    v.push_back(voice("vpopm", "Pop Vocal (male)", "Text to singing, warm", 1.0f, 5.2f, 0.010f, -1));
    v.push_back(voice("sinden", "Sinden", "Javanese gamelan voice, luk and gregel", 1.2f, 4.8f, 0.020f));
    v.push_back(voice("vdangdut", "Dangdut Vocal", "Cengkok ornaments", 1.15f, 6.5f, 0.018f));
    v.push_back(voice("mawwal", "Mawwal", "Arabic melismatic singing", 1.0f, 6.0f, 0.015f, -1));
    v.push_back(voice("choir", "Choir", "Ensemble aah and ooh", 1.08f, 5.0f, 0.008f, -1));
    v.push_back(voice("dalang", "Dalang Suluk", "Puppet-master chant, low male", 0.92f, 4.5f, 0.025f, -1));
    return v;
}

} // namespace

const std::vector<Instrument>& instrumentLibrary()
{
    static const std::vector<Instrument> lib = build();
    return lib;
}

const Instrument* findInstrument(std::string_view id)
{
    for (const auto& i : instrumentLibrary())
        if (i.id == id) return &i;
    return nullptr;
}

const Instrument& instrumentOrDefault(std::string_view id)
{
    const Instrument* i = findInstrument(id);
    return i ? *i : instrumentLibrary().front();
}

std::vector<std::string> instrumentCategories()
{
    std::vector<std::string> cats;
    for (const auto& i : instrumentLibrary())
        if (std::find(cats.begin(), cats.end(), i.category) == cats.end()) cats.push_back(i.category);
    return cats;
}

} // namespace ohm
