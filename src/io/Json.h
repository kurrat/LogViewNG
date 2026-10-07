// Small ordered JSON value for lv_report and its MCP server: insertion-ordered
// objects (so reports read top-down), int64 integers, strict parsing with
// \uXXXX + surrogate pairs, and compact or indented dumps. STL-only.
// (io/json.hpp is the GUI's older SimpleJSON — sorted keys, 32-bit ints.)
#pragma once

#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lv {

class Json {
 public:
    enum class Type : uint8_t { Null, Bool, Int, Float, String, Array, Object };
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool b) : t_(Type::Bool), b_(b) {}
    Json(int v) : t_(Type::Int), i_(v) {}
    Json(long v) : t_(Type::Int), i_(v) {}
    Json(long long v) : t_(Type::Int), i_(v) {}
    Json(unsigned v) : t_(Type::Int), i_((int64_t)v) {}
    Json(unsigned long v) : t_(Type::Int), i_((int64_t)v) {}
    Json(unsigned long long v) : t_(Type::Int), i_((int64_t)v) {}
    Json(double v) : t_(Type::Float), d_(v) {}
    Json(const char* s) : t_(Type::String), s_(s) {}
    Json(std::string s) : t_(Type::String), s_(std::move(s)) {}
    Json(std::string_view s) : t_(Type::String), s_(s) {}

    static Json array() { Json j; j.t_ = Type::Array; return j; }
    static Json object() { Json j; j.t_ = Type::Object; return j; }

    Type type() const { return t_; }
    bool isNull() const { return t_ == Type::Null; }
    bool isObject() const { return t_ == Type::Object; }
    bool isArray() const { return t_ == Type::Array; }
    bool isString() const { return t_ == Type::String; }
    bool isNumber() const { return t_ == Type::Int || t_ == Type::Float; }

    // Object access: operator[] inserts (turning null into an object).
    Json& operator[](std::string_view key);
    const Json* find(std::string_view key) const;  // nullptr when absent / not an object
    bool contains(std::string_view key) const { return find(key) != nullptr; }

    // Array access.
    void push_back(Json v);
    size_t size() const;
    bool empty() const { return size() == 0; }
    const Json& at(size_t i) const { return a_[i]; }
    Json& at(size_t i) { return a_[i]; }
    const Array& items() const { return a_; }
    const Object& members() const { return o_; }

    // Scalar reads with a fallback for missing / wrong-typed values.
    std::string str(std::string_view def = {}) const;
    int64_t integer(int64_t def = 0) const;
    double number(double def = 0) const;
    bool boolean(bool def = false) const;

    // indent < 0: compact one line; else pretty-printed with `indent` spaces.
    std::string dump(int indent = -1) const;

    // Strict RFC 8259 parse; on error returns null and sets *err (if given).
    static Json parse(std::string_view text, std::string* err = nullptr);

 private:
    void dumpTo(std::string& out, int indent, int depth) const;

    Type t_ = Type::Null;
    bool b_ = false;
    int64_t i_ = 0;
    double d_ = 0;
    std::string s_;
    Array a_;
    Object o_;
};

}  // namespace lv
