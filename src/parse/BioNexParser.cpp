#include "parse/BioNexParser.h"

#include <cctype>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Does the line begin "YYYY-MM-DD<TAB>HH:MM:SS…<TAB>LEVEL<TAB>[…"? Tab-separated
// with a bracketed thread field is what sets BioNex apart from the (space-
// separated, no thread) Director format. Cheap fixed-offset + tab-scan check.
bool isHeaderLine(std::string_view s) {
    if (s.size() < 12) return false;
    auto d = [&](size_t i) { return s[i] >= '0' && s[i] <= '9'; };
    if (!(d(0) && d(1) && d(2) && d(3))) return false;
    if (s[4] != '-' || s[7] != '-') return false;
    if (!(d(5) && d(6) && d(8) && d(9))) return false;
    if (s[10] != '\t') return false;             // date | time
    size_t t2 = s.find('\t', 11);                // time | level
    if (t2 == npos) return false;
    size_t t3 = s.find('\t', t2 + 1);            // level | thread
    if (t3 == npos) return false;
    return t3 + 1 < s.size() && s[t3 + 1] == '[';  // thread field is "[...]"
}
}  // namespace

bool BioNexParser::looksLikeBioNex(std::string_view head) {
    size_t pos = 0;
    while (pos < head.size()) {
        size_t nl = head.find('\n', pos);
        std::string_view line = head.substr(pos, (nl == npos ? head.size() : nl) - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) return isHeaderLine(line);
        pos = (nl == npos) ? head.size() : nl + 1;
    }
    return false;
}

void BioNexParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
    defined_ = false;
}

void BioNexParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void BioNexParser::ensureStyles(LogModel& model) {
    if (defined_) return;
    defined_ = true;
    auto ens = [&](const char* n, const char* def) {
        if (!model.styles.find(n)) model.styles.define(n, def);
    };
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    ens("INFORMATION", "");                       // default text
    ens("VERBOSE", "color=gray;style=italic");
    ens("CRITICAL", "background=red;color=white;style=bold");
    ens("FATAL", "background=red;color=white;style=bold");
}

std::string BioNexParser::levelToStyle(std::string_view level, LogModel& model) {
    // Levels are space-padded for alignment (e.g. "INFO "); trim before mapping.
    while (!level.empty() && level.back() == ' ') level.remove_suffix(1);
    std::string u;
    u.reserve(level.size());
    for (char c : level) u += (char)std::toupper((unsigned char)c);
    if (u == "INFO" || u == "INFORMATION") return "INFORMATION";
    if (u == "WARN" || u == "WARNING") return "WARNING";
    if (u == "ERR" || u == "ERROR") return "ERROR";
    if (u == "CRIT" || u == "CRITICAL") return "CRITICAL";
    if (u == "FATAL") return "FATAL";
    if (u == "DEBUG" || u == "DBG") return "DEBUG";
    if (u == "TRACE") return "TRACE";
    if (u == "VERBOSE" || u == "VERB" || u == "VRB") return "VERBOSE";
    if (u.empty()) return "";
    // Unknown level: register it so it colors and is filterable.
    if (!model.styles.find(u)) model.styles.define(u, "color=navy");
    return u;
}

size_t BioNexParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureStyles(model);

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

        if (!isHeaderLine(raw)) {
            // Continuation (wrapped stack trace): attach to the previous record's
            // thread as plain text, borrowing its timestamp via an empty ts.
            uint32_t tid = haveThread_ ? lastThreadId_ : model.internThread("BioNex");
            if (!haveThread_) {
                model.setThreadName(tid, "BioNex");
                lastThreadId_ = tid;
                haveThread_ = true;
            }
            runs.clear();
            stylesUsed.clear();
            std::string msg(raw);
            tok.tokenize(msg, runs, &stylesUsed);
            model.addLine(tid, lineNo_, /*ts=*/{}, msg, false, false, stylesUsed);
            continue;
        }

        // Tab fields: date | time | level | [thread] | logger - message…
        size_t t2 = raw.find('\t', 11);
        size_t t3 = raw.find('\t', t2 + 1);
        size_t t4 = raw.find('\t', t3 + 1);

        std::string_view date = raw.substr(0, 10);
        std::string_view time = raw.substr(11, t2 - 11);
        std::string_view level = raw.substr(t2 + 1, t3 - (t2 + 1));
        std::string_view thread = raw.substr(t3 + 1, t4 - (t3 + 1));
        std::string_view body = (t4 == npos) ? std::string_view{} : raw.substr(t4 + 1);

        // Strip the surrounding brackets from the thread name.
        if (thread.size() >= 2 && thread.front() == '[' && thread.back() == ']')
            thread = thread.substr(1, thread.size() - 2);

        uint32_t tid = model.internThread(thread);
        model.setThreadName(tid, thread);
        lastThreadId_ = tid;
        haveThread_ = true;

        // Director-style "YYYY-MM-DD HH:MM:SS.mmm" timestamp (ParseTsKey scans
        // numeric groups, so the separators don't matter for the merge key).
        std::string ts(date);
        ts += ' ';
        ts.append(time);

        std::string styleName = levelToStyle(level, model);
        // Prepend the level's style tag so the tokenizer colors the line and
        // records the style for tag filtering. The remaining tabs in `body`
        // collapse to spaces on render (Widen replaces control chars).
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
        model.addLine(tid, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
