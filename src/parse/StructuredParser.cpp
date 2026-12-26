// JSON lines and logfmt: lines of named fields.
#include <cstdlib>

#include "parse/GeneralParsers.h"

namespace lv {

using namespace pu;

namespace {

bool isWs(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

void skipWs(std::string_view s, size_t& i) {
    while (i < s.size() && isWs(s[i])) ++i;
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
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

bool hex4(std::string_view s, size_t i, uint32_t& v) {
    if (i + 4 > s.size()) return false;
    v = 0;
    for (size_t k = i; k < i + 4; ++k) {
        char c = s[k];
        int h = IsDigit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10
                                   : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : -1;
        if (h < 0) return false;
        v = v * 16 + (uint32_t)h;
    }
    return true;
}

// A JSON string that starts at s[i] == '"': its text in `out`, `i` behind it.
bool jsonString(std::string_view s, size_t& i, std::string& out) {
    out.clear();
    for (++i; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"') {
            ++i;
            return true;
        }
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= s.size()) return false;
        switch (s[i]) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                uint32_t cp, lo;
                if (!hex4(s, i + 1, cp)) return false;
                i += 4;
                // Two halves of one character above U+FFFF.
                if (cp >= 0xD800 && cp < 0xDC00 && i + 2 < s.size() && s[i + 1] == '\\' &&
                    s[i + 2] == 'u' && hex4(s, i + 3, lo) && lo >= 0xDC00 && lo < 0xE000) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    i += 6;
                }
                appendUtf8(out, cp);
                break;
            }
            default: out += s[i];  // \" \\ \/
        }
    }
    return false;
}

// The first of `names` among the fields (names in any case), -1 for none.
int findField(const std::vector<LogField>& fields, std::initializer_list<const char*> names) {
    for (const char* n : names)
        for (size_t i = 0; i < fields.size(); ++i)
            if (Lower(fields[i].key) == n) return (int)i;
    return -1;
}

bool isNumber(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!IsDigit(c) && c != '.') return false;
    return true;
}

// The field's value as it stands behind the message: quoted when it has blanks.
void appendPair(std::string& out, const LogField& f) {
    if (!out.empty()) out += ' ';
    out += f.key;
    out += '=';
    bool quote = f.isString && (f.value.empty() || f.value.find(' ') != std::string::npos);
    if (quote) out += '"';
    out += f.value;
    if (quote) out += '"';
}

}  // namespace

// ---- StructuredParser ----------------------------------------------------

void StructuredParser::emit(const std::vector<LogField>& fields, LineSink& sink) {
    int iTime = findField(fields, {"time", "timestamp", "ts", "@timestamp", "@t", "t", "datetime",
                                   "date", "eventtime", "asctime"});
    int iLevel = findField(fields, {"level", "severity", "lvl", "@l", "levelname", "loglevel",
                                    "log.level"});
    int iMsg = findField(fields, {"msg", "message", "@m", "@mt", "text", "log", "event"});
    int iThread = findField(fields, {"logger", "component", "module", "service", "sourcecontext",
                                     "name", "thread", "caller", "stream"});

    std::string ts;
    if (iTime >= 0) {
        const std::string& v = fields[iTime].value;
        if (isNumber(v)) {
            // Seconds, ms, µs or ns since 1970, told apart by their size.
            double n = std::atof(v.c_str());
            double ms = n >= 1e17 ? n / 1e6 : n >= 1e14 ? n / 1e3 : n >= 1e11 ? n : n * 1000;
            if (n < 1e8 || !EpochMsToLocalTs((int64_t)(ms + 0.5), ts)) iTime = -1;
        } else if (!ScanTimestamp(v, ts)) {
            iTime = -1;  // not a time we read: it stays among the fields
        }
    }

    const char* style = "INFORMATION";
    if (iLevel >= 0) {
        const std::string& v = fields[iLevel].value;
        if (const char* s = LevelStyle(v)) {
            style = s;
        } else if (isNumber(v)) {
            int n = std::atoi(v.c_str());  // pino, bunyan: 10 trace … 60 fatal
            style = n <= 10 ? "TRACE" : n <= 20 ? "DEBUG" : n <= 30 ? "INFORMATION"
                    : n <= 40 ? "WARNING" : "ERROR";
        } else {
            iLevel = -1;
        }
    }

    std::string_view thread = defaultThread();
    if (iThread >= 0 && !fields[iThread].value.empty() && fields[iThread].isString)
        thread = fields[iThread].value;
    else
        iThread = -1;

    // The message, then the other fields. A value of several lines goes below.
    std::string body;
    std::vector<std::string_view> below;
    auto firstLine = [&](std::string_view v) {
        while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.remove_suffix(1);
        size_t nl = v.find('\n');
        if (nl == npos) return v;
        size_t pos = nl + 1;
        std::string_view l;
        while (NextLine(v, pos, /*final=*/true, l))
            if (!l.empty()) below.push_back(l);
        std::string_view first = v.substr(0, nl);
        if (!first.empty() && first.back() == '\r') first.remove_suffix(1);
        return first;
    };
    if (iMsg >= 0) body.assign(firstLine(fields[iMsg].value));
    for (int i = 0; i < (int)fields.size(); ++i) {
        if (i == iTime || i == iLevel || i == iMsg || i == iThread) continue;
        const LogField& f = fields[i];
        if (f.value.find('\n') == std::string::npos) {
            appendPair(body, f);
        } else {
            LogField one{f.key, std::string(firstLine(f.value)), f.isString};
            appendPair(body, one);
        }
    }

    lastThread_ = sink.thread(thread);
    sink.add(lastThread_, lineNo_, ts, style, body);
    for (std::string_view l : below) sink.add(lastThread_, lineNo_, {}, {}, l);
}

// ---- JsonLinesParser -----------------------------------------------------

bool JsonLinesParser::parseObject(std::string_view s, std::vector<LogField>& out) {
    out.clear();
    size_t i = 0;
    skipWs(s, i);
    if (i >= s.size() || s[i] != '{') return false;
    ++i;
    skipWs(s, i);
    if (i < s.size() && s[i] == '}') return true;
    while (i < s.size()) {
        skipWs(s, i);
        if (i >= s.size() || s[i] != '"') return false;
        LogField f;
        if (!jsonString(s, i, f.key)) return false;
        skipWs(s, i);
        if (i >= s.size() || s[i] != ':') return false;
        ++i;
        skipWs(s, i);
        if (i >= s.size()) return false;
        if (s[i] == '"') {
            if (!jsonString(s, i, f.value)) return false;
            f.isString = true;
        } else if (s[i] == '{' || s[i] == '[') {
            // A nested value: kept as written.
            size_t start = i;
            int depth = 0;
            for (; i < s.size(); ++i) {
                char c = s[i];
                if (c == '"') {
                    for (++i; i < s.size() && s[i] != '"'; ++i)
                        if (s[i] == '\\') ++i;
                } else if (c == '{' || c == '[') {
                    ++depth;
                } else if (c == '}' || c == ']') {
                    if (--depth == 0) break;
                }
            }
            if (i >= s.size()) return false;
            ++i;
            f.value.assign(s.substr(start, i - start));
        } else {
            size_t start = i;
            while (i < s.size() && s[i] != ',' && s[i] != '}' && !isWs(s[i])) ++i;
            f.value.assign(s.substr(start, i - start));
            if (f.value.empty()) return false;
        }
        out.push_back(std::move(f));
        skipWs(s, i);
        if (i < s.size() && s[i] == ',') {
            ++i;
            continue;
        }
        return i < s.size() && s[i] == '}';
    }
    return false;
}

bool JsonLinesParser::looksLikeJsonLines(std::string_view head) {
    auto lines = HeadLines(head, 1);
    std::vector<LogField> f;
    return !lines.empty() && lines[0].find('"') != npos && parseObject(lines[0], f) && !f.empty();
}

void JsonLinesParser::line(std::string_view raw, LineSink& sink) {
    if (!parseObject(raw, fields_)) return continuation(raw, sink);
    emit(fields_, sink);
}

// ---- LogfmtParser --------------------------------------------------------

bool LogfmtParser::parsePairs(std::string_view s, std::vector<LogField>& out) {
    out.clear();
    size_t i = 0;
    while (true) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
        if (i >= s.size()) break;
        size_t k = i;
        while (i < s.size() && s[i] != '=' && s[i] != ' ' && s[i] != '\t' && s[i] != '"') ++i;
        if (i == k || i >= s.size() || s[i] != '=') return false;  // a word without a value
        LogField f;
        f.key.assign(s.substr(k, i - k));
        ++i;
        if (i < s.size() && s[i] == '"') {
            if (!jsonString(s, i, f.value)) return false;  // the same escapes
            f.isString = true;
        } else {
            size_t v = i;
            while (i < s.size() && s[i] != ' ' && s[i] != '\t') ++i;
            f.value.assign(s.substr(v, i - v));
            f.isString = !isNumber(f.value);
        }
        out.push_back(std::move(f));
    }
    return !out.empty();
}

bool LogfmtParser::looksLikeLogfmt(std::string_view head) {
    auto lines = HeadLines(head, 1);
    std::vector<LogField> f;
    if (lines.empty() || !parsePairs(lines[0], f) || f.size() < 2) return false;
    return findField(f, {"time", "ts", "t", "level", "lvl", "msg", "message"}) >= 0;
}

void LogfmtParser::line(std::string_view raw, LineSink& sink) {
    if (!parsePairs(raw, fields_)) return continuation(raw, sink);
    emit(fields_, sink);
}

}  // namespace lv
