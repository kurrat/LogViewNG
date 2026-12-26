#include "parse/BuildMonitorParser.h"

#include <cctype>
#include <cstring>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Length of the leading "YYYY-MM-DD HH:MM:SS[.mmm]" stamp (19 or 23; the older
// "YYYY/MM/DD …" too), or 0 when the line has none. A space or the end must follow.
// Director also writes ".mmm" but then a '[' — its "[LEVEL]" — which is why this
// check runs after Director's; the space at 10 tells it apart from Zed ('T').
size_t headerLen(std::string_view s) {
    if (s.size() < 19) return 0;
    auto d = [&](size_t i) { return s[i] >= '0' && s[i] <= '9'; };
    if (!(d(0) && d(1) && d(2) && d(3))) return 0;
    char sep = s[4];
    if ((sep != '-' && sep != '/') || s[7] != sep || s[10] != ' ' || s[13] != ':' ||
        s[16] != ':')
        return 0;
    if (!(d(5) && d(6) && d(8) && d(9) && d(11) && d(12) && d(14) && d(15) && d(17) && d(18)))
        return 0;
    size_t n = 19;
    if (s.size() >= 23 && s[19] == '.' && d(20) && d(21) && d(22)) n = 23;
    return (s.size() == n || s[n] == ' ') ? n : 0;
}

std::string lower(std::string_view s) {
    std::string u(s);
    for (char& c : u) c = (char)std::tolower((unsigned char)c);
    return u;
}

// An explicit level word (bare or bracketed), mapped to a named style; "" if none.
std::string explicitLevel(std::string_view word) {
    if (word.size() >= 2 && word.front() == '[' && word.back() == ']')
        word = word.substr(1, word.size() - 2);
    std::string u = lower(word);
    if (u == "info" || u == "information") return "INFORMATION";
    if (u == "warn" || u == "warning") return "WARNING";
    if (u == "error" || u == "err") return "ERROR";
    if (u == "debug") return "DEBUG";
    if (u == "trace") return "TRACE";
    return "";
}

// Severity from the wording when the producer wrote no level. "0 failed" /
// "0 error(s)" are counts, not failures; a failed *poll* is a transient warning.
std::string inferLevel(std::string_view msg) {
    std::string m = lower(msg);
    std::string prev;
    size_t i = 0;
    while (i < m.size()) {
        while (i < m.size() && !std::isalnum((unsigned char)m[i])) ++i;
        size_t s = i;
        while (i < m.size() && std::isalnum((unsigned char)m[i])) ++i;
        if (s == i) break;
        std::string_view w(m.data() + s, i - s);
        bool bad = w.starts_with("fail") || w.starts_with("error") || w == "panic" ||
                   w == "panicked";
        if (bad && prev != "0") return prev == "poll" ? "WARNING" : "ERROR";
        if (w.starts_with("warn")) return "WARNING";
        prev.assign(w);
    }
    return "INFORMATION";
}

bool isComponentChar(char c) {
    return std::isalpha((unsigned char)c) || c == ' ' || c == '-' || c == '_';
}
}  // namespace

namespace {
// Does a stamped line go on as BuildMonitor's do: an optional level, then
// "component: " (letters only) or "[component]"? Other logs with this time
// (Java's, .NET's) go on with a thread, a class or the message.
bool hasComponent(std::string_view rest) {
    while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    size_t we = rest.find(' ');
    if (we != npos && !explicitLevel(rest.substr(0, we)).empty()) {
        rest.remove_prefix(we);
        while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
    }
    size_t colon = rest.find(": ");
    if (colon == npos && !rest.empty() && rest.back() == ':') colon = rest.size() - 1;
    if (colon == npos || colon == 0 || colon > 40) return false;
    size_t sp = rest.find(' ');
    for (char c : rest.substr(0, sp < colon ? sp : colon))
        if (!std::isalpha((unsigned char)c) && c != '-' && c != '_') return false;
    return true;
}
}  // namespace

bool BuildMonitorParser::looksLikeBuildMonitor(std::string_view head) {
    size_t pos = 0;
    int nonEmpty = 0, headers = 0, components = 0;
    while (pos < head.size() && nonEmpty < 64) {
        size_t nl = head.find('\n', pos);
        if (nl == npos) break;  // ignore a possibly truncated last line
        std::string_view line = head.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) {
            ++nonEmpty;
            if (size_t n = headerLen(line)) {
                ++headers;
                if (hasComponent(line.substr(n))) ++components;
            }
        }
        pos = nl + 1;
    }
    return headers > 0 && headers * 4 >= nonEmpty && components * 2 >= headers;
}

void BuildMonitorParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
    defined_ = false;
}

void BuildMonitorParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void BuildMonitorParser::ensureStyles(LogModel& model) {
    if (defined_) return;
    defined_ = true;
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    if (!model.styles.find("INFORMATION")) model.styles.define("INFORMATION", "");
}

size_t BuildMonitorParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureStyles(model);
    if (!haveThread_) {
        // Fallback thread for lines without a component and for continuation
        // lines that precede the first header.
        lastThreadId_ = model.internThread("service");
        model.setThreadName(lastThreadId_, "service");
        haveThread_ = true;
    }

    Tokenizer tok(model.styles);
    std::vector<Run> runs;
    std::vector<std::string> stylesUsed;

    size_t pos = 0;
    size_t consumed = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        bool haveNewline = (nl != npos);
        if (!haveNewline && !final) break;  // wait for the rest of the line
        size_t end = haveNewline ? nl : data.size();
        std::string_view raw = data.substr(pos, end - pos);
        pos = haveNewline ? nl + 1 : data.size();
        consumed = pos;

        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        if (raw.empty()) continue;
        ++lineNo_;

        std::string ts;
        std::string styleName;
        std::string_view body = raw;
        uint32_t threadId = lastThreadId_;

        if (size_t hl = headerLen(raw)) {
            ts.assign(raw.substr(0, hl));
            ts[4] = ts[7] = '-';  // old "YYYY/MM/DD" stamps display like the new ones
            size_t i = hl;
            while (i < raw.size() && raw[i] == ' ') ++i;

            // Optional explicit level word.
            size_t we = raw.find(' ', i);
            if (we == npos) we = raw.size();
            styleName = explicitLevel(raw.substr(i, we - i));
            if (!styleName.empty()) {
                i = we;
                while (i < raw.size() && raw[i] == ' ') ++i;
            }

            std::string comp;
            if (i < raw.size() && raw[i] == '[') {
                // Explicit "[component]".
                size_t rb = raw.find(']', i + 1);
                if (rb != npos) {
                    comp.assign(raw.substr(i + 1, rb - i - 1));
                    i = rb + 1;
                    while (i < raw.size() && raw[i] == ' ') ++i;
                }
            } else {
                // "component: message" — a short, letters-only prefix. A prefix
                // carrying data ("notify from 10.0.1.50:") keeps its first word.
                // The component stays part of the message text.
                std::string_view rest = raw.substr(i);
                size_t colon = rest.find(": ");
                if (colon == npos && !rest.empty() && rest.back() == ':') colon = rest.size() - 1;
                if (colon != npos && colon > 0 && colon <= 40) {
                    std::string_view pre = rest.substr(0, colon);
                    bool clean = true;
                    for (char c : pre) clean = clean && isComponentChar(c);
                    if (clean) {
                        comp.assign(pre);
                        // "repo trigger poll failed" groups with "repo trigger".
                        for (const char* tail : {" failed", " poll"})
                            if (comp.ends_with(tail) && comp.size() > std::strlen(tail))
                                comp.resize(comp.size() - std::strlen(tail));
                    } else {
                        size_t sp = pre.find(' ');
                        std::string_view w = pre.substr(0, sp);
                        bool word = !w.empty();
                        for (char c : w) word = word && std::isalpha((unsigned char)c);
                        if (word) comp.assign(w);
                    }
                }
            }
            if (!comp.empty()) {
                threadId = model.internThread(comp);
                model.setThreadName(threadId, comp);
            } else {
                threadId = model.internThread("service");
            }
            lastThreadId_ = threadId;
            body = raw.substr(i);
            if (styleName.empty()) styleName = inferLevel(body);
        }

        // Prepend the level's style tag so the tokenizer colors the line and
        // records the style for tag filtering. Continuation lines stay plain.
        std::string msg;
        if (!styleName.empty()) {
            msg = "<";
            msg += styleName;
            msg += ">";
        }
        msg.append(body);

        runs.clear();
        stylesUsed.clear();
        tok.tokenize(msg, runs, &stylesUsed);
        model.addLine(threadId, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
