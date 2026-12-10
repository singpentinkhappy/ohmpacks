// Respelling words of other languages into the Indonesian spelling the singing
// and speaking voices read. Rule-based: good for languages written the way they
// sound (Spanish, Italian, Japanese romaji, Tagalog, the regional languages of
// Indonesia), rough for English, which has a small dictionary of common words
// and a handful of spelling rules.

#include "ohm/Singing.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>

namespace ohm {

namespace {

constexpr const char* kOpenE = "\xc3\xa9"; // é

// Lower-case ASCII with accents removed. ñ becomes '~' (Spanish ny), ü becomes 'w'
// after g (Spanish güe) and 'u' otherwise. `accent` gets the index of an accented
// vowel (Spanish/Italian stress marks), or npos.
std::string plain(std::string_view w, size_t* accent = nullptr)
{
    std::string out;
    if (accent) *accent = std::string::npos;
    for (size_t i = 0; i < w.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(w[i]);
        if (c < 0x80) {
            if (std::isalpha(c) || c == '\'') out += static_cast<char>(std::tolower(c));
            continue;
        }
        if (c == 0xC3 && i + 1 < w.size()) {
            const unsigned char d = static_cast<unsigned char>(w[++i]) | 0x20; // upper -> lower (Á 0x81 -> á 0xA1)
            char base = 0;
            bool marked = true;
            switch (d) {
                case 0xA1: case 0xA0: case 0xA2: case 0xA4: base = 'a'; break;
                case 0xA9: case 0xA8: case 0xAA: case 0xAB: base = 'e'; break;
                case 0xAD: case 0xAC: case 0xAE: case 0xAF: base = 'i'; break;
                case 0xB3: case 0xB2: case 0xB4: case 0xB6: base = 'o'; break;
                case 0xBA: case 0xB9: case 0xBB: base = 'u'; break;
                case 0xBC: base = 'u'; marked = false; if (!out.empty() && out.back() == 'g') base = 'w'; break;
                case 0xB1: base = '~'; marked = false; break; // ñ
                case 0xA7: base = 's'; marked = false; break; // ç
                default: break;
            }
            if (base) {
                if (marked && accent) *accent = out.size();
                out += base;
            }
            continue;
        }
        // Other multi-byte letters: skip their continuation bytes.
        while (i + 1 < w.size() && (static_cast<unsigned char>(w[i + 1]) & 0xC0) == 0x80) ++i;
    }
    return out;
}

bool isV(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }
bool front(char c) { return c == 'e' || c == 'i' || c == 'y'; }

// Turns 'E' (marker for an open e) into é.
std::string finish(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == 'E') out += kOpenE;
        else out += c;
    }
    return out;
}

std::string spanish(const std::string& w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        const char c = w[i], n = i + 1 < w.size() ? w[i + 1] : '\0', n2 = i + 2 < w.size() ? w[i + 2] : '\0';
        switch (c) {
            case 'c':
                if (n == 'h') { o += 'c'; ++i; }
                else if (front(n)) o += 's';
                else o += 'k';
                break;
            case 'l': if (n == 'l') { o += 'y'; ++i; } else o += 'l'; break;
            case 'r': if (n == 'r') ++i; o += 'r'; break;
            case 'q': o += 'k'; if (n == 'u') ++i; break;
            case 'g':
                if (n == 'u' && front(n2)) { o += 'g'; ++i; }
                else if (front(n)) o += 'h';
                else o += 'g';
                break;
            case 'j': o += 'h'; break;
            case 'h': break; // silent
            case 'v': o += 'b'; break;
            case 'z': o += 's'; break;
            case 'x': o += "ks"; break;
            case '~': o += "ny"; break;
            case 'y': o += (n == '\0' || !isV(n)) && i > 0 ? 'i' : 'y'; break;
            case 'e': o += 'E'; break;
            default: o += c; break;
        }
    }
    return o;
}

std::string italian(const std::string& w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        const char c = w[i], n = i + 1 < w.size() ? w[i + 1] : '\0', n2 = i + 2 < w.size() ? w[i + 2] : '\0';
        if (i + 1 < w.size() && c == n && !isV(c)) continue; // double consonants: one (held a little longer when sung)
        switch (c) {
            case 'c':
                if (n == 'h') { o += 'k'; ++i; }
                else if (n == 'i' && isV(n2)) { o += 'c'; ++i; } // "ciao"
                else if (front(n)) o += 'c';
                else o += 'k';
                break;
            case 'g':
                if (n == 'h') { o += 'g'; ++i; }
                else if (n == 'n') { o += "ny"; ++i; }
                else if (n == 'l' && n2 == 'i') { o += "ly"; i += 1; if (i + 2 < w.size() && isV(w[i + 2])) ++i; }
                else if (n == 'i' && isV(n2)) { o += 'j'; ++i; }
                else if (front(n)) o += 'j';
                else o += 'g';
                break;
            case 's':
                if (n == 'c' && front(n2)) { o += "sy"; ++i; if (n2 == 'i' && i + 2 < w.size() && isV(w[i + 2])) ++i; }
                else o += 's';
                break;
            case 'q': o += 'k'; if (n == 'u') { o += 'w'; ++i; } break;
            case 'h': break;
            case 'z': o += "ts"; break;
            case 'x': o += "ks"; break;
            case 'j': o += 'y'; break;
            case 'e': o += 'E'; break;
            default: o += c; break;
        }
    }
    return o;
}

std::string japanese(const std::string& w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        const char c = w[i], n = i + 1 < w.size() ? w[i + 1] : '\0';
        switch (c) {
            case 's': if (n == 'h') { o += "sy"; ++i; } else o += 's'; break;
            case 'c': if (n == 'h') { o += 'c'; ++i; } else o += 'k'; break;
            case 'e': o += 'E'; break;
            case 'l': o += 'r'; break;
            case '\'': break; // n' (syllable n)
            default: o += c; break;
        }
    }
    return o;
}

std::string tagalog(const std::string& w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        const char c = w[i], n = i + 1 < w.size() ? w[i + 1] : '\0';
        if (c == 'e') o += 'E';
        else if (c == 'c') { if (n == 'h') { o += "c"; ++i; } else o += front(n) ? 's' : 'k'; }
        else if (c == 'j') o += 'h' ;
        else if (c == '~') o += "ny";
        else o += c;
    }
    return o;
}

std::string sundanese(const std::string& w)
{
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        if (w[i] == 'e' && i + 1 < w.size() && w[i + 1] == 'u') { o += 'e'; ++i; continue; } // eu: a close central vowel, read as the schwa
        o += w[i];
    }
    return o;
}

// English: common words first, then rules. Respellings use E for the open e.
const std::map<std::string, std::string>& englishWords()
{
    static const std::map<std::string, std::string> words {
        {"a", "e"}, {"about", "ebaut"}, {"after", "Efter"}, {"again", "egEn"}, {"all", "ol"}, {"alone", "eloun"}, {"always", "olwEis"},
        {"am", "Em"}, {"an", "En"}, {"and", "End"}, {"any", "Eni"}, {"are", "ar"}, {"around", "eraund"}, {"as", "Es"}, {"away", "ewEi"},
        {"baby", "bEibi"}, {"be", "bi"}, {"beautiful", "byutiful"}, {"because", "bikos"}, {"been", "bin"}, {"before", "bifor"},
        {"believe", "biliv"}, {"blue", "blu"}, {"body", "bodi"}, {"break", "brEik"}, {"but", "bat"}, {"by", "bai"}, {"call", "kol"},
        {"can", "kEn"}, {"come", "kam"}, {"could", "kud"}, {"cry", "krai"}, {"dance", "dEns"}, {"day", "dEi"}, {"do", "du"},
        {"don't", "dount"}, {"down", "daun"}, {"dream", "drim"}, {"eyes", "ais"}, {"every", "Evri"}, {"ever", "Ever"}, {"face", "fEis"},
        {"fall", "fol"}, {"feel", "fil"}, {"fire", "faier"}, {"for", "for"}, {"forever", "forEver"}, {"free", "fri"}, {"friend", "frEnd"},
        {"from", "from"}, {"get", "gEt"}, {"girl", "gerl"}, {"give", "giv"}, {"go", "gou"}, {"gone", "gon"}, {"good", "gud"},
        {"goodbye", "gudbai"}, {"had", "hEd"}, {"hand", "hEnd"}, {"happy", "hEpi"}, {"have", "hEv"}, {"he", "hi"}, {"hear", "hir"},
        {"heart", "hart"}, {"hello", "helou"}, {"her", "her"}, {"here", "hir"}, {"high", "hai"}, {"hold", "hould"}, {"home", "houm"},
        {"hope", "houp"}, {"how", "hau"}, {"i", "ai"}, {"i'm", "aim"}, {"if", "if"}, {"in", "in"}, {"inside", "insaid"}, {"is", "is"},
        {"it", "it"}, {"it's", "its"}, {"just", "jast"}, {"keep", "kip"}, {"know", "nou"}, {"last", "last"}, {"let", "lEt"},
        {"life", "laif"}, {"light", "lait"}, {"like", "laik"}, {"little", "litel"}, {"live", "liv"}, {"long", "long"}, {"look", "luk"},
        {"lost", "lost"}, {"love", "lav"}, {"made", "mEid"}, {"make", "mEik"}, {"me", "mi"}, {"mind", "maind"}, {"more", "mor"},
        {"morning", "morning"}, {"my", "mai"}, {"need", "nid"}, {"never", "nEver"}, {"new", "nyu"}, {"night", "nait"}, {"no", "nou"},
        {"not", "not"}, {"nothing", "nathing"}, {"now", "nau"}, {"of", "ov"}, {"oh", "ou"}, {"on", "on"}, {"one", "wan"},
        {"only", "ounli"}, {"open", "oupen"}, {"or", "or"}, {"our", "auer"}, {"out", "aut"}, {"over", "ouver"}, {"people", "pipel"},
        {"place", "plEis"}, {"rain", "rEin"}, {"right", "rait"}, {"run", "ran"}, {"said", "sEd"}, {"same", "sEim"}, {"say", "sEi"},
        {"see", "si"}, {"she", "syi"}, {"shine", "syain"}, {"sky", "skai"}, {"so", "sou"}, {"some", "sam"}, {"someone", "samwan"},
        {"something", "samthing"}, {"song", "song"}, {"soul", "soul"}, {"stay", "stEi"}, {"still", "stil"}, {"sun", "san"},
        {"take", "tEik"}, {"tell", "tEl"}, {"than", "dEn"}, {"that", "dEt"}, {"the", "de"}, {"their", "dEr"}, {"them", "dEm"},
        {"then", "dEn"}, {"there", "dEr"}, {"these", "dis"}, {"they", "dEi"}, {"thing", "thing"}, {"think", "think"}, {"this", "dis"},
        {"through", "thru"}, {"time", "taim"}, {"to", "tu"}, {"today", "tudEi"}, {"together", "tugEder"}, {"tonight", "tunait"},
        {"too", "tu"}, {"true", "tru"}, {"two", "tu"}, {"up", "ap"}, {"us", "as"}, {"walk", "wok"}, {"want", "wont"}, {"was", "wos"},
        {"water", "woter"}, {"way", "wEi"}, {"we", "wi"}, {"were", "wer"}, {"what", "wot"}, {"when", "wEn"}, {"where", "wEr"},
        {"who", "hu"}, {"why", "wai"}, {"will", "wil"}, {"with", "wid"}, {"without", "widaut"}, {"word", "werd"}, {"world", "werld"},
        {"would", "wud"}, {"yeah", "yEe"}, {"yes", "yEs"}, {"you", "yu"}, {"you're", "yur"}, {"young", "yang"}, {"your", "yor"},
    };
    return words;
}

std::string english(const std::string& w)
{
    const auto& dict = englishWords();
    if (const auto it = dict.find(w); it != dict.end()) return it->second;
    std::string s = w;
    s.erase(std::remove(s.begin(), s.end(), '\''), s.end());
    // A final silent e makes the vowel before it long: make, time, home, cute, these.
    std::string longVowel;
    if (s.size() > 3 && s.back() == 'e' && !isV(s[s.size() - 2]) && isV(s[s.size() - 3]) && (s.size() < 4 || !isV(s[s.size() - 4]))) {
        const char v = s[s.size() - 3];
        longVowel = v == 'a' ? "Ei" : v == 'i' ? "ai" : v == 'o' ? "ou" : v == 'u' ? "yu" : "i";
        s = s.substr(0, s.size() - 3) + "#" + s.substr(s.size() - 2, 1);
    }
    auto starts = [&](size_t i, const char* t) { return s.compare(i, std::strlen(t), t) == 0; };
    std::string o;
    for (size_t i = 0; i < s.size();) {
        const char c = s[i], n = i + 1 < s.size() ? s[i + 1] : '\0';
        const bool last = i + 1 == s.size();
        if (c == '#') { o += longVowel; ++i; continue; }
        if (i + 1 < s.size() && c == n && !isV(c) && c != 'e') { ++i; continue; } // doubled consonants
        if (starts(i, "tion") || starts(i, "sion")) { o += "syen"; i += 4; continue; }
        if (starts(i, "igh")) { o += "ai"; i += 3; continue; }
        if (starts(i, "tch")) { o += "c"; i += 3; continue; }
        if (starts(i, "ee") || starts(i, "ea") || starts(i, "ie")) { o += "i"; i += 2; continue; }
        if (starts(i, "oo")) { o += "u"; i += 2; continue; }
        if (starts(i, "ou") || starts(i, "ow")) { o += "au"; i += 2; continue; }
        if (starts(i, "ai") || starts(i, "ay") || starts(i, "ey")) { o += "Ei"; i += 2; continue; }
        if (starts(i, "oa")) { o += "ou"; i += 2; continue; }
        if (starts(i, "oy") || starts(i, "oi")) { o += "oi"; i += 2; continue; }
        if (starts(i, "aw") || starts(i, "au")) { o += "o"; i += 2; continue; }
        if (starts(i, "ew")) { o += "yu"; i += 2; continue; }
        if ((starts(i, "er") || starts(i, "ir") || starts(i, "ur")) && (i + 2 == s.size() || !isV(s[i + 2]))) { o += "er"; i += 2; continue; }
        if (starts(i, "sh")) { o += "sy"; i += 2; continue; }
        if (starts(i, "ch")) { o += "c"; i += 2; continue; }
        if (starts(i, "th")) { o += i == 0 ? "d" : "t"; i += 2; continue; }
        if (starts(i, "ph")) { o += "f"; i += 2; continue; }
        if (starts(i, "ck")) { o += "k"; i += 2; continue; }
        if (starts(i, "wh")) { o += "w"; i += 2; continue; }
        if (starts(i, "qu")) { o += "kw"; i += 2; continue; }
        if (starts(i, "kn") && i == 0) { o += "n"; i += 2; continue; }
        if (starts(i, "wr") && i == 0) { o += "r"; i += 2; continue; }
        if (starts(i, "gh")) { i += 2; continue; }
        switch (c) {
            case 'c': o += front(n) ? 's' : 'k'; break;
            case 'x': o += "ks"; break;
            case 'y': o += (i == 0 && isV(n)) ? 'y' : 'i'; break;
            case 'a': o += (n == 'r' || n == 'l') ? 'a' : 'E'; break;
            case 'e': if (!(last && o.size() > 1)) o += 'E'; break; // a final e is silent
            case 'u': o += 'a'; break;
            case 'q': o += 'k'; break;
            default: o += c; break;
        }
        ++i;
    }
    return o;
}

} // namespace

const std::vector<Language>& allLanguages()
{
    static const std::vector<Language> all {Language::Indonesian, Language::Javanese, Language::Sundanese, Language::Malay, Language::Tagalog,
                                            Language::Spanish, Language::Italian, Language::Japanese, Language::English};
    return all;
}

const char* languageName(Language l) noexcept
{
    switch (l) {
        case Language::Indonesian: return "Bahasa Indonesia";
        case Language::Javanese: return "Basa Jawa";
        case Language::Sundanese: return "Basa Sunda";
        case Language::Malay: return "Bahasa Melayu";
        case Language::Tagalog: return "Tagalog";
        case Language::Spanish: return "Espanol";
        case Language::Italian: return "Italiano";
        case Language::Japanese: return "Japanese (romaji)";
        case Language::English: return "English (basic)";
    }
    return "Bahasa Indonesia";
}

const char* languageCode(Language l) noexcept
{
    switch (l) {
        case Language::Indonesian: return "id";
        case Language::Javanese: return "jv";
        case Language::Sundanese: return "su";
        case Language::Malay: return "ms";
        case Language::Tagalog: return "tl";
        case Language::Spanish: return "es";
        case Language::Italian: return "it";
        case Language::Japanese: return "ja";
        case Language::English: return "en";
    }
    return "id";
}

bool languageFromCode(std::string_view code, Language& out) noexcept
{
    for (Language l : allLanguages())
        if (code == languageCode(l)) { out = l; return true; }
    return false;
}

std::string respell(std::string_view word, Language l)
{
    switch (l) {
        case Language::Indonesian: case Language::Javanese: case Language::Malay: return std::string(word);
        default: break;
    }
    const std::string w = plain(word);
    switch (l) {
        case Language::Sundanese: return finish(sundanese(w));
        case Language::Tagalog: return finish(tagalog(w));
        case Language::Spanish: return finish(spanish(w));
        case Language::Italian: return finish(italian(w));
        case Language::Japanese: return finish(japanese(w));
        case Language::English: return finish(english(w));
        default: return std::string(word);
    }
}

size_t stressedSyllable(const std::vector<std::string>& syl, Language l)
{
    if (syl.size() < 2) return 0;
    switch (l) {
        case Language::English: return 0;                    // most English words stress the first syllable
        case Language::Japanese: return syl.size() - 1;       // pitch rises toward the end of a word
        default: break;
    }
    // Penultimate, unless that syllable's vowel is the schwa (Indonesian "beRAT" vs "BEsar"): then the last.
    const std::string& pen = syl[syl.size() - 2];
    const Syllable p = phonemize(pen);
    for (int k = 0; k < p.count; ++k)
        if (isVowel(p.ph[static_cast<size_t>(k)])) return p.ph[static_cast<size_t>(k)] == Ph::Schwa ? syl.size() - 1 : syl.size() - 2;
    return syl.size() - 2;
}

} // namespace ohm
