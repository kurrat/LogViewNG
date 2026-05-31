#include "parse/EVOwareParser.h"

#include <array>
#include <cctype>
#include <vector>

#include "model/LogModel.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;
constexpr size_t kMsgCol = 14;  // entry/continuation messages start here

bool dig(char c) { return c >= '0' && c <= '9'; }

// "<A-Z> hh:mm:ss…" — a class letter, space, then an hh:mm:ss time.
bool isEntryLine(std::string_view s) {
    if (s.size() < 10) return false;
    if (!(s[0] >= 'A' && s[0] <= 'Z') || s[1] != ' ') return false;
    return dig(s[2]) && dig(s[3]) && s[4] == ':' && dig(s[5]) && dig(s[6]) &&
           s[7] == ':' && dig(s[8]) && dig(s[9]);
}

// "yyyymmdd_hhmmss…" — the file's date/time header line.
bool isDateHeader(std::string_view s) {
    if (s.size() < 15 || s[8] != '_') return false;
    for (size_t i = 0; i < 8; ++i)
        if (!dig(s[i])) return false;
    for (size_t i = 9; i < 15; ++i)
        if (!dig(s[i])) return false;
    return true;
}

int toInt(std::string_view s, size_t off, size_t len) {
    int v = 0;
    for (size_t i = 0; i < len; ++i) v = v * 10 + (s[off + i] - '0');
    return v;
}

// Advance y/m/d by one calendar day (Gregorian, with leap years).
void nextDay(int& y, int& m, int& d) {
    static const std::array<int, 12> dim = {31, 28, 31, 30, 31, 30,
                                            31, 31, 30, 31, 30, 31};
    int last = dim[(m - 1) % 12];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) last = 29;
    if (++d > last) {
        d = 1;
        if (++m > 12) { m = 1; ++y; }
    }
}

// "yyyy.mm.dd-hh:mm:ss" — Pegasus-style timestamp the model knows how to pack.
void appendTwo(std::string& out, int v) {
    out += char('0' + (v / 10) % 10);
    out += char('0' + v % 10);
}
std::string makeTs(int y, int m, int d, std::string_view hms) {
    std::string ts;
    ts.reserve(19);
    ts += char('0' + (y / 1000) % 10);
    ts += char('0' + (y / 100) % 10);
    ts += char('0' + (y / 10) % 10);
    ts += char('0' + y % 10);
    ts += '.';
    appendTwo(ts, m);
    ts += '.';
    appendTwo(ts, d);
    ts += '-';
    ts.append(hms);
    return ts;
}
}  // namespace

bool EVOwareParser::looksLikeEVOware(std::string_view head) {
    size_t pos = 0;
    while (pos < head.size()) {
        size_t nl = head.find('\n', pos);
        std::string_view line = head.substr(pos, (nl == npos ? head.size() : nl) - pos);
        pos = (nl == npos) ? head.size() : nl + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) continue;
        // A Pegasus "thread : ts :" line wins — let that parser handle it.
        if (size_t sep = line.find(" : "); sep != npos && sep < 29) return false;
        if (isEntryLine(line)) return true;
        // Otherwise keep scanning past the file header lines.
    }
    return false;
}

void EVOwareParser::reset() {
    lineNo_ = 0;
    lastThread_ = 0;
    haveThread_ = false;
    curY_ = curM_ = curD_ = 0;
    lastSec_ = -1;
}

void EVOwareParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t EVOwareParser::feed(std::string_view data, LogModel& model, bool final) {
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

        uint32_t threadId;
        std::string ts;
        std::string_view msg;

        if (isEntryLine(raw)) {
            std::string_view cls = raw.substr(0, 1);
            std::string_view hms = raw.substr(2, 8);
            threadId = model.internThread(cls);
            lastThread_ = threadId;
            haveThread_ = true;

            // Roll the carried date forward when the clock wraps past midnight.
            int sec = toInt(hms, 0, 2) * 3600 + toInt(hms, 3, 2) * 60 + toInt(hms, 6, 2);
            if (lastSec_ >= 0 && sec < lastSec_ && curY_) nextDay(curY_, curM_, curD_);
            lastSec_ = sec;

            if (curY_) ts = makeTs(curY_, curM_, curD_, hms);
            else ts.assign(hms);  // no date header seen yet

            msg = (raw.size() > kMsgCol) ? raw.substr(kMsgCol) : std::string_view{};
        } else if (isDateHeader(raw)) {
            // yyyymmdd_hhmmss header: capture the date, emit as its own line.
            curY_ = toInt(raw, 0, 4);
            curM_ = toInt(raw, 4, 2);
            curD_ = toInt(raw, 6, 2);
            std::string hms;  // hhmmss -> hh:mm:ss
            hms.reserve(8);
            appendTwo(hms, toInt(raw, 9, 2));
            hms += ':';
            appendTwo(hms, toInt(raw, 11, 2));
            hms += ':';
            appendTwo(hms, toInt(raw, 13, 2));
            lastSec_ = toInt(raw, 9, 2) * 3600 + toInt(raw, 11, 2) * 60 + toInt(raw, 13, 2);
            ts = makeTs(curY_, curM_, curD_, hms);

            size_t m = 15;  // skip the token, then any spaces
            while (m < raw.size() && raw[m] == ' ') ++m;
            msg = raw.substr(m);
            threadId = haveThread_ ? lastThread_ : model.internThread("(none)");
        } else {
            // Continuation / file-header line: attach to the previous class.
            threadId = haveThread_ ? lastThread_ : model.internThread("(none)");
            bool padded = raw.size() >= kMsgCol &&
                          raw.substr(0, kMsgCol).find_first_not_of(' ') == npos;
            msg = padded ? raw.substr(kMsgCol) : raw;
        }

        runs.clear();
        stylesUsed.clear();
        tok.tokenize(msg, runs, &stylesUsed);
        model.addLine(threadId, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false,
                      stylesUsed);
    }

    return consumed;
}

}  // namespace lv
