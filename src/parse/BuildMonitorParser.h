// Parser for BuildMonitor / BuildMonitorRunner service logs (Rust, our build system).
//
// Line format:  YYYY-MM-DD HH:MM:SS[.mmm] [LEVEL] [[component]] message
// e.g.          2026-10-24 09:12:03.417 WARN  repo trigger poll failed: 503 …
//               2026-10-23 08:44:40 runner api: pass 141 ok (exit Some(0)), …
//
// Since 2026-10-24 both producers write milliseconds and a level (INFO/WARN/ERROR,
// BuildMonitor rust/logfmt.rs) and fold each entry onto one line. Older logs have
// neither: there the severity is inferred from the wording ("failed"/"error"/
// "panic", not after a "0 " count; a failed poll is a warning). Either way the
// component is the text before the first ':' ("runner api", "commit watch",
// "repo trigger poll failed" → "repo trigger") and becomes the line's thread; a
// bracketed [component] is honored too. The oldest logs used "YYYY/MM/DD", and
// lines without a timestamp (an untimed era, multi-line HTTP response bodies)
// attach to the previous record's component as plain continuation text.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class BuildMonitorParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "BuildMonitor"; }

    // Heuristic: at least a quarter of the head's first non-empty lines start
    // with "YYYY-MM-DD HH:MM:SS " (space right after the seconds).
    static bool looksLikeBuildMonitor(std::string_view head);

private:
    void ensureStyles(LogModel& model);

    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;  // component of the last header line, for continuations
    bool haveThread_ = false;
    bool defined_ = false;  // level styles registered once per file
};

}  // namespace lv
