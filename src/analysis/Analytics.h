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
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/Anomaly.h"
#include "model/Drain.h"

namespace lv {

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

// ---- time-of-day heatmap: lines per (day, hour) -----------------------------------
// Rows are the calendar days from the first to the last plausible timestamp
// (empty days included, so idle days show as gaps). When that span exceeds
// `maxDays`, rows fold to the 7 weekdays instead (Mon..Sun, all weeks summed),
// which is the view that makes daily/weekly rhythms visible on long runs.
// Same scope as ComputeActivity: checked sources, plausible tsKeys only.
struct HeatmapData {
    bool byWeekday = false;
    size_t rows = 0;                 // cells = rows * 24, row-major
    std::vector<uint64_t> rowKey;    // calendar: tsKey of the row's 00:00:00.000; weekday: 0..6 (Mon = 0)
    std::vector<uint8_t> rowWeekday; // 0..6 (Mon = 0) for every row
    std::vector<uint32_t> count, warn, err;  // per cell
    std::vector<uint64_t> firstKey;  // earliest tsKey in the cell (jump target), 0 = empty
    uint32_t maxCount = 0;
};
HeatmapData ComputeHeatmap(const LogModel& m, size_t maxDays = 31);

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

// ---- persisted mutes -----------------------------------------------------------
// Muted templates are remembered by their Drain template *text* (cluster ids
// only live as long as one loaded set). A stored pattern and a cluster's
// current template are compatible when they have the same token count, no
// position where both are literal and differ, and at least one position where
// both are literal and equal — so a pattern still finds its template after
// Drain generalized a position to <*> (or before it has), but an all-wildcard
// pattern can only match an identical template.
std::vector<std::string> SplitTemplate(std::string_view text);  // on single spaces
bool TemplateMatchesPattern(const std::vector<std::string>& pattern,
                            const std::vector<std::string>& tpl);
// How well a template fits a pattern: 0 = incompatible, else the number of
// agreeing literal positions; an identical template scores above any partial fit.
int TemplateMatchScore(const std::vector<std::string>& pattern, const std::vector<std::string>& tpl);
// The clusters a remembered pattern should mute: those with the best non-zero
// score (an exact template wins outright), so a pattern doesn't also catch
// sibling templates that merely share a few literal words.
std::vector<int32_t> BestPatternClusters(const std::vector<std::string>& pattern,
                                         const std::vector<Drain::Cluster>& clusters);

// ---- anomalies ---------------------------------------------------------------
// Detector input over the model's visible set (chronological).
AnomalyInput BuildAnomalyInput(const LogModel& m, const std::vector<int32_t>& lineTpl,
                               size_t clusterCount);
// The "why" line for a finding ("seen 1× · most messages repeat ≥ 50×"), UTF-8.
std::string AnomalyReason(const AnomalyFinding& f);
// The headline for a Gap finding ("4.2 s of silence"); template findings use
// the template text instead.
std::string AnomalyGapText(const AnomalyFinding& f);
// The headline for a ThreadGap finding ("thread 7464 silent for 4.2 min" /
// "… went silent — 3.1 min until the end").
std::string AnomalyThreadGapText(const AnomalyFinding& f, std::string_view threadName);
// The headline for a SlowSpan finding ("Sending command → Completed command took 12 s").
std::string AnomalySlowSpanText(const AnomalyFinding& f);
// Headline for any finding: gap texts, else the template text via tplText.
std::string AnomalyHeadline(const LogModel& m, const AnomalyFinding& f,
                            const std::function<std::string(int32_t)>& tplText);

// ---- text --------------------------------------------------------------------
// Message with markup stripped (tokenizer runs concatenated), UTF-8. Stops
// collecting once the text exceeds `cap` bytes (0 = no cap).
std::string PlainText(const Tokenizer& tok, std::string_view msg, size_t cap = 300);

}  // namespace lv
