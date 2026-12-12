#include "ohm/AmpCapture.h"
#include "ohm/Effects.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace ohm {

namespace {

constexpr double kPi = 3.14159265358979323846;

// The slow states fed to the network next to the raw samples.
struct Coefs {
    float c1, c2, c3, ce;
    explicit Coefs(double sr)
        : c1(static_cast<float>(1.0 - std::exp(-2.0 * kPi * 2000.0 / sr))),
          c2(static_cast<float>(1.0 - std::exp(-2.0 * kPi * 500.0 / sr))),
          c3(static_cast<float>(1.0 - std::exp(-2.0 * kPi * 120.0 / sr))),
          ce(static_cast<float>(1.0 - std::exp(-1.0 / (0.02 * sr))))
    {
    }
};

struct States {
    float lp1 = 0, lp2 = 0, lp3 = 0, env = 0;
    void step(float x, const Coefs& c) noexcept
    {
        lp1 += c.c1 * (x - lp1);
        lp2 += c.c2 * (x - lp2);
        lp3 += c.c3 * (x - lp3);
        env += c.ce * (std::fabs(x) - env);
    }
};

float denseTanh(const float* w, const float* b, const float* in, int nIn, int row) noexcept
{
    float s = b[row];
    const float* wr = w + static_cast<size_t>(row) * static_cast<size_t>(nIn);
    for (int i = 0; i < nIn; ++i) s += wr[i] * in[i];
    return std::tanh(s);
}

// The network's output for one feature vector (a = kInputs values); h1/h2 receive the hidden layers.
float forward(const CaptureModel& m, const float* a, float* h1, float* h2) noexcept
{
    for (int j = 0; j < CaptureModel::kHidden1; ++j) h1[j] = denseTanh(m.w1.data(), m.b1.data(), a, CaptureModel::kInputs, j);
    for (int j = 0; j < CaptureModel::kHidden2; ++j) h2[j] = denseTanh(m.w2.data(), m.b2.data(), h1, CaptureModel::kHidden1, j);
    float o = m.b3;
    for (int j = 0; j < CaptureModel::kHidden2; ++j) o += m.w3[static_cast<size_t>(j)] * h2[j];
    return o;
}

// Solves T x = y for a symmetric Toeplitz T with first row r (Levinson recursion).
std::vector<double> levinson(const std::vector<double>& r, const std::vector<double>& y)
{
    const size_t n = r.size();
    std::vector<double> f(1, 1.0 / r[0]), x(1, y[0] / r[0]);
    for (size_t k = 1; k < n; ++k) {
        double ef = 0.0;
        for (size_t i = 0; i < k; ++i) ef += r[k - i] * f[i];
        const double d = 1.0 - ef * ef;
        if (std::fabs(d) < 1e-12) break;
        std::vector<double> nf(k + 1);
        for (size_t i = 0; i <= k; ++i) {
            const double fe = i < k ? f[i] : 0.0;
            const double be = i > 0 ? f[k - i] : 0.0; // b = reverse(f), shifted by one
            nf[i] = (fe - ef * be) / d;
        }
        f = std::move(nf);
        double ex = 0.0;
        for (size_t i = 0; i < k; ++i) ex += r[k - i] * x[i];
        x.push_back(0.0);
        for (size_t i = 0; i <= k; ++i) x[i] += (y[k] - ex) * f[k - i];
    }
    x.resize(n, 0.0);
    return x;
}

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
    uint32_t next() noexcept { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return static_cast<uint32_t>(s >> 11); }
    double uniform() noexcept { return (next() & 0xFFFFFF) / 16777216.0; }
};

std::mutex& libraryMutex()
{
    static std::mutex m;
    return m;
}
std::map<std::string, std::shared_ptr<const CaptureModel>>& library()
{
    static std::map<std::string, std::shared_ptr<const CaptureModel>> l;
    return l;
}

Json floats(const std::vector<float>& v)
{
    Json a = Json::array();
    for (float f : v) a.push(static_cast<double>(f));
    return a;
}
std::vector<float> floatsOf(const Json& j)
{
    std::vector<float> v;
    for (const auto& x : j.items()) v.push_back(static_cast<float>(x.number()));
    return v;
}

} // namespace

bool CaptureModel::valid() const noexcept
{
    return w1.size() == static_cast<size_t>(kHidden1 * kInputs) && b1.size() == static_cast<size_t>(kHidden1) &&
           w2.size() == static_cast<size_t>(kHidden2 * kHidden1) && b2.size() == static_cast<size_t>(kHidden2) &&
           w3.size() == static_cast<size_t>(kHidden2) && fir.size() == static_cast<size_t>(kFir) && sampleRate > 0;
}

Json CaptureModel::toJson() const
{
    Json j = Json::object();
    j.set("name", name);
    j.set("type", "mlp28-16-8+fir256");
    j.set("sr", sampleRate);
    j.set("in", static_cast<double>(inputScale));
    j.set("out", static_cast<double>(outputScale));
    j.set("w1", floats(w1));
    j.set("b1", floats(b1));
    j.set("w2", floats(w2));
    j.set("b2", floats(b2));
    j.set("w3", floats(w3));
    j.set("b3", static_cast<double>(b3));
    j.set("fir", floats(fir));
    j.set("esr", trainError);
    return j;
}

bool CaptureModel::fromJson(const Json& j, CaptureModel& m)
{
    if (j["type"].string() != "mlp28-16-8+fir256") return false;
    m.name = j["name"].string();
    m.sampleRate = j["sr"].number(48000.0);
    m.inputScale = static_cast<float>(j["in"].number(1.0));
    m.outputScale = static_cast<float>(j["out"].number(1.0));
    m.w1 = floatsOf(j["w1"]);
    m.b1 = floatsOf(j["b1"]);
    m.w2 = floatsOf(j["w2"]);
    m.b2 = floatsOf(j["b2"]);
    m.w3 = floatsOf(j["w3"]);
    m.b3 = static_cast<float>(j["b3"].number());
    m.fir = floatsOf(j["fir"]);
    m.trainError = j["esr"].number(1.0);
    for (const auto* v : {&m.w1, &m.b1, &m.w2, &m.b2, &m.w3, &m.fir})
        for (float f : *v) if (!std::isfinite(f)) return false;
    return m.valid();
}

// ---------------------------------------------------------------- running

CaptureRunner::CaptureRunner(std::shared_ptr<const CaptureModel> model) : model_(model && model->valid() ? std::move(model) : nullptr)
{
    if (!model_) return;
    window_.assign(CaptureModel::kWindow, 0.0f);
    firBuf_.assign(CaptureModel::kFir, 0.0f);
    const Coefs c(model_->sampleRate);
    c1_ = c.c1; c2_ = c.c2; c3_ = c.c3; ce_ = c.ce;
}

void CaptureRunner::reset() noexcept
{
    std::fill(window_.begin(), window_.end(), 0.0f);
    std::fill(firBuf_.begin(), firBuf_.end(), 0.0f);
    lp1_ = lp2_ = lp3_ = env_ = 0.0f;
    firPos_ = 0;
}

float CaptureRunner::process(float in) noexcept
{
    if (!model_) return in;
    const CaptureModel& m = *model_;
    const float x = in * m.inputScale;
    // Window: newest first.
    for (int i = CaptureModel::kWindow - 1; i > 0; --i) window_[static_cast<size_t>(i)] = window_[static_cast<size_t>(i - 1)];
    window_[0] = x;
    lp1_ += c1_ * (x - lp1_);
    lp2_ += c2_ * (x - lp2_);
    lp3_ += c3_ * (x - lp3_);
    env_ += ce_ * (std::fabs(x) - env_);
    float a[CaptureModel::kInputs];
    std::copy(window_.begin(), window_.end(), a);
    a[CaptureModel::kWindow] = lp1_;
    a[CaptureModel::kWindow + 1] = lp2_;
    a[CaptureModel::kWindow + 2] = lp3_;
    a[CaptureModel::kWindow + 3] = env_;
    float h1[CaptureModel::kHidden1], h2[CaptureModel::kHidden2];
    const float o = forward(m, a, h1, h2);
    // Tone: FIR over the network's recent outputs.
    firPos_ = firPos_ == 0 ? firBuf_.size() - 1 : firPos_ - 1;
    firBuf_[firPos_] = o;
    float y = 0.0f;
    const size_t n = firBuf_.size();
    size_t k = firPos_;
    for (size_t i = 0; i < n; ++i) {
        y += m.fir[i] * firBuf_[k];
        if (++k == n) k = 0;
    }
    return y * m.outputScale;
}

// ---------------------------------------------------------------- training

int captureLatency(const std::vector<float>& dry, const std::vector<float>& wet, int maxLag)
{
    const size_t n = std::min(dry.size(), wet.size());
    if (n == 0) return 0;
    const size_t span = std::min<size_t>(n, 48000 * 8);
    int best = 0;
    double bestC = -1e300;
    for (int lag = 0; lag <= maxLag; ++lag) {
        double c = 0.0, e = 1e-12;
        for (size_t i = 0; i + static_cast<size_t>(lag) < span; i += 2) {
            const double w = wet[i + static_cast<size_t>(lag)];
            c += dry[i] * w;
            e += w * w;
        }
        const double score = std::fabs(c) / std::sqrt(e);
        if (score > bestC) { bestC = score; best = lag; }
    }
    return best;
}

CaptureModel trainCapture(const std::vector<float>& dryIn, const std::vector<float>& wetIn, double sr, const CaptureOptions& opt,
                          const std::function<bool(double)>& progress)
{
    CaptureModel m;
    m.sampleRate = sr;
    const size_t n = std::min(dryIn.size(), wetIn.size());
    if (n < static_cast<size_t>(sr) || sr <= 0) return m; // need a second of audio at least
    auto rms = [n](const std::vector<float>& v) {
        double e = 0.0;
        for (size_t i = 0; i < n; ++i) e += static_cast<double>(v[i]) * v[i];
        return std::sqrt(e / static_cast<double>(n));
    };
    const double dryRms = rms(dryIn), wetRms = rms(wetIn);
    if (dryRms < 1e-5 || wetRms < 1e-5) return m;
    m.inputScale = static_cast<float>(0.2 / dryRms);
    m.outputScale = static_cast<float>(wetRms / 0.2);
    std::vector<float> x(n), t(n);
    for (size_t i = 0; i < n; ++i) {
        x[i] = dryIn[i] * m.inputScale;
        t[i] = wetIn[i] / m.outputScale;
    }
    // Slow states for every sample.
    const Coefs c(sr);
    std::vector<float> st(n * CaptureModel::kStates);
    States s;
    for (size_t i = 0; i < n; ++i) {
        s.step(x[i], c);
        st[i * 4] = s.lp1; st[i * 4 + 1] = s.lp2; st[i * 4 + 2] = s.lp3; st[i * 4 + 3] = s.env;
    }
    // Train where something sounds.
    std::vector<uint32_t> active;
    for (size_t i = CaptureModel::kWindow; i < n; i += 1)
        if (st[i * 4 + 3] > 0.002f || std::fabs(t[i]) > 0.002f) active.push_back(static_cast<uint32_t>(i));
    if (active.size() < 1000) return m;
    auto features = [&](size_t i, float* a) {
        for (int k = 0; k < CaptureModel::kWindow; ++k) a[k] = x[i - static_cast<size_t>(k)];
        for (int k = 0; k < CaptureModel::kStates; ++k) a[CaptureModel::kWindow + k] = st[i * 4 + static_cast<size_t>(k)];
    };

    // Weights: small random (Xavier), the output layer starting near a pass-through.
    Rng rng(static_cast<uint64_t>(opt.seed));
    auto init = [&rng](std::vector<float>& w, size_t count, int fanIn, int fanOut) {
        w.resize(count);
        const double lim = std::sqrt(6.0 / (fanIn + fanOut));
        for (auto& v : w) v = static_cast<float>((rng.uniform() * 2.0 - 1.0) * lim);
    };
    init(m.w1, CaptureModel::kHidden1 * CaptureModel::kInputs, CaptureModel::kInputs, CaptureModel::kHidden1);
    init(m.w2, CaptureModel::kHidden2 * CaptureModel::kHidden1, CaptureModel::kHidden1, CaptureModel::kHidden2);
    init(m.w3, CaptureModel::kHidden2, CaptureModel::kHidden2, 1);
    m.b1.assign(CaptureModel::kHidden1, 0.0f);
    m.b2.assign(CaptureModel::kHidden2, 0.0f);
    m.b3 = 0.0f;

    // Adam over all parameters, as one flat list of pointers.
    std::vector<float*> P;
    for (auto* v : {&m.w1, &m.b1, &m.w2, &m.b2, &m.w3}) for (auto& f : *v) P.push_back(&f);
    P.push_back(&m.b3);
    const size_t np = P.size();
    std::vector<double> g(np), mo(np, 0.0), ve(np, 0.0);
    const int steps = std::max(200, static_cast<int>(opt.seconds * 2500.0));
    constexpr int batch = 32;
    constexpr int I = CaptureModel::kInputs, H1 = CaptureModel::kHidden1, H2 = CaptureModel::kHidden2;
    const size_t oW1 = 0, oB1 = oW1 + H1 * I, oW2 = oB1 + H1, oB2 = oW2 + H2 * H1, oW3 = oB2 + H2, oB3 = oW3 + H2;
    double b1p = 1.0, b2p = 1.0;
    for (int step = 0; step < steps; ++step) {
        std::fill(g.begin(), g.end(), 0.0);
        for (int b = 0; b < batch; ++b) {
            const size_t i = active[rng.next() % active.size()];
            float a[I], h1[H1], h2[H2];
            features(i, a);
            const float o = forward(m, a, h1, h2);
            const double d = 2.0 * (o - t[i]) / batch;
            double d2[H2];
            for (int j = 0; j < H2; ++j) {
                g[oW3 + static_cast<size_t>(j)] += d * h2[j];
                d2[j] = d * m.w3[static_cast<size_t>(j)] * (1.0 - h2[j] * h2[j]);
            }
            g[oB3] += d;
            double d1[H1] = {};
            for (int j = 0; j < H2; ++j) {
                g[oB2 + static_cast<size_t>(j)] += d2[j];
                for (int k = 0; k < H1; ++k) {
                    g[oW2 + static_cast<size_t>(j * H1 + k)] += d2[j] * h1[k];
                    d1[k] += d2[j] * m.w2[static_cast<size_t>(j * H1 + k)];
                }
            }
            for (int k = 0; k < H1; ++k) {
                const double dk = d1[k] * (1.0 - h1[k] * h1[k]);
                g[oB1 + static_cast<size_t>(k)] += dk;
                for (int q = 0; q < I; ++q) g[oW1 + static_cast<size_t>(k * I + q)] += dk * a[q];
            }
        }
        const double progressFrac = static_cast<double>(step) / steps;
        const double lr = 0.0004 + 0.0036 * 0.5 * (1.0 + std::cos(kPi * progressFrac)); // cosine decay
        b1p *= 0.9;
        b2p *= 0.999;
        for (size_t k = 0; k < np; ++k) {
            mo[k] = 0.9 * mo[k] + 0.1 * g[k];
            ve[k] = 0.999 * ve[k] + 0.001 * g[k] * g[k];
            const double mh = mo[k] / (1.0 - b1p), vh = ve[k] / (1.0 - b2p);
            *P[k] -= static_cast<float>(lr * mh / (std::sqrt(vh) + 1e-8));
        }
        if (progress && step % 500 == 0 && !progress(0.9 * progressFrac)) { m.w1.clear(); return m; }
    }

    // The network's output over the whole recording, then the FIR that best turns it into the amp's sound.
    std::vector<float> out(n, 0.0f);
    for (size_t i = CaptureModel::kWindow; i < n; ++i) {
        float a[I], h1[H1], h2[H2];
        features(i, a);
        out[i] = forward(m, a, h1, h2);
    }
    constexpr size_t L = CaptureModel::kFir;
    const size_t span = std::min(n, static_cast<size_t>(sr * 20.0));
    std::vector<double> r(L, 0.0), cr(L, 0.0);
    for (size_t i = 0; i < span; ++i) {
        const double oi = out[i];
        if (oi == 0.0 && t[i] == 0.0f) continue;
        for (size_t k = 0; k < L && k <= i; ++k) {
            r[k] += oi * out[i - k];
            cr[k] += static_cast<double>(t[i]) * out[i - k];
        }
    }
    r[0] = r[0] * 1.0005 + 1e-9;
    const auto h = levinson(r, cr);
    m.fir.assign(L, 0.0f);
    for (size_t k = 0; k < L; ++k) m.fir[k] = static_cast<float>(h[k]);
    // How close it got (error-to-signal ratio).
    double err = 0.0, sig = 0.0;
    for (size_t i = L; i < n; ++i) {
        double y = 0.0;
        for (size_t k = 0; k < L; ++k) y += m.fir[k] * out[i - k];
        err += (y - t[i]) * (y - t[i]);
        sig += static_cast<double>(t[i]) * t[i];
    }
    m.trainError = sig > 0 ? err / sig : 1.0;
    if (progress) progress(1.0);
    return m;
}

std::vector<float> captureTestSignal(double sr)
{
    std::vector<float> out(static_cast<size_t>(40.0 * sr), 0.0f);
    Rng rng(7);
    double t = 0.25;
    // Plucked notes and chords, quiet to loud.
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63, 440.0, 587.33, 783.99};
    while (t < 30.0) {
        const double level = 0.03 + 0.6 * std::pow(rng.uniform(), 0.7);
        const int count = rng.uniform() < 0.35 ? 3 : 1;
        const double len = rng.uniform() < 0.25 ? 0.15 : 0.4 + 1.2 * rng.uniform(); // short = palm-muted chug
        for (int c = 0; c < count; ++c) {
            const double f = notes[rng.next() % 9] * (c == 1 ? 1.4983 : c == 2 ? 2.0 : 1.0);
            const size_t start = static_cast<size_t>((t + 0.012 * c) * sr), end = std::min(out.size(), start + static_cast<size_t>(len * sr));
            const double decay = len < 0.2 ? 25.0 : 2.5;
            for (size_t i = start; i < end; ++i) {
                const double u = static_cast<double>(i - start) / sr;
                double v = 0.0;
                for (int k = 1; k <= 8; ++k) v += std::sin(2.0 * kPi * f * k * u) * std::exp(-decay * u * (0.6 + 0.4 * k)) / k;
                out[i] += static_cast<float>(level * v / count);
            }
        }
        t += len + 0.05 + 0.3 * rng.uniform();
    }
    // Sweeps at three levels, then a little silence.
    for (int s = 0; s < 3; ++s) {
        const double level = s == 0 ? 0.05 : s == 1 ? 0.2 : 0.6;
        const size_t start = static_cast<size_t>((30.5 + 3.0 * s) * sr), len = static_cast<size_t>(2.5 * sr);
        double ph = 0.0;
        for (size_t i = 0; i < len && start + i < out.size(); ++i) {
            const double u = static_cast<double>(i) / len;
            const double f = 50.0 * std::pow(8000.0 / 50.0, u);
            ph += 2.0 * kPi * f / sr;
            out[start + i] = static_cast<float>(level * std::sin(ph) * std::min(1.0, std::min(u, 1.0 - u) * 50.0));
        }
    }
    float peak = 0.0f;
    for (float v : out) peak = std::max(peak, std::fabs(v));
    if (peak > 0.0f) for (auto& v : out) v *= 0.8f / peak;
    return out;
}

void setCaptureLibrary(std::map<std::string, std::shared_ptr<const CaptureModel>> lib)
{
    std::lock_guard<std::mutex> lock(libraryMutex());
    library() = std::move(lib);
}

std::shared_ptr<const CaptureModel> findCapture(const std::string& name)
{
    std::lock_guard<std::mutex> lock(libraryMutex());
    const auto it = library().find(name);
    return it == library().end() ? nullptr : it->second;
}

namespace {

class CaptureUnit final : public FxUnit {
public:
    void prepare(double sampleRate) override { sr = sampleRate; }
    void load(const FxSlot& slot, const AudioPool*) override { runner = CaptureRunner(findCapture(slot.file)); }
    void reset() noexcept override { runner.reset(); }
    void process(float* l, float* r, int n) noexcept override
    {
        const float in = std::pow(10.0f, p(0) / 20.0f), out = std::pow(10.0f, p(1) / 20.0f), mix = p(2);
        for (int i = 0; i < n; ++i) {
            const float dry = r ? 0.5f * (l[i] + r[i]) : l[i];
            const float wet = runner.process(dry * in) * out;
            const float y = mix * wet + (1.0f - mix) * dry;
            l[i] = y;
            if (r) r[i] = y;
        }
    }
private:
    CaptureRunner runner;
};

} // namespace

std::unique_ptr<FxUnit> makeCaptureUnit() { return std::make_unique<CaptureUnit>(); }

} // namespace ohm
