#include "ohm/Ensemble.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {

struct Beat { double start, length; int degree; float velocity; };

// One entry per balungan note, lasting until the next note (the last keeps its length).
std::vector<Beat> beatsOf(std::vector<Note> notes)
{
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) {
        return a.start < b.start || (a.start == b.start && a.degree > b.degree);
    });
    std::vector<Beat> beats;
    for (size_t i = 0; i < notes.size(); ++i) {
        if (!beats.empty() && std::fabs(notes[i].start - beats.back().start) < 1e-6) continue; // chord: keep the highest
        beats.push_back({notes[i].start, notes[i].length, notes[i].degree, static_cast<float>(notes[i].velocity)});
    }
    for (size_t i = 0; i + 1 < beats.size(); ++i) beats[i].length = std::max(1.0 / 32.0, beats[i + 1].start - beats[i].start);
    return beats;
}

Note note(double start, double length, int degree, double velocity) { return {start, length * 0.92, degree, velocity, ""}; }

} // namespace

const std::vector<EnsembleStyleInfo>& ensembleStyles()
{
    static const std::vector<EnsembleStyleInfo> list = {
        {EnsembleStyle::Peking,   "Saron Peking (nacah)",   "Doubles every note, an octave up"},
        {EnsembleStyle::Bonang,   "Bonang Pipilan",         "Each pair of notes played x y x y, twice as fast"},
        {EnsembleStyle::Imbal,    "Imbal (two sarons)",     "Two parts on alternate sixteenths that interlock"},
        {EnsembleStyle::Kotekan,  "Kotekan (polos + sangsih)", "Balinese interlocking pair moving to the next note"},
        {EnsembleStyle::Colotomy, "Kenong, Kempul, Gong",   "Punctuation in a 16-beat lancaran cycle"},
    };
    return list;
}

std::vector<EnsemblePart> generateEnsemble(const std::vector<Note>& balungan, EnsembleStyle style, int n)
{
    const auto beats = beatsOf(balungan);
    std::vector<EnsemblePart> parts;
    if (beats.empty() || n <= 0) return parts;

    switch (style) {
        case EnsembleStyle::Peking: {
            EnsemblePart p{"Saron Peking", "peking", 0.25, {}};
            for (const auto& b : beats)
                for (int k = 0; k < 2; ++k)
                    p.notes.push_back(note(b.start + k * b.length / 2, b.length / 2, b.degree, k == 0 ? 0.8 : 0.65));
            parts.push_back(std::move(p));
            break;
        }
        case EnsembleStyle::Bonang: {
            EnsemblePart p{"Bonang Pipilan", "bonang", -0.25, {}};
            for (size_t i = 0; i < beats.size(); i += 2) {
                const Beat& x = beats[i];
                const Beat& y = i + 1 < beats.size() ? beats[i + 1] : beats[i];
                const double span = (i + 1 < beats.size() ? y.start + y.length : x.start + x.length) - x.start;
                const double step = span / 4;
                const int seq[] = {x.degree, y.degree, x.degree, y.degree};
                for (int k = 0; k < 4; ++k) p.notes.push_back(note(x.start + k * step, step, seq[k], k % 2 ? 0.6 : 0.75));
            }
            parts.push_back(std::move(p));
            break;
        }
        case EnsembleStyle::Imbal: {
            // Around each note t: part A plays t+1, t on the 1st and 3rd sixteenth,
            // part B plays t-1, t+1 on the 2nd and 4th; together a running line.
            EnsemblePart a{"Saron Imbal A", "saron", -0.45, {}}, b{"Saron Imbal B", "saron", 0.45, {}};
            for (const auto& bt : beats) {
                const double s = bt.length / 4;
                a.notes.push_back(note(bt.start, s, bt.degree + 1, 0.75));
                b.notes.push_back(note(bt.start + s, s, bt.degree - 1, 0.7));
                a.notes.push_back(note(bt.start + 2 * s, s, bt.degree, 0.75));
                b.notes.push_back(note(bt.start + 3 * s, s, bt.degree + 1, 0.7));
            }
            parts.push_back(std::move(a));
            parts.push_back(std::move(b));
            break;
        }
        case EnsembleStyle::Kotekan: {
            // A combined sixteenth line walks from each note to the next (or turns around
            // the note when it repeats); polos takes the on-beats, sangsih the off-beats.
            EnsemblePart polos{"Kotekan Polos", "peking", -0.5, {}}, sangsih{"Kotekan Sangsih", "peking", 0.5, {}};
            for (size_t i = 0; i < beats.size(); ++i) {
                const Beat& bt = beats[i];
                const int from = bt.degree, to = i + 1 < beats.size() ? beats[i + 1].degree : bt.degree;
                const double s = bt.length / 4;
                for (int k = 0; k < 4; ++k) {
                    int d;
                    if (to == from) d = from + (k % 2);                                  // neighbour-note turn
                    else d = from + static_cast<int>(std::lround((to - from) * (k + 1) / 4.0)); // walk toward the next note
                    if (std::abs(d - from) > n) d = from + (d > from ? n : -n);
                    auto& part = k % 2 == 0 ? polos : sangsih;
                    part.notes.push_back(note(bt.start + k * s, s, d, k == 0 ? 0.8 : 0.68));
                }
            }
            parts.push_back(std::move(polos));
            parts.push_back(std::move(sangsih));
            break;
        }
        case EnsembleStyle::Colotomy: {
            // Lancaran: gatra = 4 beats, gongan = 4 gatra. Kenong on every 4th beat,
            // kempul on the middle of gatra 2-4, gong at the end of each gongan.
            EnsemblePart kenong{"Kenong", "kenong", 0.15, {}}, kempul{"Kempul", "kempul", -0.15, {}}, gong{"Gong Ageng", "gong", 0.0, {}};
            for (size_t i = 0; i < beats.size(); ++i) {
                const Beat& bt = beats[i];
                const size_t inGongan = i % 16;
                const double ring = bt.length * 3;
                if (inGongan % 4 == 3) kenong.notes.push_back(note(bt.start, ring, bt.degree, 0.75));
                if (inGongan % 4 == 1 && inGongan > 4) kempul.notes.push_back(note(bt.start, ring, bt.degree, 0.75));
                if (inGongan == 15 || i + 1 == beats.size()) gong.notes.push_back(note(bt.start, bt.length * 8, 0, 0.95));
            }
            parts.push_back(std::move(kenong));
            parts.push_back(std::move(kempul));
            parts.push_back(std::move(gong));
            break;
        }
    }
    return parts;
}

} // namespace ohm
