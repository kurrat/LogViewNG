#include "parse/W3CParser.h"

#include <cstdlib>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

bool isSpace(char c) { return c == ' ' || c == '\t'; }

// The next column of `s` from `pos` (columns are separated by blanks).
bool nextField(std::string_view s, size_t& pos, std::string_view& field) {
    while (pos < s.size() && isSpace(s[pos])) ++pos;
    if (pos >= s.size()) return false;
    size_t start = pos;
    while (pos < s.size() && !isSpace(s[pos])) ++pos;
    field = s.substr(start, pos - start);
    return true;
}

// "yyyy-mm-dd" at the start of `s`?
bool isDate(std::string_view s) {
    if (s.size() < 10 || s[4] != '-' || s[7] != '-') return false;
    for (size_t i : {0, 1, 2, 3, 5, 6, 8, 9})
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}
}  // namespace

bool W3CParser::looksLikeW3C(std::string_view head) {
    size_t pos = 0;
    while (pos < head.size()) {
        size_t nl = head.find('\n', pos);
        std::string_view line = head.substr(pos, (nl == npos ? head.size() : nl) - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (!line.empty()) {
            for (const char* d : {"#Software:", "#Version:", "#Date:", "#Fields:", "#Start-Date:"})
                if (line.starts_with(d)) return true;
            return false;
        }
        pos = (nl == npos) ? head.size() : nl + 1;
    }
    return false;
}

void W3CParser::reset() {
    lineNo_ = 0;
    lastThreadId_ = 0;
    haveThread_ = false;
    dateCol_ = timeCol_ = statusCol_ = clientCol_ = -1;
    haveFields_ = false;
    day_.clear();
}

void W3CParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

void W3CParser::setFields(std::string_view list) {
    dateCol_ = timeCol_ = statusCol_ = clientCol_ = -1;
    haveFields_ = true;
    size_t pos = 0;
    std::string_view f;
    for (int col = 0; nextField(list, pos, f); ++col) {
        if (f == "date") dateCol_ = col;
        else if (f == "time") timeCol_ = col;
        else if (f == "sc-status") statusCol_ = col;
        else if (f == "c-ip") clientCol_ = col;
    }
}

size_t W3CParser::feed(std::string_view data, LogModel& model, bool final) {
    // WARNING / ERROR / NOTE already exist in the default style table.
    if (!model.styles.find("INFORMATION")) model.styles.define("INFORMATION", "");
    if (!haveThread_) {
        lastThreadId_ = model.internThread("w3c");
        model.setThreadName(lastThreadId_, "w3c");
        haveThread_ = true;
    }

    Tokenizer tok(model.styles);
    std::vector<Run> runs;
    std::vector<std::string> stylesUsed;
    std::string ts, msg;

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

        ts.clear();
        uint32_t threadId = model.internThread("w3c");
        if (raw.front() == '#') {
            if (raw.starts_with("#Fields:")) {
                setFields(raw.substr(8));
            } else if (raw.starts_with("#Date:")) {
                std::string_view d = raw.substr(6);
                while (!d.empty() && isSpace(d.front())) d.remove_prefix(1);
                if (isDate(d)) day_.assign(d.substr(0, 10));
            }
            msg = "<NOTE>";
            msg.append(raw);
        } else {
            // A chunk from the middle of a log has no "#Fields:": IIS's own
            // order starts with the date and the time.
            int dateCol = dateCol_, timeCol = timeCol_;
            if (!haveFields_ && isDate(raw)) dateCol = 0, timeCol = 1;

            std::string_view date, time, status, client, f;
            msg = "<INFORMATION>";
            const size_t tagLen = msg.size();
            size_t p = 0;
            for (int col = 0; nextField(raw, p, f); ++col) {
                if (col == dateCol) { date = f; continue; }
                if (col == timeCol) { time = f; continue; }
                if (col == statusCol_) status = f;
                if (col == clientCol_) client = f;
                if (msg.size() > tagLen) msg += ' ';
                msg.append(f);
            }
            if (!time.empty()) {
                if (date.empty()) date = day_;
                if (!date.empty()) {
                    ts.assign(date);
                    ts += ' ';
                }
                ts.append(time);
            }
            int code = status.empty() ? 0 : std::atoi(std::string(status).c_str());
            if (code >= 400) msg.replace(0, tagLen, code >= 500 ? "<ERROR>" : "<WARNING>");
            if (!client.empty() && client != "-") {
                threadId = model.internThread(client);
                model.setThreadName(threadId, client);
            }
        }
        lastThreadId_ = threadId;

        runs.clear();
        stylesUsed.clear();
        tok.tokenize(msg, runs, &stylesUsed);
        model.addLine(threadId, lineNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
