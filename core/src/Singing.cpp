#include "ohm/Singing.h"

#include <algorithm>
#include <cctype>

namespace ohm {

namespace {

// A letter or digraph of the lyrics, already mapped to a phoneme.
struct Unit { Ph ph; bool vowel; };

// Reads one word into units. é and è (UTF-8) are the open e; plain e is the schwa.
std::vector<Unit> units(std::string_view w)
{
    std::vector<Unit> out;
    for (size_t i = 0; i < w.size();) {
        const unsigned char c = static_cast<unsigned char>(w[i]);
        const char n = i + 1 < w.size() ? static_cast<char>(std::tolower(static_cast<unsigned char>(w[i + 1]))) : '\0';
        if (c == 0xC3 && i + 1 < w.size()) { // é è É È
            const unsigned char d = static_cast<unsigned char>(w[i + 1]);
            if (d == 0xA9 || d == 0xA8 || d == 0x89 || d == 0x88) out.push_back({Ph::E, true});
            i += 2;
            continue;
        }
        if (c >= 0x80) { ++i; continue; } // other non-ASCII: skip
        const char l = static_cast<char>(std::tolower(c));
        auto two = [&](Ph p) { out.push_back({p, false}); i += 2; };
        if (l == 'n' && n == 'g') { two(Ph::Ng); continue; }
        if (l == 'n' && n == 'y') { two(Ph::Ny); continue; }
        if (l == 's' && n == 'y') { two(Ph::Sy); continue; }
        if (l == 'k' && n == 'h') { two(Ph::Kh); continue; }
        if (l == 'd' && n == 'h') { two(Ph::D); continue; }
        if (l == 't' && n == 'h') { two(Ph::T); continue; }
        switch (l) {
            case 'a': out.push_back({Ph::A, true}); break;
            case 'i': out.push_back({Ph::I, true}); break;
            case 'u': out.push_back({Ph::U, true}); break;
            case 'e': out.push_back({Ph::Schwa, true}); break;
            case 'o': out.push_back({Ph::O, true}); break;
            case 'b': out.push_back({Ph::B, false}); break;
            case 'c': out.push_back({Ph::C, false}); break;
            case 'd': out.push_back({Ph::D, false}); break;
            case 'f': case 'v': out.push_back({Ph::F, false}); break;
            case 'g': out.push_back({Ph::G, false}); break;
            case 'h': out.push_back({Ph::H, false}); break;
            case 'j': out.push_back({Ph::J, false}); break;
            case 'k': case 'q': out.push_back({Ph::K, false}); break;
            case 'l': out.push_back({Ph::L, false}); break;
            case 'm': out.push_back({Ph::M, false}); break;
            case 'n': out.push_back({Ph::N, false}); break;
            case 'p': out.push_back({Ph::P, false}); break;
            case 'r': out.push_back({Ph::R, false}); break;
            case 's': out.push_back({Ph::S, false}); break;
            case 't': out.push_back({Ph::T, false}); break;
            case 'w': out.push_back({Ph::W, false}); break;
            case 'x': out.push_back({Ph::K, false}); out.push_back({Ph::S, false}); break;
            case 'y': out.push_back({Ph::Y, false}); break;
            case 'z': out.push_back({Ph::Z, false}); break;
            default: break; // apostrophes, digits...
        }
        ++i;
    }
    return out;
}

bool letterByte(char c) { return std::isalpha(static_cast<unsigned char>(c)) || (static_cast<unsigned char>(c) >= 0x80) || c == '\''; }

// Split one word (raw text) into syllable strings at byte positions.
void splitWord(std::string_view w, std::vector<std::string>& out)
{
    // Map each unit back to its byte range by re-reading the word unit by unit.
    struct Span { size_t from, to; bool vowel; };
    std::vector<Span> spans;
    for (size_t i = 0; i < w.size();) {
        const size_t start = i;
        size_t len = 1;
        const unsigned char c = static_cast<unsigned char>(w[i]);
        if (c >= 0xC0) len = 2;
        else if (c < 0x80 && i + 1 < w.size()) {
            const char l = static_cast<char>(std::tolower(c)), n = static_cast<char>(std::tolower(static_cast<unsigned char>(w[i + 1])));
            if ((l == 'n' && (n == 'g' || n == 'y')) || (l == 's' && n == 'y') || (l == 'k' && n == 'h') || ((l == 'd' || l == 't') && n == 'h')) len = 2;
        }
        len = std::min(len, w.size() - i);
        const auto u = units(w.substr(start, len));
        i += len;
        if (u.empty()) { if (!spans.empty()) spans.back().to = i; continue; } // apostrophe etc. sticks to the previous unit
        spans.push_back({start, i, u.front().vowel});
    }
    if (spans.empty()) return;
    // Nuclei: every vowel, except that a final "ai", "au", "oi", "ei" is one gliding vowel.
    std::vector<size_t> nuclei;
    for (size_t k = 0; k < spans.size(); ++k) {
        if (!spans[k].vowel) continue;
        if (!nuclei.empty() && nuclei.back() + 1 == k && k + 1 == spans.size()) {
            const char prev = static_cast<char>(std::tolower(static_cast<unsigned char>(w[spans[k - 1].from])));
            const char cur = static_cast<char>(std::tolower(static_cast<unsigned char>(w[spans[k].from])));
            if ((cur == 'i' || cur == 'u') && (prev == 'a' || prev == 'o' || prev == 'e')) continue; // glide of the previous vowel
        }
        nuclei.push_back(k);
    }
    if (nuclei.empty()) { out.emplace_back(w); return; }
    // Boundaries: between two nuclei, one consonant goes right; two or more, the first stays left.
    std::vector<size_t> cuts; // span index where a new syllable starts
    for (size_t j = 0; j + 1 < nuclei.size(); ++j) {
        size_t a = nuclei[j] + 1;
        while (a < nuclei[j + 1] && spans[a].vowel) ++a; // a final glide vowel stays with its nucleus
        const size_t b = nuclei[j + 1];
        const size_t cons = b - a;
        cuts.push_back(cons <= 1 ? a : a + 1);
    }
    size_t from = 0;
    for (size_t c : cuts) {
        out.emplace_back(w.substr(spans[from].from, spans[c].from - spans[from].from));
        from = c;
    }
    out.emplace_back(w.substr(spans[from].from));
}

} // namespace

bool isVowel(Ph p) noexcept { return p >= Ph::A && p <= Ph::Schwa; }

bool isVoiced(Ph p) noexcept
{
    switch (p) {
        case Ph::S: case Ph::Sy: case Ph::H: case Ph::F: case Ph::Kh:
        case Ph::P: case Ph::T: case Ph::K: case Ph::C: case Ph::Glottal: case Ph::None:
            return false;
        default: return true;
    }
}

Syllable phonemize(std::string_view text)
{
    Syllable s;
    std::string_view t = text;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == ',' || t.back() == '.')) t.remove_suffix(1);
    if (t == "-" || t == "_" || t == "~") { s.melisma = true; return s; }
    auto u = units(t);
    bool seenVowel = false;
    for (size_t k = 0; k < u.size() && s.count < s.ph.size(); ++k) {
        Ph p = u[k].ph;
        if (u[k].vowel && seenVowel) p = p == Ph::I ? Ph::Y : p == Ph::U ? Ph::W : p; // a second vowel glides
        if (!u[k].vowel && seenVowel && p == Ph::K && k + 1 == u.size()) p = Ph::Glottal; // "tidak": final k is a glottal stop
        seenVowel = seenVowel || u[k].vowel;
        s.ph[s.count++] = p;
    }
    if (!seenVowel && s.count < s.ph.size()) s.ph[s.count++] = Ph::A; // "hmm" or empty: sing on a
    return s;
}

std::vector<std::string> syllabify(std::string_view lyrics)
{
    std::vector<std::string> out;
    size_t i = 0;
    while (i < lyrics.size()) {
        const char c = lyrics[i];
        if ((c == '-' || c == '_' || c == '~') && (i == 0 || !letterByte(lyrics[i - 1])) && (i + 1 >= lyrics.size() || !letterByte(lyrics[i + 1]))) {
            out.emplace_back("-");
            ++i;
            continue;
        }
        if (!letterByte(c)) { ++i; continue; }
        size_t j = i;
        while (j < lyrics.size() && letterByte(lyrics[j])) ++j;
        splitWord(lyrics.substr(i, j - i), out);
        i = j;
    }
    return out;
}

std::vector<std::string> syllabify(std::string_view lyrics, Language lang)
{
    if (lang == Language::Indonesian) return syllabify(lyrics);
    std::vector<std::string> out;
    size_t i = 0;
    while (i < lyrics.size()) {
        const char c = lyrics[i];
        if ((c == '-' || c == '_' || c == '~') && (i == 0 || !letterByte(lyrics[i - 1])) && (i + 1 >= lyrics.size() || !letterByte(lyrics[i + 1]))) {
            out.emplace_back("-");
            ++i;
            continue;
        }
        if (!letterByte(c)) { ++i; continue; }
        size_t j = i;
        while (j < lyrics.size() && (letterByte(lyrics[j]) || lyrics[j] == '-')) ++j;
        // Hyphens inside a word still split it, after respelling each part.
        std::string_view word = lyrics.substr(i, j - i);
        size_t a = 0;
        while (a <= word.size()) {
            size_t b = word.find('-', a);
            if (b == std::string_view::npos) b = word.size();
            if (b > a) {
                const std::string r = respell(word.substr(a, b - a), lang);
                if (!r.empty()) splitWord(r, out);
            }
            a = b + 1;
        }
        i = j;
    }
    return out;
}

const PhonemeSound& phonemeSound(Ph p) noexcept
{
    //                          f1    f2    f3    b1   b2   b3  voice noise noiseHz noiseQ  ms
    static const PhonemeSound table[] = {
        /* None    */ {500, 1500, 2500, 100, 120, 160, 0.0f, 0.0f, 1000, 1.0f, 40},
        /* A       */ {730, 1090, 2440, 90, 110, 160, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* I       */ {270, 2290, 3010, 60, 100, 150, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* U       */ {300, 870, 2240, 70, 90, 150, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* E       */ {460, 1890, 2500, 80, 100, 150, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* O       */ {540, 860, 2450, 80, 100, 150, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* Schwa   */ {500, 1400, 2450, 90, 110, 160, 1.0f, 0.0f, 1000, 1.0f, 0},
        /* W       */ {300, 700, 2200, 70, 90, 150, 0.9f, 0.0f, 1000, 1.0f, 55},
        /* Y       */ {260, 2300, 3000, 60, 100, 150, 0.9f, 0.0f, 1000, 1.0f, 55},
        /* M       */ {250, 1000, 2200, 60, 200, 250, 0.5f, 0.0f, 1000, 1.0f, 75},
        /* N       */ {250, 1600, 2600, 60, 200, 250, 0.5f, 0.0f, 1000, 1.0f, 70},
        /* Ng      */ {250, 2000, 2800, 60, 200, 250, 0.5f, 0.0f, 1000, 1.0f, 75},
        /* Ny      */ {250, 2100, 2900, 60, 200, 250, 0.5f, 0.0f, 1000, 1.0f, 75},
        /* L       */ {360, 1300, 2800, 70, 120, 200, 0.8f, 0.0f, 1000, 1.0f, 60},
        /* R       */ {450, 1300, 1700, 80, 120, 200, 0.8f, 0.0f, 1000, 1.0f, 75},
        /* S       */ {400, 1600, 2600, 100, 150, 200, 0.0f, 0.7f, 6500, 2.5f, 110},
        /* Sy      */ {400, 1800, 2600, 100, 150, 200, 0.0f, 0.6f, 3400, 2.0f, 110},
        /* H       */ {600, 1400, 2500, 200, 200, 250, 0.0f, 0.35f, 0, 1.0f, 70},
        /* F       */ {400, 1300, 2500, 100, 150, 200, 0.0f, 0.3f, 5000, 0.8f, 100},
        /* Z       */ {300, 1600, 2600, 80, 150, 200, 0.3f, 0.45f, 6000, 2.5f, 90},
        /* Kh      */ {500, 1500, 2500, 100, 150, 200, 0.0f, 0.5f, 1800, 3.0f, 100},
        /* P       */ {400, 900, 2200, 100, 150, 200, 0.0f, 0.5f, 900, 1.0f, 70},
        /* B       */ {300, 900, 2200, 80, 150, 200, 0.25f, 0.3f, 900, 1.0f, 60},
        /* T       */ {400, 1700, 2600, 100, 150, 200, 0.0f, 0.6f, 4000, 1.2f, 70},
        /* D       */ {300, 1700, 2600, 80, 150, 200, 0.25f, 0.35f, 3500, 1.2f, 60},
        /* K       */ {400, 1900, 2400, 100, 150, 200, 0.0f, 0.6f, 2000, 1.5f, 75},
        /* G       */ {300, 1900, 2400, 80, 150, 200, 0.25f, 0.35f, 2000, 1.5f, 65},
        /* C       */ {400, 2000, 2700, 100, 150, 200, 0.0f, 0.6f, 3200, 1.5f, 100},
        /* J       */ {300, 2000, 2700, 80, 150, 200, 0.3f, 0.4f, 3000, 1.5f, 90},
        /* Glottal */ {500, 1500, 2500, 100, 120, 160, 0.0f, 0.0f, 1000, 1.0f, 45},
    };
    const auto i = static_cast<size_t>(p);
    return table[i < sizeof(table) / sizeof(table[0]) ? i : 0];
}

} // namespace ohm
