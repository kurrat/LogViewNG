#include "parse/DirectorParser.h"

#include <cctype>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Does the line begin "YYYY-MM-DD HH:MM:SS.mmm [" (23-char timestamp + space +
// '[')? Cheap fixed-offset check.
bool isHeaderLine(std::string_view s) {
    if (s.size() < 25) return false;
    auto d = [&](size_t i) { return s[i] >= '0' && s[i] <= '9'; };
    if (!(d(0) && d(1) && d(2) && d(3))) return false;
    if (s[4] != '-' || s[7] != '-' || s[10] != ' ' || s[13] != ':' || s[16] != ':' ||
        s[19] != '.')
        return false;
    if (!(d(5) && d(6) && d(8) && d(9) && d(11) && d(12) && d(14) && d(15) && d(17) && d(18) &&
          d(20) && d(21) && d(22)))
        return false;
    return s[23] == ' ' && s[24] == '[';
}
}  // namespace

bool DirectorParser::looksLikeDirector(std::string_view head) {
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

void DirectorParser::reset() {
    lineNo_ = 0;
    threadId_ = 0;
    haveThread_ = false;
    defined_ = false;
}

void DirectorParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void DirectorParser::ensureStyles(LogModel& model) {
    if (defined_) return;
    defined_ = true;
    auto ens = [&](const char* n, const char* def) {
        if (!model.styles.find(n)) model.styles.define(n, def);
    };
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    ens("INFORMATION", "");                                     // default text
    ens("VERBOSE", "color=gray;style=italic");
    ens("CRITICAL", "background=red;color=white;style=bold");
    ens("FATAL", "background=red;color=white;style=bold");
}

std::string DirectorParser::levelToStyle(std::string_view level, LogModel& model) {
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

size_t DirectorParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureStyles(model);
    if (!haveThread_) {
        threadId_ = model.internThread("FlowPilot");
        model.setThreadName(threadId_, "FlowPilot");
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

        std::string_view ts;
        std::string styleName;
        std::string_view body = raw;
        if (isHeaderLine(raw)) {
            ts = raw.substr(0, 23);
            size_t rb = raw.find(']', 24);
            std::string_view level =
                (rb != npos) ? raw.substr(25, rb - 25) : std::string_view{};
            size_t ms = (rb != npos) ? rb + 1 : raw.size();
            while (ms < raw.size() && raw[ms] == ' ') ++ms;
            body = raw.substr(ms);
            styleName = levelToStyle(level, model);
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
        model.addLine(threadId_, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
