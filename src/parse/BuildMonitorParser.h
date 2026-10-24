// Parser for BuildMonitor / BuildMonitorRunner service logs (Rust, our build system).
//
// Line format:  YYYY-MM-DD HH:MM:SS [LEVEL] [[component]] message
// e.g.          2026-10-23 08:44:40 runner api: pass 141 ok (exit Some(0)), …
//               2026-10-23 08:46:42 prune buildserver: 14 item(s), 18 MB freed, …
//
// No milliseconds and, in the current producers, no level: the component is the
// text before the first ':' ("runner api", "commit watch", "repo trigger poll
// failed" → "repo trigger"), which becomes the line's thread. Without a level the
// severity is inferred from the wording ("failed"/"error"/"panic", not after a
// "0 " count). An explicit LEVEL word and a bracketed [component] are honored if
// a producer ever writes them. Older logs used "YYYY/MM/DD", and lines without a
// timestamp (an early untimed era, multi-line HTTP response bodies) are attached
// to the previous record's component as plain continuation text.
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
