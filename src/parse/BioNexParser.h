// Parser for BioNex global logs (a tab-separated .NET-style logger).
//
// Line format (tab-separated, 7 fields):
//   DATE \t TIME.mmm \t LEVEL \t [thread] \t logger \t - \t message
// e.g. 2026-06-18<TAB>11:51:20.736<TAB>DEBUG<TAB>[HiG integration init thread]<TAB>HiG1<TAB>-<TAB>Loaded …
//
// The bracketed field is the real thread, so each distinct one gets its own
// channel in the Threads panel. The LEVEL maps to a named style for color +
// tag filtering (INFO/DEBUG/ERROR/WARNING/…). The logger + message tail is kept
// in the message text (tabs collapse to spaces on render) so the component stays
// visible and searchable. Lines that don't match the header shape (e.g. wrapped
// stack traces) attach to the previous record as plain continuation text.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class BioNexParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "BioNex"; }

    // Heuristic: first non-empty line is "<date>\t<time>.mmm\t<LEVEL>\t[…".
    static bool looksLikeBioNex(std::string_view head);

private:
    void ensureStyles(LogModel& model);
    std::string levelToStyle(std::string_view level, LogModel& model);

    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;  // for continuation lines
    bool haveThread_ = false;
    bool defined_ = false;  // level styles registered once per file
};

}  // namespace lv
