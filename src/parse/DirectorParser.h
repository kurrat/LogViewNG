// Parser for Tecan "Director" / "FlowPilot" logs (a .NET-style logger).
//
// Line format:  YYYY-MM-DD HH:MM:SS.mmm [LEVEL] message
// e.g.          2026-05-08 08:19:02.460 [INFORMATION] Base Directory is C:\...
//
// There is no thread/channel field, so all lines share a single "Director"
// thread; the LEVEL is mapped to a named style so each line is colored and is
// filterable in the Tags panel (INFORMATION, WARNING, ERROR, DEBUG, …). Lines
// that don't start with the timestamp+level shape (e.g. wrapped stack traces)
// are attached to the previous record as plain continuation text.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class DirectorParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Director/FlowPilot"; }

    // Heuristic: first non-empty line is "<date> <time>.mmm [LEVEL] …".
    static bool looksLikeDirector(std::string_view head);

private:
    void ensureStyles(LogModel& model);
    std::string levelToStyle(std::string_view level, LogModel& model);

    uint32_t lineNo_ = 0;
    uint32_t threadId_ = 0;
    bool haveThread_ = false;
    bool defined_ = false;  // level styles registered once per file
};

}  // namespace lv
