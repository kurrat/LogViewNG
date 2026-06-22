// Parser for Zed editor logs (a Rust `env_logger`/`tracing`-style logger).
//
// Line format:  <ISO-8601 timestamp> LEVEL  [module] message
// e.g.          2026-06-19T23:39:02+02:00 INFO  [zed] starting zed version …
//               2026-06-19T23:39:02+02:00 ERROR [crates/zed/src/main.rs:1985] …
//
// Unlike the Director/FlowPilot format the level is a bare word (not bracketed)
// and the bracketed token is the source *module* (crate / file path), which makes
// a natural per-line "thread" for filtering. The LEVEL is mapped to a named style
// so each line is colored and is filterable in the Tags panel. Lines that don't
// start with the ISO timestamp (e.g. wrapped panics / stack traces) are attached
// to the previous record's module as plain continuation text.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class ZedParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Zed"; }

    // Heuristic: first non-empty line is "<ISO-8601 ts> LEVEL [module] …".
    static bool looksLikeZed(std::string_view head);

private:
    void ensureStyles(LogModel& model);
    std::string levelToStyle(std::string_view level, LogModel& model);

    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;  // module of the last header line, for continuations
    bool haveThread_ = false;
    bool defined_ = false;  // level styles registered once per file
};

}  // namespace lv
