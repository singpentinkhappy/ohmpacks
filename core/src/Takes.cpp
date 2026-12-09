#include "ohm/Takes.h"

#include "ohm/Vocal.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {
constexpr double kHalfPi = 1.5707963267948966;

void mergeComp(std::vector<CompSegment>& comp)
{
    std::vector<CompSegment> out;
    for (const auto& s : comp) {
        if (!out.empty() && s.at - out.back().at < 1e-6) { out.back().take = s.take; } // zero-length part
        else out.push_back(s);
        if (out.size() >= 2 && out[out.size() - 2].take == out.back().take) out.pop_back();
    }
    if (!out.empty()) out.front().at = 0.0;
    comp = std::move(out);
}

const AudioData* audioOf(const AudioPool& pool, const std::string& file)
{
    const auto it = pool.find(file);
    return it == pool.end() || !it->second ? nullptr : it->second.get();
}
} // namespace

void syncCompHead(AudioClip& clip)
{
    if (!clip.isComped()) return;
    const auto& t = clip.takes[static_cast<size_t>(std::clamp(clip.comp.front().take, 0, static_cast<int>(clip.takes.size()) - 1))];
    clip.file = t.file;
    clip.offset = t.offset;
}

void addTake(AudioClip& clip, const Take& take)
{
    if (clip.takes.empty()) clip.takes.push_back({clip.file, clip.offset});
    clip.takes.push_back(take);
    clip.comp = {{0.0, static_cast<int>(clip.takes.size()) - 1}};
    clip.unedited.clear(); // the pitch edits belonged to the previous audio
    clip.noteEdits.clear();
    clip.voice = {};
    syncCompHead(clip);
}

int takeAt(const AudioClip& clip, double at) noexcept
{
    if (!clip.isComped()) return 0;
    int take = clip.comp.front().take;
    for (const auto& s : clip.comp) {
        if (s.at > at + 1e-9) break;
        take = s.take;
    }
    return take;
}

void swipeComp(AudioClip& clip, double from, double to, int take)
{
    if (!clip.isComped() || take < 0 || take >= static_cast<int>(clip.takes.size())) return;
    from = std::clamp(std::min(from, to), 0.0, clip.length);
    to = std::clamp(std::max(from, to), 0.0, clip.length);
    if (to - from < 1e-6) return;
    std::vector<double> at{0.0, from, to};
    for (const auto& s : clip.comp) at.push_back(s.at);
    std::sort(at.begin(), at.end());
    at.erase(std::unique(at.begin(), at.end(), [](double a, double b) { return std::fabs(a - b) < 1e-9; }), at.end());
    std::vector<CompSegment> next;
    for (double a : at) {
        if (a >= clip.length - 1e-9) break;
        next.push_back({a, a >= from - 1e-9 && a < to - 1e-9 ? take : takeAt(clip, a)});
    }
    mergeComp(next);
    clip.comp = std::move(next);
    syncCompHead(clip);
}

void removeTake(AudioClip& clip, int take)
{
    if (!clip.isComped() || take < 0 || take >= static_cast<int>(clip.takes.size())) return;
    int replacement = take > 0 ? take - 1 : 1;
    if (replacement > take) --replacement;
    clip.takes.erase(clip.takes.begin() + take);
    for (auto& s : clip.comp) {
        if (s.take == take) s.take = replacement;
        else if (s.take > take) --s.take;
    }
    mergeComp(clip.comp);
    if (clip.takes.size() == 1) {
        clip.file = clip.takes[0].file;
        clip.offset = clip.takes[0].offset;
        clip.takes.clear();
        clip.comp.clear();
        return;
    }
    syncCompHead(clip);
}

std::vector<CompPlay> compPlays(const AudioClip& clip, double bpm)
{
    const double spb = 60.0 / std::max(1.0, bpm);
    if (!clip.isComped()) return {{0.0, clip.length, clip.offset, 0.0, 0.0, -1}};
    const double xf = kCompCrossfadeSeconds / spb;
    std::vector<CompPlay> plays;
    for (size_t i = 0; i < clip.comp.size(); ++i) {
        const auto& s = clip.comp[i];
        const double end = i + 1 < clip.comp.size() ? clip.comp[i + 1].at : clip.length;
        if (end - s.at < 1e-9 || s.take < 0 || s.take >= static_cast<int>(clip.takes.size())) continue;
        CompPlay p;
        p.take = s.take;
        p.from = s.at;
        p.to = end;
        if (i > 0) { p.from -= xf / 2; p.fadeIn = xf; }
        if (i + 1 < clip.comp.size()) { p.to += xf / 2; p.fadeOut = xf; }
        p.offsetSeconds = std::max(0.0, clip.takes[static_cast<size_t>(s.take)].offset + p.from * spb);
        plays.push_back(p);
    }
    return plays;
}

float compFadeGain(const CompPlay& p, double x) noexcept
{
    double g = 1.0;
    if (p.fadeIn > 0 && x < p.from + p.fadeIn) g *= std::sin(kHalfPi * std::clamp((x - p.from) / p.fadeIn, 0.0, 1.0));
    if (p.fadeOut > 0 && x > p.to - p.fadeOut) g *= std::cos(kHalfPi * std::clamp((x - (p.to - p.fadeOut)) / p.fadeOut, 0.0, 1.0));
    return static_cast<float>(g);
}

AudioData renderClip(const AudioClip& clip, const AudioPool& pool, double bpm)
{
    AudioData out;
    const double spb = 60.0 / std::max(1.0, bpm);
    const auto plays = compPlays(clip, bpm);
    bool stereo = false, found = false;
    for (const auto& p : plays)
        if (const AudioData* d = audioOf(pool, p.file(clip))) {
            if (!found) out.sampleRate = d->sampleRate;
            found = true;
            stereo = stereo || d->right.size() == d->frames();
        }
    const size_t n = static_cast<size_t>(std::max(0.0, clip.length * spb * out.sampleRate));
    out.left.assign(n, 0.0f);
    if (stereo) out.right.assign(n, 0.0f);
    for (const auto& p : plays) {
        const AudioData* d = audioOf(pool, p.file(clip));
        if (!d) continue;
        const bool dStereo = d->right.size() == d->frames();
        const size_t i0 = static_cast<size_t>(std::max(0.0, p.from * spb * out.sampleRate));
        const size_t i1 = std::min(n, static_cast<size_t>(std::max(0.0, p.to * spb * out.sampleRate)));
        for (size_t i = i0; i < i1; ++i) {
            const double x = static_cast<double>(i) / out.sampleRate / spb; // beats from the clip start
            const double src = (p.offsetSeconds + (x - p.from) * spb) * d->sampleRate;
            const size_t k = static_cast<size_t>(src);
            if (src < 0 || k + 1 >= d->frames()) continue;
            const float fr = static_cast<float>(src - static_cast<double>(k));
            const float g = compFadeGain(p, x);
            const float l = d->left[k] + fr * (d->left[k + 1] - d->left[k]);
            const float r = dStereo ? d->right[k] + fr * (d->right[k + 1] - d->right[k]) : l;
            out.left[i] += l * g;
            if (stereo) out.right[i] += r * g;
        }
    }
    return out;
}

std::vector<CompSegment> bestTakes(const AudioClip& clip, const AudioPool& pool, double bpm, const std::vector<double>& steps)
{
    if (!clip.isComped()) return clip.comp;
    const double spb = 60.0 / std::max(1.0, bpm);
    const double hop = 0.01;
    const size_t frames = static_cast<size_t>(clip.length * spb / hop) + 1;
    const size_t takes = clip.takes.size();

    // Per take and frame (10 ms on the clip's timeline): level, sung pitch error, clipping.
    std::vector<std::vector<float>> level(takes, std::vector<float>(frames, 0.0f)), err(takes, std::vector<float>(frames, -1.0f));
    std::vector<std::vector<uint8_t>> clipped(takes, std::vector<uint8_t>(frames, 0));
    std::vector<bool> present(takes, false);
    float loudest = 0;
    for (size_t t = 0; t < takes; ++t) {
        const AudioData* d = audioOf(pool, clip.takes[t].file);
        if (!d || d->frames() == 0) continue;
        present[t] = true;
        const PitchTrack tr = trackPitch(*d);
        const double off = clip.takes[t].offset;
        const size_t win = static_cast<size_t>(0.02 * d->sampleRate);
        for (size_t f = 0; f < frames; ++f) {
            const double sec = off + static_cast<double>(f) * hop;
            const long s0 = static_cast<long>(sec * d->sampleRate) - static_cast<long>(win / 2);
            double e = 0;
            uint8_t clips = 0;
            for (size_t i = 0; i < win; ++i) {
                const long k = s0 + static_cast<long>(i);
                if (k < 0 || k >= static_cast<long>(d->frames())) continue;
                const float v = d->left[static_cast<size_t>(k)];
                e += v * v;
                if (std::fabs(v) > 0.98f) clips = 1;
            }
            level[t][f] = static_cast<float>(std::sqrt(e / static_cast<double>(win)));
            clipped[t][f] = clips;
            loudest = std::max(loudest, level[t][f]);
            const float hz = tr.hz.empty() ? 0.0f : tr.hz[tr.frameAt(sec)];
            if (hz > 0 && sec >= 0) {
                if (steps.empty()) { err[t][f] = 0.0f; continue; }
                const double c = 1200.0 * std::log2(hz / 440.0);
                const auto it = std::lower_bound(steps.begin(), steps.end(), c);
                double best = 1e9;
                if (it != steps.end()) best = std::fabs(*it - c);
                if (it != steps.begin()) best = std::min(best, std::fabs(*(it - 1) - c));
                err[t][f] = static_cast<float>(std::min(best, 100.0));
            }
        }
    }
    if (loudest <= 0) return clip.comp;

    // Cut points: the middle of every pause (60 ms or more) where all takes are quiet.
    std::vector<size_t> cuts{0};
    size_t run = 0;
    bool heard = false; // no cut in the silence before the first sound
    for (size_t f = 0; f <= frames; ++f) {
        bool quiet = f < frames;
        for (size_t t = 0; quiet && t < takes; ++t) quiet = level[t][f] < loudest * 0.06f;
        if (quiet) { ++run; continue; }
        if (heard && run >= 6 && f - run / 2 > cuts.back() + 10 && f < frames) cuts.push_back(f - run / 2);
        heard = true;
        run = 0;
    }
    cuts.push_back(frames);

    std::vector<CompSegment> comp;
    int previous = -1;
    for (size_t r = 0; r + 1 < cuts.size(); ++r) {
        const size_t a = cuts[r], b = cuts[r + 1];
        std::vector<double> energy(takes, 0), voiced(takes, 0), errSum(takes, 0), clipCount(takes, 0);
        for (size_t t = 0; t < takes; ++t)
            for (size_t f = a; f < b; ++f) {
                energy[t] += level[t][f] * level[t][f];
                clipCount[t] += clipped[t][f];
                if (err[t][f] >= 0) { voiced[t] += 1; errSum[t] += err[t][f]; }
            }
        const double maxEnergy = *std::max_element(energy.begin(), energy.end());
        const double maxVoiced = *std::max_element(voiced.begin(), voiced.end());
        int pick = static_cast<int>(takes) - 1;
        double best = -1e18;
        for (size_t t = 0; t < takes; ++t) {
            double score = present[t] ? 0.0 : -1e12;
            score -= voiced[t] > 0 ? errSum[t] / voiced[t] : 0.0;           // cents off the scale
            score -= 5000.0 * clipCount[t] / static_cast<double>(b - a);     // distortion
            if (energy[t] < 0.35 * maxEnergy) score -= 40.0;                 // missed or mumbled entry
            if (voiced[t] < 0.7 * maxVoiced) score -= 30.0;                  // words missing
            if (static_cast<int>(t) == previous) score += 3.0;               // fewer joins
            if (score >= best) { best = score; pick = static_cast<int>(t); } // ties: the newer take
        }
        comp.push_back({static_cast<double>(a) * hop / spb, pick});
        previous = pick;
    }
    mergeComp(comp);
    return comp;
}

} // namespace ohm
