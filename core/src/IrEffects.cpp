// The impulse-response effects: IR Cabinet and Convolution Reverb, plus the
// built-in impulses (the Cabinet effect's models captured as IRs, and
// synthesized spaces with generic names).

#include "ohm/Convolver.h"
#include "ohm/Effects.h"
#include "ohm/Engine.h"
#include "ohm/SoundPacks.h"

#include "FxDsp.h"

#include <random>

namespace ohm {

using namespace fxdsp;

const std::vector<std::string>& irCabinetModels()
{
    static const std::vector<std::string> m{"1x12 Open Back", "2x12 Open Back", "4x12 Closed Back", "Bass 4x10", "Bass 1x15", "Acoustic Body", "User IR",
                                            "Recorded Cab A", "Recorded Cab B", "Recorded Cab C", "Recorded Cab D", "Recorded Cab E", "Recorded Cab F"};
    return m;
}

namespace {
std::vector<float> resampledMono(const AudioData& d, double sampleRate, double maxSeconds)
{
    const bool stereo = d.right.size() == d.frames();
    const double ratio = d.sampleRate / sampleRate;
    const size_t len = std::min(static_cast<size_t>(maxSeconds * sampleRate), static_cast<size_t>(static_cast<double>(d.frames()) / ratio));
    std::vector<float> h(len);
    auto at = [&](size_t i) { return stereo ? 0.5f * (d.left[i] + d.right[i]) : d.left[i]; };
    for (size_t i = 0; i < len; ++i) {
        const double pos = static_cast<double>(i) * ratio;
        const size_t a = static_cast<size_t>(pos);
        const float f = static_cast<float>(pos - static_cast<double>(a));
        const float x0 = at(a), x1 = a + 1 < d.frames() ? at(a + 1) : 0.0f;
        h[i] = x0 + (x1 - x0) * f;
    }
    return h;
}
} // namespace

std::vector<float> recordedCabinetImpulse(int k, double sampleRate)
{
    static const char* ids[] = {"cab-a", "cab-b", "cab-c", "cab-d", "cab-e", "cab-f"};
    if (k < 0 || k >= 6) return {};
    auto d = SoundLibrary::get().impulse(ids[k]);
    if (!d || d->frames() == 0) return {};
    return resampledMono(*d, sampleRate, 0.5);
}

const std::vector<std::string>& reverbSpaces()
{
    static const std::vector<std::string> m{"Small Room", "Studio Room", "Concert Hall", "Cathedral", "Plate",
                                            "Open Pavilion", "Temple Courtyard", "Cave", "User IR"};
    return m;
}

std::vector<float> cabinetImpulse(int model, int mic, double sampleRate)
{
    auto cab = makeFxUnit("cabinet");
    cab->prepare(sampleRate);
    cab->params[0].store(static_cast<float>(std::clamp(model, 0, 5)));
    cab->params[1].store(static_cast<float>(std::clamp(mic, 0, 2)));
    cab->params[2].store(0.0f);
    const size_t len = static_cast<size_t>(std::ceil(0.045 * sampleRate));
    std::vector<float> l(len, 0.0f), r(len, 0.0f);
    l[0] = r[0] = 1.0f;
    for (size_t i = 0; i < len; i += 64) {
        const int n = static_cast<int>(std::min<size_t>(64, len - i));
        cab->process(l.data() + i, r.data() + i, n);
    }
    for (size_t i = len - len / 8; i < len; ++i) l[i] *= static_cast<float>(len - i) / static_cast<float>(len / 8); // fade the end
    return l;
}

void spaceImpulse(int space, double sampleRate, std::vector<float>& left, std::vector<float>& right)
{
    struct Space {
        double rt60;     // seconds
        double early;    // ms over which early reflections arrive and the tail builds up
        int reflections; // early reflections per channel
        double bright;   // 0 dark .. 1 bright
        double echo;     // ms between discrete wall echoes, 0 = none
    };
    static const Space spaces[] = {
        {0.45, 12, 8, 0.6, 0},    // Small Room
        {0.8, 18, 10, 0.55, 0},   // Studio Room
        {2.3, 38, 14, 0.45, 0},   // Concert Hall
        {4.8, 70, 16, 0.35, 0},   // Cathedral
        {1.9, 2, 0, 0.85, 0},     // Plate
        {1.1, 25, 6, 0.7, 0},     // Open Pavilion
        {1.7, 20, 8, 0.6, 85},    // Temple Courtyard: slap-back off the walls
        {3.2, 45, 12, 0.25, 33},  // Cave: dark, with flutter
    };
    const Space& sp = spaces[std::clamp(space, 0, 7)];
    const double sr = sampleRate;
    const size_t len = static_cast<size_t>(std::min(sp.rt60 * 1.25, 6.0) * sr);
    std::vector<float>* out[2] = {&left, &right};
    for (int ch = 0; ch < 2; ++ch) {
        std::mt19937 rng(static_cast<unsigned>(1000 + space * 17 + ch));
        std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
        std::vector<float>& h = *out[ch];
        h.assign(len, 0.0f);
        const double earlyS = sp.early / 1000.0;
        // Diffuse tail: noise that decays, and darkens as it decays.
        double z = 0, hp = 0;
        const double hiHz = 4000 + 14000 * sp.bright, loHz = 400 + 1600 * sp.bright;
        for (size_t i = 0; i < len; ++i) {
            const double t = static_cast<double>(i) / sr;
            const double env = std::exp(-6.9078 * t / sp.rt60) * std::min(1.0, t / std::max(earlyS, 0.001));
            const double hz = loHz + (hiHz - loHz) * std::exp(-3.0 * t / sp.rt60);
            const double a = std::exp(-kTwoPi * hz / sr);
            const double w = noise(rng);
            z = w + a * (z - w);
            const double x = z;
            hp = hp * 0.995 + x * 0.005; // remove the rumble below ~40 Hz
            double v = (x - hp) * env;
            if (sp.echo > 0) { // repeating echoes between parallel walls
                const double period = sp.echo / 1000.0;
                const double ph = std::fmod(t + (ch ? period * 0.31 : 0.0), period);
                if (ph < 1.0 / sr * 1.5 && t > earlyS) v += 0.5 * std::exp(-6.9078 * t / (sp.rt60 * 0.7)) * (noise(rng) > 0 ? 1 : -1);
            }
            h[i] = static_cast<float>(v);
        }
        // Early reflections: discrete taps, louder and sparser first.
        for (int k = 0; k < sp.reflections; ++k) {
            const double t = earlyS * (0.15 + 0.85 * std::pow((k + 0.5 + 0.4 * noise(rng)) / sp.reflections, 1.3));
            const size_t at = static_cast<size_t>(t * sr);
            if (at < len) h[at] += static_cast<float>((noise(rng) > 0 ? 1 : -1) * 0.7 * std::exp(-2.0 * k / sp.reflections));
        }
        // Equal energy for every space: white noise in, about -3 dB out.
        double e = 0;
        for (float v : h) e += static_cast<double>(v) * v;
        const float g = e > 0 ? static_cast<float>(std::sqrt(0.5 / e)) : 0.0f;
        for (float& v : h) v *= g;
    }
}

std::vector<float> poolImpulse(const AudioPool* pool, const std::string& file, double sampleRate, int channel)
{
    if (!pool || file.empty()) return {};
    auto it = pool->find(file);
    if (it == pool->end() || !it->second || it->second->frames() == 0) return {};
    const AudioData& d = *it->second;
    const bool stereo = !d.right.empty();
    auto sample = [&](size_t i) {
        if (!stereo || channel == 0) return d.left[i];
        if (channel == 1) return d.right[i];
        return 0.5f * (d.left[i] + d.right[i]);
    };
    const double ratio = d.sampleRate / sampleRate; // source samples per output sample
    const size_t maxLen = static_cast<size_t>(10.0 * sampleRate);
    const size_t len = std::min(maxLen, static_cast<size_t>(static_cast<double>(d.frames()) / ratio));
    std::vector<float> h(len);
    for (size_t i = 0; i < len; ++i) {
        const double pos = static_cast<double>(i) * ratio;
        const size_t a = static_cast<size_t>(pos);
        const float f = static_cast<float>(pos - static_cast<double>(a));
        const float x0 = sample(a), x1 = a + 1 < d.frames() ? sample(a + 1) : 0.0f;
        h[i] = x0 + (x1 - x0) * f;
    }
    return h;
}

namespace fxdsp {
namespace {

void scaleEnergy(std::vector<float>& h, double energy)
{
    double e = 0;
    for (float v : h) e += static_cast<double>(v) * v;
    if (e <= 1e-12) return;
    const float g = static_cast<float>(std::sqrt(energy / e));
    for (float& v : h) v *= g;
}

// IR Cabinet: a cabinet impulse response, low and high cut, level.
class IrCabinet final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; }
    void load(const FxSlot& slot, const AudioPool* pool) override
    {
        const int model = std::clamp(static_cast<int>(fxParam(slot, "model")), 0, static_cast<int>(irCabinetModels().size()) - 1);
        const int mic = std::clamp(static_cast<int>(fxParam(slot, "mic")), 0, 2);
        std::vector<float> ir;
        usingUser = false;
        if (model == kIrCabUser) {
            ir = poolImpulse(pool, slot.file, sr);
            usingUser = !ir.empty();
        } else if (model >= kIrCabRecorded) {
            ir = recordedCabinetImpulse(model - kIrCabRecorded, sr);
        }
        if (!ir.empty()) scaleEnergy(ir, cabinetEnergy());
        if (ir.empty()) ir = cabinetImpulse(model < kIrCabUser ? model : 2, mic, sr); // a missing file falls back to the 4x12
        for (auto& c : conv) c.prepare(ir);
    }
    void reset() noexcept override { for (auto& c : conv) c.reset(); for (auto& f : lo) f.reset(); for (auto& f : hi) f.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this))
            for (size_t c = 0; c < 2; ++c) { lo[c].highPass(sr, p(2), 0.7); hi[c].lowPass(sr, p(3), 0.7); }
        conv[0].process(l, l, n);
        conv[1].process(r, r, n);
        const float g = dbToGain(p(4));
        for (int i = 0; i < n; ++i) {
            l[i] = hi[0].run(lo[0].run(l[i])) * g;
            r[i] = hi[1].run(lo[1].run(r[i])) * g;
        }
    }
    bool usingUser = false;
private:
    double cabinetEnergy() const
    {
        double e = 0;
        for (float v : cabinetImpulse(2, 0, sr)) e += static_cast<double>(v) * v;
        return e;
    }
    std::array<Convolver, 2> conv;
    std::array<Biquad, 2> lo, hi;
    Watch watch;
};

// Convolution Reverb: pre-delay, a stereo impulse response, tone and width.
class ConvReverb final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (auto& d : pre) d.prepare(static_cast<size_t>(0.26 * sr));
        wetL.assign(64, 0.0f); wetR.assign(64, 0.0f);
    }
    void load(const FxSlot& slot, const AudioPool* pool) override
    {
        const int space = std::clamp(static_cast<int>(fxParam(slot, "space")), 0, 8);
        std::vector<float> il, ir;
        if (space == 8) {
            il = poolImpulse(pool, slot.file, sr, 0);
            ir = poolImpulse(pool, slot.file, sr, 1);
            if (!il.empty()) {
                // Equal energy for both channels together, as the built-in spaces.
                double e = 0;
                for (float v : il) e += static_cast<double>(v) * v;
                for (float v : ir) e += static_cast<double>(v) * v;
                const float g = e > 0 ? static_cast<float>(std::sqrt(1.0 / e)) : 0.0f;
                for (float& v : il) v *= g;
                for (float& v : ir) v *= g;
            }
        }
        if (il.empty()) spaceImpulse(space == 8 ? 1 : space, sr, il, ir);
        conv[0].prepare(il);
        conv[1].prepare(ir);
    }
    void reset() noexcept override { for (auto& c : conv) c.reset(); for (auto& d : pre) d.clear(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            const double hz = 1500.0 * std::pow(12.0, static_cast<double>(p(2)));
            for (auto& t : tone) t.lowPass(sr, hz, 0.6);
        }
        const double delay = std::max(1.0, p(1) * 0.001 * sr);
        const int m = std::min(n, 64);
        for (int i = 0; i < m; ++i) {
            pre[0].push(l[i]); pre[1].push(r[i]);
            wetL[static_cast<size_t>(i)] = pre[0].read(delay);
            wetR[static_cast<size_t>(i)] = pre[1].read(delay);
        }
        conv[0].process(wetL.data(), wetL.data(), m);
        conv[1].process(wetR.data(), wetR.data(), m);
        const float width = p(3), mix = p(4);
        for (int i = 0; i < m; ++i) {
            const float a = tone[0].run(wetL[static_cast<size_t>(i)]), b = tone[1].run(wetR[static_cast<size_t>(i)]);
            const float mid = 0.5f * (a + b), side = 0.5f * (a - b) * width;
            l[i] = l[i] * (1 - mix) + (mid + side) * mix;
            r[i] = r[i] * (1 - mix) + (mid - side) * mix;
        }
    }
private:
    std::array<Convolver, 2> conv;
    std::array<DelayLine, 2> pre;
    std::array<Biquad, 2> tone;
    std::vector<float> wetL, wetR;
    Watch watch;
};

} // namespace

std::unique_ptr<FxUnit> makeIrUnit(std::string_view id)
{
    if (id == "ircab") return std::make_unique<IrCabinet>();
    if (id == "convreverb") return std::make_unique<ConvReverb>();
    return nullptr;
}

} // namespace fxdsp
} // namespace ohm
