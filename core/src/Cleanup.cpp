#include "ohm/Cleanup.h"

#include "ohm/Fft.h"
#include "ohm/Vocal.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {
constexpr double kPi = 3.141592653589793;

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    static Biquad lowPass(double sr, double hz, double q = 0.7071)
    {
        const double w = 2 * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        return {(1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, -2 * c / a0, (1 - al) / a0};
    }
    static Biquad highPass(double sr, double hz, double q = 0.7071)
    {
        const double w = 2 * kPi * hz / sr, c = std::cos(w), al = std::sin(w) / (2 * q), a0 = 1 + al;
        return {(1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, -2 * c / a0, (1 - al) / a0};
    }
    void run(std::vector<float>& x) const
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (float& v : x) {
            const double in = v, y = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = in; y2 = y1; y1 = y;
            v = static_cast<float>(y);
        }
    }
    // Forward and backward: zero phase, so x - filtered(x) is the exact complement.
    std::vector<float> zeroPhase(const std::vector<float>& x) const
    {
        std::vector<float> y = x;
        run(y);
        std::reverse(y.begin(), y.end());
        run(y);
        std::reverse(y.begin(), y.end());
        return y;
    }
};

template <typename F> void eachChannel(AudioData& a, F&& f)
{
    f(a.left);
    if (a.right.size() == a.left.size() && !a.right.empty()) f(a.right);
}

std::vector<float> monoOf(const AudioData& a)
{
    std::vector<float> m = a.left;
    if (a.right.size() == a.left.size())
        for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (m[i] + a.right[i]);
    return m;
}

// Moving RMS over `win` samples, centred.
std::vector<float> movingRms(const std::vector<float>& x, size_t win)
{
    std::vector<double> cs(x.size() + 1, 0.0);
    for (size_t i = 0; i < x.size(); ++i) cs[i + 1] = cs[i] + static_cast<double>(x[i]) * x[i];
    std::vector<float> out(x.size());
    for (size_t i = 0; i < x.size(); ++i) {
        const size_t a = i >= win / 2 ? i - win / 2 : 0, b = std::min(x.size(), i + win / 2 + 1);
        out[i] = static_cast<float>(std::sqrt((cs[b] - cs[a]) / static_cast<double>(b - a)));
    }
    return out;
}

// Gain envelope -> audio, with the same gain on both channels.
void applyGain(AudioData& a, const std::vector<float>& g)
{
    eachChannel(a, [&](std::vector<float>& x) { for (size_t i = 0; i < x.size() && i < g.size(); ++i) x[i] *= g[i]; });
}
} // namespace

void highPass(AudioData& audio, double hz)
{
    const Biquad hp = Biquad::highPass(audio.sampleRate, hz);
    eachChannel(audio, [&](std::vector<float>& x) { hp.run(x); });
}

int removeMouthClicks(AudioData& audio)
{
    const double sr = audio.sampleRate;
    const auto mono = monoOf(audio);
    const size_t n = mono.size();
    if (n < 64) return 0;
    // A click is a spike in the second difference far above its surroundings.
    std::vector<float> d2(n, 0.0f);
    for (size_t i = 2; i < n; ++i) d2[i] = std::fabs(mono[i] - 2 * mono[i - 1] + mono[i - 2]);
    const auto local = movingRms(d2, static_cast<size_t>(0.02 * sr));
    float peak = 0;
    for (float v : mono) peak = std::max(peak, std::fabs(v));
    const float floorLevel = peak * 0.01f;
    std::vector<std::pair<size_t, size_t>> regions;
    const size_t pad = static_cast<size_t>(0.0007 * sr), maxLen = static_cast<size_t>(0.004 * sr);
    for (size_t i = 2; i < n; ++i) {
        if (d2[i] < 7.0f * local[i] || d2[i] < floorLevel) continue;
        const size_t a = i > pad ? i - pad : 0, b = std::min(n, i + pad);
        if (!regions.empty() && a <= regions.back().second + pad) regions.back().second = b;
        else regions.push_back({a, b});
    }
    int count = 0;
    const Biquad lp = Biquad::lowPass(sr, 2500.0);
    for (const auto& [a, b] : regions) {
        if (b - a > maxLen) continue; // longer than a click: a consonant or a real attack
        const size_t ctx = static_cast<size_t>(0.005 * sr);
        const size_t s0 = a > ctx ? a - ctx : 0, s1 = std::min(n, b + ctx);
        eachChannel(audio, [&](std::vector<float>& x) {
            std::vector<float> seg(x.begin() + static_cast<long>(s0), x.begin() + static_cast<long>(s1));
            const auto smooth = lp.zeroPhase(seg);
            for (size_t i = a; i < b; ++i) {
                // Short raised-cosine blend into the smoothed signal.
                const double t = static_cast<double>(i - a) / static_cast<double>(std::max<size_t>(1, b - a));
                const float w = static_cast<float>(std::sin(kPi * t));
                x[i] = x[i] * (1 - w) + smooth[i - s0] * w;
            }
        });
        ++count;
    }
    return count;
}

int removePlosives(AudioData& audio)
{
    const double sr = audio.sampleRate;
    const auto mono = monoOf(audio);
    const size_t n = mono.size();
    if (n < static_cast<size_t>(0.1 * sr)) return 0;
    const Biquad lp = Biquad::lowPass(sr, 110.0);
    const auto low = lp.zeroPhase(mono);
    const size_t win = static_cast<size_t>(0.01 * sr);
    const auto lowRms = movingRms(low, win), allRms = movingRms(mono, win);
    float loudest = 0;
    for (float v : allRms) loudest = std::max(loudest, v);
    const size_t back = static_cast<size_t>(0.03 * sr), len = static_cast<size_t>(0.08 * sr);
    std::vector<float> w(n, 0.0f); // how much of the lows to remove
    int count = 0;
    for (size_t i = back; i < n; i += win / 2) {
        const bool burst = lowRms[i] > 0.06f * loudest && lowRms[i] > 4.0f * lowRms[i - back] + 1e-6f && lowRms[i] > 0.6f * allRms[i];
        if (!burst) continue;
        const size_t a = i > win ? i - win : 0;
        for (size_t k = a; k < std::min(n, a + len); ++k) {
            const double t = static_cast<double>(k - a) / sr;
            const double up = std::min(1.0, t / 0.004), down = std::clamp((0.08 - t) / 0.025, 0.0, 1.0);
            w[k] = std::max(w[k], static_cast<float>(std::min(up, down)));
        }
        ++count;
        i = a + len; // one plosive at a time
    }
    if (count == 0) return 0;
    eachChannel(audio, [&](std::vector<float>& x) {
        const auto lows = lp.zeroPhase(x);
        for (size_t i = 0; i < n; ++i) x[i] -= lows[i] * w[i];
    });
    return count;
}

void deEss(AudioData& audio, double maxReductionDb)
{
    const double sr = audio.sampleRate;
    if (audio.frames() < 64 || sr < 16000) return;
    const Biquad hp = Biquad::highPass(sr, 4500.0);
    const auto mono = monoOf(audio);
    const auto band = hp.zeroPhase(mono);
    const size_t win = static_cast<size_t>(0.004 * sr);
    const auto bandRms = movingRms(band, win), allRms = movingRms(mono, win);
    float loudest = 0;
    for (float v : allRms) loudest = std::max(loudest, v);
    const float minGain = static_cast<float>(std::pow(10.0, -maxReductionDb / 20.0));
    std::vector<float> g(mono.size(), 1.0f);
    for (size_t i = 0; i < mono.size(); ++i) {
        const float ratio = allRms[i] > 1e-9f ? bandRms[i] / allRms[i] : 0.0f;
        if (ratio > 0.35f && bandRms[i] > 0.02f * loudest)
            g[i] = std::max(minGain, static_cast<float>(std::pow(0.35f / ratio, 1.5f)));
    }
    // Fast attack, 60 ms release, so the "s" is caught without pumping.
    const float rel = static_cast<float>(std::exp(-1.0 / (0.06 * sr)));
    float env = 1.0f;
    for (auto& v : g) { env = v < env ? v : v + rel * (env - v); v = env; }
    const float att = static_cast<float>(std::exp(-1.0 / (0.002 * sr)));
    env = 1.0f;
    for (size_t i = g.size(); i-- > 0;) { env = g[i] < env ? g[i] : g[i] + att * (env - g[i]); g[i] = env; } // starts 2 ms early
    eachChannel(audio, [&](std::vector<float>& x) {
        const auto hi = hp.zeroPhase(x);
        for (size_t i = 0; i < x.size(); ++i) x[i] -= hi[i] * (1.0f - g[i]);
    });
}

int reduceBreaths(AudioData& audio, double reductionDb)
{
    const double sr = audio.sampleRate;
    const size_t n = audio.frames();
    if (n < static_cast<size_t>(0.2 * sr)) return 0;
    const PitchTrack tr = trackPitch(audio);
    const auto mono = monoOf(audio);
    const size_t hop = static_cast<size_t>(tr.hopSeconds * sr);
    const size_t frames = n / hop;
    std::vector<float> level(frames), zcr(frames);
    float loudest = 0;
    for (size_t f = 0; f < frames; ++f) {
        double e = 0;
        int crossings = 0;
        const size_t a = f * hop, b = std::min(n, a + 2 * hop);
        for (size_t i = a; i < b; ++i) {
            e += static_cast<double>(mono[i]) * mono[i];
            if (i > a && (mono[i] >= 0) != (mono[i - 1] >= 0)) ++crossings;
        }
        level[f] = static_cast<float>(std::sqrt(e / static_cast<double>(b - a)));
        zcr[f] = static_cast<float>(crossings) / static_cast<float>(b - a) * static_cast<float>(sr / 48000.0);
        loudest = std::max(loudest, level[f]);
    }
    auto voicedNear = [&](size_t f) {
        for (size_t k = f > 2 ? f - 2 : 0; k <= f + 2 && k < tr.hz.size(); ++k) if (tr.hz[k] > 0) return true;
        return false;
    };
    // Breath: no pitch, softer than singing but above the noise, noisy but not as bright as an "s".
    std::vector<uint8_t> cand(frames, 0);
    for (size_t f = 0; f < frames; ++f)
        cand[f] = !voicedNear(f) && level[f] > loudest * 0.004f && level[f] < loudest * 0.25f && zcr[f] > 0.03f && zcr[f] < 0.3f;
    const float target = static_cast<float>(std::pow(10.0, -reductionDb / 20.0));
    std::vector<float> g(n, 1.0f);
    const size_t fade = static_cast<size_t>(0.012 * sr);
    int count = 0;
    for (size_t f = 0; f < frames;) {
        if (!cand[f]) { ++f; continue; }
        size_t e = f;
        while (e < frames && cand[e]) ++e;
        const double dur = static_cast<double>(e - f) * tr.hopSeconds;
        if (dur >= 0.12 && dur <= 1.0) {
            const size_t a = f * hop, b = std::min(n, e * hop);
            for (size_t i = a; i < b; ++i) {
                const float inW = std::min(1.0f, static_cast<float>(i - a) / static_cast<float>(fade));
                const float outW = std::min(1.0f, static_cast<float>(b - i) / static_cast<float>(fade));
                g[i] = 1.0f - (1.0f - target) * std::min(inW, outW);
            }
            ++count;
        }
        f = e;
    }
    if (count) applyGain(audio, g);
    return count;
}

double reduceNoise(AudioData& audio, double amount)
{
    const size_t N = 2048, hop = N / 4, bins = N / 2 + 1;
    const size_t n = audio.frames();
    if (n < N * 4 || amount <= 0) return -120.0;
    std::vector<double> win(N);
    for (size_t i = 0; i < N; ++i) win[i] = std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * static_cast<double>(i) / static_cast<double>(N)));
    const size_t frames = (n + N) / hop;
    auto frameStart = [&](size_t f) { return static_cast<long>(f * hop) - static_cast<long>(N); };

    // Noise profile from the mono mix: per bin, the average over the quietest 10% of frames.
    const auto mono = monoOf(audio);
    std::vector<std::vector<float>> mags(frames, std::vector<float>(bins));
    std::vector<double> energy(frames, 0.0);
    std::vector<Cx> buf(N);
    for (size_t f = 0; f < frames; ++f) {
        const long s = frameStart(f);
        for (size_t i = 0; i < N; ++i) {
            const long k = s + static_cast<long>(i);
            buf[i] = Cx(k >= 0 && k < static_cast<long>(n) ? mono[static_cast<size_t>(k)] * win[i] : 0.0, 0.0);
        }
        fft(buf, false);
        for (size_t b = 0; b < bins; ++b) { mags[f][b] = static_cast<float>(std::abs(buf[b])); energy[f] += mags[f][b] * mags[f][b]; }
    }
    // Frames fully inside the audio only.
    std::vector<size_t> order;
    for (size_t f = 0; f < frames; ++f)
        if (frameStart(f) >= 0 && frameStart(f) + static_cast<long>(N) <= static_cast<long>(n)) order.push_back(f);
    if (order.size() < 10) return -120.0;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return energy[a] < energy[b]; });
    const size_t quiet = std::max<size_t>(5, order.size() / 10);
    std::vector<double> noise(bins, 0.0);
    for (size_t q = 0; q < quiet; ++q) for (size_t b = 0; b < bins; ++b) noise[b] += mags[order[q]][b];
    double noisePower = 0, winPower = 0;
    for (size_t b = 0; b < bins; ++b) { noise[b] /= static_cast<double>(quiet); noisePower += noise[b] * noise[b]; }
    for (double w : win) winPower += w * w;
    const double noiseRms = std::sqrt(2.0 * noisePower / (winPower * static_cast<double>(N)));
    if (noiseRms < 1e-6) return -120.0; // digital silence: nothing to remove

    // Spectral gain per frame and bin, smoothed over frequency and time against "musical noise".
    const double over = 1.0 + 1.5 * amount;
    const double floorGain = std::pow(10.0, -(6.0 + 14.0 * amount) / 20.0);
    std::vector<std::vector<float>> gain(frames, std::vector<float>(bins, 1.0f));
    std::vector<float> prev(bins, 1.0f);
    for (size_t f = 0; f < frames; ++f) {
        std::vector<float> g(bins);
        for (size_t b = 0; b < bins; ++b) {
            const double m = std::max(1e-12, static_cast<double>(mags[f][b]));
            g[b] = static_cast<float>(std::max(floorGain, 1.0 - over * noise[b] / m));
        }
        for (size_t b = 0; b < bins; ++b) {
            const float avg = (g[b > 0 ? b - 1 : b] + g[b] + g[b + 1 < bins ? b + 1 : b]) / 3.0f;
            gain[f][b] = std::max(avg, prev[b] * 0.55f); // gentle release
            prev[b] = gain[f][b];
        }
    }
    // Same gains on each channel, overlap-add with the sqrt-Hann window (sum = 2 at 75 % overlap).
    eachChannel(audio, [&](std::vector<float>& x) {
        std::vector<double> out(n, 0.0);
        for (size_t f = 0; f < frames; ++f) {
            const long s = frameStart(f);
            for (size_t i = 0; i < N; ++i) {
                const long k = s + static_cast<long>(i);
                buf[i] = Cx(k >= 0 && k < static_cast<long>(n) ? x[static_cast<size_t>(k)] * win[i] : 0.0, 0.0);
            }
            fft(buf, false);
            for (size_t b = 0; b < bins; ++b) {
                buf[b] *= gain[f][b];
                if (b > 0 && b < N / 2) buf[N - b] = std::conj(buf[b]);
            }
            fft(buf, true);
            for (size_t i = 0; i < N; ++i) {
                const long k = s + static_cast<long>(i);
                if (k >= 0 && k < static_cast<long>(n)) out[static_cast<size_t>(k)] += buf[i].real() / static_cast<double>(N) * win[i];
            }
        }
        for (size_t i = 0; i < n; ++i) x[i] = static_cast<float>(out[i] / 2.0);
    });
    return 20.0 * std::log10(noiseRms);
}

CleanupReport cleanUpVocal(AudioData& audio)
{
    CleanupReport r;
    highPass(audio, 70.0);
    r.clicks = removeMouthClicks(audio);
    r.plosives = removePlosives(audio);
    r.noiseDb = reduceNoise(audio, 0.8);
    deEss(audio, 6.0);
    r.breaths = reduceBreaths(audio, 10.0);
    return r;
}

} // namespace ohm
