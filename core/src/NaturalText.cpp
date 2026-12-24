#include "ohm/NaturalText.h"

#include <algorithm>
#include <array>
#include <iterator>

namespace ohm {

namespace {

#include "NfkdTable.inc"

using U32 = std::u32string;

U32 decode(std::string_view s)
{
    U32 out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (n == 0 || i + static_cast<size_t>(n) > s.size()) { ++i; continue; } // not UTF-8: skip the byte
        char32_t cp = n == 1 ? c : static_cast<char32_t>(c & (0x7F >> n));
        bool ok = true;
        for (int k = 1; k < n; ++k) {
            const auto t = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
            if ((t & 0xC0) != 0x80) ok = false;
            cp = (cp << 6) | (t & 0x3F);
        }
        if (!ok) { ++i; continue; }
        out.push_back(cp);
        i += static_cast<size_t>(n);
    }
    return out;
}

std::string encode(const U32& s)
{
    std::string out;
    out.reserve(s.size());
    for (const char32_t cp : s) {
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || static_cast<unsigned char>(c) >= 0x80; }
bool space(char32_t c) { return c == U' ' || c == U'\t' || c == U'\n' || c == U'\r' || c == 0xA0 || c == 0x3000; }

// ---- numbers in Indonesian (and Malay)

struct NumberWords {
    std::array<const char*, 10> digits;
    const char *billion, *trillion, *point, *percent;
};
constexpr NumberWords kIndonesian{{"nol", "satu", "dua", "tiga", "empat", "lima", "enam", "tujuh", "delapan", "sembilan"},
                                  "miliar", "triliun", "koma", "persen"};
constexpr NumberWords kMalay{{"kosong", "satu", "dua", "tiga", "empat", "lima", "enam", "tujuh", "lapan", "sembilan"},
                             "bilion", "trilion", "perpuluhan", "peratus"};

void add(std::string& out, const std::string& word)
{
    if (word.empty()) return;
    if (!out.empty()) out += ' ';
    out += word;
}

std::string belowThousand(int n, const NumberWords& w)
{
    std::string out;
    if (n >= 100) { add(out, n / 100 == 1 ? "seratus" : std::string(w.digits[static_cast<size_t>(n / 100)]) + " ratus"); n %= 100; }
    if (n == 10) add(out, "sepuluh");
    else if (n == 11) add(out, "sebelas");
    else if (n > 11 && n < 20) add(out, std::string(w.digits[static_cast<size_t>(n - 10)]) + " belas");
    else {
        if (n >= 20) add(out, std::string(w.digits[static_cast<size_t>(n / 10)]) + " puluh");
        if (n % 10 != 0) add(out, w.digits[static_cast<size_t>(n % 10)]);
    }
    return out;
}

std::string digitByDigit(std::string_view digits, const NumberWords& w)
{
    std::string out;
    for (const char c : digits) if (digit(c)) add(out, w.digits[static_cast<size_t>(c - '0')]);
    return out;
}

std::string integerWords(std::string_view digits, const NumberWords& w)
{
    // Phone numbers and codes (a leading zero) and very long numbers: one digit at a time.
    if (digits.size() > 15 || (digits.size() > 1 && digits[0] == '0')) return digitByDigit(digits, w);
    uint64_t n = 0;
    for (const char c : digits) n = n * 10 + static_cast<uint64_t>(c - '0');
    if (n == 0) return w.digits[0];
    std::string out;
    const std::pair<uint64_t, const char*> units[] = {{1000000000000ull, w.trillion}, {1000000000ull, w.billion}, {1000000ull, "juta"}};
    for (const auto& [size, name] : units) {
        const auto k = static_cast<int>(n / size);
        if (k > 0) add(out, belowThousand(k, w) + " " + name);
        n %= size;
    }
    if (const auto k = static_cast<int>(n / 1000); k > 0) add(out, k == 1 ? "seribu" : belowThousand(k, w) + " ribu");
    add(out, belowThousand(static_cast<int>(n % 1000), w));
    return out;
}

} // namespace

const std::vector<NaturalLanguage>& naturalLanguages()
{
    static const std::vector<NaturalLanguage> list = {
        {"id", "Bahasa Indonesia", "id", false},
        {"jv", "Javanese (Indonesian accent)", "id", true},
        {"su", "Sundanese (Indonesian accent)", "id", true},
        {"ms", "Malay (Indonesian accent)", "id", true},
        {"en", "English", "en", false},
        {"ar", "Arabic", "ar", false},
        {"bg", "Bulgarian", "bg", false},
        {"hr", "Croatian", "hr", false},
        {"cs", "Czech", "cs", false},
        {"da", "Danish", "da", false},
        {"nl", "Dutch", "nl", false},
        {"et", "Estonian", "et", false},
        {"fi", "Finnish", "fi", false},
        {"fr", "French", "fr", false},
        {"de", "German", "de", false},
        {"el", "Greek", "el", false},
        {"hi", "Hindi", "hi", false},
        {"hu", "Hungarian", "hu", false},
        {"it", "Italian", "it", false},
        {"ja", "Japanese", "ja", false},
        {"ko", "Korean", "ko", false},
        {"lv", "Latvian", "lv", false},
        {"lt", "Lithuanian", "lt", false},
        {"pl", "Polish", "pl", false},
        {"pt", "Portuguese", "pt", false},
        {"ro", "Romanian", "ro", false},
        {"ru", "Russian", "ru", false},
        {"sk", "Slovak", "sk", false},
        {"sl", "Slovenian", "sl", false},
        {"es", "Spanish", "es", false},
        {"sv", "Swedish", "sv", false},
        {"tl", "Tagalog (approximate)", "na", true},
        {"tr", "Turkish", "tr", false},
        {"uk", "Ukrainian", "uk", false},
        {"vi", "Vietnamese", "vi", false},
    };
    return list;
}

const NaturalLanguage* findNaturalLanguage(std::string_view code) noexcept
{
    for (const auto& l : naturalLanguages()) if (code == l.code) return &l;
    return nullptr;
}

const std::vector<NaturalVoice>& naturalVoices()
{
    static const std::vector<NaturalVoice> list = {
        {"woman-1", "Woman 1", 0}, {"woman-2", "Woman 2", 1}, {"woman-3", "Woman 3", 2}, {"woman-4", "Woman 4", 3}, {"woman-5", "Woman 5", 4},
        {"man-1", "Man 1", 5}, {"man-2", "Man 2", 6}, {"man-3", "Man 3", 7}, {"man-4", "Man 4", 8}, {"man-5", "Man 5", 9},
    };
    return list;
}

const NaturalVoice* findNaturalVoice(std::string_view id) noexcept
{
    for (const auto& v : naturalVoices()) if (id == v.id) return &v;
    return nullptr;
}

std::string spellNumbers(std::string_view text, std::string_view code)
{
    const bool malay = code == "ms";
    if (!malay && code != "id" && code != "jv" && code != "su") return std::string(text);
    const NumberWords& w = malay ? kMalay : kIndonesian;
    std::string out;
    const size_t n = text.size();
    auto run = [&](size_t from) { size_t e = from; while (e < n && digit(text[e])) ++e; return e; };
    for (size_t i = 0; i < n;) {
        // "Rp 15.000": the currency is said after the amount.
        size_t at = i;
        bool rupiah = false;
        if (n - i > 2 && (text[i] == 'R' || text[i] == 'r') && (text[i + 1] == 'p' || text[i + 1] == 'P') && (i == 0 || !letter(text[i - 1]))) {
            size_t k = i + 2;
            if (k < n && text[k] == '.') ++k;
            while (k < n && text[k] == ' ') ++k;
            if (k < n && digit(text[k])) { rupiah = true; at = k; }
        }
        if (!digit(text[at])) { out += text[i++]; continue; }

        size_t end = run(at);
        std::string whole(text.substr(at, end - at));
        std::string words;
        // Thousands: groups of three after dots.
        bool grouped = false;
        if (whole.size() <= 3)
            while (end < n && text[end] == '.' && run(end + 1) - (end + 1) == 3) {
                whole += text.substr(end + 1, 3);
                end += 4;
                grouped = true;
            }
        const size_t next = end + 1 < n ? run(end + 1) - (end + 1) : 0; // digits after one separator
        const int value = whole.size() <= 2 ? std::stoi(whole) : 100;
        if (!grouped && !rupiah && next == 2 && (text[end] == ':' || text[end] == '.') && value < 25 && text[end + 1] < '6') {
            // A time of day: 19.30, 07:05.
            const int minutes = (text[end + 1] - '0') * 10 + (text[end + 2] - '0');
            words = value == 0 ? w.digits[0] : belowThousand(value, w);
            if (minutes > 0) add(words, (minutes < 10 ? std::string(w.digits[0]) + " " : std::string()) + belowThousand(minutes, w));
            end += 3;
        } else {
            words = integerWords(whole, w);
            if (next > 0 && (text[end] == ',' || (text[end] == '.' && !grouped))) { // a decimal
                add(words, w.point);
                add(words, digitByDigit(text.substr(end + 1, next), w));
                end += 1 + next;
            }
        }
        if (end < n && text[end] == '%') { add(words, w.percent); ++end; }
        if (rupiah) add(words, "rupiah");
        if (!out.empty() && letter(out.back())) out += ' '; // MP3 -> MP tiga
        out += words;
        if (end < n && letter(text[end])) out += ' ';
        i = end;
    }
    return out;
}

std::vector<std::string> naturalChunks(std::string_view text, std::string_view code)
{
    // Signs the model does not know, by what they mean when read aloud.
    U32 clean;
    for (const char32_t c : decode(spellNumbers(text, code))) {
        switch (c) {
            case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: clean += U'-'; break;
            case 0x201C: case 0x201D: case 0x201E: case 0xAB: case 0xBB: clean += U'"'; break;
            case 0x2018: case 0x2019: case 0xB4: case U'`': clean += U'\''; break;
            case 0x2026: clean += U"..."; break;
            case U'_': case U'[': case U']': case U'|': case U'/': case U'\\': case U'#': case U'*': case U'\t': case 0xA0: case 0x3000: clean += U' '; break;
            case U'\r': break;
            default:
                if (c == U'\n' || (c >= 0x20 && c != 0x7F && !(c >= 0x2600 && c <= 0x27BF) && c < 0x10000)) clean += c; // no emoji
        }
    }

    // Sentences: up to and including their closing punctuation, or a line break.
    auto closes = [](char32_t c) { return c == U'.' || c == U'!' || c == U'?' || c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == 0x0964 || c == 0x061F; };
    auto trailing = [](char32_t c) { return c == U'"' || c == U'\'' || c == U')' || c == 0x300D || c == 0x300F; };
    auto trim = [](U32 s) {
        U32 out;
        for (const char32_t c : s) { // single spaces, none before punctuation
            if (space(c)) { if (!out.empty() && out.back() != U' ') out += U' '; continue; }
            if ((c == U',' || c == U'.' || c == U'!' || c == U'?' || c == U';' || c == U':') && !out.empty() && out.back() == U' ') out.pop_back();
            out += c;
        }
        while (!out.empty() && out.back() == U' ') out.pop_back();
        return out;
    };
    auto speaks = [](const U32& s) {
        return std::any_of(s.begin(), s.end(), [](char32_t c) {
            return (c >= U'0' && c <= U'9') || (c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z')
                || (c >= 0xC0 && !(c >= 0x2000 && c <= 0x2BFF) && !(c >= 0x3000 && c <= 0x3004) && !(c >= 0x3008 && c <= 0x3020) && !(c >= 0xFF00 && c <= 0xFF0F)
                    && c != 0xFF1F && c != 0xFF1A && c != 0xFF1B && c != 0x0964 && c != 0x061F && c != 0x060C);
        });
    };
    // A line without closing punctuation still ends in a pause.
    auto ended = [&](U32 s, char32_t with) {
        const char32_t last = s.back();
        if (!closes(last) && !trailing(last) && last != U',' && last != U';' && last != U':' && last != U'>') s += with;
        return s;
    };
    std::vector<U32> sentences;
    U32 cur;
    auto flush = [&] { auto s = trim(cur); if (speaks(s)) sentences.push_back(ended(std::move(s), U'.')); cur.clear(); };
    for (size_t i = 0; i < clean.size(); ++i) {
        if (clean[i] == U'\n') { flush(); continue; }
        cur += clean[i];
        if (!closes(clean[i])) continue;
        while (i + 1 < clean.size() && (closes(clean[i + 1]) || trailing(clean[i + 1]))) cur += clean[++i];
        const bool wide = clean[i] > 0x7F;
        if (wide || i + 1 >= clean.size() || space(clean[i + 1])) flush(); // not inside "3.5" or "ohm.app"
    }
    flush();

    // Pack them; a sentence that is too long on its own is cut at a comma or a space.
    const size_t most = code == "ja" || code == "ko" ? 120 : 280;
    std::vector<U32> packed;
    for (auto& s : sentences) {
        while (s.size() > most) {
            size_t cut = 0;
            for (size_t i = most; i-- > most / 3;)
                if (s[i] == U',' || s[i] == U';' || s[i] == U':' || s[i] == 0x3001 || s[i] == 0xFF0C || s[i] == 0x060C) { cut = i + 1; break; }
            if (cut == 0) for (size_t i = most; i-- > 1;) if (s[i] == U' ') { cut = i; break; }
            if (cut == 0) cut = most;
            packed.push_back(ended(trim(s.substr(0, cut)), U','));
            s = trim(s.substr(cut));
        }
        if (s.empty()) continue;
        if (!packed.empty() && packed.back().size() + s.size() + 1 <= most) packed.back() += U" " + s;
        else packed.push_back(s);
    }

    std::vector<std::string> out;
    for (const auto& s : packed) out.push_back(encode(s));
    return out;
}

std::vector<uint16_t> naturalCharacters(std::string_view chunk, std::string_view code)
{
    const auto* lang = findNaturalLanguage(code);
    const std::string tag = lang != nullptr ? lang->tag : "na";
    std::vector<uint16_t> out;
    for (const char32_t cp : decode("<" + tag + ">" + std::string(chunk) + "</" + tag + ">")) {
        if (cp >= 0xAC00 && cp <= 0xD7A3) { // Hangul syllables into their letters (Unicode Annex 15)
            const auto s = static_cast<uint32_t>(cp - 0xAC00);
            out.push_back(static_cast<uint16_t>(0x1100 + s / 588));
            out.push_back(static_cast<uint16_t>(0x1161 + (s % 588) / 28));
            if (s % 28 != 0) out.push_back(static_cast<uint16_t>(0x11A7 + s % 28));
            continue;
        }
        if (cp > 0xFFFF) continue;
        const auto c = static_cast<uint16_t>(cp);
        const auto* at = std::lower_bound(std::begin(kNfkdPoints), std::end(kNfkdPoints), c);
        if (at != std::end(kNfkdPoints) && *at == c) {
            const auto i = static_cast<size_t>(at - std::begin(kNfkdPoints));
            out.insert(out.end(), kNfkdPool + kNfkdOffsets[i], kNfkdPool + kNfkdOffsets[i + 1]);
        } else {
            out.push_back(c);
        }
    }
    return out;
}

} // namespace ohm
