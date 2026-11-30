#include "ohm/Tuning.h"

#include <cmath>
#include <sstream>

namespace ohm {

namespace {
int floorDiv(int a, int b) noexcept { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
int floorMod(int a, int b) noexcept { return a - floorDiv(a, b) * b; }

double totalCents(const Tuning& t, int degree, int keySemitones, int octave) noexcept
{
    const int n = t.notesPerOctave();
    if (n == 0) return 0.0;
    int key = keySemitones;
    if (key > 6) key -= 12; // keep the tonic near C4
    return 100.0 * key
         + t.period * floorDiv(degree, n) + 1200.0 * octave
         + t.cents[static_cast<size_t>(floorMod(degree, n))];
}
} // namespace

double Tuning::frequency(int degree, int keySemitones, int octave) const noexcept
{
    return 261.6255653 * std::pow(2.0, totalCents(*this, degree, keySemitones, octave) / 1200.0);
}

int Tuning::nearestMidiNote(int degree, int keySemitones, int octave) const noexcept
{
    const double c = totalCents(*this, degree, keySemitones, octave);
    const int note = 60 + static_cast<int>(std::lround(c / 100.0));
    return note < 0 ? 0 : (note > 127 ? 127 : note);
}

const std::vector<Tuning>& builtInTunings()
{
    // Pelog/Slendro values are a representative Javanese set; real gamelan
    // sets differ, so OHMPACKS lets every ensemble carry its own table.
    static const std::vector<Tuning> list = {
        {"major",     "Major",          {0, 200, 400, 500, 700, 900, 1100}, {}},
        {"minor",     "Minor",          {0, 200, 300, 500, 700, 800, 1000}, {}},
        {"harmonic",  "Harmonic Minor", {0, 200, 300, 500, 700, 800, 1100}, {}},
        {"dorian",    "Dorian",         {0, 200, 300, 500, 700, 900, 1000}, {}},
        {"penta",     "Pentatonic",     {0, 200, 400, 700, 900}, {}},
        {"pelog",     "Pelog (Jawa)",   {0, 120, 258, 539, 675, 785, 943}, {"1","2","3","4","5","6","7"}},
        {"slendro",   "Slendro (Jawa)", {0, 231, 474, 717, 955}, {"1","2","3","5","6"}},
        // Gamelan sets are each tuned by ear, so the same laras differs from place to
        // place. These are representative values; import a .scl for a specific set.
        {"pelog_solo",    "Pelog (Surakarta)",   {0, 115, 270, 545, 680, 790, 950}, {"1","2","3","4","5","6","7"}},
        {"pelog_yogya",   "Pelog (Yogyakarta)",  {0, 130, 265, 530, 670, 780, 940}, {"1","2","3","4","5","6","7"}},
        {"slendro_solo",  "Slendro (Surakarta)", {0, 235, 475, 710, 950}, {"1","2","3","5","6"}},
        {"slendro_yogya", "Slendro (Yogyakarta)",{0, 228, 466, 724, 962}, {"1","2","3","5","6"}},
        {"degung",        "Degung (Sunda)",      {0, 120, 390, 680, 790}, {}},
        {"selisir",       "Selisir (Bali)",      {0, 130, 280, 680, 800}, {"ding","dong","deng","dung","dang"}},
        {"hijaz",     "Maqam Hijaz",    {0, 90, 380, 500, 700, 800, 1000}, {}},
        {"rast",      "Maqam Rast",     {0, 200, 350, 500, 700, 900, 1050}, {}},
        // Turkish makam theory: 53 commas per octave (one comma = 22.64 cents).
        {"makam_rast", "Makam Rast (53 commas)", {0, 203.77, 384.91, 498.11, 701.89, 905.66, 1086.79}, {}},
        {"yaman",     "Raga Yaman",     {0, 204, 386, 590, 702, 884, 1088}, {}},
        {"bhairav",   "Raga Bhairav",   {0, 100, 400, 500, 700, 800, 1100}, {}},
        {"hirajoshi", "Hirajoshi",      {0, 200, 300, 700, 800}, {}},
        {"in",        "In (Japan)",     {0, 100, 500, 700, 800}, {}},
        {"yo",        "Yo (Japan)",     {0, 200, 500, 700, 900}, {}},
    };
    return list;
}

const Tuning* findTuning(std::string_view id)
{
    for (const auto& t : builtInTunings())
        if (t.id == id) return &t;
    return nullptr;
}

bool parseScala(std::string_view sclText, Tuning& out)
{
    std::istringstream in{std::string(sclText)};
    std::string line;
    std::vector<std::string> body;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] == '!') continue;
        body.push_back(line);
    }
    if (body.size() < 2) return false;

    Tuning t;
    t.id = "scala";
    t.name = body[0];
    const auto first = t.name.find_first_not_of(" \t");
    t.name = first == std::string::npos ? std::string("Scala tuning") : t.name.substr(first);
    try {
        const int count = std::stoi(body[1]);
        if (count <= 0 || count > 1024 || static_cast<int>(body.size()) < 2 + count) return false;
        std::vector<double> pitches;
        for (int i = 0; i < count; ++i) {
            std::istringstream ls(body[static_cast<size_t>(2 + i)]);
            std::string tok;
            ls >> tok;
            if (tok.empty()) return false;
            double c = 0.0;
            if (tok.find('.') != std::string::npos) {
                c = std::stod(tok);                       // cents
            } else {
                const auto slash = tok.find('/');
                const double num = std::stod(tok.substr(0, slash));
                const double den = slash == std::string::npos ? 1.0 : std::stod(tok.substr(slash + 1));
                if (num <= 0 || den <= 0) return false;
                c = 1200.0 * std::log2(num / den);         // ratio
            }
            if (!std::isfinite(c)) return false;
            pitches.push_back(c);
        }
        t.period = pitches.back();                        // last entry is the repeat interval
        if (t.period <= 0.0) return false;
        t.cents.push_back(0.0);
        for (int i = 0; i + 1 < count; ++i) {
            const double c = pitches[static_cast<size_t>(i)];
            if (c <= t.cents.back() || c >= t.period) return false; // must rise inside the period
            t.cents.push_back(c);
        }
    } catch (...) {
        return false;
    }
    out = std::move(t);
    return true;
}

} // namespace ohm
