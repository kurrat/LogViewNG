#include "parse/ZedParser.h"

#include <cctype>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Does the line begin with an ISO-8601 datetime "YYYY-MM-DDTHH:MM:SS" (19 chars)?
// The literal 'T' at offset 10 is what distinguishes a Zed line from a Director
// line (which has a space there) and from ordinary text. Cheap fixed-offset check.
bool isHeaderLine(std::string_view s) {
    if (s.size() < 19) return false;
    auto d = [&](size_t i) { return s[i] >= '0' && s[i] <= '9'; };
    if (!(d(0) && d(1) && d(2) && d(3))) return false;
    if (s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':')
        return false;
    return d(5) && d(6) && d(8) && d(9) && d(11) && d(12) && d(14) && d(15) && d(17) && d(18);
}
}  // namespace

bool ZedParser::looksLikeZed(std::string_view head) {
    size_t pos = 0;
    while (pos < head.size()) {
        size_t nl = head.find('\n', pos);
        std::string_view line = head.substr(pos, (nl == npos ? head.size() : nl) - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) {
            // "<time> LEVEL …": other formats start with such a time too (syslog,
            // container logs), but go on with a host or the message.
            if (!isHeaderLine(line)) return false;
            size_t i = line.find(' ');
            while (i < line.size() && line[i] == ' ') ++i;
            size_t e = i < line.size() ? line.find(' ', i) : npos;
            if (e == npos) return false;
            std::string_view level = line.substr(i, e - i);
            for (const char* l : {"INFO", "WARN", "ERROR", "DEBUG", "TRACE"})
                if (level == l) return true;
            return false;
        }
        pos = (nl == npos) ? head.size() : nl + 1;
    }
    return false;
}

void ZedParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
    defined_ = false;
}

void ZedParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void ZedParser::ensureStyles(LogModel& model) {
    if (defined_) return;
    defined_ = true;
    auto ens = [&](const char* n, const char* def) {
        if (!model.styles.find(n)) model.styles.define(n, def);
    };
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    ens("INFORMATION", "");                       // default text
    ens("VERBOSE", "color=gray;style=italic");    // Zed's TRACE-adjacent level
}

std::string ZedParser::levelToStyle(std::string_view level, LogModel& model) {
    std::string u;
    u.reserve(level.size());
    for (char c : level) u += (char)std::toupper((unsigned char)c);
    if (u == "INFO" || u == "INFORMATION") return "INFORMATION";
    if (u == "WARN" || u == "WARNING") return "WARNING";
    if (u == "ERR" || u == "ERROR") return "ERROR";
    if (u == "DEBUG" || u == "DBG") return "DEBUG";
    if (u == "TRACE" || u == "TRC") return "TRACE";
    if (u.empty()) return "";
    // Unknown level: register it so it colors and is filterable.
    if (!model.styles.find(u)) model.styles.define(u, "color=navy");
    return u;
}

size_t ZedParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureStyles(model);
    if (!haveThread_) {
        // Fallback thread used until the first real module is seen (and for any
        // continuation lines that precede one).
        lastThreadId_ = model.internThread("zed");
        model.setThreadName(lastThreadId_, "zed");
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

        if (isHeaderLine(raw)) {
            // Display timestamp: drop the 'T' and the trailing timezone so it
            // lines up with the other .NET-style formats ("YYYY-MM-DD HH:MM:SS").
            ts.assign(raw.substr(0, 19));
            ts[10] = ' ';

            // Skip the whole timestamp token (no internal spaces) to the level.
            size_t i = raw.find(' ');
            if (i == npos) i = raw.size();
            while (i < raw.size() && raw[i] == ' ') ++i;
            size_t levelStart = i;
            while (i < raw.size() && raw[i] != ' ') ++i;
            std::string_view level = raw.substr(levelStart, i - levelStart);
            styleName = levelToStyle(level, model);

            while (i < raw.size() && raw[i] == ' ') ++i;
            // The module sits in "[…]"; it becomes the line's thread.
            if (i < raw.size() && raw[i] == '[') {
                size_t rb = raw.find(']', i + 1);
                if (rb != npos) {
                    std::string_view mod = raw.substr(i + 1, rb - i - 1);
                    threadId = model.internThread(mod);
                    model.setThreadName(threadId, mod);
                    lastThreadId_ = threadId;
                    i = rb + 1;
                    while (i < raw.size() && raw[i] == ' ') ++i;
                }
            }
            body = raw.substr(i);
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
