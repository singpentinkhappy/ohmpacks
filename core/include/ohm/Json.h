#pragma once
// Small JSON value, parser and writer used for .ohm project files.
// Object keys keep their order so files round-trip cleanly.

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ohm {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : type_(Type::Bool), bool_(b) {}
    Json(int v) : type_(Type::Number), num_(v) {}
    Json(double v) : type_(Type::Number), num_(v) {}
    Json(const char* s) : type_(Type::String), str_(s) {}
    Json(std::string s) : type_(Type::String), str_(std::move(s)) {}

    static Json array() { Json j; j.type_ = Type::Array; return j; }
    static Json object() { Json j; j.type_ = Type::Object; return j; }

    Type type() const noexcept { return type_; }
    bool isNull() const noexcept { return type_ == Type::Null; }
    bool isNumber() const noexcept { return type_ == Type::Number; }
    bool isString() const noexcept { return type_ == Type::String; }
    bool isBool() const noexcept { return type_ == Type::Bool; }
    bool isArray() const noexcept { return type_ == Type::Array; }
    bool isObject() const noexcept { return type_ == Type::Object; }

    double number(double fallback = 0.0) const noexcept { return isNumber() ? num_ : fallback; }
    int integer(int fallback = 0) const noexcept { return isNumber() ? static_cast<int>(num_ < 0 ? num_ - 0.5 : num_ + 0.5) : fallback; }
    bool boolean(bool fallback = false) const noexcept { return isBool() ? bool_ : fallback; }
    const std::string& string() const noexcept { static const std::string empty; return isString() ? str_ : empty; }
    std::string string(const std::string& fallback) const { return isString() ? str_ : fallback; }

    // Arrays.
    const std::vector<Json>& items() const noexcept { static const std::vector<Json> none; return isArray() ? arr_ : none; }
    Json& push(Json v) { if (!isArray()) *this = array(); arr_.push_back(std::move(v)); return arr_.back(); }
    size_t size() const noexcept { return isArray() ? arr_.size() : (isObject() ? obj_.size() : 0); }

    // Objects.
    const std::vector<Member>& members() const noexcept { static const std::vector<Member> none; return isObject() ? obj_ : none; }
    const Json* find(std::string_view key) const noexcept;
    const Json& operator[](std::string_view key) const noexcept; // Null when missing
    Json& set(const std::string& key, Json v);                    // replaces or appends
    bool has(std::string_view key) const noexcept { return find(key) != nullptr; }

    std::string dump() const;  // compact
    static bool parse(std::string_view text, Json& out, std::string* error = nullptr);

private:
    void dumpTo(std::string& o) const;
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<Json> arr_;
    std::vector<Member> obj_;
};

std::string escapeJson(const std::string& s);

} // namespace ohm
