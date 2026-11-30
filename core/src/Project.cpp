#include "ohm/Project.h"

#include <cstdio>
#include <sstream>

namespace ohm {

std::string escapeJson(const std::string& s)
{
    std::string o;
    o.reserve(s.size() + 2);
    for (unsigned char c : s) {
        switch (c) {
            case '"':  o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n";  break;
            case '\r': o += "\\r";  break;
            case '\t': o += "\\t";  break;
            default:
                if (c < 0x20) { char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b; }
                else o += static_cast<char>(c);
        }
    }
    return o;
}

namespace {
std::string num(double v)
{
    char b[32];
    std::snprintf(b, sizeof b, "%.6g", v);
    return b;
}
const char* boolStr(bool b) { return b ? "true" : "false"; }
} // namespace

std::string Project::toJson() const
{
    std::ostringstream o;
    o << "{\"format\":\"ohm\",\"version\":" << kFormatVersion
      << ",\"bpm\":" << num(bpm) << ",\"key\":" << key
      << ",\"scale\":\"" << escapeJson(scale) << "\",\"bars\":" << bars
      << ",\"master\":" << num(masterVolume) << ",\"tracks\":[";
    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto& t = tracks[i];
        if (i) o << ',';
        o << "{\"id\":\"" << escapeJson(t.id) << "\",\"name\":\"" << escapeJson(t.name)
          << "\",\"inst\":\"" << escapeJson(t.instrument) << "\",\"vol\":" << num(t.volume)
          << ",\"pan\":" << num(t.pan) << ",\"rev\":" << num(t.reverbSend) << ",\"oct\":" << t.octave
          << ",\"mute\":" << boolStr(t.mute) << ",\"solo\":" << boolStr(t.solo)
          << ",\"lock\":" << boolStr(t.locked) << ",\"amp\":" << boolStr(t.ampRig)
          << ",\"color\":\"" << escapeJson(t.color) << "\",\"notes\":[";
        for (size_t j = 0; j < t.notes.size(); ++j) {
            const auto& n = t.notes[j];
            if (j) o << ',';
            o << "{\"t\":" << num(n.start) << ",\"d\":" << num(n.length) << ",\"deg\":" << n.degree
              << ",\"v\":" << num(n.velocity);
            if (!n.lyric.empty()) o << ",\"ly\":\"" << escapeJson(n.lyric) << '"';
            o << '}';
        }
        o << "]}";
    }
    o << "]}";
    return o.str();
}

} // namespace ohm
