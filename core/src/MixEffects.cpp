// Mixing and mastering effects: Limiter, Multiband Compressor, Transient
// Shaper, De-esser, Tilt EQ, Saturation, Bitcrusher, Ring Mod, Stereo Width
// and Utility. Parameter order matches the catalog in Effects.cpp.

#include "FxDsp.h"

#include <cstdint>

namespace ohm::fxdsp {

namespace {

float toDb(float a) noexcept { return a > 1e-9f ? 20.0f * std::log10(a) : -180.0f; }
float coefMs(double sr, double ms) noexcept { return static_cast<float>(std::exp(-1.0 / (std::max(0.01, ms) * 0.001 * sr))); }

// Brickwall limiter: the gain the next 1.5 ms needs is found ahead of time
// (minimum over the look-ahead window, then averaged over it), so peaks are
// caught without clicks; the dry signal is delayed by the same amount.
class Limiter final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s;
        look = std::max<size_t>(8, static_cast<size_t>(0.0015 * sr));
        dl.assign(look - 1, 0.0f); dr.assign(look - 1, 0.0f); // a peak leaves when the averaged gain has fully reached it
        need.assign(look, 1.0f); held.assign(look, 1.0f);
        pos = 0; dpos = 0; sum = static_cast<double>(look); gain = 1.0f;
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const float in = dbToGain(p(0)), ceiling = dbToGain(p(1));
        const float rel = coefMs(sr, p(2));
        for (int i = 0; i < n; ++i) {
            const float xl = l[i] * in, xr = r[i] * in;
            const float peak = std::max(std::fabs(xl), std::fabs(xr));
            const float want = peak > ceiling ? ceiling / peak : 1.0f;
            gain = want < gain ? want : want + rel * (gain - want); // drops at once, recovers with the release
            need[pos] = gain;
            float m = 1.0f;
            for (float v : need) m = std::min(m, v); // minimum over the look-ahead window
            sum += m - held[pos];
            held[pos] = m;
            const float g = static_cast<float>(sum / static_cast<double>(look));
            const float ol = dl[dpos], orr = dr[dpos];
            dl[dpos] = xl; dr[dpos] = xr;
            dpos = (dpos + 1) % dl.size();
            pos = (pos + 1) % look;
            l[i] = std::clamp(ol * g, -ceiling, ceiling);
            r[i] = std::clamp(orr * g, -ceiling, ceiling);
        }
    }
private:
    size_t look = 72, pos = 0, dpos = 0;
    std::vector<float> dl, dr, need, held;
    double sum = 72;
    float gain = 1.0f;
};

// Linkwitz-Riley 4th-order split (two cascaded Butterworth sections).
struct Lr4 {
    Biquad a, b;
    void lowPass(double sr, double hz) noexcept { a.lowPass(sr, hz); b.lowPass(sr, hz); }
    void highPass(double sr, double hz) noexcept { a.highPass(sr, hz); b.highPass(sr, hz); }
    float run(float x) noexcept { return b.run(a.run(x)); }
    void reset() noexcept { a.reset(); b.reset(); }
};

class Multiband final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (auto& ch : bands) for (auto& f : ch) f.reset();
        env.fill(0.0f);
    }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            const double f1 = std::clamp(static_cast<double>(p(0)), 20.0, sr * 0.2);
            const double f2 = std::clamp(static_cast<double>(p(1)), f1 * 1.5, sr * 0.45);
            for (auto& ch : bands) {
                ch[0].lowPass(sr, f1); ch[1].highPass(sr, f1);
                ch[2].lowPass(sr, f2); ch[3].highPass(sr, f2);
                ch[4].lowPass(sr, f2); ch[5].highPass(sr, f2); // all-pass for the low band, so the bands sum flat
            }
        }
        const float ratio = std::max(1.0f, p(5)), slope = 1.0f - 1.0f / ratio, makeup = dbToGain(p(6));
        const float thr[3] = {p(2), p(3), p(4)};
        static constexpr double kAtt[3] = {20, 8, 3}, kRel[3] = {250, 150, 80};
        float* io[2] = {l, r};
        for (int i = 0; i < n; ++i) {
            float band[2][3];
            for (int c = 0; c < 2; ++c) {
                auto& f = bands[static_cast<size_t>(c)];
                const float x = io[c][i];
                const float low = f[0].run(x), rest = f[1].run(x);
                band[c][0] = f[4].run(low) + f[5].run(low);
                band[c][1] = f[2].run(rest);
                band[c][2] = f[3].run(rest);
            }
            float out[2] = {0, 0};
            for (size_t b = 0; b < 3; ++b) {
                const float a = std::max(std::fabs(band[0][b]), std::fabs(band[1][b]));
                const float over = toDb(a) - thr[b];
                const float cut = over > 3.0f ? over * slope : (over > -3.0f ? slope * (over + 3) * (over + 3) / 12.0f : 0.0f);
                const float coef = cut > env[b] ? coefMs(sr, kAtt[b]) : coefMs(sr, kRel[b]);
                env[b] = cut + coef * (env[b] - cut);
                const float g = dbToGain(-env[b]);
                out[0] += band[0][b] * g;
                out[1] += band[1][b] * g;
            }
            l[i] = out[0] * makeup;
            r[i] = out[1] * makeup;
        }
    }
    float reductionDb(int band) const noexcept { return env[static_cast<size_t>(band)]; }
private:
    std::array<std::array<Lr4, 6>, 2> bands;
    std::array<float, 3> env{};
    Watch watch;
};

// Attack: compares a fast and a slow envelope (the difference is the hit).
// Sustain: compares a slow-release envelope with a fast one (the difference is the ring).
class TransientShaper final : public FxUnit {
public:
    void prepare(double s) override { sr = s; fast = slow = susFast = susSlow = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const float attack = p(0), sustain = p(1), out = dbToGain(p(2));
        const float fa = coefMs(sr, 0.5), sa = coefMs(sr, 20), rl = coefMs(sr, 60);
        const float sfr = coefMs(sr, 25), ssr = coefMs(sr, 350), sat = coefMs(sr, 1);
        for (int i = 0; i < n; ++i) {
            const float a = std::max(std::fabs(l[i]), std::fabs(r[i]));
            fast = a > fast ? a + fa * (fast - a) : a + rl * (fast - a);
            slow = a > slow ? a + sa * (slow - a) : a + rl * (slow - a);
            susFast = a > susFast ? a + sat * (susFast - a) : a + sfr * (susFast - a);
            susSlow = a > susSlow ? a + sat * (susSlow - a) : a + ssr * (susSlow - a);
            const float hit = std::clamp(toDb(fast + 1e-9f) - toDb(slow + 1e-9f), 0.0f, 12.0f);
            const float ring = std::clamp(toDb(susSlow + 1e-9f) - toDb(susFast + 1e-9f), 0.0f, 12.0f);
            const float g = dbToGain(attack * hit * 1.5f + sustain * ring * 1.5f) * out;
            l[i] *= g; r[i] *= g;
        }
    }
private:
    float fast = 0, slow = 0, susFast = 0, susSlow = 0;
};

// De-esser: a high shelf that dips only while the band above the frequency
// is over the threshold (coefficients follow the gain every 16 samples).
class DeEsser final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; env = 0; applied = 0; for (auto& f : shelf) f.reset(); for (auto& f : det) f.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) for (auto& f : det) f.bandPass(sr, p(0) * 1.2, 1.2);
        const float thr = p(1), range = p(2);
        const float att = coefMs(sr, 0.5), rel = coefMs(sr, 60);
        for (int i = 0; i < n; ++i) {
            const float s = std::max(std::fabs(det[0].run(l[i])), std::fabs(det[1].run(r[i])));
            const float cut = std::clamp((toDb(s) - thr) * 0.75f, 0.0f, range);
            env = cut > env ? cut + att * (env - cut) : cut + rel * (env - cut);
            if ((i & 15) == 0 && std::fabs(env - applied) > 0.05f) {
                applied = env;
                for (auto& f : shelf) { const double z1 = f.z1, z2 = f.z2; f.highShelf(sr, p(0) * 0.8, -applied); f.z1 = z1; f.z2 = z2; }
            }
            l[i] = shelf[0].run(l[i]);
            r[i] = shelf[1].run(r[i]);
        }
    }
    float reductionDb() const noexcept { return env; }
private:
    std::array<Biquad, 2> shelf, det;
    float env = 0, applied = 0;
    Watch watch;
};

class TiltEq final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; for (auto& f : lo) f.reset(); for (auto& f : hi) f.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) {
            for (auto& f : lo) f.lowShelf(sr, p(1), -p(0));
            for (auto& f : hi) f.highShelf(sr, p(1), p(0));
        }
        const float g = dbToGain(p(2));
        for (int i = 0; i < n; ++i) {
            l[i] = hi[0].run(lo[0].run(l[i])) * g;
            r[i] = hi[1].run(lo[1].run(r[i])) * g;
        }
    }
private:
    std::array<Biquad, 2> lo, hi;
    Watch watch;
};

// Tape: soft symmetric curve and a gentle high roll-off. Tube: asymmetric
// (even harmonics). Transistor: harder knee (odd harmonics). 2x oversampled.
class Saturation final : public FxUnit {
public:
    void prepare(double s) override
    {
        sr = s; watch.first = true;
        for (auto& o : os) { o.prepare(sr); o.reset(); }
        for (auto& f : tone) f.reset();
        for (auto& f : dc) f.reset();
    }
    void process(float* l, float* r, int n) noexcept override
    {
        const int type = std::clamp(static_cast<int>(std::lround(p(0))), 0, 2);
        if (watch.changed(*this)) {
            const double hz = 2000.0 * std::pow(10.0, static_cast<double>(p(2)) * 1.0); // 2 kHz .. 20 kHz
            for (auto& f : tone) f.lowPass(sr, std::min(hz * (type == 0 ? 0.8 : 1.0), sr * 0.45));
            for (auto& f : dc) f.highPass(sr, 10.0);
        }
        const float drive = dbToGain(p(1)), mix = p(3), out = dbToGain(p(4));
        const float comp = 1.0f / std::pow(drive, 0.6f);
        auto shape = [type](float x) {
            switch (type) {
                case 1: return std::tanh(x + 0.35f) - 0.336376f; // biased like a tube stage: even harmonics
                case 2: { const float a = std::fabs(x); return x / std::pow(1.0f + a * a * a * a, 0.25f); }
                default: return std::tanh(x);
            }
        };
        float* io[2] = {l, r};
        for (int c = 0; c < 2; ++c) {
            auto& o = os[static_cast<size_t>(c)];
            for (int i = 0; i < n; ++i) {
                const float x = io[c][i];
                float y = o.run(x * drive, shape) * comp;
                y = dc[static_cast<size_t>(c)].run(tone[static_cast<size_t>(c)].run(y));
                io[c][i] = (x + (y - x) * mix) * out;
            }
        }
    }
private:
    std::array<Oversampler, 2> os;
    std::array<Biquad, 2> tone, dc;
    Watch watch;
};

class Bitcrusher final : public FxUnit {
public:
    void prepare(double s) override { sr = s; count = 0; hl = hr = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const float levels = std::pow(2.0f, std::clamp(p(0), 1.0f, 16.0f) - 1.0f);
        const int step = std::max(1, static_cast<int>(std::lround(p(1))));
        const float mix = p(2);
        for (int i = 0; i < n; ++i) {
            if (count <= 0) {
                hl = std::round(l[i] * levels) / levels;
                hr = std::round(r[i] * levels) / levels;
                count = step;
            }
            --count;
            l[i] += (hl - l[i]) * mix;
            r[i] += (hr - r[i]) * mix;
        }
    }
private:
    int count = 0;
    float hl = 0, hr = 0;
};

class RingMod final : public FxUnit {
public:
    void prepare(double s) override { sr = s; phase = 0; }
    void process(float* l, float* r, int n) noexcept override
    {
        const double inc = static_cast<double>(p(0)) / sr;
        const float mix = p(1);
        for (int i = 0; i < n; ++i) {
            const float m = static_cast<float>(std::sin(kTwoPi * phase));
            phase += inc;
            if (phase >= 1.0) phase -= 1.0;
            l[i] += (l[i] * m - l[i]) * mix;
            r[i] += (r[i] * m - r[i]) * mix;
        }
    }
private:
    double phase = 0;
};

class StereoWidth final : public FxUnit {
public:
    void prepare(double s) override { sr = s; watch.first = true; side.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        if (watch.changed(*this)) side.highPass(sr, std::max(20.0f, p(1)));
        const bool monoBass = p(1) > 21.0f;
        const float width = p(0), out = dbToGain(p(2));
        for (int i = 0; i < n; ++i) {
            const float m = 0.5f * (l[i] + r[i]);
            float s = 0.5f * (l[i] - r[i]);
            if (monoBass) s = side.run(s);
            s *= width;
            l[i] = (m + s) * out;
            r[i] = (m - s) * out;
        }
    }
private:
    Lr4 side;
    Watch watch;
};

class Utility final : public FxUnit {
public:
    void prepare(double s) override { sr = s; }
    void process(float* l, float* r, int n) noexcept override
    {
        const float g = dbToGain(p(0)), pan = std::clamp(p(1), -1.0f, 1.0f);
        const int invert = static_cast<int>(std::lround(p(2)));
        const bool mono = p(3) > 0.5f;
        const float pl = (pan > 0 ? 1.0f - pan : 1.0f) * g * ((invert == 1 || invert == 3) ? -1.0f : 1.0f);
        const float pr = (pan < 0 ? 1.0f + pan : 1.0f) * g * ((invert == 2 || invert == 3) ? -1.0f : 1.0f);
        for (int i = 0; i < n; ++i) {
            float a = l[i], b = r[i];
            if (mono) a = b = 0.5f * (a + b);
            l[i] = a * pl;
            r[i] = b * pr;
        }
    }
};

} // namespace

std::unique_ptr<FxUnit> makeMixUnit(std::string_view id)
{
    if (id == "limiter") return std::make_unique<Limiter>();
    if (id == "multiband") return std::make_unique<Multiband>();
    if (id == "transient") return std::make_unique<TransientShaper>();
    if (id == "deesser") return std::make_unique<DeEsser>();
    if (id == "tilteq") return std::make_unique<TiltEq>();
    if (id == "saturation") return std::make_unique<Saturation>();
    if (id == "bitcrusher") return std::make_unique<Bitcrusher>();
    if (id == "ringmod") return std::make_unique<RingMod>();
    if (id == "width") return std::make_unique<StereoWidth>();
    if (id == "utility") return std::make_unique<Utility>();
    return nullptr;
}

} // namespace ohm::fxdsp
