// Overview analytics shared by the GUI's analytics tabs (Log Activity, Tags,
// Top messages, Anomalies) and the headless lv_report / MCP server, so the
// report and the GUI never disagree. Pure functions over a LogModel — no
// Win32, no colors: the GUI decorates the results (swatches, wide strings).
//
// Scope convention (same as the tabs): activity, tag counts and template
// ranking count every line of the *checked* sources and ignore thread/tag
// filters; the anomaly input is built from the *visible* set.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/Anomaly.h"

namespace lv {

class Drain;
class LogModel;
class Tokenizer;
struct LogLine;

// 0 = none, 1 = warning, 2 = error/exception — by the line's primary (first)
// named style, the canvas minimap's rule (model/Severity.h).
uint8_t LineSeverity(const LogModel& m, const LogLine& l);

// ---- activity: lines per (checked source, time bucket) ------------------------
struct ActivityData {
    uint64_t firstKey = 0;    // tsKey of bucket 0 (bucket-aligned); 0 = no plausible ts
    uint64_t bucketMs = 1000; // bucket width in tsKey units (ms)
    size_t buckets = 0;
    std::vector<uint32_t> sourceIds;             // series i charts source sourceIds[i]
    std::vector<std::vector<uint32_t>> counts;   // [series][bucket]
    std::vector<uint32_t> warn, err;             // per bucket, all charted sources
};
// The bucket width is the smallest wall-clock-dividing step that keeps the
// bucket count under `maxBuckets`; lines without a plausible tsKey are skipped.
ActivityData ComputeActivity(const LogModel& m, size_t maxBuckets = 1000);

// ---- tags: lines per named style ---------------------------------------------
struct TagCounts {
    struct Tag { uint16_t styleId = 0; uint32_t count = 0; };
    std::vector<Tag> tags;  // count > 0 only, sorted by count descending (stable)
    uint64_t total = 0;     // lines counted (checked sources)
    uint64_t untagged = 0;
};
// A line carrying several tags counts once per tag, so percentages can sum past 100.
TagCounts CountTags(const LogModel& m);

// ---- top templates (Drain) ---------------------------------------------------
// Classify lines [lineTpl.size(), lineCount()) into `drain`, appending to
// `lineTpl` (per-line cluster ids). Remines from scratch if the model shrank.
void EnsureTemplates(const LogModel& m, Drain& drain, std::vector<int32_t>& lineTpl);

struct TemplateCount { int32_t cluster = -1; uint32_t count = 0; };
// Rank clusters by line count over the checked sources (stable on ties),
// capped at `maxRows`. `total` receives the number of lines counted.
std::vector<TemplateCount> RankTemplates(const LogModel& m, const std::vector<int32_t>& lineTpl,
                                         size_t clusterCount, size_t maxRows, uint64_t* total);

// Templates whose lines reach `minSeverity` (1 = warning, 2 = error) at most
// `maxCount` times over the visible set, chronological by first occurrence.
// One-off errors are often the root cause yet drown in the count-ranked lists
// under a few high-volume error templates.
struct RareSeverity { int32_t cluster = -1; uint32_t count = 0; uint32_t firstLine = 0; uint8_t sev = 0; };
std::vector<RareSeverity> RareSeverityTemplates(const LogModel& m, const std::vector<int32_t>& lineTpl,
                                                size_t clusterCount, uint8_t minSeverity,
                                                uint32_t maxCount);

// ---- anomalies ---------------------------------------------------------------
// Detector input over the model's visible set (chronological).
AnomalyInput BuildAnomalyInput(const LogModel& m, const std::vector<int32_t>& lineTpl,
                               size_t clusterCount);
// The "why" line for a finding ("seen 1× · most messages repeat ≥ 50×"), UTF-8.
std::string AnomalyReason(const AnomalyFinding& f);
// The headline for a Gap finding ("4.2 s of silence"); template findings use
// the template text instead.
std::string AnomalyGapText(const AnomalyFinding& f);

// ---- text --------------------------------------------------------------------
// Message with markup stripped (tokenizer runs concatenated), UTF-8. Stops
// collecting once the text exceeds `cap` bytes (0 = no cap).
std::string PlainText(const Tokenizer& tok, std::string_view msg, size_t cap = 300);

}  // namespace lv
