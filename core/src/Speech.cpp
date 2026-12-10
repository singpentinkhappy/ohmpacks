#include "ohm/Speech.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>

namespace ohm {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct VoiceShape { double hz, formant, breath, jitter; };
VoiceShape shapeOf(SpeechVoice v) noexcept
{
    switch (v) {
        case SpeechVoice::Man: return {112.0, 1.0, 0.03, 0.004};
        case SpeechVoice::Woman: return {205.0, 1.16, 0.06, 0.004};
        case SpeechVoice::Child: return {285.0, 1.32, 0.05, 0.005};
        case SpeechVoice::Elder: return {98.0, 0.97, 0.09, 0.014};
    }
    return {205.0, 1.16, 0.06, 0.004};
}

bool isStop(Ph p) noexcept
{
    switch (p) {
        case Ph::P: case Ph::B: case Ph::T: case Ph::D: case Ph::K: case Ph::G: case Ph::C: case Ph::J: case Ph::Glottal: return true;
        default: return false;
    }
}

bool letterByte(char c) { return std::isalpha(static_cast<unsigned char>(c)) || static_cast<unsigned char>(c) >= 0x80 || c == '\''; }

enum class Ending { Statement, Question, Exclaim, Continue };

struct Word { std::string text; std::vector<std::string> syllables; size_t stress = 0; };
struct Phrase { std::vector<Word> words; Ending ending = Ending::Statement; double pauseAfter = 0; };

std::vector<Phrase> phrasesOf(std::string_view text, Language lang)
{
    std::vector<Phrase> out(1);
    auto close = [&](Ending e, double pause) {
        if (out.back().words.empty()) { out.back().pauseAfter = std::max(out.back().pauseAfter, pause); return; }
        out.back().ending = e;
        out.back().pauseAfter = pause;
        out.emplace_back();
    };
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (letterByte(c)) {
            size_t j = i;
            while (j < text.size() && (letterByte(text[j]) || (text[j] == '-' && j + 1 < text.size() && letterByte(text[j + 1])))) ++j;
            Word w;
            w.text = std::string(text.substr(i, j - i));
            w.syllables = syllabify(w.text, lang);
            w.syllables.erase(std::remove(w.syllables.begin(), w.syllables.end(), std::string("-")), w.syllables.end());
            if (!w.syllables.empty()) {
                w.stress = stressedSyllable(w.syllables, lang);
                out.back().words.push_back(std::move(w));
            }
            i = j;
            continue;
        }
        switch (c) {
            case ',': case ';': case ':': close(Ending::Continue, 0.22); break;
            case '.': close(Ending::Statement, 0.45); break;
            case '!': close(Ending::Exclaim, 0.45); break;
            case '?': close(Ending::Question, 0.5); break;
            case '\n': close(Ending::Statement, 0.5); break;
            default: break;
        }
        ++i;
    }
    if (out.back().words.empty()) out.pop_back();
    return out;
}

// A two-pole resonator with unity gain at 0 Hz (Klatt).
struct Resonator {
    double a = 1, b = 0, c = 0, y1 = 0, y2 = 0;
    void set(double hz, double bw, double sr) noexcept
    {
        const double t = 1.0 / sr;
        c = -std::exp(-2.0 * kPi * bw * t);
        b = 2.0 * std::exp(-kPi * bw * t) * std::cos(2.0 * kPi * std::min(hz, 0.45 * sr) * t);
        a = 1.0 - b - c;
    }
    double tick(double x) noexcept
    {
        const double y = a * x + b * y1 + c * y2;
        y2 = y1;
        y1 = y;
        return y;
    }
};

struct BandPass { // state-variable band-pass for frication
    double ic1 = 0, ic2 = 0, g = 0, k = 1;
    void set(double hz, double q, double sr) noexcept
    {
        g = std::tan(kPi * std::clamp(hz, 50.0, 0.45 * sr) / sr);
        k = 1.0 / std::max(0.3, q);
    }
    double tick(double x) noexcept
    {
        const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const double v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1;
        ic2 = 2 * v2 - ic2;
        return v1;
    }
};

} // namespace

const char* speechVoiceName(SpeechVoice v) noexcept
{
    switch (v) {
        case SpeechVoice::Man: return "Man";
        case SpeechVoice::Woman: return "Woman";
        case SpeechVoice::Child: return "Child";
        case SpeechVoice::Elder: return "Elder";
    }
    return "Woman";
}

SpeechPlan planSpeech(std::string_view text, const SpeechSettings& st)
{
    SpeechPlan plan;
    const auto phrases = phrasesOf(text, st.language);
    const double rate = std::clamp(st.rate, 0.4, 2.5);
    const double expr = std::clamp(st.expression, 0.0, 2.0);
    const double f0 = shapeOf(st.voice).hz * std::exp2(std::clamp(st.pitch, -12.0, 12.0) / 12.0);
    double t = 0.12; // a breath before the first word
    auto push = [&](Ph ph, double len, double hz, bool stressed, int word) {
        plan.segments.push_back({ph, t, len, hz, stressed, word});
        t += len;
    };
    for (const auto& phrase : phrases) {
        size_t total = 0;
        for (const auto& w : phrase.words) total += w.syllables.size();
        size_t index = 0;
        // The last stressed syllable carries the phrase's final rise or fall.
        for (size_t wi = 0; wi < phrase.words.size(); ++wi) {
            const Word& w = phrase.words[wi];
            const int wordIndex = static_cast<int>(plan.words.size());
            plan.words.push_back(w.text);
            const bool lastWord = wi + 1 == phrase.words.size();
            for (size_t si = 0; si < w.syllables.size(); ++si, ++index) {
                const double x = total > 1 ? static_cast<double>(index) / static_cast<double>(total - 1) : 0.0;
                const bool stressed = si == w.stress && (w.syllables.size() > 1 || phrase.words.size() <= 2 || lastWord);
                const bool finalSyl = lastWord && si + 1 == w.syllables.size();
                const bool afterStressInLast = lastWord && si >= w.stress;
                double semis = (1.5 - 3.0 * x) * expr; // declination
                if (stressed) semis += (phrase.ending == Ending::Exclaim ? 4.0 : 2.5) * expr;
                if (afterStressInLast) {
                    switch (phrase.ending) {
                        case Ending::Question: semis += (si == w.stress ? 2.0 : 5.0) * expr; break;
                        case Ending::Continue: semis += (finalSyl ? 1.5 : 0.0) * expr; break;
                        case Ending::Statement: case Ending::Exclaim: semis -= (finalSyl ? 3.0 : 1.0) * expr; break;
                    }
                }
                const double hz = f0 * std::exp2(semis / 12.0);
                const Syllable syl = phonemize(w.syllables[si]);
                double vowelLen = 0.075 * (stressed ? 1.4 : 1.0) * (finalSyl ? 1.6 : 1.0);
                // Count the vowels in the syllable so diphthongs share the nucleus time.
                for (int k = 0; k < syl.count; ++k) {
                    const Ph p = syl.ph[static_cast<size_t>(k)];
                    if (isVowel(p)) push(p, vowelLen / rate, hz, stressed, wordIndex);
                    else push(p, phonemeSound(p).ms * 0.001 * (isStop(p) ? 1.0 : 0.85) / rate, hz, stressed, wordIndex);
                    if (isVowel(p)) vowelLen *= 0.6; // a second vowel in the nucleus (glide) is shorter
                }
            }
            // Words run together inside a phrase; a tiny gap after a final stop keeps them apart.
            if (!lastWord && !plan.segments.empty() && isStop(plan.segments.back().ph)) push(Ph::None, 0.02 / rate, 0, false, -1);
        }
        push(Ph::None, phrase.pauseAfter / rate, 0, false, -1);
    }
    plan.seconds = t;
    return plan;
}

AudioData speak(std::string_view text, const SpeechSettings& st)
{
    AudioData out;
    out.sampleRate = st.sampleRate > 8000 ? st.sampleRate : 48000.0;
    const SpeechPlan plan = planSpeech(text, st);
    if (plan.segments.empty()) return out;
    const double sr = out.sampleRate;
    const size_t n = static_cast<size_t>((plan.seconds + 0.15) * sr);
    out.left.assign(n, 0.0f);
    const VoiceShape shape = shapeOf(st.voice);
    const double fs = shape.formant;

    // Pitch: a line through the middles of the voiced segments.
    std::vector<std::pair<double, double>> pitchPts;
    for (const auto& s : plan.segments)
        if (s.hz > 0) pitchPts.emplace_back(s.start + 0.5 * s.length, s.hz);
    auto pitchAt = [&](double t) {
        if (pitchPts.empty()) return shape.hz;
        if (t <= pitchPts.front().first) return pitchPts.front().second;
        if (t >= pitchPts.back().first) return pitchPts.back().second;
        const auto it = std::upper_bound(pitchPts.begin(), pitchPts.end(), t, [](double v, const auto& p) { return v < p.first; });
        const auto& b = *it;
        const auto& a = *(it - 1);
        const double x = (t - a.first) / std::max(1e-9, b.first - a.first);
        return a.second * std::pow(b.second / a.second, x);
    };

    Resonator res[5];
    BandPass fric;
    double cf[5] = {500 * fs, 1500 * fs, 2500 * fs, 3500 * fs, 4500 * fs};
    double cb[5] = {90, 110, 160, 250, 300};
    double av = 0, an = 0, ah = 0; // smoothed voice, frication and aspiration levels
    double phase = 0, prevGlottal = 0, drift = 0;
    uint32_t rng = 0x1234567u;
    auto noise = [&rng]() {
        rng = rng * 1664525u + 1013904223u;
        return static_cast<double>(rng >> 8) / 8388608.0 - 1.0;
    };
    const double formantGlide = 1.0 - std::exp(-1.0 / (0.012 * sr));
    const double levelGlide = 1.0 - std::exp(-1.0 / (0.004 * sr));
    size_t seg = 0;
    for (size_t i = 0; i < n; ++i) {
        const double t = static_cast<double>(i) / sr;
        while (seg + 1 < plan.segments.size() && t >= plan.segments[seg].start + plan.segments[seg].length) ++seg;
        const SpeechSegment& s = plan.segments[seg];
        const bool inside = t >= s.start && t < s.start + s.length;
        const PhonemeSound& ps = phonemeSound(inside ? s.ph : Ph::None);
        const double pos = inside ? (t - s.start) / std::max(1e-9, s.length) : 1.0;
        // Targets for this moment.
        double tv = ps.voice, tn = ps.noise, th = 0;
        if (!inside || s.ph == Ph::None) { tv = 0; tn = 0; }
        else if (isStop(s.ph)) {
            const bool closed = pos < 0.6;
            tv = closed ? ps.voice * 0.4 : ps.voice;          // a voice bar under b, d, g, j
            tn = closed ? 0.0 : ps.noise * std::exp(-(pos - 0.6) * 12.0) * 1.6; // the burst
            if (s.ph == Ph::Glottal) { tv = 0; tn = 0; }
        } else if (s.ph == Ph::H) { tv = 0; tn = 0; th = 0.5; }
        else if (isVowel(s.ph)) th = 0;
        if (ps.noiseHz <= 0 && s.ph != Ph::H) { th += tn; tn = 0; }
        if (i % 32 == 0) {
            const double tf[5] = {ps.f1 * fs, ps.f2 * fs, ps.f3 * fs, 3500 * fs, 4500 * fs};
            const double tb[5] = {ps.b1, ps.b2, ps.b3, 250, 300};
            const double g = 1.0 - std::pow(1.0 - formantGlide, 32.0);
            for (int k = 0; k < 5; ++k) {
                if (!inside || s.ph != Ph::None) cf[k] += g * (tf[k] - cf[k]); // pauses keep the last vowel's shape
                cb[k] += g * (tb[k] - cb[k]);
                res[k].set(cf[k], cb[k], sr);
            }
            fric.set(ps.noiseHz > 0 ? ps.noiseHz * (0.85 + 0.15 * fs) : 1000.0, ps.noiseQ, sr);
        }
        av += levelGlide * (tv - av);
        an += levelGlide * (tn - an);
        ah += levelGlide * (th - ah);

        // Glottal source: a Rosenberg pulse, differentiated (lip radiation).
        drift += 0.0005 * (noise() - drift * 0.05);
        const double hz = pitchAt(t) * (1.0 + shape.jitter * drift * 20.0);
        phase += hz / sr;
        if (phase >= 1.0) phase -= 1.0;
        double g = 0;
        if (phase < 0.4) g = 0.5 * (1.0 - std::cos(kPi * phase / 0.4));
        else if (phase < 0.6) g = std::cos(0.5 * kPi * (phase - 0.4) / 0.2);
        const double glottal = (g - prevGlottal) * sr / (hz * 6.0);
        prevGlottal = g;
        const double breath = noise() * (shape.breath * (phase < 0.6 ? 1.0 : 0.3));
        double x = av * (glottal + breath) + ah * 0.25 * noise();
        for (auto& r : res) x = r.tick(x);
        const double f = an * 0.22 * fric.tick(noise());
        out.left[i] = static_cast<float>(0.25 * x + f);
    }
    // A gentle high-pass (keeps DC out) and the level to -3 dBFS.
    double prevIn = 0, prevOut = 0, peak = 0;
    const double hp = std::exp(-2.0 * kPi * 60.0 / sr);
    for (auto& v : out.left) {
        const double y = static_cast<double>(v) - prevIn + hp * prevOut;
        prevIn = v;
        prevOut = y;
        v = static_cast<float>(y);
        peak = std::max(peak, std::fabs(y));
    }
    if (peak > 1e-9) {
        const float gain = static_cast<float>(0.708 / peak);
        for (auto& v : out.left) v *= gain;
    }
    return out;
}

} // namespace ohm
