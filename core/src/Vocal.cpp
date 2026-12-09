#include "ohm/Vocal.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ohm {

namespace {
constexpr double kPi = 3.141592653589793;

std::vector<float> monoOf(const AudioData& a)
{
    std::vector<float> m(a.frames());
    const bool stereo = a.right.size() == a.left.size();
    for (size_t i = 0; i < m.size(); ++i) m[i] = stereo ? 0.5f * (a.left[i] + a.right[i]) : a.left[i];
    return m;
}

double centsOf(double hz) { return 1200.0 * std::log2(hz / 440.0); }

// Nearest step with hysteresis: keep the current step until another is clearly closer.
struct StepFollower {
    const std::vector<double>& steps;
    long current = -1;
    long follow(double cents)
    {
        const auto it = std::lower_bound(steps.begin(), steps.end(), cents);
        long best = static_cast<long>(it - steps.begin());
        if (best >= static_cast<long>(steps.size())) best = static_cast<long>(steps.size()) - 1;
        if (best > 0 && std::fabs(steps[static_cast<size_t>(best - 1)] - cents) < std::fabs(steps[static_cast<size_t>(best)] - cents)) --best;
        if (current < 0 || std::fabs(steps[static_cast<size_t>(best)] - cents) + 20.0 < std::fabs(steps[static_cast<size_t>(current)] - cents))
            current = best;
        return current;
    }
};
} // namespace

PitchTrack trackPitch(const AudioData& audio)
{
    PitchTrack tr;
    if (audio.frames() < 1024 || audio.sampleRate <= 0) return tr;
    // Work at about 24 kHz: enough for a voice's fundamental and four times cheaper.
    const auto mono = monoOf(audio);
    const int dec = audio.sampleRate >= 40000 ? 2 : 1;
    std::vector<float> x(mono.size() / static_cast<size_t>(dec));
    for (size_t i = 0; i < x.size(); ++i) {
        const size_t j = i * static_cast<size_t>(dec);
        x[i] = dec == 1 ? mono[j] : 0.25f * mono[j > 0 ? j - 1 : 0] + 0.5f * mono[j] + 0.25f * mono[std::min(mono.size() - 1, j + 1)];
    }
    const double sr = audio.sampleRate / dec;
    const size_t hop = static_cast<size_t>(tr.hopSeconds * sr);
    const size_t win = static_cast<size_t>(0.025 * sr);
    const size_t tauMin = static_cast<size_t>(sr / 1000.0), tauMax = static_cast<size_t>(sr / 70.0);
    const size_t frames = x.size() / hop + 1;
    tr.hz.assign(frames, 0.0f);
    float loudest = 0;
    std::vector<float> level(frames, 0.0f);
    for (size_t f = 0; f < frames; ++f) {
        const size_t s = f * hop;
        double e = 0;
        for (size_t i = s; i < std::min(x.size(), s + win); ++i) e += x[i] * x[i];
        level[f] = static_cast<float>(std::sqrt(e / static_cast<double>(win)));
        loudest = std::max(loudest, level[f]);
    }
    std::vector<double> d(tauMax + 2), cm(tauMax + 2);
    for (size_t f = 0; f < frames; ++f) {
        const size_t s = f * hop;
        if (s + win + tauMax + 1 >= x.size() || level[f] < loudest * 0.03f) continue;
        double run = 0;
        cm[0] = 1;
        for (size_t tau = 1; tau <= tauMax + 1; ++tau) {
            double sum = 0;
            const float* a = x.data() + s;
            const float* b = a + tau;
            for (size_t i = 0; i < win; ++i) { const double v = a[i] - b[i]; sum += v * v; }
            d[tau] = sum;
            run += sum;
            cm[tau] = run > 0 ? sum * static_cast<double>(tau) / run : 1.0;
        }
        size_t best = 0;
        for (size_t tau = tauMin; tau <= tauMax; ++tau)
            if (cm[tau] < 0.15) {
                while (tau + 1 <= tauMax && cm[tau + 1] < cm[tau]) ++tau;
                best = tau;
                break;
            }
        if (best == 0) {
            best = tauMin;
            for (size_t tau = tauMin; tau <= tauMax; ++tau) if (cm[tau] < cm[best]) best = tau;
            if (cm[best] > 0.3) continue;
        }
        const double a = cm[best - 1], b = cm[best], c = cm[best + 1];
        const double den = a - 2 * b + c;
        const double shift = std::fabs(den) > 1e-12 ? std::clamp(0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
        tr.hz[f] = static_cast<float>(sr / (static_cast<double>(best) + shift));
    }
    // Remove single-frame octave jumps with a 5-frame median on voiced runs.
    std::vector<float> out = tr.hz;
    for (size_t f = 2; f + 2 < frames; ++f) {
        if (tr.hz[f] <= 0) continue;
        float w[5];
        int n = 0;
        for (size_t k = f - 2; k <= f + 2; ++k) if (tr.hz[k] > 0) w[n++] = tr.hz[k];
        if (n >= 3) { std::nth_element(w, w + n / 2, w + n); out[f] = w[n / 2]; }
    }
    tr.hz = std::move(out);
    return tr;
}

std::vector<double> scaleStepsCents(const Tuning& tuning, int key)
{
    std::vector<double> steps;
    const int n = std::max(1, tuning.notesPerOctave());
    for (int deg = -6 * n; deg <= 6 * n; ++deg) {
        const double hz = tuning.frequency(deg, key, 0);
        if (hz >= 30.0 && hz <= 4000.0) steps.push_back(centsOf(hz));
    }
    std::sort(steps.begin(), steps.end());
    return steps;
}

std::vector<float> correctionRatios(const PitchTrack& tr, const std::vector<double>& steps, const VocalFixSettings& s)
{
    std::vector<float> r(tr.hz.size(), 1.0f);
    if (steps.empty()) return r;
    StepFollower follow{steps};
    const double coeff = s.speed > 0 ? std::exp(-tr.hopSeconds / s.speed) : 0.0;
    double shift = 0;
    bool wasVoiced = false;
    for (size_t f = 0; f < tr.hz.size(); ++f) {
        if (tr.hz[f] <= 0) { wasVoiced = false; follow.current = -1; r[f] = static_cast<float>(std::exp2(shift * s.amount / 1200.0)); continue; }
        const double c = centsOf(tr.hz[f]);
        const double err = steps[static_cast<size_t>(follow.follow(c))] - c;
        // A new note starts already corrected; inside a note the correction moves
        // only as fast as the speed allows, so faster movements (ornaments) stay.
        shift = wasVoiced ? err + (shift - err) * coeff : err;
        wasVoiced = true;
        r[f] = static_cast<float>(std::exp2(shift * s.amount / 1200.0));
    }
    return r;
}

std::vector<float> harmonyRatios(const PitchTrack& tr, const std::vector<double>& steps, int k)
{
    std::vector<float> r(tr.hz.size(), 1.0f);
    if (steps.empty()) return r;
    StepFollower follow{steps};
    float last = 1.0f;
    for (size_t f = 0; f < tr.hz.size(); ++f) {
        if (tr.hz[f] <= 0) { follow.current = -1; r[f] = last; continue; }
        const long s = follow.follow(centsOf(tr.hz[f]));
        const long t = std::clamp(s + k, 0L, static_cast<long>(steps.size()) - 1);
        last = r[f] = static_cast<float>(std::exp2((steps[static_cast<size_t>(t)] - steps[static_cast<size_t>(s)]) / 1200.0));
    }
    return r;
}

std::vector<float> doubleRatios(const PitchTrack& tr, unsigned seed)
{
    std::vector<float> r(tr.hz.size(), 1.0f);
    double a = 0, b = 0;
    uint32_t x = seed * 2654435761u + 1u;
    for (size_t f = 0; f < r.size(); ++f) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        const double n = static_cast<double>(x) / 4294967296.0 * 2.0 - 1.0;
        a += (n * 7.0 - a) * 0.02; // slow wander of a few cents
        b += (a - b) * 0.05;
        r[f] = static_cast<float>(std::exp2(b / 1200.0));
    }
    return r;
}

std::vector<VocalNote> detectNotes(const PitchTrack& tr)
{
    std::vector<VocalNote> notes;
    const size_t n = tr.hz.size();
    std::vector<double> c(n, 0.0);
    for (size_t f = 0; f < n; ++f) if (tr.hz[f] > 0) c[f] = centsOf(tr.hz[f]);
    auto medianOf = [&](size_t a, size_t b) {
        std::vector<double> v(c.begin() + static_cast<long>(a), c.begin() + static_cast<long>(b));
        std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
        return v[v.size() / 2];
    };
    size_t f = 0;
    while (f < n) {
        if (tr.hz[f] <= 0) { ++f; continue; }
        size_t runEnd = f;
        while (runEnd < n && tr.hz[runEnd] > 0) ++runEnd;
        // Inside a voiced run: split where the pitch leaves the note's centre for 8 frames.
        size_t begin = f;
        size_t away = 0;
        for (size_t k = f; k < runEnd; ++k) {
            const double centre = medianOf(begin, std::max(k, begin + 1));
            if (k - begin >= 6 && std::fabs(c[k] - centre) > 80.0) {
                if (++away >= 8) {
                    const size_t split = k + 1 - away;
                    notes.push_back({begin, split, medianOf(begin, split)});
                    begin = split;
                    away = 0;
                }
            } else {
                away = 0;
            }
        }
        if (runEnd - begin >= 6 || notes.empty() || notes.back().end != begin) {
            if (runEnd > begin) notes.push_back({begin, runEnd, medianOf(begin, runEnd)});
        } else {
            notes.back().end = runEnd; // a short tail belongs to the note before
        }
        f = runEnd;
    }
    return notes;
}

std::vector<NoteEdit> matchNoteEdits(const PitchTrack& tr, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& saved)
{
    std::vector<NoteEdit> edits(notes.size());
    for (size_t i = 0; i < notes.size(); ++i) edits[i].at = notes[i].seconds(tr);
    for (const auto& e : saved) {
        const double frame = e.at / tr.hopSeconds;
        for (size_t i = 0; i < notes.size(); ++i)
            if (frame >= static_cast<double>(notes[i].begin) && frame < static_cast<double>(notes[i].end)) {
                const double at = edits[i].at;
                edits[i] = e;
                edits[i].at = at;
                break;
            }
    }
    return edits;
}

NoteEditCurves noteEditCurves(const PitchTrack& tr, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& edits)
{
    const size_t n = tr.hz.size();
    std::vector<double> cents(n, 0.0), db(n, 0.0);
    for (size_t i = 0; i < notes.size() && i < edits.size(); ++i) {
        const VocalNote& note = notes[i];
        const NoteEdit& e = edits[i];
        if (e.isPitchNeutral()) continue;
        const size_t len = note.end - note.begin;
        std::vector<double> d(len), slow(len);
        for (size_t k = 0; k < len; ++k) {
            const float hz = tr.hz[note.begin + k];
            d[k] = hz > 0 ? centsOf(hz) - note.cents : 0.0;
        }
        // Drift = the deviation averaged over 200 ms (longer than a vibrato cycle); vibrato = what is left.
        const long half = static_cast<long>(0.1 / tr.hopSeconds);
        for (size_t k = 0; k < len; ++k) {
            double sum = 0; int cnt = 0;
            for (long j = static_cast<long>(k) - half; j <= static_cast<long>(k) + half; ++j)
                if (j >= 0 && j < static_cast<long>(len)) { sum += d[static_cast<size_t>(j)]; ++cnt; }
            slow[k] = sum / cnt;
        }
        for (size_t k = 0; k < len; ++k) {
            const double vib = d[k] - slow[k];
            cents[note.begin + k] = e.shiftCents - e.flatten * slow[k] + (e.vibrato - 1.0) * vib;
            db[note.begin + k] = e.gainDb;
        }
        // The consonants around the note follow its level.
        for (size_t k = 1; k <= 12 && note.begin >= k && tr.hz[note.begin - k] <= 0; ++k) db[note.begin - k] = e.gainDb;
        for (size_t k = note.end; k < n && k < note.end + 12 && tr.hz[k] <= 0; ++k) db[k] = e.gainDb;
    }
    // Smooth the joins (about 15 ms both ways) so nothing clicks.
    const double a = std::exp(-tr.hopSeconds / 0.008);
    auto smooth = [a](std::vector<double>& v) {
        for (size_t k = 1; k < v.size(); ++k) v[k] = v[k] + a * (v[k - 1] - v[k]);
        for (size_t k = v.size(); k-- > 1;) v[k - 1] = v[k - 1] + a * (v[k] - v[k - 1]);
    };
    smooth(cents);
    smooth(db);
    NoteEditCurves out;
    out.ratios.resize(n);
    out.gains.resize(n);
    for (size_t f = 0; f < n; ++f) {
        out.ratios[f] = static_cast<float>(std::exp2(cents[f] / 1200.0));
        out.gains[f] = static_cast<float>(std::pow(10.0, db[f] / 20.0));
    }
    return out;
}

void applyFrameGains(AudioData& audio, const PitchTrack& tr, const std::vector<float>& gains)
{
    if (gains.empty()) return;
    const bool stereo = audio.right.size() == audio.left.size();
    for (size_t i = 0; i < audio.frames(); ++i) {
        const double pos = static_cast<double>(i) / audio.sampleRate / tr.hopSeconds;
        const size_t f = std::min(gains.size() - 1, static_cast<size_t>(pos));
        const size_t g = std::min(gains.size() - 1, f + 1);
        const float fr = static_cast<float>(std::clamp(pos - static_cast<double>(f), 0.0, 1.0));
        const float gain = gains[f] + fr * (gains[g] - gains[f]);
        audio.left[i] *= gain;
        if (stereo) audio.right[i] *= gain;
    }
}

AudioData shiftPitch(const AudioData& in, const PitchTrack& tr, const std::vector<float>& ratios)
{
    AudioData out;
    out.sampleRate = in.sampleRate;
    const size_t n = in.frames();
    out.left.assign(n, 0.0f);
    const bool stereo = in.right.size() == n;
    if (stereo) out.right.assign(n, 0.0f);
    if (n == 0 || tr.hz.empty()) { out = in; return out; }
    const double sr = in.sampleRate;
    const auto mono = monoOf(in);
    const size_t fixedP = static_cast<size_t>(0.005 * sr);

    // Analysis marks: one per period on the waveform peaks when voiced, every 5 ms otherwise.
    struct Mark { size_t at, period; bool voiced; };
    std::vector<Mark> marks;
    size_t t = 0;
    while (t < n) {
        const float hz = tr.hz[tr.frameAt(static_cast<double>(t) / sr)];
        if (hz <= 0) { marks.push_back({t, fixedP, false}); t += fixedP; continue; }
        const size_t p = std::max<size_t>(16, static_cast<size_t>(sr / hz));
        const bool follows = !marks.empty() && marks.back().voiced;
        const size_t lo = follows ? marks.back().at + p * 8 / 10 : t;
        const size_t hi = std::min(n - 1, follows ? marks.back().at + p * 12 / 10 : t + p);
        if (lo >= n) break;
        size_t best = lo;
        for (size_t i = lo; i <= hi; ++i) if (mono[i] > mono[best]) best = i;
        marks.push_back({best, p, true});
        t = best + p; // where an unvoiced stretch would continue
    }
    if (marks.empty()) { out = in; return out; }
    // The real spacing of the marks is the local period, so ratio 1 gives the input back.
    for (size_t i = 0; i + 1 < marks.size(); ++i)
        if (marks[i].voiced && marks[i + 1].voiced) {
            const size_t gap = marks[i + 1].at - marks[i].at;
            if (gap > marks[i].period / 2 && gap < marks[i].period * 3 / 2) marks[i].period = gap;
        }

    std::vector<float> wsum(n, 0.0f);
    double ts = static_cast<double>(marks.front().at);
    size_t mi = 0;
    while (ts < static_cast<double>(n)) {
        while (mi + 1 < marks.size() && std::fabs(static_cast<double>(marks[mi + 1].at) - ts) <= std::fabs(static_cast<double>(marks[mi].at) - ts)) ++mi;
        const Mark& m = marks[mi];
        const float ratio = m.voiced ? std::clamp(ratios[tr.frameAt(static_cast<double>(m.at) / sr)], 0.5f, 2.0f) : 1.0f;
        const long p = static_cast<long>(m.period);
        const long centre = static_cast<long>(std::lround(ts));
        for (long k = -p; k <= p; ++k) {
            const long src = static_cast<long>(m.at) + k, dst = centre + k;
            if (src < 0 || dst < 0 || src >= static_cast<long>(n) || dst >= static_cast<long>(n)) continue;
            const float w = 0.5f + 0.5f * static_cast<float>(std::cos(kPi * static_cast<double>(k) / static_cast<double>(p)));
            out.left[static_cast<size_t>(dst)] += in.left[static_cast<size_t>(src)] * w;
            if (stereo) out.right[static_cast<size_t>(dst)] += in.right[static_cast<size_t>(src)] * w;
            wsum[static_cast<size_t>(dst)] += w;
        }
        ts += static_cast<double>(m.period) / ratio;
    }
    for (size_t i = 0; i < n; ++i) {
        const float g = 1.0f / std::max(0.25f, wsum[i]);
        out.left[i] *= g;
        if (stereo) out.right[i] *= g;
    }
    return out;
}


// ---- Timing and formants.

bool TimeWarp::isIdentity() const noexcept
{
    for (const auto& pt : points)
        if (std::fabs(pt.first - pt.second) > 1e-6) return false;
    return true;
}

namespace {
double mapThrough(const std::vector<std::pair<double, double>>& pts, double x, bool forward) noexcept
{
    if (pts.size() < 2) return x;
    auto from = [&](size_t i) { return forward ? pts[i].first : pts[i].second; };
    auto to = [&](size_t i) { return forward ? pts[i].second : pts[i].first; };
    if (x <= from(0)) return to(0) + (x - from(0));
    const size_t last = pts.size() - 1;
    if (x >= from(last)) return to(last) + (x - from(last));
    size_t lo = 0, hi = last;
    while (hi - lo > 1) {
        const size_t mid = (lo + hi) / 2;
        (from(mid) <= x ? lo : hi) = mid;
    }
    const double span = from(hi) - from(lo);
    if (span <= 1e-12) return to(hi);
    return to(lo) + (x - from(lo)) / span * (to(hi) - to(lo));
}
} // namespace

double TimeWarp::toInput(double outputSeconds) const noexcept { return mapThrough(points, outputSeconds, true); }
double TimeWarp::toOutput(double inputSeconds) const noexcept { return mapThrough(points, inputSeconds, false); }

TimeWarp timeWarpFromEdits(const PitchTrack& tr, const std::vector<VocalNote>& notes, const std::vector<NoteEdit>& edits,
                           double total)
{
    TimeWarp w;
    bool any = false;
    for (size_t i = 0; i < notes.size() && i < edits.size(); ++i) any = any || !edits[i].isTimingNeutral();
    if (!any || total <= 0) return w;
    constexpr double kMinNote = 0.03;
    const size_t n = notes.size();
    std::vector<double> s(n), e(n), so(n), eo(n);
    for (size_t i = 0; i < n; ++i) {
        s[i] = static_cast<double>(notes[i].begin) * tr.hopSeconds;
        e[i] = std::min(total, static_cast<double>(notes[i].end) * tr.hopSeconds);
        const NoteEdit ed = i < edits.size() ? edits[i] : NoteEdit {};
        so[i] = s[i] + ed.moveSeconds;
        eo[i] = std::max(so[i] + kMinNote, e[i] + ed.moveSeconds + ed.stretchSeconds);
    }
    // Keep the notes in order and inside the audio: forwards, then backwards.
    double prev = 0.0;
    for (size_t i = 0; i < n; ++i) {
        so[i] = std::max(so[i], prev);
        eo[i] = std::max(eo[i], so[i] + kMinNote);
        prev = eo[i];
    }
    double next = total;
    for (size_t i = n; i-- > 0;) {
        eo[i] = std::min(eo[i], next);
        so[i] = std::max(0.0, std::min(so[i], eo[i] - kMinNote));
        next = so[i];
    }
    w.points.emplace_back(0.0, 0.0);
    auto add = [&w](double out, double in) {
        const auto& last = w.points.back();
        if (in <= last.second + 1e-9 || out < last.first) return; // same moment (touching notes) or squeezed out
        w.points.emplace_back(out, in);
    };
    for (size_t i = 0; i < n; ++i) { add(so[i], s[i]); add(eo[i], e[i]); }
    if (w.points.back().second < total - 1e-9) w.points.emplace_back(total, total);
    else w.points.back().first = total;
    return w;
}

AudioData transformVoice(const AudioData& in, const PitchTrack& tr, const std::vector<float>& ratios, double formantSemitones,
                         const TimeWarp& warp)
{
    const size_t n = in.frames();
    const double sr = in.sampleRate;
    const bool warped = warp.points.size() >= 2 && !warp.isIdentity();
    const double f = std::exp2(std::clamp(formantSemitones, -12.0, 12.0) / 12.0);
    if (!warped && std::fabs(f - 1.0) < 1e-6) return shiftPitch(in, tr, ratios);

    AudioData out;
    out.sampleRate = in.sampleRate;
    const size_t outN = warped ? static_cast<size_t>(std::llround(std::max(0.0, warp.points.back().first) * sr)) : n;
    const bool stereo = in.right.size() == n;
    out.left.assign(outN, 0.0f);
    if (stereo) out.right.assign(outN, 0.0f);
    if (n == 0 || outN == 0 || tr.hz.empty()) return out;
    const auto mono = monoOf(in);
    const size_t fixedP = static_cast<size_t>(0.005 * sr);

    // The same pitch marks as shiftPitch.
    struct Mark { size_t at, period; bool voiced; };
    std::vector<Mark> marks;
    size_t t = 0;
    while (t < n) {
        const float hz = tr.hz[tr.frameAt(static_cast<double>(t) / sr)];
        if (hz <= 0) { marks.push_back({t, fixedP, false}); t += fixedP; continue; }
        const size_t p = std::max<size_t>(16, static_cast<size_t>(sr / hz));
        const bool follows = !marks.empty() && marks.back().voiced;
        const size_t lo = follows ? marks.back().at + p * 8 / 10 : t;
        const size_t hi = std::min(n - 1, follows ? marks.back().at + p * 12 / 10 : t + p);
        if (lo >= n) break;
        size_t best = lo;
        for (size_t i = lo; i <= hi; ++i) if (mono[i] > mono[best]) best = i;
        marks.push_back({best, p, true});
        t = best + p;
    }
    if (marks.empty()) return out;
    for (size_t i = 0; i + 1 < marks.size(); ++i)
        if (marks[i].voiced && marks[i + 1].voiced) {
            const size_t gap = marks[i + 1].at - marks[i].at;
            if (gap > marks[i].period / 2 && gap < marks[i].period * 3 / 2) marks[i].period = gap;
        }

    auto sample = [n](const std::vector<float>& v, double pos) -> float {
        if (pos < 0 || pos > static_cast<double>(n - 1)) return 0.0f;
        const size_t i = static_cast<size_t>(pos);
        const size_t j = std::min(n - 1, i + 1);
        const float fr = static_cast<float>(pos - static_cast<double>(i));
        return v[i] + fr * (v[j] - v[i]);
    };

    std::vector<float> wsum(outN, 0.0f);
    double ts = warped ? 0.0 : static_cast<double>(marks.front().at);
    size_t mi = 0;
    while (ts < static_cast<double>(outN)) {
        const double want = warped ? std::clamp(warp.toInput(ts / sr) * sr, 0.0, static_cast<double>(n - 1)) : ts;
        while (mi + 1 < marks.size() && std::fabs(static_cast<double>(marks[mi + 1].at) - want) <= std::fabs(static_cast<double>(marks[mi].at) - want)) ++mi;
        while (mi > 0 && std::fabs(static_cast<double>(marks[mi - 1].at) - want) < std::fabs(static_cast<double>(marks[mi].at) - want)) --mi;
        const Mark& m = marks[mi];
        const double ratio = m.voiced ? std::clamp(static_cast<double>(ratios[tr.frameAt(static_cast<double>(m.at) / sr)]), 0.25, 4.0) : 1.0;
        const double p = static_cast<double>(m.period);
        const double step = p / ratio;
        // Voiced: one period, resampled by the formant factor. Unvoiced: noise read where the warp points, unchanged.
        const double centreIn = m.voiced ? static_cast<double>(m.at) : want;
        const double ff = m.voiced ? f : 1.0;
        const double half = std::max(p / ff, step);
        const long h = static_cast<long>(std::ceil(half));
        const long centre = static_cast<long>(std::lround(ts));
        for (long k = -h; k <= h; ++k) {
            const long dst = centre + k;
            if (dst < 0 || dst >= static_cast<long>(outN)) continue;
            const double x = static_cast<double>(k) / half;
            if (x <= -1.0 || x >= 1.0) continue;
            const float w = 0.5f + 0.5f * static_cast<float>(std::cos(kPi * x));
            const double src = centreIn + static_cast<double>(k) * ff;
            out.left[static_cast<size_t>(dst)] += sample(in.left, src) * w;
            if (stereo) out.right[static_cast<size_t>(dst)] += sample(in.right, src) * w;
            wsum[static_cast<size_t>(dst)] += w;
        }
        ts += step;
    }
    for (size_t i = 0; i < outN; ++i) {
        const float g = 1.0f / std::max(0.25f, wsum[i]);
        out.left[i] *= g;
        if (stereo) out.right[i] *= g;
    }
    return out;
}

namespace {
// Per 10 ms: level (0 = loudest, -1 = 60 dB down), its rise, voicing and pitch.
struct AlignFrame { double level, rise; bool voiced; double cents; };
std::vector<AlignFrame> alignFeatures(const AudioData& a, const PitchTrack& tr, size_t frames, double hop)
{
    std::vector<AlignFrame> f(frames, AlignFrame {-1.0, 0.0, false, 0.0});
    if (a.frames() == 0) return f;
    const auto mono = monoOf(a);
    const double sr = a.sampleRate;
    double peak = -120.0;
    for (size_t i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) * hop;
        const long c = static_cast<long>(t * sr), half = static_cast<long>(0.01 * sr);
        double e = 0; long cnt = 0;
        for (long k = c - half; k < c + half; ++k)
            if (k >= 0 && k < static_cast<long>(mono.size())) { e += static_cast<double>(mono[static_cast<size_t>(k)]) * mono[static_cast<size_t>(k)]; ++cnt; }
        const double db = 10.0 * std::log10(cnt ? e / static_cast<double>(cnt) + 1e-12 : 1e-12);
        f[i].level = db;
        peak = std::max(peak, db);
        const float hz = !tr.hz.empty() && t < static_cast<double>(tr.hz.size()) * tr.hopSeconds ? tr.hz[tr.frameAt(t)] : 0.0f;
        f[i].voiced = hz > 0;
        f[i].cents = hz > 0 ? 1200.0 * std::log2(hz / 440.0) : 0.0;
    }
    for (auto& x : f) x.level = std::clamp((x.level - peak) / 60.0, -1.0, 0.0);
    for (size_t i = 0; i < frames; ++i) f[i].rise = std::max(0.0, f[i].level - (i >= 3 ? f[i - 3].level : -1.0));
    return f;
}
} // namespace

std::vector<NoteEdit> alignToGuide(const AudioData& audio, const PitchTrack& tr, const std::vector<VocalNote>& notes,
                                   std::vector<NoteEdit> edits, const AudioData& guide, const std::vector<int>& which,
                                   double strength, double maxShift)
{
    edits.resize(notes.size());
    if (notes.empty() || audio.frames() == 0 || guide.frames() == 0) return edits;
    constexpr double hop = 0.01;
    const double total = static_cast<double>(audio.frames()) / audio.sampleRate;
    const size_t n = static_cast<size_t>(total / hop) + 1;
    const auto a = alignFeatures(audio, tr, n, hop);
    const auto g = alignFeatures(guide, trackPitch(guide), n, hop);

    // Dynamic time warping in a band around the diagonal.
    const long band = std::max(2L, static_cast<long>(std::ceil(maxShift / hop)) + 2);
    const size_t w = static_cast<size_t>(2 * band + 1);
    constexpr double kInf = 1e18;
    std::vector<double> cost(n * w, kInf);
    std::vector<uint8_t> from(n * w, 0); // 0 diagonal, 1 from (i-1, j), 2 from (i, j-1)
    auto at = [&](size_t i, long j) -> long { const long d = j - static_cast<long>(i) + band; return d < 0 || d >= static_cast<long>(w) ? -1 : static_cast<long>(i * w) + d; };
    auto local = [&](size_t i, size_t j) {
        const auto& x = a[i];
        const auto& y = g[j];
        double c = std::fabs(x.level - y.level) + 3.0 * std::fabs(x.rise - y.rise);
        if (x.voiced != y.voiced) c += 0.4;
        else if (x.voiced) {
            double d = std::fmod(std::fabs(x.cents - y.cents), 1200.0);
            d = std::min(d, 1200.0 - d);
            c += 0.4 * d / 600.0;
        }
        return c;
    };
    for (size_t i = 0; i < n; ++i)
        for (long j = static_cast<long>(i) - band; j <= static_cast<long>(i) + band; ++j) {
            if (j < 0 || j >= static_cast<long>(n)) continue;
            const long here = at(i, j);
            const double c = local(i, static_cast<size_t>(j));
            if (i == 0 && j == 0) { cost[static_cast<size_t>(here)] = c; continue; }
            double best = kInf; uint8_t step = 0;
            if (i > 0 && j > 0) { const long p = at(i - 1, j - 1); if (p >= 0 && cost[static_cast<size_t>(p)] < best) { best = cost[static_cast<size_t>(p)]; step = 0; } }
            if (i > 0) { const long p = at(i - 1, j); if (p >= 0 && cost[static_cast<size_t>(p)] + 0.05 < best) { best = cost[static_cast<size_t>(p)] + 0.05; step = 1; } }
            if (j > 0) { const long p = at(i, j - 1); if (p >= 0 && cost[static_cast<size_t>(p)] + 0.05 < best) { best = cost[static_cast<size_t>(p)] + 0.05; step = 2; } }
            if (best >= kInf) continue;
            cost[static_cast<size_t>(here)] = best + c;
            from[static_cast<size_t>(here)] = step;
        }
    // Walk back: the guide time of every audio frame (the mean where it holds still).
    std::vector<double> sum(n, 0.0), cnt(n, 0.0);
    size_t i = n - 1;
    long j = static_cast<long>(n) - 1;
    for (;;) {
        sum[i] += static_cast<double>(j);
        cnt[i] += 1.0;
        if (i == 0 && j == 0) break;
        const long here = at(i, j);
        if (here < 0) break;
        const uint8_t step = from[static_cast<size_t>(here)];
        if (step == 0) { --i; --j; } else if (step == 1) --i; else --j;
        if (j < 0) break;
    }
    std::vector<double> map(n);
    for (size_t k = 0; k < n; ++k) map[k] = cnt[k] > 0 ? sum[k] / cnt[k] * hop : static_cast<double>(k) * hop;
    auto guideTime = [&](double t) {
        const double pos = std::clamp(t / hop, 0.0, static_cast<double>(n - 1));
        const size_t k = static_cast<size_t>(pos);
        const size_t k2 = std::min(n - 1, k + 1);
        return map[k] + (pos - static_cast<double>(k)) * (map[k2] - map[k]);
    };

    std::vector<bool> chosen(notes.size(), which.empty());
    for (int k : which) if (k >= 0 && static_cast<size_t>(k) < notes.size()) chosen[static_cast<size_t>(k)] = true;
    const double s = std::clamp(strength, 0.0, 1.0);
    for (size_t k = 0; k < notes.size(); ++k) {
        if (!chosen[k]) continue;
        const double b = static_cast<double>(notes[k].begin) * tr.hopSeconds, e = static_cast<double>(notes[k].end) * tr.hopSeconds;
        const double gb = std::clamp(guideTime(b), b - maxShift, b + maxShift);
        const double ge = std::clamp(guideTime(e), e - maxShift, e + maxShift);
        edits[k].moveSeconds = s * (gb - b);
        edits[k].stretchSeconds = s * ((ge - gb) - (e - b));
    }
    return edits;
}

const std::vector<VoicePreset>& voicePresets()
{
    static const std::vector<VoicePreset> presets {
        {"As sung", "The voice as it was recorded", {0.0, 0.0}},
        {"Lower voice (male)", "Pitch down, formants down: a deeper, male-sounding voice", {-3.5, -900.0}},
        {"Higher voice (female)", "Pitch up, formants up: a lighter, female-sounding voice", {3.5, 900.0}},
        {"Child", "High and small", {6.0, 1200.0}},
        {"Giant", "Low and huge", {-7.0, -1200.0}},
        {"Darker tone", "Same notes, a bigger, darker throat", {-2.5, 0.0}},
        {"Brighter tone", "Same notes, a smaller, brighter throat", {2.5, 0.0}},
    };
    return presets;
}

} // namespace ohm
