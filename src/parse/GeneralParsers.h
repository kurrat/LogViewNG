// Parsers for the log formats of general use. Each reads a text line by line;
// TextParser holds what they share.
//
//   GenericParser    any "<date time> [level] [thread] message" text: Log4j,
//                    Logback, log4net, NLog, Serilog, Python logging, Spring
//                    Boot, Windows' CBS/DISM logs … The fallback for a text
//                    whose lines start with a date and a time.
//   SyslogParser     syslog: "Jan 15 14:00:01 host tag[pid]: msg" (RFC 3164),
//                    "<34>1 2026-01-15T14:00:01Z host app pid id - msg" (RFC
//                    5424) and rsyslog's "2026-01-15T14:00:01+01:00 host tag: msg".
//   JsonLinesParser  one JSON object per line (Serilog compact, pino, bunyan,
//                    zap, Docker's json-file …).
//   LogfmtParser     "time=… level=info msg="…" key=value" lines.
//   NginxErrorParser nginx's error log: "2026/01/15 14:00:01 [error] 1234#0: *5 msg".
//   LogcatParser     Android logcat, "threadtime" and "time" output.
//
// What each makes of a line is said at its class.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "parse/ILogParser.h"
#include "parse/ParseUtil.h"

namespace lv {

// A parser of a text made of lines: feed() cuts the lines, line() reads one.
class TextParser : public ILogParser {
public:
    void reset() override {
        lineNo_ = 0;
        lastThread_ = 0;
        haveThread_ = false;
        onReset();
    }
    void parse(std::string_view data, LogModel& model) override {
        reset();
        feed(data, model, /*final=*/true);
        model.applyFilter();
    }
    size_t feed(std::string_view data, LogModel& model, bool final) override {
        pu::LineSink sink(model);
        if (!haveThread_) {
            lastThread_ = sink.thread(defaultThread());
            haveThread_ = true;
        }
        size_t pos = 0;
        std::string_view raw;
        while (pu::NextLine(data, pos, final, raw)) {
            if (raw.empty()) continue;
            ++lineNo_;
            line(raw, sink);
        }
        return pos;
    }

protected:
    virtual void onReset() {}
    // The thread of lines that name none.
    virtual const char* defaultThread() const = 0;
    // Add the line `raw` (not empty, without its line ending) to the model.
    virtual void line(std::string_view raw, pu::LineSink& sink) = 0;

    // A line that is no entry of its own: it belongs to the entry before it.
    void continuation(std::string_view raw, pu::LineSink& sink) {
        sink.add(lastThread_, lineNo_, {}, {}, raw);
    }

    uint32_t lineNo_ = 0;
    uint32_t lastThread_ = 0;  // thread of the last entry, for the lines that follow it
    bool haveThread_ = false;
};

// "<date time> [level] [thread] message". After the time come, in any order, a
// level (bare, "[LEVEL]" or "LEVEL:") and a thread in brackets; Python's
// "name - LEVEL - message" and Spring Boot's "LEVEL pid --- [thread]" are known
// too. Thread "log" and level INFORMATION when the line has none. Lines without
// a time (a stack) belong to the entry before them.
class GenericParser : public TextParser {
public:
    const char* name() const override { return "Generic"; }
    // Heuristic: a quarter of the first lines start with a date and a time.
    static bool looksLikeGeneric(std::string_view head);

protected:
    const char* defaultThread() const override { return "log"; }
    void line(std::string_view raw, pu::LineSink& sink) override;
};

// The program ("tag") is the thread, the message what follows it, after the
// process id in brackets. A host other than the file's first one goes in front
// of the thread ("host/tag"). Severity from the priority ("<34>") when the line
// has one, else from the wording. RFC 3164 lines have no year: it is counted
// back from the file's date (setFileDate), else the time shows without one.
class SyslogParser : public TextParser {
public:
    const char* name() const override { return "Syslog"; }
    void setFileDate(int year, int month, int day) override { year_.setFileDate(year, month, day); }
    static bool looksLikeSyslog(std::string_view head);

protected:
    void onReset() override {
        year_.reset();
        host_.clear();
    }
    const char* defaultThread() const override { return "syslog"; }
    void line(std::string_view raw, pu::LineSink& sink) override;

private:
    pu::YearGuess year_;
    std::string host_;  // the first host of the file
};

// One field of a structured line.
struct LogField {
    std::string key;
    std::string value;      // a string unescaped, a number or a nested value as written
    bool isString = false;
};

// Shared by JSON lines and logfmt: the time, level, message and logger are taken
// from the fields of the usual names, the other fields follow the message as
// key=value. A number as time is seconds, ms, µs or ns since 1970 and shown as
// local time; a number as level is pino's (30 = info). A value of several lines
// (a stack) continues on lines of its own.
class StructuredParser : public TextParser {
protected:
    void emit(const std::vector<LogField>& fields, pu::LineSink& sink);
};

class JsonLinesParser : public StructuredParser {
public:
    const char* name() const override { return "JSON lines"; }
    // Heuristic: the first non-empty line is a JSON object.
    static bool looksLikeJsonLines(std::string_view head);
    // The fields of the JSON object `line`; false when it is none.
    static bool parseObject(std::string_view line, std::vector<LogField>& out);

protected:
    const char* defaultThread() const override { return "json"; }
    void line(std::string_view raw, pu::LineSink& sink) override;

private:
    std::vector<LogField> fields_;
};

class LogfmtParser : public StructuredParser {
public:
    const char* name() const override { return "logfmt"; }
    // Heuristic: the first non-empty line is key=value pairs, a time, level or
    // message among them.
    static bool looksLikeLogfmt(std::string_view head);
    static bool parsePairs(std::string_view line, std::vector<LogField>& out);

protected:
    const char* defaultThread() const override { return "logfmt"; }
    void line(std::string_view raw, pu::LineSink& sink) override;

private:
    std::vector<LogField> fields_;
};

// The worker process is the thread ("worker 1234"), the level the severity; the
// message starts at the connection number ("*5").
class NginxErrorParser : public TextParser {
public:
    const char* name() const override { return "nginx error"; }
    static bool looksLikeNginxError(std::string_view head);

protected:
    const char* defaultThread() const override { return "nginx"; }
    void line(std::string_view raw, pu::LineSink& sink) override;
};

// "01-15 14:00:01.123  1234  5678 I Tag: msg" (threadtime, also with the year in
// front) and "01-15 14:00:01.123 I/Tag( 1234): msg" (time). The tag is the
// thread, the level letter the severity. Without a year in the line it is
// counted back from the file's date, as for syslog.
class LogcatParser : public TextParser {
public:
    const char* name() const override { return "Android logcat"; }
    void setFileDate(int year, int month, int day) override { year_.setFileDate(year, month, day); }
    static bool looksLikeLogcat(std::string_view head);

protected:
    void onReset() override { year_.reset(); }
    const char* defaultThread() const override { return "logcat"; }
    void line(std::string_view raw, pu::LineSink& sink) override;

private:
    pu::YearGuess year_;
};

}  // namespace lv
