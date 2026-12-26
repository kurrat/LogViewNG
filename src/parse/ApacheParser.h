// Parsers for the Apache HTTP Server's two logs.
//
// Access log (Common / Combined Log Format; nginx and IIS's NCSA format write
// it too):
//   10.0.0.21 - - [15/Jan/2026:14:00:01 +0100] "GET /index.html HTTP/1.1" 200 5120 "-" "Mozilla/5.0"
//   www.example.com:443 10.0.0.21 - anna [15/Jan/2026:14:00:02 +0100] "POST /login HTTP/1.1" 302 0
// The client host becomes the line's thread, the status its severity (5xx =
// error, 4xx = warning). The message is the request and what follows it, after
// the user's name when there is one. The time is shown as logged, without its zone.
//
// Error log (2.4, and 2.2 without module, pid and microseconds):
//   [Thu Jan 15 14:00:01.123456 2026] [core:error] [pid 4120:tid 1320] [client 10.0.0.21:50112] AH00128: File does not exist: /srv/www/favicon.ico
//   [Thu Jan 15 14:00:01 2026] [error] [client 10.0.0.21] File does not exist: /srv/www/favicon.ico
// The module becomes the thread ("httpd" when the line names none), the level
// the severity. Lines without the bracketed time (a script's stderr, a stack)
// attach to the entry before them.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class ApacheAccessParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Apache access"; }

    // Heuristic: the first non-empty line is `host … [dd/Mon/yyyy:hh:mm:ss zone] "…`.
    static bool looksLikeApacheAccess(std::string_view head);

private:
    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;  // client of the last entry, for lines that are none
    bool haveThread_ = false;
};

class ApacheErrorParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Apache error"; }

    // Heuristic: one of the first non-empty lines starts with
    // "[Www Mmm dd hh:mm:ss[.uuuuuu] yyyy] [".
    static bool looksLikeApacheError(std::string_view head);

private:
    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;  // module of the last entry, for continuation lines
    bool haveThread_ = false;
};

}  // namespace lv
