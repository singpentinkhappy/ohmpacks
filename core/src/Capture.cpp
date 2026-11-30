#include "ohm/Capture.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace ohm {

namespace {
constexpr size_t kHop = 256;

float monoAt(const AudioData& d, size_t i)
{
    return d.right.size() == d.left.size() ? 0.5f * (d.left[i] + d.right[i]) : d.left[i];
}
} // namespace

std::vector<CapturedHit> findHits(const AudioData& rec)
{
    std::vector<CapturedHit> hits;
    const size_t n = rec.frames();
    if (n < kHop * 4 || rec.sampleRate <= 0) return hits;
    const size_t frames = n / kHop;
    std::vector<float> env(frames);
    for (size_t f = 0; f < frames; ++f) {
        double s = 0;
        for (size_t i = f * kHop; i < (f + 1) * kHop; ++i) { const float x = monoAt(rec, i); s += x * x; }
        env[f] = static_cast<float>(std::sqrt(s / kHop));
    }
    std::vector<float> sorted = env;
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<long>(frames / 10), sorted.end());
    const float floor = sorted[frames / 10];
    const float top = *std::max_element(env.begin(), env.end());
    if (top < 1e-4f) return hits;
    const float thr = std::max({floor * 4.0f, top * 0.02f, 1e-4f});
    const double hopSec = static_cast<double>(kHop) / rec.sampleRate;
    const size_t quiet = std::max<size_t>(2, static_cast<size_t>(0.05 / hopSec));    // 50 ms below = ended
    const size_t minLen = std::max<size_t>(2, static_cast<size_t>(0.03 / hopSec));   // shorter = a click
    const size_t minSplit = static_cast<size_t>(0.08 / hopSec);                      // re-strikes at least 80 ms apart
    const size_t maxLen = static_cast<size_t>(10.0 / hopSec);

    auto close = [&](size_t s, size_t lastLoud) {
        if (lastLoud + 1 - s < minLen) return;
        CapturedHit h;
        const size_t pre = static_cast<size_t>(0.002 * rec.sampleRate);
        h.start = s * kHop > pre ? s * kHop - pre : 0;
        h.length = std::min(n, (lastLoud + 2) * kHop) - h.start;
        for (size_t i = h.start; i < h.start + h.length; ++i) h.peak = std::max(h.peak, std::fabs(monoAt(rec, i)));
        hits.push_back(h);
    };
    bool in = false;
    size_t start = 0, lastLoud = 0;
    for (size_t f = 0; f < frames; ++f) {
        const float e = env[f];
        if (!in) {
            if (e > thr) { in = true; start = f > 0 ? f - 1 : 0; lastLoud = f; }
            continue;
        }
        const float before = env[f >= 2 ? f - 2 : 0];
        if (f - start >= minSplit && e > thr * 3.0f && e > before * 2.5f) { // struck again
            close(start, f - 2);
            start = f - 1; lastLoud = f;
            continue;
        }
        if (e > thr * 0.7f) lastLoud = f;
        if (f - lastLoud >= quiet || f - start >= maxLen) { close(start, lastLoud); in = false; }
    }
    if (in) close(start, lastLoud);
    return hits;
}

double detectPitch(const float* x, size_t n, double sr)
{
    const size_t tauMin = static_cast<size_t>(sr / 2000.0), tauMax = static_cast<size_t>(sr / 40.0);
    if (n < tauMax + 256) return 0;
    const size_t w = std::min<size_t>(2048, n - tauMax);
    std::vector<double> d(tauMax + 2, 0.0);
    for (size_t tau = 1; tau <= tauMax + 1; ++tau) {
        double s = 0;
        for (size_t i = 0; i < w; ++i) { const double v = x[i] - x[i + tau]; s += v * v; }
        d[tau] = s;
    }
    // Cumulative mean normalised difference.
    std::vector<double> cm(tauMax + 2, 1.0);
    double run = 0;
    for (size_t tau = 1; tau <= tauMax + 1; ++tau) {
        run += d[tau];
        cm[tau] = run > 0 ? d[tau] * static_cast<double>(tau) / run : 1.0;
    }
    size_t best = 0;
    for (size_t tau = std::max<size_t>(2, tauMin); tau <= tauMax; ++tau)
        if (cm[tau] < 0.15) {
            while (tau + 1 <= tauMax && cm[tau + 1] < cm[tau]) ++tau;
            best = tau;
            break;
        }
    if (best == 0) { // no dip under the threshold: take the deepest one if it is clear enough
        best = std::max<size_t>(2, tauMin);
        for (size_t tau = best; tau <= tauMax; ++tau) if (cm[tau] < cm[best]) best = tau;
        if (cm[best] > 0.35) return 0;
    }
    const double a = cm[best - 1], b = cm[best], c = cm[best + 1];
    const double den = a - 2 * b + c;
    const double shift = std::fabs(den) > 1e-12 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
    return sr / (static_cast<double>(best) + shift);
}

CapturePlan planCapture(const AudioData& rec)
{
    CapturePlan plan;
    auto hits = findHits(rec);
    if (hits.empty()) return plan;
    // Pitch from the steady part: skip the first 30 ms of strike noise.
    std::vector<float> mono;
    for (auto& h : hits) {
        const size_t skip = std::min(h.length / 3, static_cast<size_t>(0.03 * rec.sampleRate));
        const size_t len = std::min(h.length - skip, static_cast<size_t>(0.2 * rec.sampleRate));
        mono.resize(len);
        for (size_t i = 0; i < len; ++i) mono[i] = monoAt(rec, h.start + skip + i);
        h.pitchHz = detectPitch(mono.data(), len, rec.sampleRate);
    }
    const auto pitchedCount = std::count_if(hits.begin(), hits.end(), [](const CapturedHit& h) { return h.pitchHz > 0; });
    plan.pitched = pitchedCount * 2 >= static_cast<long>(hits.size());
    if (plan.pitched) hits.erase(std::remove_if(hits.begin(), hits.end(), [](const CapturedHit& h) { return h.pitchHz <= 0; }), hits.end());
    if (hits.size() > 64) hits.resize(64);

    // Group hits by pitch (within half a semitone); unpitched sounds form one group at middle C.
    auto keyOf = [&](const CapturedHit& h) { return plan.pitched ? 69.0 + 12.0 * std::log2(h.pitchHz / 440.0) : 60.0; };
    std::vector<size_t> order(hits.size());
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return keyOf(hits[a]) < keyOf(hits[b]); });
    std::vector<std::vector<size_t>> groups;
    for (size_t i : order) {
        if (groups.empty() || keyOf(hits[i]) - keyOf(hits[groups.back().front()]) > 0.5) groups.push_back({});
        groups.back().push_back(i);
    }
    std::vector<double> roots;
    for (const auto& g : groups) {
        double sum = 0;
        for (size_t i : g) sum += keyOf(hits[i]);
        roots.push_back(sum / static_cast<double>(g.size()));
    }
    float maxPeak = 0;
    for (const auto& h : hits) maxPeak = std::max(maxPeak, h.peak);
    const double gain = maxPeak > 0 ? 0.8 / maxPeak : 1.0;

    for (size_t gi = 0; gi < groups.size(); ++gi) {
        auto g = groups[gi];
        std::sort(g.begin(), g.end(), [&](size_t a, size_t b) { return hits[a].peak < hits[b].peak; });
        // Velocity layers when the same sound was played clearly softer and louder (4 dB or more).
        const float lo = hits[g.front()].peak, hi = hits[g.back()].peak;
        const int layers = (g.size() >= 2 && hi > lo * 1.6f) ? static_cast<int>(std::min<size_t>(3, g.size())) : 1;
        for (size_t k = 0; k < g.size(); ++k) {
            const int layer = static_cast<int>(k * static_cast<size_t>(layers) / g.size());
            SampleZone z;
            z.rootKey = roots[gi];
            const double root = std::round(roots[gi]);
            z.loKey = gi == 0 ? 0 : static_cast<int>(std::floor((std::round(roots[gi - 1]) + root) / 2.0)) + 1;
            z.hiKey = gi + 1 == groups.size() ? 127 : static_cast<int>(std::floor((root + std::round(roots[gi + 1])) / 2.0));
            z.loVel = 1 + 127 * layer / layers;
            z.hiVel = 127 * (layer + 1) / layers;
            z.gain = gain;
            plan.hits.push_back(hits[g[k]]);
            plan.zones.push_back(z);
        }
    }
    return plan;
}

AudioData sliceHit(const AudioData& rec, const CapturedHit& h)
{
    AudioData out;
    out.sampleRate = rec.sampleRate;
    const size_t n = std::min(h.length, rec.frames() - std::min(rec.frames(), h.start));
    const bool stereo = rec.right.size() == rec.left.size();
    out.left.assign(rec.left.begin() + static_cast<long>(h.start), rec.left.begin() + static_cast<long>(h.start + n));
    if (stereo) out.right.assign(rec.right.begin() + static_cast<long>(h.start), rec.right.begin() + static_cast<long>(h.start + n));
    const size_t fadeIn = std::min(n / 4, static_cast<size_t>(0.002 * rec.sampleRate));
    const size_t fadeOut = std::min(n / 4, static_cast<size_t>(0.02 * rec.sampleRate));
    for (size_t i = 0; i < fadeIn; ++i) {
        const float g = static_cast<float>(i) / static_cast<float>(fadeIn);
        out.left[i] *= g;
        if (stereo) out.right[i] *= g;
    }
    for (size_t i = 0; i < fadeOut; ++i) {
        const float g = static_cast<float>(i) / static_cast<float>(fadeOut);
        out.left[n - 1 - i] *= g;
        if (stereo) out.right[n - 1 - i] *= g;
    }
    return out;
}

} // namespace ohm
