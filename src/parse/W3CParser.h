// Parser for W3C Extended Log File Format, as written by IIS (u_ex*.log), by
// HTTP.sys (HTTPERR) and by other Microsoft services.
//
//   #Software: Microsoft Internet Information Services 10.0
//   #Version: 1.0
//   #Date: 2026-01-15 15:00:00
//   #Fields: date time s-ip cs-method cs-uri-stem cs-uri-query s-port cs-username c-ip cs(User-Agent) sc-status sc-substatus sc-win32-status time-taken
//   2026-01-15 15:00:01 10.0.0.5 GET /index.html - 80 - 10.0.0.21 Mozilla/5.0+(Windows+NT+10.0) 200 0 0 15
//
// "#Fields:" names the columns and may come again with other columns when the
// service starts anew. `date` + `time` make the line's time (as logged: IIS
// writes UTC), `c-ip` its thread ("w3c" without it), `sc-status` its severity
// (5xx = error, 4xx = warning). The message is the other columns in their order.
// A log with a time but no date column takes the day from the last "#Date:".
// The "#" lines are kept, as notes.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class W3CParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "IIS/W3C"; }

    // Heuristic: the first non-empty line is one of the "#Software:" /
    // "#Version:" / "#Date:" / "#Fields:" directives.
    static bool looksLikeW3C(std::string_view head);

private:
    void setFields(std::string_view list);

    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;
    bool haveThread_ = false;
    // Column numbers from the last "#Fields:", -1 for a column it does not have.
    int dateCol_ = -1, timeCol_ = -1, statusCol_ = -1, clientCol_ = -1;
    bool haveFields_ = false;
    std::string day_;  // "yyyy-mm-dd" of the last "#Date:"
};

}  // namespace lv
