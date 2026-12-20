// Headless log overview for lv_report (CLI) and its MCP server: loads one or
// more logs into a LogModel with LogViewNG's own parsers, then answers
// overview / activity / severity / tags / top templates / anomalies / Pegasus
// unit-test queries as JSON, built on analysis/Analytics.h — the same code the
// GUI's analytics tabs call, so the report and the GUI never disagree.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "analysis/Anomaly.h"
#include "analysis/Operations.h"
#include "io/Json.h"
#include "model/Drain.h"
#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv::report {

using json = lv::Json;

// A parsed log set plus its lazily mined templates and anomalies. Not movable:
// the tokenizer holds a reference to model.styles.
struct LoadedLog {
    LoadedLog() : tok(model.styles) {}
    LoadedLog(const LoadedLog&) = delete;
    LoadedLog& operator=(const LoadedLog&) = delete;

    std::vector<std::string> paths;  // UTF-8, as resolved
    std::string format;              // parser name of the first file
    uint64_t bytes = 0;              // parsed (unzipped) bytes
    LogModel model;
    Tokenizer tok;

    // Lazy: EnsureMined() fills these on first use.
    Drain drain;
    std::vector<int32_t> lineTpl;
    bool anomaliesDone = false;
    std::vector<AnomalyFinding> anomalies;
    bool opsDone = false;
    OpsResult ops;  // operations (start/end spans + unit tests) over the visible set
    void EnsureMined();
    void EnsureAnomalies();
    void EnsureOps();
};

// Resolve a command-line input: a file stays itself; a folder becomes its
// newest log of the requested family ("pegasus" by default, falling back to the
// newest log of any family). Returns UTF-8 paths; `err` set on failure.
std::vector<std::string> ResolveInput(const std::string& input, const std::string& family,
                                      std::string& err);

// Read + (un)zip + parse every path into one model (merged when >1).
std::unique_ptr<LoadedLog> Load(const std::vector<std::string>& paths, std::string& err);

// Restrict a loaded log to a time window / thread set / text filter. Copies the
// matching lines into a fresh model so every query below applies unchanged.
// Empty fields mean "no restriction". Times: "hh:mm:ss[.mmm]" (the log's first
// date) or a full timestamp.
struct Scope {
    std::string from, to;
    std::vector<std::string> threads;  // thread key or name, case-insensitive
    std::string filter;                // regex over the raw message (case-insensitive)
    bool empty() const { return from.empty() && to.empty() && threads.empty() && filter.empty(); }
};
std::unique_ptr<LoadedLog> Subset(const LoadedLog& src, const Scope& scope, std::string& err);

// ---- queries (all JSON; every list capped) ---------------------------------
json Overview(LoadedLog& L);
json Activity(LoadedLog& L, size_t maxBuckets = 48);
json Severity(LoadedLog& L, size_t maxPerThread = 3);
json Tags(LoadedLog& L);
// minSeverity: 0 = all lines, 1 = warnings+errors, 2 = errors only.
json Top(LoadedLog& L, size_t n, int minSeverity = 0);
json Anomalies(LoadedLog& L, size_t n);
// Error (minSeverity 2) or warning+error (1) templates seen at most maxCount
// times — the one-off failures the count-ranked lists bury.
json RareErrors(LoadedLog& L, size_t n, uint8_t minSeverity = 2, uint32_t maxCount = 2);
json Tests(LoadedLog& L, size_t maxFailures = 50);
// Operations: auto-detected start/end span types (+ unit tests) with count,
// median/p95/max duration, failures, never-finished and the slowest /
// failed instances (up to `perType` each). Null when none were found.
json Operations(LoadedLog& L, size_t perType = 5);
// Lines of one template (cluster id from Top/Anomalies), chronological.
json TemplateLines(LoadedLog& L, int32_t cluster, size_t n);
// A page of lines: all lines of the (already scoped) log, or ±context around
// source line `around` (of source file `src`).
json Window(LoadedLog& L, size_t page, size_t pageSize, int64_t around = -1, size_t context = 20,
            uint32_t src = 0);

// LogViewNG's find-all: every line whose message matches `query` (regex by
// default, or a glob like the toolbar's toggle), with per-thread counts, the
// first/last hit and a page of hits. `offset`/`n` page through the hits.
json Find(LoadedLog& L, const std::string& query, bool glob, bool caseSensitive, size_t offset,
          size_t n);
// Find in files: recursive scan of a folder's logs (.log/.ulf/.trc/.txt) for
// `query`; files with at least one matching line and their match counts.
json FindInFiles(const std::string& folder, const std::string& query, bool glob,
                 bool caseSensitive, size_t maxFiles);

// The full report: overview + activity + severity + tags + top + anomalies (+ tests
// for Pegasus logs that ran unit tests).
json FullReport(LoadedLog& L, size_t top);

// Human-readable rendering of FullReport()'s JSON.
std::string RenderText(const json& r);

// One line as JSON: {line, src?, ts, thread, sev?, text}.
json LineJson(const LoadedLog& L, uint32_t idx, size_t cap = 300);

}  // namespace lv::report
