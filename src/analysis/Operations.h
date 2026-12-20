// Operations (roadmap #10): things that *start, run and end* — device commands,
// driver macros, script commands, init sequences, unit tests — found in a log
// and measured. Two sources feed the same result:
//
//  * Auto-detected spans: no format knowledge. A line whose words include a
//    start verb ("Sending", "started", "Init", …) or an end verb ("Completed",
//    "finished", "done", "result", …) gets a role, and a *key* made of its
//    template's leading literal words with the verbs removed — so
//    "Sending command: …" and "Completed command: …" share the key "command:",
//    and "unloading ScriptStore started" / "… done" share "unloading
//    scriptstore". Verbs are also recognized where Drain generalized them to
//    <*> (the line's own token is checked). Starts and ends of one key are then
//    paired per thread (an end closes the open start that shares most variable
//    tokens with it — a command id, a macro name — else the innermost one), or
//    across threads when the same-thread pairing fails. A key is an operation
//    type only if most of its starts and ends pair up.
//  * Recognizers for known shapes: Pegasus unit tests (`testing <clear>Class
//    (n) name <ok|nok>…`, duration = time since the thread's previous result).
//
// Per span: duration, outcome (failed when the end line is an error or says
// failed/nok), error lines on the same thread inside the span, and whether it
// never ended. Pure STL over a LogModel; shared by the GUI tab, lv_report/MCP
// and the Anomalies tab's slow-span rows.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "analysis/Anomaly.h"

namespace lv {

class LogModel;

struct OpSpan {
    uint32_t startLine = 0;   // model line id of the start (unit tests: previous result, or the result)
    uint32_t endLine = 0;     // model line id of the end (== startLine when unfinished)
    int64_t ms = -1;          // duration; -1 = unknown (no plausible timestamps / no start)
    bool unfinished = false;  // started but never ended within the analyzed lines
    bool failed = false;      // end line is an error / says failed, nok
    uint32_t errorsInside = 0;  // error lines on the start's thread inside the span
    uint32_t thread = 0;      // thread id of the start line
    uint64_t startKey = 0;    // tsKey of the start line (0 = none plausible)
    uint64_t endKey = 0;      // tsKey of the end line (0 = none plausible / unfinished)
    std::string name;         // instance label (unit tests: "Class (n) name"); empty = use the line text
};

struct OpType {
    enum class Source : uint8_t { Auto, UnitTest };
    Source source = Source::Auto;
    std::string label;          // "Sending command → Completed command" / "Unit tests"
    std::string key;            // auto: the shared key words
    int32_t startCluster = -1;  // a representative start template (for menus / anomaly text)
    bool crossThread = false;   // auto: pairs only matched across threads
    std::vector<OpSpan> spans;  // chronological by start
    uint32_t failed = 0, unfinished = 0, withErrors = 0;
    int64_t medianMs = -1, p95Ms = -1, maxMs = -1;  // over spans with a known duration
};

struct OpsResult {
    std::vector<OpType> types;  // recognizers first, then auto types (failures first, then count)
    size_t analyzed = 0;        // lines scanned
};

// Detect operations over the model's *visible* set (same scope as the
// Anomalies tab). `in` is BuildAnomalyInput's output for the same set (it
// carries cluster ids, threads and severities); `templateTokens` returns a
// cluster's Drain template tokens.
OpsResult DetectOperations(const LogModel& m, const AnomalyInput& in,
                           const std::function<const std::vector<std::string>*(int32_t)>& templateTokens);

// Slow / never-finished spans as Anomalies findings (Kind::SlowSpan): a span
// ≥ 10× its type's median and ≥ 1 s (types with ≥ 8 timed spans), or a span
// that never ended in a type where ≥ 90% (and ≥ 5) did. Capped at 3 per type
// and 10 overall; scored on the same log scale as the gap detectors.
std::vector<AnomalyFinding> SlowSpanFindings(const OpsResult& ops, uint64_t lastKey);

// Append `more` to `findings` and re-sort by score (stable), descending.
void MergeFindings(std::vector<AnomalyFinding>& findings, std::vector<AnomalyFinding> more);

}  // namespace lv
