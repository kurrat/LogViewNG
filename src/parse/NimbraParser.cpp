#include "parse/NimbraParser.h"

#include <cctype>
#include <cstdio>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Seconds since midnight of a leading "HH:MM:SS" (a space or the end follows), or -1.
int stampSeconds(std::string_view s) {
    if (s.size() < 8) return -1;
    auto d = [&](size_t i) { return s[i] >= '0' && s[i] <= '9'; };
    if (!(d(0) && d(1) && s[2] == ':' && d(3) && d(4) && s[5] == ':' && d(6) && d(7)))
        return -1;
    if (s.size() > 8 && s[8] != ' ') return -1;
    int h = (s[0] - '0') * 10 + (s[1] - '0');
    int m = (s[3] - '0') * 10 + (s[4] - '0');
    int sec = (s[6] - '0') * 10 + (s[7] - '0');
    if (h > 23 || m > 59 || sec > 60) return -1;
    return h * 3600 + m * 60 + sec;
}

// Days since 1970-01-01 of a calendar date, and back (Gregorian).
int64_t daysFromCivil(int64_t y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned)d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
void civilFromDays(int64_t z, int& y, int& m, int& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)((int64_t)yoe + era * 400 + (m <= 2));
}

// How often the clock goes back in `data`: the midnights the file spans.
int64_t countMidnights(std::string_view data) {
    int64_t n = 0;
    int last = -1;
    size_t pos = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        size_t end = nl == npos ? data.size() : nl;
        int sec = stampSeconds(data.substr(pos, end - pos));
        if (sec >= 0) {
            if (last >= 0 && sec < last) ++n;
            last = sec;
        }
        pos = nl == npos ? data.size() : nl + 1;
    }
    return n;
}

std::string lower(std::string_view s) {
    std::string u(s);
    for (char& c : u) c = (char)std::tolower((unsigned char)c);
    return u;
}

std::string levelStyle(std::string_view word) {
    std::string u = lower(word);
    if (u == "info") return "INFORMATION";
    if (u == "warn" || u == "warning") return "WARNING";
    if (u == "error") return "ERROR";
    if (u == "debug") return "DEBUG";
    if (u == "trace") return "TRACE";
    return "";
}

// `word` is in `m`, and not as a count of none ("0 passed over", "0 failed").
bool counted(const std::string& m, std::string_view word) {
    size_t f = m.find(word);
    if (f == std::string::npos) return false;
    bool none = f >= 2 && m[f - 1] == ' ' && m[f - 2] == '0' &&
                (f == 2 || !std::isdigit((unsigned char)m[f - 3]));
    return !none;
}

// Severity of a line the app wrote without a level, from Nimbra's own wording.
std::string inferLevel(std::string_view msg) {
    std::string m = lower(msg);
    auto has = [&](const char* w) { return m.find(w) != std::string::npos; };
    // A message the server sent in a form that could not be read is skipped, no more.
    if (counted(m, "passed over")) return "WARNING";
    if (has("panicked") || has("crashed (") || has("did not load") || has("could not") ||
        has("(an error)"))
        return "ERROR";
    if (counted(m, "failed")) return "ERROR";
    if (has("took too long") || has("took over") || has("was gone") || has("trying again") ||
        has("cannot ") || has("may not") || has("a step has run") || has("a step took") ||
        has("write took"))
        return "WARNING";
    return "INFORMATION";
}
}  // namespace

bool NimbraParser::looksLikeNimbra(std::string_view head) {
    size_t pos = 0;
    int lines = 0;
    bool named = false;
    while (pos < head.size() && lines < 64) {
        size_t nl = head.find('\n', pos);
        if (nl == npos) break;  // ignore a possibly truncated last line
        std::string_view line = head.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        if (stampSeconds(line) < 0) return false;
        ++lines;
        std::string_view rest = line.size() > 9 ? line.substr(9) : std::string_view{};
        if (rest.starts_with("nimbra: ") || rest.starts_with("nimbra [") ||
            (rest.starts_with("nimbra ") && rest.find(" started") != npos))
            named = true;
    }
    return named;
}

void NimbraParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
    defined_ = false;
    inPanic_ = false;
    curDay_ = -1;
    lastSec_ = -1;
    // fileDay_ stays: it is set between reset() and the first feed().
}

void NimbraParser::setFileDate(int year, int month, int day) {
    fileDay_ = (year >= 1970 && month >= 1 && month <= 12 && day >= 1 && day <= 31)
                   ? daysFromCivil(year, month, day)
                   : -1;
}

void NimbraParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void NimbraParser::ensureStyles(LogModel& model) {
    if (defined_) return;
    defined_ = true;
    // WARNING / ERROR / DEBUG / TRACE already exist in the default style table.
    if (!model.styles.find("INFORMATION")) model.styles.define("INFORMATION", "");
    if (!model.styles.find("START")) model.styles.define("START", "style=bold");
}

size_t NimbraParser::feed(std::string_view data, LogModel& model, bool final) {
    ensureStyles(model);
    if (!haveThread_) {
        lastThreadId_ = model.internThread("nimbra");
        model.setThreadName(lastThreadId_, "nimbra");
        haveThread_ = true;
    }
    // The first feed holds the file as it is now: its last line was written on
    // the file's day, so the first one is as many days back as it has midnights.
    if (lineNo_ == 0 && fileDay_ >= 0 && curDay_ < 0) curDay_ = fileDay_ - countMidnights(data);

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
        bool start = false;  // "nimbra x.y.z started": a run begins

        int sec = stampSeconds(raw);
        if (sec >= 0) {
            if (lastSec_ >= 0 && sec < lastSec_ && curDay_ >= 0) ++curDay_;
            lastSec_ = sec;
            if (curDay_ >= 0) {
                int y, m, d;
                civilFromDays(curDay_, y, m, d);
                char date[16];
                std::snprintf(date, sizeof(date), "%04d-%02d-%02d ", y, m, d);
                ts = date;
            }
            ts.append(raw.substr(0, 8));
            body = raw.size() > 9 ? raw.substr(9) : std::string_view{};

            std::string thread = "stderr";
            if (body.starts_with("nimbra: ")) {
                body.remove_prefix(8);
                thread = "nimbra";
                inPanic_ = false;
                styleName = inferLevel(body);
            } else if (body.starts_with("nimbra [")) {
                // GPUI's log: "nimbra [LEVEL target] message".
                size_t rb = body.find(']');
                size_t sp = body.find(' ', 8);
                if (rb != npos && sp != npos && sp < rb) {
                    styleName = levelStyle(body.substr(8, sp - 8));
                    std::string_view target = body.substr(sp + 1, rb - sp - 1);
                    if (size_t colons = target.find("::"); colons != npos)
                        target = target.substr(0, colons);
                    if (!target.empty()) thread.assign(target);
                    body = body.substr(rb + 1);
                    if (!body.empty() && body.front() == ' ') body.remove_prefix(1);
                }
                if (styleName.empty()) styleName = "INFORMATION";
                inPanic_ = false;
            } else if (body.starts_with("nimbra ") && body.find(" started") != npos) {
                thread = "nimbra";
                inPanic_ = false;
                styleName = "INFORMATION";
                start = true;
            } else {
                // What else went to stderr: a panic and the lines that belong to it.
                if (body.find("panicked at") != npos) inPanic_ = true;
                styleName = inPanic_ ? "ERROR" : inferLevel(body);
            }
            threadId = model.internThread(thread);
            model.setThreadName(threadId, thread);
            lastThreadId_ = threadId;
            if (body.empty()) continue;  // a blank line printed before a panic
        }

        std::string msg;
        if (!styleName.empty()) {
            msg = "<";
            msg += styleName;
            msg += ">";
        }
        if (start) msg += "<START>";  // a tag of its own, to find the runs by
        msg.append(body);

        runs.clear();
        stylesUsed.clear();
        tok.tokenize(msg, runs, &stylesUsed);
        model.addLine(threadId, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
