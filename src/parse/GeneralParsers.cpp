#include "parse/GeneralParsers.h"

#include <cstdio>

namespace lv {

using namespace pu;

namespace {

bool isBlank(char c) { return c == ' ' || c == '\t'; }

void skipBlanks(std::string_view s, size_t& i) {
    while (i < s.size() && isBlank(s[i])) ++i;
}

// Blanks, and the marks that stand alone between the parts of a line
// ("14:00:01, Info", "name - INFO - text", "a | b"). A mark that belongs to a
// word ("-5") stays.
void skipSeparators(std::string_view s, size_t& i) {
    skipBlanks(s, i);
    while (i < s.size() && (s[i] == '-' || s[i] == '|' || s[i] == ':' || s[i] == ',') &&
           (i + 1 == s.size() || isBlank(s[i + 1]))) {
        ++i;
        skipBlanks(s, i);
    }
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && isBlank(s.front())) s.remove_prefix(1);
    while (!s.empty() && isBlank(s.back())) s.remove_suffix(1);
    return s;
}

// The word at `i` (to the next blank or '|'), and the level it names.
const char* levelWord(std::string_view s, size_t i, size_t& end) {
    end = i;
    while (end < s.size() && !isBlank(s[end]) && s[end] != '|') ++end;
    std::string_view w = s.substr(i, end - i);
    if (!w.empty() && w.back() == ':') w.remove_suffix(1);
    return LevelStyle(w);
}

// The time at the start of a generic line, also in brackets. Its length, 0 for none.
size_t genericStamp(std::string_view raw, std::string& ts) {
    size_t br = (!raw.empty() && raw[0] == '[') ? 1 : 0;
    size_t n = ScanTimestamp(raw.substr(br), ts);
    if (!n) return 0;
    n += br;
    if (br && n < raw.size() && raw[n] == ']') ++n;
    return n;
}

}  // namespace

// ---- GenericParser -------------------------------------------------------

bool GenericParser::looksLikeGeneric(std::string_view head) {
    auto lines = HeadLines(head, 32);
    size_t stamped = 0;
    std::string ts;
    for (std::string_view l : lines)
        if (genericStamp(l, ts)) ++stamped;
    return stamped > 0 && stamped * 4 >= lines.size();
}

void GenericParser::line(std::string_view raw, LineSink& sink) {
    std::string ts;
    size_t i = genericStamp(raw, ts);
    if (!i) return continuation(raw, sink);

    const char* style = nullptr;
    std::string_view thread;
    for (int k = 0; k < 3; ++k) {
        skipSeparators(raw, i);
        if (i >= raw.size()) break;
        char open = raw[i];
        if (open == '[' || open == '(') {
            size_t rb = raw.find(open == '[' ? ']' : ')', i + 1);
            if (rb == npos || rb - i > 64) break;
            std::string_view inner = trim(raw.substr(i + 1, rb - i - 1));
            if (const char* s = LevelStyle(inner); s && !style) style = s;
            else if (open == '[' && thread.empty() && !inner.empty()) thread = inner;
            else break;
            i = rb + 1;
            continue;
        }
        size_t end;
        if (const char* s = levelWord(raw, i, end); s && !style) {
            style = s;
            i = end;
            continue;
        }
        // Python's "name - LEVEL - message" (a mark between them: "Disk error" is no such).
        if (k == 0 && !style) {
            size_t j = end, end2;
            skipSeparators(raw, j);
            if (const char* s = levelWord(raw, j, end2); s && !trim(raw.substr(end, j - end)).empty()) {
                thread = raw.substr(i, end - i);
                style = s;
                i = end2;
                continue;
            }
        }
        break;
    }
    skipSeparators(raw, i);

    // Spring Boot: "INFO 1234 --- [thread] logger : message".
    if (thread.empty()) {
        size_t j = i;
        while (j < raw.size() && IsDigit(raw[j])) ++j;
        if (j > i && raw.substr(j).starts_with(" --- [")) {
            size_t rb = raw.find(']', j + 6);
            if (rb != npos) {
                thread = trim(raw.substr(j + 6, rb - j - 6));
                i = rb + 1;
                skipBlanks(raw, i);
            }
        }
    }

    lastThread_ = sink.thread(thread.empty() ? std::string_view("log") : thread);
    sink.add(lastThread_, lineNo_, ts, style ? style : "INFORMATION", raw.substr(i));
}

// ---- SyslogParser --------------------------------------------------------

namespace {

struct SyslogLine {
    int pri = -1;            // -1: the line has none
    std::string ts;          // "yyyy-mm-dd hh:mm:ss[.mmm]"; for RFC 3164 "hh:mm:ss" only
    int month = 0, day = 0;  // RFC 3164: the date without its year
    std::string_view host, tag, pid, msg;
};

std::string_view word(std::string_view s, size_t& i) {
    size_t start = i;
    while (i < s.size() && s[i] != ' ') ++i;
    std::string_view w = s.substr(start, i - start);
    if (i < s.size()) ++i;
    return w;
}

bool isTagChar(char c) {
    return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || c == '/';
}

// `strict`: for detection — the forms that other formats share must show their tag.
bool parseSyslog(std::string_view s, SyslogLine& out, bool strict) {
    size_t i = 0;
    if (!s.empty() && s[0] == '<') {
        size_t gt = s.find('>');
        if (gt == npos || gt < 2 || gt > 4) return false;
        int pri = 0;
        for (size_t k = 1; k < gt; ++k) {
            if (!IsDigit(s[k])) return false;
            pri = pri * 10 + (s[k] - '0');
        }
        out.pri = pri;
        i = gt + 1;
    }
    std::string_view r = s.substr(i);

    // RFC 5424: "1 time host app procid msgid structured-data message".
    if (out.pri >= 0 && r.starts_with("1 ")) {
        size_t n = ScanTimestamp(r.substr(2), out.ts);
        if (!n || 2 + n >= r.size() || r[2 + n] != ' ') return false;
        size_t p = 2 + n + 1;
        out.host = word(r, p);
        out.tag = word(r, p);
        out.pid = word(r, p);
        word(r, p);  // the message id
        if (p < r.size() && r[p] == '[') {
            // Structured data: "[id key="value" …]", one after another.
            while (p < r.size() && r[p] == '[') {
                bool quoted = false;
                for (++p; p < r.size(); ++p) {
                    if (r[p] == '\\' && quoted) ++p;
                    else if (r[p] == '"') quoted = !quoted;
                    else if (r[p] == ']' && !quoted) break;
                }
                if (p < r.size()) ++p;
            }
            if (p < r.size() && r[p] == ' ') ++p;
        } else {
            word(r, p);  // "-"
        }
        out.msg = p < r.size() ? r.substr(p) : std::string_view{};
        if (out.msg.starts_with("\xEF\xBB\xBF")) out.msg.remove_prefix(3);
        if (out.tag == "-") out.tag = {};
        if (out.pid == "-") out.pid = {};
        return !out.host.empty();
    }

    size_t p;
    bool iso = false;
    if (int mon = MonthNumber(r); mon && r.size() > 16 && r[3] == ' ' &&
                                  (IsDigit(r[4]) || r[4] == ' ') && IsDigit(r[5]) && r[6] == ' ' &&
                                  IsDigit(r[7]) && IsDigit(r[8]) && r[9] == ':' && IsDigit(r[10]) &&
                                  IsDigit(r[11]) && r[12] == ':' && IsDigit(r[13]) &&
                                  IsDigit(r[14]) && r[15] == ' ') {
        // RFC 3164: "Jan 15 14:00:01 host tag[pid]: message".
        out.month = mon;
        out.day = (r[4] == ' ' ? 0 : r[4] - '0') * 10 + (r[5] - '0');
        out.ts.assign(r.substr(7, 8));
        p = 16;
    } else if (size_t n = ScanTimestamp(r, out.ts); n && r[10] == 'T' && n < r.size() && r[n] == ' ') {
        // rsyslog's "2026-01-15T14:00:01.123456+01:00 host tag[pid]: message".
        p = n + 1;
        iso = true;
    } else {
        return false;
    }

    out.host = word(r, p);
    if (out.host.empty()) return false;
    // "tag:" or "tag[pid]:"; else the rest is the message ("last message repeated …").
    size_t t = p;
    while (t < r.size() && isTagChar(r[t])) ++t;
    std::string_view tag = r.substr(p, t - p), pid;
    if (t < r.size() && r[t] == '[') {
        size_t rb = r.find(']', t);
        if (rb != npos) {
            pid = r.substr(t + 1, rb - t - 1);
            t = rb + 1;
        }
    }
    if (!tag.empty() && t < r.size() && r[t] == ':') {
        out.tag = tag;
        out.pid = pid;
        p = t + 1;
        if (p < r.size() && r[p] == ' ') ++p;
    } else if (strict && iso) {
        return false;
    }
    out.msg = p < r.size() ? r.substr(p) : std::string_view{};
    return true;
}

}  // namespace

bool SyslogParser::looksLikeSyslog(std::string_view head) {
    auto lines = HeadLines(head, 1);
    SyslogLine l;
    return !lines.empty() && parseSyslog(lines[0], l, /*strict=*/true);
}

void SyslogParser::line(std::string_view raw, LineSink& sink) {
    SyslogLine l;
    if (!parseSyslog(raw, l, /*strict=*/false)) return continuation(raw, sink);

    if (l.month) {
        char date[16];
        if (int y = year_.yearFor(l.month, l.day))
            std::snprintf(date, sizeof(date), "%04d-%02d-%02d ", y, l.month, l.day);
        else
            std::snprintf(date, sizeof(date), "%02d-%02d ", l.month, l.day);
        l.ts.insert(0, date);
    }

    if (host_.empty()) host_.assign(l.host);
    std::string thread;
    if (l.host != host_) {
        thread.assign(l.host);
        thread += '/';
    }
    thread.append(l.tag.empty() ? std::string_view("syslog") : l.tag);

    std::string body;
    if (!l.pid.empty()) {
        body += '[';
        body.append(l.pid);
        body += "] ";
    }
    body.append(l.msg);

    const char* style;
    if (l.pri >= 0) {
        int sev = l.pri & 7;  // 0 emergency … 7 debug
        style = sev <= 3 ? "ERROR" : sev == 4 ? "WARNING" : sev == 7 ? "DEBUG" : "INFORMATION";
    } else {
        style = InferSeverity(l.msg);
    }
    lastThread_ = sink.thread(thread);
    sink.add(lastThread_, lineNo_, l.ts, style, body);
}

// ---- NginxErrorParser ----------------------------------------------------

namespace {
// "2026/01/15 14:00:01 [level] " — the level's style and where it ends.
const char* nginxHeader(std::string_view raw, std::string& ts, size_t& after) {
    if (raw.size() < 22 || raw[4] != '/') return nullptr;
    size_t n = ScanTimestamp(raw, ts);
    if (n != 19 || !raw.substr(n).starts_with(" [")) return nullptr;
    size_t rb = raw.find(']', n + 2);
    if (rb == npos) return nullptr;
    after = rb + 1;
    return LevelStyle(raw.substr(n + 2, rb - n - 2));
}
}  // namespace

bool NginxErrorParser::looksLikeNginxError(std::string_view head) {
    auto lines = HeadLines(head, 1);
    std::string ts;
    size_t after;
    return !lines.empty() && nginxHeader(lines[0], ts, after);
}

void NginxErrorParser::line(std::string_view raw, LineSink& sink) {
    std::string ts;
    size_t i = 0;
    const char* style = nginxHeader(raw, ts, i);
    if (!style) return continuation(raw, sink);
    skipBlanks(raw, i);

    // "pid#tid: " — the worker.
    std::string thread = "nginx";
    size_t j = i;
    while (j < raw.size() && IsDigit(raw[j])) ++j;
    if (j > i && j < raw.size() && raw[j] == '#') {
        size_t k = j + 1;
        while (k < raw.size() && IsDigit(raw[k])) ++k;
        if (k < raw.size() && raw[k] == ':') {
            thread = "worker ";
            thread.append(raw.substr(i, j - i));
            i = k + 1;
            skipBlanks(raw, i);
        }
    }
    lastThread_ = sink.thread(thread);
    sink.add(lastThread_, lineNo_, ts, style, raw.substr(i));
}

// ---- LogcatParser --------------------------------------------------------

namespace {

struct LogcatLine {
    int year = 0, month = 0, day = 0;
    std::string_view time;  // "hh:mm:ss.mmm"
    char level = 0;
    std::string_view tag, msg;
};

const char* logcatStyle(char level) {
    switch (level) {
        case 'V': return "TRACE";
        case 'D': return "DEBUG";
        case 'I': return "INFORMATION";
        case 'W': return "WARNING";
        case 'E': case 'F': case 'A': return "ERROR";
        default: return nullptr;
    }
}

bool digits(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!IsDigit(c)) return false;
    return true;
}

bool parseLogcat(std::string_view s, LogcatLine& out) {
    size_t i = 0;
    auto d = [&](size_t k) { return k < s.size() && IsDigit(s[k]); };
    if (d(0) && d(1) && d(2) && d(3) && s.size() > 5 && s[4] == '-') {
        out.year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
        i = 5;
    }
    // "MM-DD hh:mm:ss.mmm"
    if (s.size() < i + 19 || !(d(i) && d(i + 1) && s[i + 2] == '-' && d(i + 3) && d(i + 4) &&
                               s[i + 5] == ' ' && d(i + 6) && d(i + 7) && s[i + 8] == ':' &&
                               d(i + 9) && d(i + 10) && s[i + 11] == ':' && d(i + 12) &&
                               d(i + 13) && s[i + 14] == '.' && d(i + 15) && d(i + 16) &&
                               d(i + 17) && s[i + 18] == ' '))
        return false;
    out.month = (s[i] - '0') * 10 + (s[i + 1] - '0');
    out.day = (s[i + 3] - '0') * 10 + (s[i + 4] - '0');
    out.time = s.substr(i + 6, 12);
    i += 18;
    skipBlanks(s, i);

    // "time" output: "I/Tag( 1234): message".
    if (i + 1 < s.size() && s[i + 1] == '/' && logcatStyle(s[i])) {
        size_t paren = s.find('(', i + 2);
        size_t close = paren == npos ? npos : s.find("):", paren);
        if (close == npos || !digits(trim(s.substr(paren + 1, close - paren - 1)))) return false;
        out.level = s[i];
        out.tag = trim(s.substr(i + 2, paren - i - 2));
        out.msg = s.substr(close + 2);
        if (!out.msg.empty() && out.msg.front() == ' ') out.msg.remove_prefix(1);
        return true;
    }

    // "threadtime" output: "1234  5678 I Tag: message".
    for (int k = 0; k < 2; ++k) {
        size_t e = i;
        while (e < s.size() && !isBlank(s[e])) ++e;
        if (!digits(s.substr(i, e - i))) return false;
        i = e;
        skipBlanks(s, i);
    }
    if (i + 1 >= s.size() || s[i + 1] != ' ' || !logcatStyle(s[i])) return false;
    out.level = s[i];
    i += 2;
    size_t colon = s.find(": ", i);
    if (colon == npos && !s.empty() && s.back() == ':') colon = s.size() - 1;
    if (colon == npos) return false;
    out.tag = trim(s.substr(i, colon - i));
    out.msg = colon + 2 <= s.size() ? s.substr(colon + 2) : std::string_view{};
    return true;
}

}  // namespace

bool LogcatParser::looksLikeLogcat(std::string_view head) {
    // "--------- beginning of main" stands between the buffers.
    for (std::string_view l : HeadLines(head, 4)) {
        if (l.starts_with("-----")) continue;
        LogcatLine parsed;
        return parseLogcat(l, parsed);
    }
    return false;
}

void LogcatParser::line(std::string_view raw, LineSink& sink) {
    LogcatLine l;
    if (!parseLogcat(raw, l)) {
        // "--------- beginning of main" belongs to no entry.
        if (raw.starts_with("-----")) lastThread_ = sink.thread(defaultThread());
        return continuation(raw, sink);
    }

    int y = l.year ? l.year : year_.yearFor(l.month, l.day);
    char date[16];
    if (y) std::snprintf(date, sizeof(date), "%04d-%02d-%02d ", y, l.month, l.day);
    else std::snprintf(date, sizeof(date), "%02d-%02d ", l.month, l.day);
    std::string ts = date;
    ts.append(l.time);

    lastThread_ = sink.thread(l.tag.empty() ? std::string_view("logcat") : l.tag);
    sink.add(lastThread_, lineNo_, ts, logcatStyle(l.level), l.msg);
}

}  // namespace lv
