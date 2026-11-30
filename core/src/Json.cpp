#include "ohm/Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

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

const Json* Json::find(std::string_view key) const noexcept
{
    if (!isObject()) return nullptr;
    for (const auto& m : obj_)
        if (m.first == key) return &m.second;
    return nullptr;
}

const Json& Json::operator[](std::string_view key) const noexcept
{
    static const Json null;
    const Json* j = find(key);
    return j ? *j : null;
}

Json& Json::set(const std::string& key, Json v)
{
    if (!isObject()) *this = object();
    for (auto& m : obj_)
        if (m.first == key) { m.second = std::move(v); return m.second; }
    obj_.emplace_back(key, std::move(v));
    return obj_.back().second;
}

void Json::dumpTo(std::string& o) const
{
    switch (type_) {
        case Type::Null: o += "null"; break;
        case Type::Bool: o += bool_ ? "true" : "false"; break;
        case Type::Number: {
            if (!std::isfinite(num_)) { o += '0'; break; }
            char b[32];
            if (num_ == std::floor(num_) && std::fabs(num_) < 1e15) std::snprintf(b, sizeof b, "%.0f", num_);
            else std::snprintf(b, sizeof b, "%.10g", num_);
            o += b;
            break;
        }
        case Type::String: o += '"'; o += escapeJson(str_); o += '"'; break;
        case Type::Array:
            o += '[';
            for (size_t i = 0; i < arr_.size(); ++i) { if (i) o += ','; arr_[i].dumpTo(o); }
            o += ']';
            break;
        case Type::Object:
            o += '{';
            for (size_t i = 0; i < obj_.size(); ++i) {
                if (i) o += ',';
                o += '"'; o += escapeJson(obj_[i].first); o += "\":";
                obj_[i].second.dumpTo(o);
            }
            o += '}';
            break;
    }
}

std::string Json::dump() const
{
    std::string o;
    dumpTo(o);
    return o;
}

namespace {

struct Parser {
    std::string_view s;
    size_t i = 0;
    std::string err;
    int depth = 0;

    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    bool fail(const char* m) { if (err.empty()) err = std::string(m) + " at offset " + std::to_string(i); return false; }

    static void appendUtf8(std::string& o, unsigned cp)
    {
        if (cp < 0x80) o += static_cast<char>(cp);
        else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    }

    bool hex4(unsigned& v)
    {
        if (i + 4 > s.size()) return fail("bad \\u escape");
        v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return fail("bad hex digit");
        }
        return true;
    }

    bool str(std::string& o)
    {
        ++i; // opening quote
        while (i < s.size()) {
            const char c = s[i++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (i >= s.size()) break;
            const char e = s[i++];
            switch (e) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        i += 2;
                        unsigned lo = 0;
                        if (!hex4(lo)) return false;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    appendUtf8(o, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }

    bool value(Json& out)
    {
        if (++depth > 200) return fail("nesting too deep");
        ws();
        if (i >= s.size()) return fail("unexpected end");
        const char c = s[i];
        bool ok = true;
        if (c == '{') {
            out = Json::object();
            ++i; ws();
            if (i < s.size() && s[i] == '}') { ++i; }
            else for (;;) {
                ws();
                if (i >= s.size() || s[i] != '"') { ok = fail("expected key"); break; }
                std::string k;
                if (!str(k)) { ok = false; break; }
                ws();
                if (i >= s.size() || s[i] != ':') { ok = fail("expected ':'"); break; }
                ++i;
                Json v;
                if (!value(v)) { ok = false; break; }
                out.set(k, std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; break; }
                ok = fail("expected ',' or '}'");
                break;
            }
        } else if (c == '[') {
            out = Json::array();
            ++i; ws();
            if (i < s.size() && s[i] == ']') { ++i; }
            else for (;;) {
                Json v;
                if (!value(v)) { ok = false; break; }
                out.push(std::move(v));
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; break; }
                ok = fail("expected ',' or ']'");
                break;
            }
        } else if (c == '"') {
            std::string v;
            ok = str(v);
            out = Json(std::move(v));
        } else if (s.compare(i, 4, "true") == 0) { i += 4; out = Json(true); }
        else if (s.compare(i, 5, "false") == 0) { i += 5; out = Json(false); }
        else if (s.compare(i, 4, "null") == 0) { i += 4; out = Json(); }
        else if (c == '-' || (c >= '0' && c <= '9')) {
            const size_t start = i;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
            const std::string tok(s.substr(start, i - start));
            char* end = nullptr;
            const double v = std::strtod(tok.c_str(), &end);
            if (end != tok.c_str() + tok.size()) ok = fail("bad number");
            out = Json(v);
        } else ok = fail("unexpected character");
        --depth;
        return ok;
    }
};

} // namespace

bool Json::parse(std::string_view text, Json& out, std::string* error)
{
    Parser p;
    p.s = text;
    // Skip a UTF-8 byte order mark.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) p.i = 3;
    Json v;
    bool ok = p.value(v);
    if (ok) { p.ws(); if (p.i != text.size()) ok = p.fail("trailing characters"); }
    if (!ok) { if (error) *error = p.err; return false; }
    out = std::move(v);
    return true;
}

} // namespace ohm
