#include "parse/ApacheParser.h"

#include <cstdio>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

bool digit(char c) { return c >= '0' && c <= '9'; }

// 1..12 for "Jan".."Dec" at the start of `s`, else 0.
int monthNumber(std::string_view s) {
    static const char* const kNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (s.size() < 3) return 0;
    for (int i = 0; i < 12; ++i)
        if (s.substr(0, 3) == kNames[i]) return i + 1;
    return 0;
}

// The next line of `data` from `pos`, without its line ending. False when the
// data ends inside a line and more may follow (`final` is false).
bool nextLine(std::string_view data, size_t& pos, bool final, std::string_view& line) {
    if (pos >= data.size()) return false;
    size_t nl = data.find('\n', pos);
    if (nl == npos && !final) return false;
    size_t end = (nl == npos) ? data.size() : nl;
    line = data.substr(pos, end - pos);
    pos = (nl == npos) ? data.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return true;
}

void ensureInformation(LogModel& model) {
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    if (!model.styles.find("INFORMATION")) model.styles.define("INFORMATION", "");
}

void addLine(LogModel& model, const Tokenizer& tok, uint32_t threadId, uint32_t lineNo,
             std::string_view ts, std::string_view style, std::string_view body) {
    // The style's tag in front colors the line and makes it filterable by tag.
    std::string msg;
    if (!style.empty()) {
        msg = "<";
        msg += style;
        msg += ">";
    }
    msg.append(body);
    std::vector<Run> runs;
    std::vector<std::string> stylesUsed;
    tok.tokenize(msg, runs, &stylesUsed);
    model.addLine(threadId, lineNo, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
}

// ---- access log ----------------------------------------------------------

struct AccessLine {
    std::string_view host;  // the client
    std::string_view user;  // "" when "-"
    std::string_view rest;  // the request and what follows it
    std::string ts;         // "yyyy-mm-dd hh:mm:ss"
    int status = 0;         // 0 when the line has none
};

// "dd/Mon/yyyy:hh:mm:ss" at the start of `s`, as "yyyy-mm-dd hh:mm:ss".
bool accessStamp(std::string_view s, std::string& ts) {
    if (s.size() < 20) return false;
    int mon = monthNumber(s.substr(3));
    if (!mon || s[2] != '/' || s[6] != '/' || s[11] != ':' || s[14] != ':' || s[17] != ':')
        return false;
    for (size_t i : {0, 1, 7, 8, 9, 10, 12, 13, 15, 16, 18, 19})
        if (!digit(s[i])) return false;
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%.4s-%02d-%.2s %.8s", s.data() + 7, mon, s.data(),
                  s.data() + 12);
    ts = buf;
    return true;
}

bool parseAccess(std::string_view line, AccessLine& out) {
    // The time is the first "[…]" after the host, identity and user.
    size_t lb = line.find(" [");
    if (lb == npos || lb == 0) return false;
    if (!accessStamp(line.substr(lb + 2), out.ts)) return false;
    size_t rb = line.find(']', lb + 22);
    if (rb == npos) return false;

    // "host ident user", or "vhost:port host ident user": the host is the
    // third word from the end.
    std::string_view words[3];
    std::string_view pre = line.substr(0, lb);
    int n = 0;
    while (!pre.empty()) {
        size_t sp = pre.rfind(' ');
        std::string_view w = (sp == npos) ? pre : pre.substr(sp + 1);
        pre = (sp == npos) ? std::string_view{} : pre.substr(0, sp);
        if (w.empty()) continue;
        if (n < 3) words[n] = w;
        ++n;
    }
    if (n >= 3) {
        out.host = words[2];
        out.user = words[0] == "-" ? std::string_view{} : words[0];
    } else {
        out.host = words[n ? n - 1 : 0];
        out.user = {};
    }
    if (out.host.empty()) return false;

    out.rest = line.substr(rb + 1);
    while (!out.rest.empty() && out.rest.front() == ' ') out.rest.remove_prefix(1);

    // The status follows the quoted request (in which a quote is written \").
    out.status = 0;
    std::string_view r = out.rest;
    if (!r.empty() && r.front() == '"') {
        size_t i = 1;
        while (i < r.size() && r[i] != '"') i += (r[i] == '\\' && i + 1 < r.size()) ? 2 : 1;
        if (i + 4 < r.size() && r[i + 1] == ' ' && digit(r[i + 2]) && digit(r[i + 3]) &&
            digit(r[i + 4]) && (i + 5 == r.size() || r[i + 5] == ' '))
            out.status = (r[i + 2] - '0') * 100 + (r[i + 3] - '0') * 10 + (r[i + 4] - '0');
    }
    return true;
}

// ---- error log -----------------------------------------------------------

// "[Www Mmm dd hh:mm:ss[.uuuuuu] yyyy]" at the start of `s`: its length, and
// the time as "yyyy-mm-dd hh:mm:ss[.mmm]". 0 when the line starts otherwise.
size_t errorStamp(std::string_view s, std::string* ts) {
    // "[Thu Jan 15 14:00:01 2026]" is 26 characters.
    if (s.size() < 26 || s[0] != '[' || s[4] != ' ' || s[8] != ' ' || s[11] != ' ' ||
        s[14] != ':' || s[17] != ':')
        return 0;
    int mon = monthNumber(s.substr(5));
    if (!mon) return 0;
    if (!(digit(s[9]) || s[9] == ' ') || !digit(s[10])) return 0;
    for (size_t i : {12, 13, 15, 16, 18, 19})
        if (!digit(s[i])) return 0;
    size_t i = 20;
    std::string_view frac;
    if (s[i] == '.') {
        size_t f = ++i;
        while (i < s.size() && digit(s[i])) ++i;
        frac = s.substr(f, i - f);
    }
    if (i + 6 > s.size() || s[i] != ' ' || s[i + 5] != ']') return 0;
    for (size_t k = i + 1; k <= i + 4; ++k)
        if (!digit(s[k])) return 0;
    if (ts) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "%.4s-%02d-%c%c %.8s", s.data() + i + 1, mon,
                      s[9] == ' ' ? '0' : s[9], s[10], s.data() + 12);
        *ts = buf;
        if (frac.size() >= 3) {
            *ts += '.';
            ts->append(frac.substr(0, 3));
        }
    }
    return i + 6;
}

// Apache's level as a named style; "" when `level` is none of them.
const char* errorLevelStyle(std::string_view level) {
    if (level == "emerg" || level == "alert" || level == "crit" || level == "error")
        return "ERROR";
    if (level == "warn") return "WARNING";
    if (level == "notice" || level == "info") return "INFORMATION";
    if (level == "debug") return "DEBUG";
    if (level.starts_with("trace")) return "TRACE";
    return "";
}
}  // namespace

// ---- ApacheAccessParser --------------------------------------------------

bool ApacheAccessParser::looksLikeApacheAccess(std::string_view head) {
    size_t pos = 0;
    std::string_view line;
    while (nextLine(head, pos, /*final=*/true, line)) {
        if (line.empty()) continue;
        AccessLine a;
        return parseAccess(line, a) && !a.rest.empty() && a.rest.front() == '"';
    }
    return false;
}

void ApacheAccessParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
}

void ApacheAccessParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t ApacheAccessParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureInformation(model);
    if (!haveThread_) {
        lastThreadId_ = model.internThread("httpd");
        model.setThreadName(lastThreadId_, "httpd");
        haveThread_ = true;
    }

    Tokenizer tok(model.styles);
    size_t pos = 0;
    std::string_view raw;
    std::string body;
    while (nextLine(data, pos, final, raw)) {
        if (raw.empty()) continue;
        ++lineNo_;

        AccessLine a;
        if (!parseAccess(raw, a)) {
            // Not an entry: keep it, with the entry before it.
            addLine(model, tok, lastThreadId_, lineNo_, {}, {}, raw);
            continue;
        }
        uint32_t threadId = model.internThread(a.host);
        model.setThreadName(threadId, a.host);
        lastThreadId_ = threadId;

        const char* style = a.status >= 500 ? "ERROR" : a.status >= 400 ? "WARNING" : "INFORMATION";
        body.clear();
        if (!a.user.empty()) {
            body.assign(a.user);
            body += ' ';
        }
        body.append(a.rest);
        addLine(model, tok, threadId, lineNo_, a.ts, style, body);
    }
    return pos;
}

// ---- ApacheErrorParser ---------------------------------------------------

bool ApacheErrorParser::looksLikeApacheError(std::string_view head) {
    // A chunk from the middle of a log may begin with a script's own lines.
    size_t pos = 0;
    std::string_view line;
    for (int seen = 0; seen < 8 && nextLine(head, pos, /*final=*/true, line);) {
        if (line.empty()) continue;
        ++seen;
        size_t n = errorStamp(line, nullptr);
        if (n && line.substr(n).starts_with(" [")) return true;
    }
    return false;
}

void ApacheErrorParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
}

void ApacheErrorParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t ApacheErrorParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureInformation(model);
    if (!haveThread_) {
        lastThreadId_ = model.internThread("httpd");
        model.setThreadName(lastThreadId_, "httpd");
        haveThread_ = true;
    }

    Tokenizer tok(model.styles);
    size_t pos = 0;
    std::string_view raw;
    std::string ts;
    while (nextLine(data, pos, final, raw)) {
        if (raw.empty()) continue;
        ++lineNo_;

        size_t n = errorStamp(raw, &ts);
        if (!n) {
            // A script's output or a stack: it belongs to the entry before it.
            addLine(model, tok, lastThreadId_, lineNo_, {}, {}, raw);
            continue;
        }
        std::string_view body = raw.substr(n);
        while (!body.empty() && body.front() == ' ') body.remove_prefix(1);

        // "[module:level]" (2.4) or "[level]" (2.2).
        std::string_view module = "httpd";
        const char* style = "INFORMATION";
        if (!body.empty() && body.front() == '[') {
            if (size_t rb = body.find(']'); rb != npos) {
                std::string_view spec = body.substr(1, rb - 1);
                size_t colon = spec.find(':');
                std::string_view level = (colon == npos) ? spec : spec.substr(colon + 1);
                if (const char* s = errorLevelStyle(level); *s) {
                    style = s;
                    if (colon != npos && colon > 0) module = spec.substr(0, colon);
                    body.remove_prefix(rb + 1);
                    while (!body.empty() && body.front() == ' ') body.remove_prefix(1);
                }
            }
        }
        uint32_t threadId = model.internThread(module);
        model.setThreadName(threadId, module);
        lastThreadId_ = threadId;
        addLine(model, tok, threadId, lineNo_, ts, style, body);
    }
    return pos;
}

}  // namespace lv
