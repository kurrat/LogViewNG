#include "io/Json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace lv {

Json& Json::operator[](std::string_view key) {
    if (t_ != Type::Object) {
        *this = object();
    }
    for (auto& kv : o_)
        if (kv.first == key) return kv.second;
    o_.emplace_back(std::string(key), Json());
    return o_.back().second;
}

const Json* Json::find(std::string_view key) const {
    if (t_ != Type::Object) return nullptr;
    for (const auto& kv : o_)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

void Json::push_back(Json v) {
    if (t_ != Type::Array) *this = array();
    a_.push_back(std::move(v));
}

size_t Json::size() const {
    if (t_ == Type::Array) return a_.size();
    if (t_ == Type::Object) return o_.size();
    return 0;
}

std::string Json::str(std::string_view def) const {
    return t_ == Type::String ? s_ : std::string(def);
}

int64_t Json::integer(int64_t def) const {
    if (t_ == Type::Int) return i_;
    if (t_ == Type::Float) return (int64_t)d_;
    if (t_ == Type::String && !s_.empty()) {
        char* end = nullptr;
        long long v = std::strtoll(s_.c_str(), &end, 10);
        if (end && *end == 0) return v;
    }
    return def;
}

double Json::number(double def) const {
    if (t_ == Type::Float) return d_;
    if (t_ == Type::Int) return (double)i_;
    return def;
}

bool Json::boolean(bool def) const { return t_ == Type::Bool ? b_ : def; }

namespace {

void EscapeTo(std::string& out, std::string_view s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;  // UTF-8 passes through
                }
        }
    }
    out += '"';
}

void Newline(std::string& out, int indent, int depth) {
    out += '\n';
    out.append((size_t)(indent * depth), ' ');
}

}  // namespace

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (t_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += b_ ? "true" : "false"; break;
        case Type::Int: out += std::to_string(i_); break;
        case Type::Float: {
            if (!std::isfinite(d_)) { out += "null"; break; }
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.6g", d_);
            out += buf;
            break;
        }
        case Type::String: EscapeTo(out, s_); break;
        case Type::Array: {
            if (a_.empty()) { out += "[]"; break; }
            out += '[';
            for (size_t i = 0; i < a_.size(); ++i) {
                if (i) out += ',';
                if (indent >= 0) Newline(out, indent, depth + 1);
                a_[i].dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) Newline(out, indent, depth);
            out += ']';
            break;
        }
        case Type::Object: {
            if (o_.empty()) { out += "{}"; break; }
            out += '{';
            for (size_t i = 0; i < o_.size(); ++i) {
                if (i) out += ',';
                if (indent >= 0) Newline(out, indent, depth + 1);
                EscapeTo(out, o_[i].first);
                out += indent >= 0 ? ": " : ":";
                o_[i].second.dumpTo(out, indent, depth + 1);
            }
            if (indent >= 0) Newline(out, indent, depth);
            out += '}';
            break;
        }
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

// ---- parser ------------------------------------------------------------------

namespace {

struct Parser {
    std::string_view s;
    size_t p = 0;
    std::string err;
    int depth = 0;

    void ws() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) ++p;
    }
    bool fail(const char* m) {
        if (err.empty()) err = std::string(m) + " at offset " + std::to_string(p);
        return false;
    }
    bool lit(std::string_view w) {
        if (s.substr(p, w.size()) != w) return fail("invalid literal");
        p += w.size();
        return true;
    }
    static void Utf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(uint32_t& v) {
        if (p + 4 > s.size()) return fail("short \\u escape");
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[p++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool string(std::string& out) {
        ++p;  // opening quote
        while (p < s.size()) {
            char c = s[p++];
            if (c == '"') return true;
            if ((unsigned char)c < 0x20) return fail("control character in string");
            if (c != '\\') { out += c; continue; }
            if (p >= s.size()) break;
            char e = s[p++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    uint32_t cp;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= s.size() && s[p] == '\\' &&
                        s[p + 1] == 'u') {
                        p += 2;
                        uint32_t lo;
                        if (!hex4(lo)) return false;
                        if (lo >= 0xDC00 && lo <= 0xDFFF)
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        else { Utf8(out, 0xFFFD); cp = lo; }
                    }
                    Utf8(out, cp);
                    break;
                }
                default: return fail("bad escape");
            }
        }
        return fail("unterminated string");
    }
    bool value(Json& v) {
        if (++depth > 256) return fail("nesting too deep");
        ws();
        if (p >= s.size()) return fail("unexpected end");
        char c = s[p];
        bool ok = true;
        if (c == '{') {
            v = Json::object();
            ++p;
            ws();
            if (p < s.size() && s[p] == '}') { ++p; --depth; return true; }
            while (ok) {
                ws();
                if (p >= s.size() || s[p] != '"') return fail("expected key");
                std::string k;
                if (!string(k)) return false;
                ws();
                if (p >= s.size() || s[p] != ':') return fail("expected ':'");
                ++p;
                Json item;
                if (!value(item)) return false;
                v[k] = std::move(item);
                ws();
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == '}') { ++p; break; }
                return fail("expected ',' or '}'");
            }
        } else if (c == '[') {
            v = Json::array();
            ++p;
            ws();
            if (p < s.size() && s[p] == ']') { ++p; --depth; return true; }
            while (ok) {
                Json item;
                if (!value(item)) return false;
                v.push_back(std::move(item));
                ws();
                if (p < s.size() && s[p] == ',') { ++p; continue; }
                if (p < s.size() && s[p] == ']') { ++p; break; }
                return fail("expected ',' or ']'");
            }
        } else if (c == '"') {
            std::string str;
            if (!string(str)) return false;
            v = Json(std::move(str));
        } else if (c == 't') {
            if (!lit("true")) return false;
            v = Json(true);
        } else if (c == 'f') {
            if (!lit("false")) return false;
            v = Json(false);
        } else if (c == 'n') {
            if (!lit("null")) return false;
            v = Json();
        } else if (c == '-' || (c >= '0' && c <= '9')) {
            size_t b = p;
            bool isFloat = false;
            if (s[p] == '-') ++p;
            while (p < s.size()) {
                char d = s[p];
                if (d >= '0' && d <= '9') { ++p; continue; }
                if (d == '.' || d == 'e' || d == 'E' || d == '+' || d == '-') { isFloat = true; ++p; continue; }
                break;
            }
            std::string num(s.substr(b, p - b));
            char* end = nullptr;
            if (isFloat) {
                double d = std::strtod(num.c_str(), &end);
                if (!end || *end) return fail("bad number");
                v = Json(d);
            } else {
                long long i = std::strtoll(num.c_str(), &end, 10);
                if (!end || *end) return fail("bad number");
                v = Json(i);
            }
        } else {
            return fail("unexpected character");
        }
        --depth;
        return true;
    }
};

}  // namespace

Json Json::parse(std::string_view text, std::string* err) {
    Parser ps;
    ps.s = text;
    Json v;
    if (!ps.value(v)) {
        if (err) *err = ps.err;
        return Json();
    }
    ps.ws();
    if (ps.p != text.size()) {
        if (err) *err = "trailing characters at offset " + std::to_string(ps.p);
        return Json();
    }
    if (err) err->clear();
    return v;
}

}  // namespace lv
