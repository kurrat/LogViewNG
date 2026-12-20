// Self-baseline anomaly detection (roadmap #5, Phase A of
// todo/anomaly-and-diff-design.md): pure O(n) heuristics that compare a log
// against its *own* distributions — no ML, no thresholds UI. Every finding
// carries the numbers that justify it ("seen 1×, most repeat ≥ 50×") so the
// UI can always explain why a line was flagged. Six detectors:
//   Rare  — templates whose count is far below the log's median template count,
//   Gap   — inter-line silences far above the log's own gap distribution,
//   Late  — templates whose first occurrence lands in the tail of the run,
//   Run   — a consecutive repeat far longer than the template's typical run
//           (stuck retry loop; design doc item A4),
//   RareError — error templates seen at most twice (needs per-line severity):
//           one-off failures are often the root cause, yet they drown under a
//           few high-volume error templates in count-ranked views.
//   ThreadGap — one thread going quiet far beyond its own rhythm while the
//           other threads keep logging (a hung worker hides inside a busy
//           log, where the whole-log Gap detector sees no silence at all);
//           includes a thread that falls silent and never logs again.
//   SlowSpan — produced by analysis/Operations.h (not by DetectAnomalies): an
//           operation instance far slower than its type's own median, or one
//           that never finished; callers merge them in with MergeFindings.
// STL-only (plus the header-only model/TimeKey.h) so lv_probe can drive it
// headlessly on the log-samples files.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lv {

// Chronologically-ordered lines to analyze, as parallel arrays. The caller
// picks the scope — the app passes the model's *visible* set, so the existing
// source/thread/tag/text filters scope the analysis (e.g. one thread only).
struct AnomalyInput {
    std::vector<uint32_t> line;    // caller's line ids (model indices), for jumping
    std::vector<uint64_t> tsKey;   // packed keys; 0/implausible skipped by time detectors
    std::vector<int32_t> cluster;  // Drain cluster id per line (-1 = none)
    size_t clusterCount = 0;       // cluster ids are < clusterCount
    std::vector<uint8_t> severity; // optional, parallel: 0 none / 1 warning / 2 error
                                   //   (empty = RareError detector off)
    std::vector<uint32_t> thread;  // optional, parallel: thread id per line
                                   //   (empty = ThreadGap detector off)
};

struct AnomalyFinding {
    enum class Kind : uint8_t { Rare, Gap, Late, Run, RareError, ThreadGap, SlowSpan };
    Kind kind = Kind::Rare;
    int32_t cluster = -1;    // Rare/Late/Run/RareError: the template; -1 for Gap
    uint32_t line = 0;       // anchor line id (Gap: the line *after* the silence;
                             //   Run: the first line of the outlier run)
    uint32_t count = 0;      // Rare/Late: template occurrences; Run: the run's length;
                             //   RareError: error lines of the template
    uint32_t medianCount = 0;  // Rare: the log's median template count (the "most
                               //   repeat ≥N×"); Run: the template's median run length
    double meanCount = 0.0;    // Rare: unused; Run: the template's mean run length (double for precision)
    uint64_t gapMs = 0;      // Gap: silence length in ms
    uint64_t typicalMs = 0;  // Gap: the log's median inter-line gap in ms
    double posPct = 0.0;     // Late: first occurrence position, % into the run's time span
    uint64_t atKey = 0;      // anchor line's tsKey (0 if none plausible)
    uint32_t thread = 0;     // ThreadGap: the silent thread's id
    uint32_t others = 0;     // ThreadGap: lines other threads logged during the silence
    bool toEnd = false;      // ThreadGap: the thread never logged again (anchor = its
                             //   last line; gapMs = silence up to the end of the input)
                             //   SlowSpan: the operation never ended
    std::string label;       // SlowSpan: the operation type ("Sending command → Completed command");
                             //   count = its timed spans, gapMs = this span's duration,
                             //   typicalMs = the type's median (analysis/Operations.h)
    double score = 0.0;      // cross-type ranking weight (bigger = more anomalous)
};

// Run all detectors and return the findings sorted by score, descending.
// `tplText` (optional, may be empty) fetches a cluster's template text; it is
// used only to dedupe near-identical templates (Drain over-splitting would
// otherwise inflate the Rare list with variants of the same message).
std::vector<AnomalyFinding> DetectAnomalies(
    const AnomalyInput& in, const std::function<std::string(int32_t)>& tplText);

// "80 ms" / "4.2 s" / "3.1 min" / "1.5 h" — for gap explanations.
std::string FormatMs(uint64_t ms);
// "02:14:03" from a packed tsKey; empty for implausible keys.
std::string FormatTimeOfDay(uint64_t tsKey);

}  // namespace lv
