#include "ohm/Editing.h"

#include <cctype>
#include <cmath>
#include <cstring>

namespace ohm {

int typingStep(char key, int notesPerOctave) noexcept
{
    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(key)));
    static const char home[] = "asdfghjkl;'";
    static const char top[] = "qwertyuiop";
    if (const char* p = std::strchr(home, c); p && c) return static_cast<int>(p - home);
    if (const char* p = std::strchr(top, c); p && c) return notesPerOctave + static_cast<int>(p - top);
    return kNoStep;
}

double snapBeat(double beat, double grid) noexcept
{
    if (grid <= 0) return beat;
    return std::round(beat / grid) * grid;
}

const char* keyName(int key) noexcept
{
    static const char* names[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    return names[((key % 12) + 12) % 12];
}

std::string stepName(const Tuning& t, int key, int degree)
{
    const int n = t.notesPerOctave();
    if (n == 0) return "?";
    const int oct = degree >= 0 ? degree / n : -((-degree + n - 1) / n);
    const int i = degree - oct * n;
    if (!t.degreeNames.empty()) {
        std::string s = t.degreeNames[static_cast<size_t>(i)];
        if (oct > 0) s += std::string(static_cast<size_t>(oct), '\'');
        if (oct < 0) s += std::string(static_cast<size_t>(-oct), ',');
        return s;
    }
    const double semi = t.cents[static_cast<size_t>(i)] / 100.0;
    const int r = static_cast<int>(std::lround(semi));
    const bool quarter = std::fabs(semi - r) > 0.3;
    const int s = quarter ? static_cast<int>(std::ceil(semi)) : r;
    const int k = key > 6 ? key - 12 : key;
    const int abs = 60 + k + s + 12 * oct;
    const int octaveNumber = (abs >= 0 ? abs / 12 : -((-abs + 11) / 12)) - 1;
    std::string name = keyName(abs);
    if (quarter) name += "\xc2\xbd" "b"; // half-flat
    return name + std::to_string(octaveNumber);
}

} // namespace ohm
