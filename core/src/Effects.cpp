#include "ohm/Effects.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ohm {

namespace {
constexpr double kPi = 3.141592653589793;
constexpr double kTwoPi = 6.283185307179586;

// ---------------------------------------------------------------- catalog

FxParamInfo num(const char* id, const char* name, float min, float max, float def, const char* unit = "")
{
    FxParamInfo p;
    p.id = id; p.name = name; p.min = min; p.max = max; p.def = def; p.unit = unit;
    return p;
}
FxParamInfo choice(const char* id, const char* name, std::vector<std::string> choices, int def = 0)
{
    FxParamInfo p;
    p.id = id; p.name = name; p.min = 0; p.max = static_cast<float>(choices.size() - 1); p.def = static_cast<float>(def);
    p.choices = std::move(choices);
    return p;
}

const std::vector<std::string>& ampModels()
{
    static const std::vector<std::string> m{"Clean Amp", "Bright Clean Amp", "Crunch Amp", "Classic Rock Amp",
                                            "High Gain Amp", "Modern High Gain Amp", "Bass Amp", "Acoustic Amp"};
    return m;
}
const std::vector<std::string>& cabinetModels()
{
    static const std::vector<std::string> m{"1x12 Open Back", "2x12 Open Back", "4x12 Closed Back", "Bass 4x10", "Bass 1x15", "Acoustic Body"};
    return m;
}

std::vector<FxInfo> buildCatalog()
{
    std::vector<FxInfo> c;
    auto add = [&](const char* id, const char* name, const char* cat, const char* desc, std::vector<FxParamInfo> params) {
        c.push_back({id, name, cat, desc, std::move(params)});
    };
    add("gate", "Noise Gate", "Dynamics", "Silences hiss and hum between notes",
        {num("threshold", "Threshold", -90, -20, -60, "dB"), num("release", "Release", 10, 500, 80, "ms")});
    add("compressor", "Compressor", "Dynamics", "Evens out the level",
        {num("threshold", "Threshold", -40, 0, -18, "dB"), num("ratio", "Ratio", 1, 20, 4), num("attack", "Attack", 0.1f, 100, 10, "ms"),
         num("release", "Release", 10, 1000, 120, "ms"), num("makeup", "Makeup", 0, 24, 4, "dB"), num("mix", "Mix", 0, 1, 1, "%")});
    add("eq", "EQ", "EQ", "Low cut, three bands and high cut",
        {num("lowcut", "Low Cut", 20, 400, 20, "Hz"), num("low", "Low", -15, 15, 0, "dB"), num("midfreq", "Mid Freq", 200, 5000, 1000, "Hz"),
         num("mid", "Mid", -15, 15, 0, "dB"), num("high", "High", -15, 15, 0, "dB"), num("highcut", "High Cut", 2000, 20000, 20000, "Hz")});
    add("boost", "Boost", "Drive", "Clean level boost with tone",
        {num("gain", "Gain", 0, 24, 6, "dB"), num("tone", "Tone", -1, 1, 0)});
    add("overdrive", "Overdrive", "Drive", "Warm, mid-forward breakup",
        {num("drive", "Drive", 0, 1, 0.5f), num("tone", "Tone", 0, 1, 0.5f), num("level", "Level", -24, 6, -6, "dB")});
    add("distortion", "Distortion", "Drive", "Tight, hard-clipped distortion",
        {num("drive", "Drive", 0, 1, 0.6f), num("tone", "Tone", 0, 1, 0.5f), num("level", "Level", -24, 6, -10, "dB")});
    add("fuzz", "Fuzz", "Drive", "Thick, buzzy fuzz",
        {num("fuzz", "Fuzz", 0, 1, 0.7f), num("tone", "Tone", 0, 1, 0.5f), num("level", "Level", -24, 6, -12, "dB")});
    add("wah", "Wah", "Filter", "Sweeping resonant filter: pedal position or auto",
        {num("position", "Position", 0, 1, 0.5f), choice("mode", "Mode", {"Pedal", "Auto"}, 0), num("sensitivity", "Sensitivity", 0, 1, 0.5f),
         num("resonance", "Resonance", 0, 1, 0.6f)});
    add("amp", "Amp", "Amp", "Guitar, bass and acoustic amps",
        {choice("model", "Model", ampModels(), 2), num("gain", "Gain", 0, 1, 0.5f), num("bass", "Bass", 0, 1, 0.5f), num("middle", "Middle", 0, 1, 0.5f),
         num("treble", "Treble", 0, 1, 0.5f), num("presence", "Presence", 0, 1, 0.5f), num("master", "Master", 0, 1, 0.5f)});
    add("cabinet", "Cabinet", "Amp", "Speaker cabinet with a microphone",
        {choice("model", "Cabinet", cabinetModels(), 2), choice("mic", "Mic", {"Close", "Edge", "Room"}, 0), num("level", "Level", -24, 12, 0, "dB")});
    add("chorus", "Chorus", "Modulation", "Shimmering doubled sound",
        {num("rate", "Rate", 0.05f, 5, 0.8f, "Hz"), num("depth", "Depth", 0, 1, 0.5f), num("mix", "Mix", 0, 1, 0.5f, "%")});
    add("flanger", "Flanger", "Modulation", "Jet-like sweep",
        {num("rate", "Rate", 0.05f, 5, 0.3f, "Hz"), num("depth", "Depth", 0, 1, 0.7f), num("feedback", "Feedback", -0.95f, 0.95f, 0.6f),
         num("mix", "Mix", 0, 1, 0.5f, "%")});
    add("phaser", "Phaser", "Modulation", "Swirling phase sweep",
        {num("rate", "Rate", 0.05f, 5, 0.5f, "Hz"), num("depth", "Depth", 0, 1, 0.7f), num("feedback", "Feedback", 0, 0.9f, 0.4f),
         num("mix", "Mix", 0, 1, 0.5f, "%")});
    add("tremolo", "Tremolo", "Modulation", "Pulsing volume",
        {num("rate", "Rate", 0.5f, 15, 5, "Hz"), num("depth", "Depth", 0, 1, 0.6f), choice("shape", "Shape", {"Sine", "Square"}, 0)});
    add("autopan", "Auto Pan", "Modulation", "Moves the sound left and right",
        {num("rate", "Rate", 0.05f, 10, 1, "Hz"), num("depth", "Depth", 0, 1, 0.7f)});
    add("delay", "Delay", "Time", "Echoes: digital, analog, tape or ping-pong",
        {choice("type", "Type", {"Digital", "Analog", "Tape", "Ping-Pong"}, 0),
         choice("sync", "Sync", {"Free", "1/4", "1/8 dotted", "1/8", "1/16", "1/4 dotted", "1/8 triplet"}, 0),
         num("time", "Time", 20, 2000, 350, "ms"), num("feedback", "Feedback", 0, 0.95f, 0.35f), num("tone", "Tone", 0, 1, 0.6f),
         num("mix", "Mix", 0, 1, 0.3f, "%")});
    add("reverb", "Reverb", "Time", "Room, hall, plate or spring",
        {choice("type", "Type", {"Room", "Hall", "Plate", "Spring"}, 0), num("decay", "Decay", 0.2f, 10, 1.6f, "s"),
         num("predelay", "Pre-delay", 0, 200, 15, "ms"), num("tone", "Tone", 0, 1, 0.6f), num("mix", "Mix", 0, 1, 0.3f, "%")});
    return c;
}

FxSlot slotWith(const char* id, std::vector<std::pair<std::string, double>> values, bool on = true)
{
    FxSlot s = makeFxSlot(id);
    s.on = on;
    for (const auto& [k, v] : values)
        for (auto& p : s.params) if (p.first == k) p.second = v;
    return s;
}

// ---------------------------------------------------------------- DSP blocks

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    float run(float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return static_cast<float>(y);
    }
    void reset() noexcept { z1 = z2 = 0; }
    void set(double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
    {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void lowPass(double sr, double hz, double q = 0.7071) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass(double sr, double hz, double q = 0.7071) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void bandPass(double sr, double hz, double q) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    void peak(double sr, double hz, double q, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf(double sr, double hz, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
            (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void highShelf(double sr, double hz, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
            (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
};

// One-pole low-pass for smoothing and tone.
struct OnePole {
    float a = 0, z = 0;
    void setHz(double sr, double hz) noexcept { a = static_cast<float>(std::exp(-kTwoPi * hz / sr)); }
    float run(float x) noexcept { z = x + a * (z - x); return z; }
};

// 2x oversampling around a waveshaper, against aliasing.
struct Oversampler {
    Biquad up1, up2, dn1, dn2;
    void prepare(double sr) noexcept
    {
        const double osr = 2 * sr, fc = 0.45 * sr;
        up1.lowPass(osr, fc, 0.5412); up2.lowPass(osr, fc, 1.3066); // 4th-order Butterworth
        dn1.lowPass(osr, fc, 0.5412); dn2.lowPass(osr, fc, 1.3066);
    }
    template <typename F> float run(float x, F&& shape) noexcept
    {
        const float a = up2.run(up1.run(2.0f * x)), b = up2.run(up1.run(0.0f));
        dn2.run(dn1.run(shape(a)));
        return dn2.run(dn1.run(shape(b)));
    }
    void reset() noexcept { up1.reset(); up2.reset(); dn1.reset(); dn2.reset(); }
};

// Fractional delay line.
struct DelayLine {
    std::vector<float> buf;
    size_t w = 0;
    void prepare(size_t size) { buf.assign(size + 4, 0.0f); w = 0; }
    void push(float x) noexcept { buf[w] = x; w = (w + 1) % buf.size(); }
    float read(double delay) const noexcept // samples ago (>= 1)
    {
        delay = std::clamp(delay, 1.0, static_cast<double>(buf.size() - 3));
        const double pos = static_cast<double>(w) - delay + static_cast<double>(buf.size());
        const size_t i = static_cast<size_t>(pos) % buf.size();
        const float f = static_cast<float>(pos - std::floor(pos));
        const float a = buf[i], b = buf[(i + 1) % buf.size()];
        return a + f * (b - a);
    }
    void clear() noexcept { std::fill(buf.begin(), buf.end(), 0.0f); }
};

float dbToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }

// Values that only change when a knob moves: recompute filters only then.
struct Watch {
    std::array<float, kMaxFxParams> last{};
    bool first = true;
    bool changed(const FxUnit& u) noexcept
    {
        bool c = first;
        for (size_t i = 0; i < last.size(); ++i) {
            const float v = u.params[i].load(std::memory_order_relaxed);
            if (std::fabs(v - last[i]) > 1e-7f) { c = true; last[i] = v; }
        }
        first = false;
        return c;
    }
};

// ---------------------------------------------------------------- effects

class Gate final : public FxUnit {
public:
    void prepare(double s) override { sr = s; env = 0; gain = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const float thr = dbToGain(p(0));
        const float att = static_cast<float>(std::exp(-1.0 / (0.0005 * sr))), rel = static_cast<float>(std::exp(-1.0 / (0.001 * p(1) * sr)));
        const float envRel = static_cast<float>(std::exp(-1.0 / (0.02 * sr)));
        for (int i = 0; i < n; ++i) {
            const float a = std::max(std::fabs(l[i]), std::fabs(r[i]));
            env = a > env ? a : a + envRel * (env - a);
            const float target = env > thr ? 1.0f : 0.0f;
            gain = target > gain ? target + att * (gain - target) : target + rel * (gain - target);
            l[i] *= gain; r[i] *= gain;
        }
    }
private:
    float env = 0, gain = 0;
};

class Compressor final : public FxUnit {
public:
    void prepare(double s) override { sr = s; env = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const float thr = p(0), ratio = std::max(1.0f, p(1)), makeup = dbToGain(p(4)), mix = p(5);
        const float att = static_cast<float>(std::exp(-1.0 / (0.001 * p(2) * sr))), rel = static_cast<float>(std::exp(-1.0 / (0.001 * p(3) * sr)));
        for (int i = 0; i < n; ++i) {
            const float a = std::max(std::fabs(l[i]), std::fabs(r[i]));
            const float db = a > 1e-6f ? 20.0f * std::log10(a) : -120.0f;
            // Soft knee 6 dB.
            const float over = db - thr;
            float cut = 0;
            if (over > 3.0f) cut = over * (1.0f - 1.0f / ratio);
            else if (over > -3.0f) cut = (1.0f - 1.0f / ratio) * (over + 3.0f) * (over + 3.0f) / 12.0f;
            env = cut > env ? cut + att * (env - cut) : cut + rel * (env - cut);
            const float g = dbToGain(-env) * makeup;
            l[i] = l[i] * (1 - mix) + l[i] * g * mix;
            r[i] = r[i] * (1 - mix) + r[i] * g * mix;
        }
    }
    float reductionDb() const noexcept { return env; }
private:
    float env = 0;
};

class Eq final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; for (auto& b : f) b.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            for (int ch = 0; ch < 2; ++ch) {
                auto* b = &f[static_cast<size_t>(ch * 5)];
                b[0].highPass(sr, std::max(20.0f, p(0)));
                b[1].lowShelf(sr, 110, p(1));
                b[2].peak(sr, p(2), 0.9, p(3));
                b[3].highShelf(sr, 6000, p(4));
                b[4].lowPass(sr, std::min(20000.0f, p(5)));
            }
        }
        const bool cutLow = p(0) > 21.0f, cutHigh = p(5) < 19900.0f;
        for (int i = 0; i < n; ++i) {
            float x = l[i], y = r[i];
            if (cutLow) { x = f[0].run(x); y = f[5].run(y); }
            x = f[3].run(f[2].run(f[1].run(x)));
            y = f[8].run(f[7].run(f[6].run(y)));
            if (cutHigh) { x = f[4].run(x); y = f[9].run(y); }
            l[i] = x; r[i] = y;
        }
    }
private:
    std::array<Biquad, 10> f;
    Watch watch;
};

class Boost final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            for (int ch = 0; ch < 2; ++ch) {
                lo[static_cast<size_t>(ch)].lowShelf(sr, 400, -4.0 * p(1));
                hi[static_cast<size_t>(ch)].highShelf(sr, 2500, 4.0 * p(1));
            }
        }
        const float g = dbToGain(p(0));
        for (int i = 0; i < n; ++i) {
            l[i] = hi[0].run(lo[0].run(l[i])) * g;
            r[i] = hi[1].run(lo[1].run(r[i])) * g;
        }
    }
private:
    std::array<Biquad, 2> lo, hi;
    Watch watch;
};

// Overdrive, Distortion and Fuzz share a body: input filter, gain, waveshaper
// (2x oversampled), tone and level.
class Drive final : public FxUnit {
public:
    enum class Kind { Overdrive, Distortion, Fuzz };
    explicit Drive(Kind k) : kind(k) {}
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (auto& o : os) { o.prepare(sr); o.reset(); }
        for (auto& b : pre) b.reset();
        for (auto& b : post) b.reset();
    }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            const double toneHz = 800.0 * std::pow(10.0, p(1) * 1.1); // 800 Hz .. 10 kHz
            for (int ch = 0; ch < 2; ++ch) {
                // Overdrive drives the mids (low end kept clean); fuzz takes everything.
                pre[static_cast<size_t>(ch)].highPass(sr, kind == Kind::Overdrive ? 720.0 : kind == Kind::Distortion ? 160.0 : 60.0);
                post[static_cast<size_t>(ch)].lowPass(sr, toneHz);
                dc[static_cast<size_t>(ch)].highPass(sr, 20.0);
            }
        }
        const float d = p(0);
        const float gain = kind == Kind::Overdrive ? 1.0f + 60.0f * d * d : kind == Kind::Distortion ? 2.0f + 400.0f * d * d : 5.0f + 900.0f * d * d;
        const float level = dbToGain(p(2));
        auto shape = [this](float x) {
            switch (kind) {
            case Kind::Overdrive: return std::tanh(x + 0.15f) - 0.1488850f;                // soft, slightly asymmetric
            case Kind::Distortion: return std::clamp(1.5f * x / (1.0f + std::fabs(1.5f * x)) * 1.6f, -1.0f, 1.0f) * 0.9f; // harder knee
            case Kind::Fuzz: { const float y = x + 0.35f; return (y > 0 ? 1.0f - std::exp(-y) : -1.0f + std::exp(y)) - 0.2953f; } // biased, squarish
            }
            return x;
        };
        for (int i = 0; i < n; ++i) {
            float* s[2] = {&l[i], &r[i]};
            for (size_t ch = 0; ch < 2; ++ch) {
                const float x = *s[ch];
                const float driven = kind == Kind::Overdrive ? pre[ch].run(x) * gain + x * 2.0f : pre[ch].run(x) * gain;
                const float y = os[ch].run(driven, shape);
                *s[ch] = post[ch].run(dc[ch].run(y)) * level;
            }
        }
    }
private:
    Kind kind;
    std::array<Oversampler, 2> os;
    std::array<Biquad, 2> pre, post, dc;
    Watch watch;
};

class Wah final : public FxUnit {
public:
    void prepare(double s) override { sr = s; env = 0; for (auto& b : bp) b.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        const bool autoMode = p(1) > 0.5f;
        const float sens = p(2), q = 2.0f + 8.0f * p(3);
        const float rel = static_cast<float>(std::exp(-1.0 / (0.08 * sr)));
        for (int i = 0; i < n; ++i) {
            const float a = std::fabs(l[i]) + std::fabs(r[i]);
            env = a > env ? a : a + rel * (env - a);
            if ((i & 15) == 0) {
                const float pos = autoMode ? std::clamp(env * (1.0f + 20.0f * sens), 0.0f, 1.0f) : p(0);
                const double hz = 350.0 * std::pow(2200.0 / 350.0, static_cast<double>(pos));
                for (auto& b : bp) { const double z1 = b.z1, z2 = b.z2; b.bandPass(sr, hz, q); b.z1 = z1; b.z2 = z2; }
            }
            l[i] = bp[0].run(l[i]) * 2.5f;
            r[i] = bp[1].run(r[i]) * 2.5f;
        }
    }
private:
    std::array<Biquad, 2> bp;
    float env = 0;
};

// Amp: preamp stages (tube-like asymmetric curves, oversampled), tone stack,
// power amp with sag, presence and master.
struct AmpVoice {
    double inHp, gainLo, gainHi; int stages; float bias;
    double bassHz, midHz, trebleHz, midQ, toneRange, midScoop;
    float sag, bright, powerDrive;
};
const AmpVoice& ampVoice(int model)
{
    static const AmpVoice v[] = {
        {80, 1.0, 6, 1, 0.05f, 120, 650, 3200, 0.7, 12, 0, 0.15f, 2.0f, 1.0f},   // Clean Amp
        {90, 1.0, 8, 1, 0.08f, 110, 700, 3500, 0.7, 12, -2, 0.15f, 5.0f, 1.2f},  // Bright Clean Amp
        {100, 2.0, 40, 2, 0.12f, 110, 750, 3000, 0.8, 12, 1, 0.3f, 1.5f, 1.8f},  // Crunch Amp
        {100, 4.0, 80, 2, 0.15f, 100, 800, 2800, 0.8, 12, 3, 0.35f, 1.0f, 2.2f}, // Classic Rock Amp
        {120, 10.0, 300, 3, 0.18f, 90, 650, 3200, 0.9, 12, -2, 0.25f, 2.0f, 2.0f}, // High Gain Amp
        {130, 20.0, 600, 3, 0.2f, 85, 500, 3600, 1.0, 14, -5, 0.15f, 3.0f, 1.6f}, // Modern High Gain Amp
        {35, 1.0, 20, 1, 0.1f, 70, 500, 2500, 0.7, 14, -1, 0.3f, 0.0f, 1.4f},    // Bass Amp
        {60, 1.0, 3, 1, 0.02f, 150, 900, 5000, 0.6, 10, -3, 0.05f, 2.0f, 1.0f},   // Acoustic Amp
    };
    return v[std::clamp(model, 0, 7)];
}

class Amp final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; watch.first = true; sagEnv = 0;
        for (auto& c : chans) { c = {}; for (auto& o : c.os) o.prepare(sr); }
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const int model = static_cast<int>(std::lround(p(0)));
        const AmpVoice& v = ampVoice(model);
        if (watch.changed(*this)) {
            for (auto& c : chans) {
                c.in.highPass(sr, v.inHp);
                c.bright.highShelf(sr, 2500, v.bright);
                for (auto& cpl : c.couple) cpl.highPass(sr, 40);
                c.bass.lowShelf(sr, v.bassHz, (p(2) - 0.5) * 2 * v.toneRange);
                c.mid.peak(sr, v.midHz, v.midQ, (p(3) - 0.5) * 2 * v.toneRange + v.midScoop);
                c.treble.highShelf(sr, v.trebleHz, (p(4) - 0.5) * 2 * v.toneRange);
                c.presence.highShelf(sr, 4500, (p(5) - 0.5) * 12);
                c.dc.highPass(sr, 15);
            }
        }
        const double g = v.gainLo * std::pow(v.gainHi / v.gainLo, static_cast<double>(p(1)));
        const float stageGain = static_cast<float>(std::pow(g, 1.0 / v.stages));
        const float master = 0.05f + 1.2f * p(6) * p(6);
        const float bias = v.bias;
        const float sagRel = static_cast<float>(std::exp(-1.0 / (0.15 * sr))), sagAtt = static_cast<float>(std::exp(-1.0 / (0.01 * sr)));
        auto tube = [bias](float x) { return std::tanh(x + bias) - std::tanh(bias); };
        for (int i = 0; i < n; ++i) {
            float* s[2] = {&l[i], &r[i]};
            float peak = 0;
            for (size_t ch = 0; ch < 2; ++ch) {
                Chan& c = chans[ch];
                float x = c.bright.run(c.in.run(*s[ch]));
                for (int st = 0; st < v.stages; ++st) {
                    x = c.os[static_cast<size_t>(st)].run(x * stageGain, tube);
                    x = c.couple[static_cast<size_t>(st)].run(x) * 0.9f;
                }
                x = c.treble.run(c.mid.run(c.bass.run(x)));
                // Power amp: a softer curve that sags (compresses) when pushed.
                const float drive = v.powerDrive * master * (1.0f - v.sag * std::min(1.0f, sagEnv));
                const float y = std::tanh(x * drive * 1.5f) / std::max(0.3f, std::tanh(drive * 1.5f));
                peak = std::max(peak, std::fabs(y));
                *s[ch] = c.dc.run(c.presence.run(y)) * (0.25f + 0.75f * master) * 0.6f;
            }
            sagEnv = peak > sagEnv ? peak + sagAtt * (sagEnv - peak) : peak + sagRel * (sagEnv - peak);
        }
    }
private:
    struct Chan {
        Biquad in, bright, bass, mid, treble, presence, dc;
        std::array<Biquad, 3> couple;
        std::array<Oversampler, 3> os;
    };
    std::array<Chan, 2> chans;
    float sagEnv = 0;
    Watch watch;
};

// Cabinet: speaker and box resonances, the speaker's top-end roll-off and the mic.
class Cabinet final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (auto& c : chans) { c = {}; c.room.prepare(static_cast<size_t>(0.04 * sr)); }
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const int model = std::clamp(static_cast<int>(std::lround(p(0))), 0, 5), mic = std::clamp(static_cast<int>(std::lround(p(1))), 0, 2);
        if (watch.changed(*this)) {
            struct Cab { double lowHz, lowRes, lp1, lp2, notchHz, notchDb, presHz, presDb; };
            static const Cab cabs[] = {
                {95, 3, 5200, 7000, 1500, -2, 2600, 3},  // 1x12 Open Back
                {85, 4, 5000, 6500, 1200, -3, 2400, 3},  // 2x12 Open Back
                {75, 6, 4200, 5500, 1000, -4, 2200, 4},  // 4x12 Closed Back
                {55, 5, 3500, 5000, 800, -3, 1800, 2},   // Bass 4x10
                {45, 6, 2500, 3500, 600, -2, 1200, 2},   // Bass 1x15
                {90, 2, 11000, 15000, 3000, 0, 5000, 2}, // Acoustic Body
            };
            const Cab& c0 = cabs[model];
            const double micLp = mic == 0 ? 1.0 : mic == 1 ? 0.7 : 0.6;
            const double micPres = mic == 0 ? c0.presDb : mic == 1 ? c0.presDb - 3 : c0.presDb - 4;
            for (auto& c : chans) {
                c.hp.highPass(sr, c0.lowHz * 0.7, 0.7);
                c.res.peak(sr, c0.lowHz, 1.4, c0.lowRes);
                c.notch.peak(sr, c0.notchHz, 1.2, c0.notchDb);
                c.pres.peak(sr, c0.presHz, 1.5, micPres);
                c.lp1.lowPass(sr, c0.lp1 * micLp, 0.9);
                c.lp2.lowPass(sr, c0.lp2 * micLp, 0.6);
            }
        }
        const float level = dbToGain(p(2));
        const float roomMix = mic == 2 ? 0.35f : 0.0f;
        for (int i = 0; i < n; ++i) {
            float* s[2] = {&l[i], &r[i]};
            for (size_t ch = 0; ch < 2; ++ch) {
                Chan& c = chans[ch];
                float x = c.lp2.run(c.lp1.run(c.pres.run(c.notch.run(c.res.run(c.hp.run(*s[ch]))))));
                if (roomMix > 0) { // a few early reflections off the walls
                    c.room.push(x);
                    const double base = ch == 0 ? 0.0 : 0.0017 * sr;
                    x = x * (1 - roomMix) + roomMix * (0.6f * c.room.read(0.0071 * sr + base) + 0.45f * c.room.read(0.0133 * sr + base)
                                                      + 0.3f * c.room.read(0.0217 * sr - base));
                }
                *s[ch] = x * level;
            }
        }
    }
private:
    struct Chan { Biquad hp, res, notch, pres, lp1, lp2; DelayLine room; };
    std::array<Chan, 2> chans;
    Watch watch;
};

// Chorus and Flanger: modulated short delays.
class ModDelay final : public FxUnit {
public:
    explicit ModDelay(bool flanger) : isFlanger(flanger) {}
    void prepare(double s) override
    {
        sr = s; phase = 0;
        for (auto& d : lines) d.prepare(static_cast<size_t>(0.05 * sr));
        fb = {0, 0};
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const double rate = p(0), depth = p(1);
        const float feedback = isFlanger ? p(2) : 0.0f, mix = isFlanger ? p(3) : p(2);
        const double base = isFlanger ? 0.0015 : 0.012, span = isFlanger ? 0.004 * depth : 0.006 * depth;
        for (int i = 0; i < n; ++i) {
            phase += rate / sr;
            if (phase >= 1) phase -= 1;
            float* s[2] = {&l[i], &r[i]};
            for (size_t ch = 0; ch < 2; ++ch) {
                const double ph = phase + (ch ? 0.25 : 0.0); // stereo: a quarter cycle apart
                const double lfo = 0.5 + 0.5 * std::sin(kTwoPi * ph);
                const float wet = lines[ch].read((base + span * lfo) * sr);
                lines[ch].push(*s[ch] + wet * feedback);
                fb[ch] = wet;
                *s[ch] = *s[ch] * (1 - mix * 0.5f) + wet * mix;
            }
        }
    }
private:
    bool isFlanger;
    std::array<DelayLine, 2> lines;
    std::array<float, 2> fb{};
    double phase = 0;
};

class Phaser final : public FxUnit {
public:
    void prepare(double s) override { sr = s; phase = 0; state = {}; last = {}; }
    void process(float* l, float* r, int n) noexcept override
    {
        const double rate = p(0), depth = p(1);
        const float feedback = p(2), mix = p(3);
        for (int i = 0; i < n; ++i) {
            phase += rate / sr;
            if (phase >= 1) phase -= 1;
            float* s[2] = {&l[i], &r[i]};
            for (size_t ch = 0; ch < 2; ++ch) {
                const double lfo = 0.5 + 0.5 * std::sin(kTwoPi * (phase + (ch ? 0.2 : 0.0)));
                const double hz = 200.0 * std::pow(10.0, lfo * depth * 1.1);
                const double t = std::tan(kPi * std::min(hz, sr * 0.45) / sr);
                const float a = static_cast<float>((t - 1) / (t + 1));
                float x = *s[ch] + last[ch] * feedback;
                for (auto& z : state[ch]) { // first-order all-pass stages
                    const float y = a * x + z;
                    z = x - a * y;
                    x = y;
                }
                last[ch] = x;
                *s[ch] = *s[ch] * (1 - mix * 0.5f) + x * mix;
            }
        }
    }
private:
    std::array<std::array<float, 6>, 2> state{};
    std::array<float, 2> last{};
    double phase = 0;
};

class Tremolo final : public FxUnit {
public:
    explicit Tremolo(bool pan) : autoPan(pan) {}
    void prepare(double s) override { sr = s; phase = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const double rate = p(0);
        const float depth = p(1);
        const bool square = !autoPan && p(2) > 0.5f;
        for (int i = 0; i < n; ++i) {
            phase += rate / sr;
            if (phase >= 1) phase -= 1;
            float m = static_cast<float>(std::sin(kTwoPi * phase));
            if (square) m = std::tanh(m * 6.0f) / std::tanh(6.0f);
            if (autoPan) {
                const float pan = m * depth; // -1..1
                const float gl = std::cos(static_cast<float>(kPi / 4) * (1 + pan)) * 1.4142f, gr = std::sin(static_cast<float>(kPi / 4) * (1 + pan)) * 1.4142f;
                l[i] *= gl; r[i] *= gr;
            } else {
                const float g = 1.0f - depth * (0.5f + 0.5f * m);
                l[i] *= g; r[i] *= g;
            }
        }
    }
private:
    bool autoPan;
    double phase = 0;
};

class Delay final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; wow = 0; current = -1;
        for (auto& d : lines) d.prepare(static_cast<size_t>(2.6 * sr));
        for (auto& t : tone) t.z = 0;
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const int type = static_cast<int>(std::lround(p(0))), sync = static_cast<int>(std::lround(p(1)));
        double seconds = p(2) / 1000.0;
        if (sync > 0 && tempo) {
            static constexpr double beats[] = {0, 1.0, 0.75, 0.5, 0.25, 1.5, 1.0 / 3.0};
            seconds = beats[std::clamp(sync, 0, 6)] * 60.0 / std::max(20.0, tempo->load(std::memory_order_relaxed));
        }
        const double target = std::clamp(seconds, 0.02, 2.5) * sr;
        if (current < 0) current = target;
        const float feedback = p(3), mix = p(5);
        const double toneHz = 1500.0 * std::pow(10.0, p(4)); // 1.5 .. 15 kHz
        for (auto& t : tone) t.setHz(sr, type == 1 ? std::min(toneHz, 3500.0) : type == 2 ? std::min(toneHz, 5000.0) : toneHz);
        const float slew = static_cast<float>(1.0 / (0.08 * sr));
        for (int i = 0; i < n; ++i) {
            current += (target - current) * slew; // glide when the time changes, like tape
            double d = current;
            if (type == 2) { wow += 0.55 / sr; if (wow >= 1) wow -= 1; d += 0.0012 * sr * std::sin(kTwoPi * wow); }
            float a = tone[0].run(lines[0].read(d)), b = tone[1].run(lines[1].read(d));
            if (type == 1 || type == 2) { a = std::tanh(a * 1.2f) / 1.2f; b = std::tanh(b * 1.2f) / 1.2f; }
            if (type == 3) { // ping-pong: the echoes cross sides
                const float mono = 0.5f * (l[i] + r[i]);
                lines[0].push(mono + b * feedback);
                lines[1].push(a * feedback);
            } else {
                lines[0].push(l[i] + a * feedback);
                lines[1].push(r[i] + b * feedback);
            }
            l[i] += a * mix;
            r[i] += b * mix;
        }
    }
private:
    std::array<DelayLine, 2> lines;
    std::array<OnePole, 2> tone;
    double current = -1, wow = 0;
};

// Reverb: a feedback delay network of 8 lines with damping, input diffusion,
// and pre-delay. Spring adds a chain of dispersive all-passes for its "boing".
class Reverb final : public FxUnit {
public:
    bool wetOnly = false;
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (size_t i = 0; i < kLines; ++i) lines[i].prepare(static_cast<size_t>(0.25 * sr));
        for (auto& a : diff) a.prepare(static_cast<size_t>(0.02 * sr));
        for (auto& a : springAp) a.prepare(16);
        pre.prepare(static_cast<size_t>(0.25 * sr));
        damp = {};
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const int type = std::clamp(static_cast<int>(std::lround(p(0))), 0, 3);
        if (watch.changed(*this)) {
            static constexpr double base[kLines] = {0.0297, 0.0371, 0.0411, 0.0437, 0.0533, 0.0617, 0.0677, 0.0749};
            const double size = type == 0 ? 0.45 : type == 1 ? 1.25 : type == 2 ? 0.75 : 0.6;
            const double decay = std::max(0.1f, p(1));
            for (size_t i = 0; i < kLines; ++i) {
                len[i] = base[i] * size * sr;
                gain[i] = static_cast<float>(std::pow(10.0, -3.0 * base[i] * size / decay));
            }
            const double toneHz = 2000.0 * std::pow(8.0, p(3)) * (type == 2 ? 1.6 : 1.0);
            for (auto& d : damp) d.setHz(sr, std::min(toneHz, sr * 0.45));
        }
        const float mix = p(4);
        const double preSamples = std::max(1.0, p(2) / 1000.0 * sr);
        static constexpr double diffMs[4] = {0.0047, 0.0071, 0.0113, 0.0163};
        for (int i = 0; i < n; ++i) {
            pre.push(0.5f * (l[i] + r[i]));
            float x = pre.read(preSamples);
            // Input diffusion: four all-passes.
            for (size_t k = 0; k < 4; ++k) {
                const float delayed = diff[k].read(diffMs[k] * sr);
                const float y = -0.6f * x + delayed;
                diff[k].push(x + 0.6f * y);
                x = y;
            }
            // FDN with a Householder mix.
            std::array<float, kLines> o{};
            float sum = 0;
            for (size_t k = 0; k < kLines; ++k) { o[k] = damp[k].run(lines[k].read(len[k])) * gain[k]; sum += o[k]; }
            sum *= 2.0f / kLines;
            for (size_t k = 0; k < kLines; ++k) lines[k].push(x + o[k] - sum);
            float wl = o[0] + o[2] + o[4] + o[6], wr = o[1] + o[3] + o[5] + o[7];
            if (type == 3) { // spring: dispersion
                for (size_t k = 0; k < springAp.size(); ++k) {
                    DelayLine& a = springAp[k];
                    const float in = k % 2 ? wr : wl;
                    const float delayed = a.read(2.0);
                    const float y = -0.7f * in + delayed;
                    a.push(in + 0.7f * y);
                    (k % 2 ? wr : wl) = y;
                }
            }
            if (wetOnly) { l[i] = wl * 0.35f; r[i] = wr * 0.35f; continue; }
            l[i] = l[i] * (1 - mix * 0.5f) + wl * 0.35f * mix;
            r[i] = r[i] * (1 - mix * 0.5f) + wr * 0.35f * mix;
        }
    }
private:
    static constexpr size_t kLines = 8;
    std::array<DelayLine, kLines> lines;
    std::array<DelayLine, 4> diff;
    std::array<DelayLine, 8> springAp;
    std::array<OnePole, kLines> damp;
    std::array<double, kLines> len{};
    std::array<float, kLines> gain{};
    DelayLine pre;
    Watch watch;
};

} // namespace

// ---------------------------------------------------------------- public

int FxInfo::paramIndex(std::string_view pid) const noexcept
{
    for (size_t i = 0; i < params.size(); ++i) if (params[i].id == pid) return static_cast<int>(i);
    return -1;
}

const std::vector<FxInfo>& fxCatalog()
{
    static const std::vector<FxInfo> c = buildCatalog();
    return c;
}

const FxInfo* findFx(std::string_view id) noexcept
{
    for (const auto& f : fxCatalog()) if (f.id == id) return &f;
    return nullptr;
}

FxSlot makeFxSlot(std::string_view id)
{
    FxSlot s;
    s.type = std::string(id);
    if (const FxInfo* info = findFx(id))
        for (const auto& p : info->params) s.params.emplace_back(p.id, p.def);
    return s;
}

double fxParam(const FxSlot& slot, std::string_view param)
{
    for (const auto& [k, v] : slot.params) if (k == param) return v;
    if (const FxInfo* info = findFx(slot.type)) {
        const int i = info->paramIndex(param);
        if (i >= 0) return info->params[static_cast<size_t>(i)].def;
    }
    return 0.0;
}

const std::vector<FxPreset>& fxPresets()
{
    static const std::vector<FxPreset> presets = [] {
        std::vector<FxPreset> v;
        v.push_back({"Clean Chorus", "Sparkling clean guitar",
                     {slotWith("gate", {{"threshold", -70}}), slotWith("compressor", {{"threshold", -24}, {"ratio", 3}}),
                      slotWith("amp", {{"model", 1}, {"gain", 0.3}, {"treble", 0.6}}), slotWith("cabinet", {{"model", 1}}),
                      slotWith("chorus", {{"rate", 0.7}, {"depth", 0.5}, {"mix", 0.45}}),
                      slotWith("reverb", {{"type", 0}, {"decay", 1.4}, {"mix", 0.25}})}});
        v.push_back({"Crunch Rhythm", "Driven amp for chords and riffs",
                     {slotWith("gate", {{"threshold", -62}}), slotWith("amp", {{"model", 2}, {"gain", 0.6}, {"middle", 0.6}}),
                      slotWith("cabinet", {{"model", 2}}), slotWith("reverb", {{"type", 0}, {"decay", 1.0}, {"mix", 0.15}})}});
        v.push_back({"High Gain Lead", "Saturated lead with delay",
                     {slotWith("gate", {{"threshold", -55}}), slotWith("overdrive", {{"drive", 0.2}, {"tone", 0.6}, {"level", 0}}),
                      slotWith("amp", {{"model", 4}, {"gain", 0.7}, {"middle", 0.55}}), slotWith("cabinet", {{"model", 2}}),
                      slotWith("delay", {{"type", 1}, {"sync", 2}, {"feedback", 0.35}, {"mix", 0.25}}),
                      slotWith("reverb", {{"type", 1}, {"decay", 2.2}, {"mix", 0.2}})}});
        v.push_back({"Modern Metal", "Tight, scooped rhythm",
                     {slotWith("gate", {{"threshold", -50}, {"release", 40}}), slotWith("boost", {{"gain", 8}, {"tone", 0.4}}),
                      slotWith("amp", {{"model", 5}, {"gain", 0.65}, {"middle", 0.35}, {"bass", 0.6}}), slotWith("cabinet", {{"model", 2}})}});
        v.push_back({"Fuzz Solo", "Thick vintage fuzz",
                     {slotWith("fuzz", {{"fuzz", 0.75}, {"tone", 0.55}}), slotWith("amp", {{"model", 0}, {"gain", 0.4}}),
                      slotWith("cabinet", {{"model", 0}}), slotWith("reverb", {{"type", 3}, {"decay", 1.8}, {"mix", 0.25}})}});
        v.push_back({"Funk Wah", "Auto wah and a clean amp",
                     {slotWith("compressor", {{"threshold", -26}, {"ratio", 5}}), slotWith("wah", {{"mode", 1}, {"sensitivity", 0.6}}),
                      slotWith("amp", {{"model", 0}, {"gain", 0.35}}), slotWith("cabinet", {{"model", 1}})}});
        v.push_back({"Surf Spring", "Clean amp, tremolo and spring",
                     {slotWith("amp", {{"model", 1}, {"gain", 0.4}}), slotWith("cabinet", {{"model", 0}}),
                      slotWith("tremolo", {{"rate", 6}, {"depth", 0.5}}), slotWith("reverb", {{"type", 3}, {"decay", 2.5}, {"mix", 0.45}})}});
        v.push_back({"Bass Amp", "Round bass with a compressor",
                     {slotWith("compressor", {{"threshold", -22}, {"ratio", 4}, {"attack", 20}}),
                      slotWith("amp", {{"model", 6}, {"gain", 0.35}, {"bass", 0.6}}), slotWith("cabinet", {{"model", 3}})}});
        v.push_back({"Acoustic Through Amp", "For Sape', Kacapi, Sasando and other plucked strings",
                     {slotWith("compressor", {{"threshold", -20}, {"ratio", 3}}), slotWith("amp", {{"model", 7}, {"gain", 0.3}}),
                      slotWith("cabinet", {{"model", 5}}), slotWith("reverb", {{"type", 2}, {"decay", 1.8}, {"mix", 0.25}})}});
        v.push_back({"Ethnic Crunch", "Traditional strings through a driven amp with delay",
                     {slotWith("overdrive", {{"drive", 0.35}, {"tone", 0.55}, {"level", -4}}), slotWith("amp", {{"model", 2}, {"gain", 0.45}}),
                      slotWith("cabinet", {{"model", 1}}), slotWith("delay", {{"sync", 3}, {"feedback", 0.3}, {"mix", 0.2}}),
                      slotWith("reverb", {{"type", 1}, {"decay", 2.0}, {"mix", 0.2}})}});
        v.push_back({"Vocal Chain", "Low cut, compressor, presence and plate",
                     {slotWith("eq", {{"lowcut", 90}, {"midfreq", 400}, {"mid", -2}, {"high", 3}}),
                      slotWith("compressor", {{"threshold", -22}, {"ratio", 3}, {"attack", 5}, {"makeup", 5}}),
                      slotWith("delay", {{"sync", 3}, {"feedback", 0.2}, {"mix", 0.1}}), slotWith("reverb", {{"type", 2}, {"decay", 1.6}, {"mix", 0.22}})}});
        v.push_back({"Ambient Wash", "Long delays and a big hall",
                     {slotWith("chorus", {{"rate", 0.3}, {"depth", 0.6}, {"mix", 0.4}}),
                      slotWith("delay", {{"type", 3}, {"sync", 5}, {"feedback", 0.55}, {"mix", 0.35}}),
                      slotWith("reverb", {{"type", 1}, {"decay", 7}, {"predelay", 40}, {"mix", 0.5}})}});
        return v;
    }();
    return presets;
}

std::vector<FxSlot> defaultChainFor(const Instrument& instrument)
{
    if (!instrument.ampRig) return {};
    for (const auto& p : fxPresets()) if (p.name == "Crunch Rhythm") return p.chain;
    return {};
}

std::unique_ptr<FxUnit> makeFxUnit(std::string_view id)
{
    std::unique_ptr<FxUnit> u;
    if (id == "gate") u = std::make_unique<Gate>();
    else if (id == "compressor") u = std::make_unique<Compressor>();
    else if (id == "eq") u = std::make_unique<Eq>();
    else if (id == "boost") u = std::make_unique<Boost>();
    else if (id == "overdrive") u = std::make_unique<Drive>(Drive::Kind::Overdrive);
    else if (id == "distortion") u = std::make_unique<Drive>(Drive::Kind::Distortion);
    else if (id == "fuzz") u = std::make_unique<Drive>(Drive::Kind::Fuzz);
    else if (id == "wah") u = std::make_unique<Wah>();
    else if (id == "amp") u = std::make_unique<Amp>();
    else if (id == "cabinet") u = std::make_unique<Cabinet>();
    else if (id == "chorus") u = std::make_unique<ModDelay>(false);
    else if (id == "flanger") u = std::make_unique<ModDelay>(true);
    else if (id == "phaser") u = std::make_unique<Phaser>();
    else if (id == "tremolo") u = std::make_unique<Tremolo>(false);
    else if (id == "autopan") u = std::make_unique<Tremolo>(true);
    else if (id == "delay") u = std::make_unique<Delay>();
    else if (id == "reverb") u = std::make_unique<Reverb>();
    return u;
}

std::unique_ptr<FxUnit> makeSendReverb(double sampleRate)
{
    auto r = std::make_unique<Reverb>();
    r->wetOnly = true;
    r->prepare(sampleRate);
    const float values[] = {1.0f, 2.2f, 20.0f, 0.55f, 1.0f}; // Hall, 2.2 s
    for (size_t i = 0; i < 5; ++i) r->params[i].store(values[i]);
    return r;
}

std::string FxChain::signatureOf(const std::vector<FxSlot>& slots, double sampleRate)
{
    std::string s = std::to_string(static_cast<long>(sampleRate));
    for (const auto& slot : slots) if (findFx(slot.type)) s += "|" + slot.type;
    return s;
}

FxChain::FxChain(const std::vector<FxSlot>& slots, double sampleRate) : signature_(signatureOf(slots, sampleRate))
{
    for (const auto& slot : slots) {
        auto u = makeFxUnit(slot.type);
        if (!u) continue;
        u->prepare(sampleRate);
        u->tempo = &tempo_;
        units_.push_back(std::move(u));
    }
    update(slots, 120.0);
    for (auto& u : units_) u->fade = u->enabled.load() ? 1.0f : 0.0f;
}

void FxChain::update(const std::vector<FxSlot>& slots, double bpm)
{
    tempo_.store(bpm, std::memory_order_relaxed);
    size_t k = 0;
    for (const auto& slot : slots) {
        const FxInfo* info = findFx(slot.type);
        if (!info || k >= units_.size()) continue;
        FxUnit& u = *units_[k++];
        for (size_t i = 0; i < info->params.size() && i < kMaxFxParams; ++i) {
            const auto& pi = info->params[i];
            const float v = std::clamp(static_cast<float>(fxParam(slot, pi.id)), pi.min, pi.max);
            u.params[i].store(v, std::memory_order_relaxed);
        }
        u.enabled.store(slot.on, std::memory_order_relaxed);
    }
}

void FxChain::process(float* l, float* r, int n) noexcept
{
    constexpr int kBlock = 64;
    for (int off = 0; off < n; off += kBlock) {
        const int m = std::min(kBlock, n - off);
        float* bl = l + off;
        float* br = r + off;
        for (auto& up : units_) {
            FxUnit& u = *up;
            const bool on = u.enabled.load(std::memory_order_relaxed);
            if (!on && u.fade <= 0.0f) continue;
            if (on && u.fade >= 1.0f) { u.process(bl, br, m); continue; }
            // Switching on or off: crossfade over about 10 ms.
            float dl[kBlock], dr[kBlock];
            std::memcpy(dl, bl, sizeof(float) * static_cast<size_t>(m));
            std::memcpy(dr, br, sizeof(float) * static_cast<size_t>(m));
            u.process(bl, br, m);
            const float step = 1.0f / 480.0f;
            for (int i = 0; i < m; ++i) {
                u.fade = std::clamp(u.fade + (on ? step : -step), 0.0f, 1.0f);
                bl[i] = dl[i] + (bl[i] - dl[i]) * u.fade;
                br[i] = dr[i] + (br[i] - dr[i]) * u.fade;
            }
        }
    }
}

std::shared_ptr<FxChain> FxCache::chainFor(const std::string& trackId, const std::vector<FxSlot>& slots, double bpm)
{
    const std::string sig = FxChain::signatureOf(slots, sampleRate);
    for (auto& [id, chain] : chains)
        if (id == trackId) {
            if (!chain || chain->signature() != sig) chain = std::make_shared<FxChain>(slots, sampleRate);
            chain->update(slots, bpm);
            return chain;
        }
    auto chain = std::make_shared<FxChain>(slots, sampleRate);
    chain->update(slots, bpm);
    chains.emplace_back(trackId, chain);
    return chain;
}

void processOffline(FxChain& chain, std::vector<float>& left, std::vector<float>& right)
{
    right.resize(left.size(), 0.0f);
    for (size_t i = 0; i < left.size(); i += 32) {
        const int n = static_cast<int>(std::min<size_t>(32, left.size() - i));
        chain.process(left.data() + i, right.data() + i, n);
    }
}

} // namespace ohm
