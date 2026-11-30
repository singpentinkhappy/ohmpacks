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
         + 1200.0 * (floorDiv(degree, n) + octave)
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
        {"hijaz",     "Maqam Hijaz",    {0, 90, 380, 500, 700, 800, 1000}, {}},
        {"rast",      "Maqam Rast",     {0, 200, 350, 500, 700, 900, 1050}, {}},
        {"bhairav",   "Raga Bhairav",   {0, 100, 400, 500, 700, 800, 1100}, {}},
        {"hirajoshi", "Hirajoshi",      {0, 200, 300, 700, 800}, {}},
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
    t.name = body[0].empty() ? "Scala tuning" : body[0];
    int count = 0;
    try { count = std::stoi(body[1]); } catch (...) { return false; }
    if (count <= 0 || static_cast<int>(body.size()) < 2 + count) return false;

    t.cents.push_back(0.0);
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
        if (i < count - 1) t.cents.push_back(c);       // last entry is the octave/period
    }
    out = std::move(t);
    return true;
}

} // namespace ohm
