// Helpers shared by the line-oriented parsers of the general formats (generic
// timestamped text, syslog, JSON lines, logfmt, nginx, logcat). Header-only.
#pragma once

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv::pu {

constexpr size_t npos = std::string_view::npos;

inline bool IsDigit(char c) { return c >= '0' && c <= '9'; }

// The next line of `data` from `pos`, without its line ending. False when the
// data ends inside a line and more may follow (`final` is false).
inline bool NextLine(std::string_view data, size_t& pos, bool final, std::string_view& line) {
    if (pos >= data.size()) return false;
    size_t nl = data.find('\n', pos);
    if (nl == npos && !final) return false;
    size_t end = (nl == npos) ? data.size() : nl;
    line = data.substr(pos, end - pos);
    pos = (nl == npos) ? data.size() : nl + 1;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    return true;
}

// The first non-empty lines of `head` (at most `max`), for format detection. A
// last line without its line ending counts only when it is the only one.
inline std::vector<std::string_view> HeadLines(std::string_view head, size_t max) {
    std::vector<std::string_view> out;
    size_t pos = 0;
    while (pos < head.size() && out.size() < max) {
        size_t nl = head.find('\n', pos);
        if (nl == npos && !out.empty()) break;
        std::string_view line = head.substr(pos, (nl == npos ? head.size() : nl) - pos);
        pos = (nl == npos) ? head.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) out.push_back(line);
    }
    return out;
}

inline std::string Lower(std::string_view s) {
    std::string u(s);
    for (char& c : u) c = (char)std::tolower((unsigned char)c);
    return u;
}

// 1..12 for "Jan".."Dec" at the start of `s`, else 0.
inline int MonthNumber(std::string_view s) {
    static const char* const kNames[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (s.size() < 3) return 0;
    for (int i = 0; i < 12; ++i)
        if (s.substr(0, 3) == kNames[i]) return i + 1;
    return 0;
}

// A level word of the usual loggers (any case) as a named style, nullptr when
// `word` is none. One-letter levels are not taken here.
inline const char* LevelStyle(std::string_view word) {
    if (word.size() < 3 || word.size() > 11) return nullptr;
    std::string u = Lower(word);
    for (const char* w : {"info", "inf", "information", "informational", "notice", "config"})
        if (u == w) return "INFORMATION";
    for (const char* w : {"warn", "warning", "wrn"})
        if (u == w) return "WARNING";
    for (const char* w : {"error", "err", "severe", "fatal", "ftl", "critical", "crit", "emerg",
                          "alert", "panic"})
        if (u == w) return "ERROR";
    for (const char* w : {"debug", "dbg", "fine"})
        if (u == w) return "DEBUG";
    for (const char* w : {"trace", "trc", "verbose", "vrb", "finer", "finest"})
        if (u == w) return "TRACE";
    return nullptr;
}

// Severity of a line whose writer gave none, from its wording. A count of none
// ("0 errors") is no failure.
inline const char* InferSeverity(std::string_view msg) {
    std::string m = Lower(msg);
    std::string_view prev;
    size_t i = 0;
    while (i < m.size()) {
        while (i < m.size() && !std::isalnum((unsigned char)m[i])) ++i;
        size_t s = i;
        while (i < m.size() && std::isalnum((unsigned char)m[i])) ++i;
        if (s == i) break;
        std::string_view w(m.data() + s, i - s);
        bool bad = w.starts_with("fail") || w.starts_with("error") || w.starts_with("panic") ||
                   w == "fatal" || w == "critical" || w == "segfault" || w == "denied";
        if (bad && prev != "0" && prev != "no") return "ERROR";
        if (w.starts_with("warn")) return "WARNING";
        prev = w;
    }
    return "INFORMATION";
}

// A date and time at the start of `s`:
//   2026-01-15 14:00:01   2026-01-15T14:00:01.123456Z   2026/01/15 14:00:01,123
//   2026-01-15 14:00:01.123 +01:00   15.01.2026 14:00:01
// Returns its length (with fraction and zone) and sets `ts` to
// "yyyy-mm-dd hh:mm:ss[.mmm]", as logged (the zone is dropped). 0 when there is none.
inline size_t ScanTimestamp(std::string_view s, std::string& ts) {
    if (s.size() < 19) return 0;
    auto d = [&](size_t i) { return IsDigit(s[i]); };
    char buf[24];
    if (d(0) && d(1) && d(2) && d(3) && (s[4] == '-' || s[4] == '/') && s[7] == s[4]) {
        if (!(d(5) && d(6) && d(8) && d(9)) || (s[10] != ' ' && s[10] != 'T')) return 0;
        std::snprintf(buf, sizeof(buf), "%.4s-%.2s-%.2s", s.data(), s.data() + 5, s.data() + 8);
    } else if (d(0) && d(1) && s[2] == '.' && d(3) && d(4) && s[5] == '.' && d(6) && d(7) &&
               d(8) && d(9) && s[10] == ' ') {
        std::snprintf(buf, sizeof(buf), "%.4s-%.2s-%.2s", s.data() + 6, s.data() + 3, s.data());
    } else {
        return 0;
    }
    if (!(d(11) && d(12) && s[13] == ':' && d(14) && d(15) && s[16] == ':' && d(17) && d(18)))
        return 0;
    ts = buf;
    ts += ' ';
    ts.append(s.substr(11, 8));
    size_t i = 19;
    if (i + 1 < s.size() && (s[i] == '.' || s[i] == ',') && d(i + 1)) {
        size_t f = ++i;
        while (i < s.size() && d(i)) ++i;
        std::string frac(s.substr(f, i - f));
        frac.resize(3, '0');
        ts += '.';
        ts += frac;
    }
    // The zone: "Z", "+01:00", "+0100", the last two also after one space.
    if (i < s.size() && s[i] == 'Z') return i + 1;
    size_t z = (i + 1 < s.size() && s[i] == ' ' && (s[i + 1] == '+' || s[i + 1] == '-')) ? i + 1 : i;
    if (z + 4 < s.size() && (s[z] == '+' || s[z] == '-') && d(z + 1) && d(z + 2)) {
        size_t e = z + 3;
        if (s[e] == ':') ++e;
        if (e + 1 < s.size() && d(e) && d(e + 1) && (e + 2 == s.size() || !std::isalnum((unsigned char)s[e + 2])))
            return e + 2;
    }
    return i;
}

// A time in milliseconds since 1970 (UTC) as local "yyyy-mm-dd hh:mm:ss.mmm".
inline bool EpochMsToLocalTs(int64_t ms, std::string& ts) {
    if (ms < 0) return false;
    __time64_t secs = (__time64_t)(ms / 1000);
    std::tm tm{};
    if (_localtime64_s(&tm, &secs) != 0) return false;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d.%03d", tm.tm_year + 1900,
                  tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(ms % 1000));
    ts = buf;
    return true;
}

// The year of lines that give a month and a day but no year (syslog, logcat):
// counted back from the day the file was last written, and on from there when
// the months start anew.
struct YearGuess {
    int fileYear = 0, fileMonth = 0, fileDay = 0;  // 0: not known
    int year = 0;
    int lastMonth = 0;

    void reset() { year = lastMonth = 0; }  // the file's date stays
    void setFileDate(int y, int m, int d) { fileYear = y, fileMonth = m, fileDay = d; }

    // The year of a line dated `month`/`day`, 0 when the file's date is not known.
    int yearFor(int month, int day) {
        if (!fileYear) return 0;
        if (!year) {
            bool later = month > fileMonth || (month == fileMonth && day > fileDay);
            year = later ? fileYear - 1 : fileYear;
        } else if (month < lastMonth && lastMonth - month > 6) {
            ++year;  // December to January
        }
        lastMonth = month;
        return year;
    }
};

// Adds lines to the model: the style's tag goes in front of the message, so the
// line is colored and can be filtered by tag.
class LineSink {
public:
    explicit LineSink(LogModel& model) : model_(model), tok_(model.styles) {
        // WARNING / ERROR / DEBUG / TRACE / NOTE exist in the default style table.
        if (!model.styles.find("INFORMATION")) model.styles.define("INFORMATION", "");
    }

    uint32_t thread(std::string_view name) {
        uint32_t id = model_.internThread(name);
        model_.setThreadName(id, name);
        return id;
    }

    void add(uint32_t threadId, uint32_t lineNo, std::string_view ts, std::string_view style,
             std::string_view body) {
        msg_.clear();
        if (!style.empty()) {
            msg_ += '<';
            msg_ += style;
            msg_ += '>';
        }
        msg_.append(body);
        runs_.clear();
        used_.clear();
        tok_.tokenize(msg_, runs_, &used_);
        model_.addLine(threadId, lineNo, ts, msg_, /*hasCrc=*/false, /*crcOk=*/false, used_);
    }

private:
    LogModel& model_;
    Tokenizer tok_;
    std::vector<Run> runs_;
    std::vector<std::string> used_;
    std::string msg_;
};

}  // namespace lv::pu
