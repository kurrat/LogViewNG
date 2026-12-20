#include "analysis/Analytics.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>

#include "model/Drain.h"
#include "model/LogModel.h"
#include "model/Severity.h"
#include "model/Signature.h"
#include "model/TimeKey.h"
#include "parse/Tokenizer.h"

namespace lv {

uint8_t LineSeverity(const LogModel& m, const LogLine& l) {
    auto [ids, cnt] = m.lineStyles(l);
    return cnt ? StyleSeverity(m.styleList()[ids[0]].name) : 0;
}

ActivityData ComputeActivity(const LogModel& m, size_t maxBuckets) {
    ActivityData a;
    const auto& srcs = m.sources();
    auto srcOn = [&](uint32_t id) { return id < srcs.size() && srcs[id].visible; };
    const size_t n = m.lineCount();
    uint64_t lo = 0, hi = 0;
    for (size_t i = 0; i < n; ++i) {
        const LogLine& l = m.line(i);
        uint64_t k = l.tsKey;
        if (!k || !PlausibleTsKey(k) || !srcOn(l.srcFileId)) continue;
        if (!lo || k < lo) lo = k;
        if (k > hi) hi = k;
    }
    if (!lo || srcs.empty()) return a;
    // Bucket width: the smallest "nice" step keeping the bucket count bounded
    // (tsKey deltas are linear in ms). Each step divides a day, so buckets sit
    // on wall-clock boundaries; very long spans fall back to doubling days.
    static const uint64_t kSteps[] = {1000,     2000,     5000,     10000,    15000,
                                      30000,    60000,    120000,   300000,   600000,
                                      900000,   1800000,  3600000,  7200000,  10800000,
                                      21600000, 43200000, 86400000};
    const uint64_t kMaxBuckets = maxBuckets ? maxBuckets : 1000;
    uint64_t span = hi - lo;
    uint64_t bucket = kSteps[std::size(kSteps) - 1];
    for (uint64_t s : kSteps)
        if (span / s < kMaxBuckets) { bucket = s; break; }
    while (span / bucket >= kMaxBuckets) bucket *= 2;
    a.bucketMs = bucket;
    a.firstKey = lo - lo % bucket;
    a.buckets = (size_t)((hi - a.firstKey) / bucket) + 1;
    std::vector<int> seriesOf(srcs.size(), -1);  // source id -> series index (-1 = unchecked)
    for (size_t i = 0; i < srcs.size(); ++i) {
        if (!srcs[i].visible) continue;
        seriesOf[i] = (int)a.sourceIds.size();
        a.sourceIds.push_back((uint32_t)i);
        a.counts.emplace_back(a.buckets, 0);
    }
    // Per-bucket warning/error totals (all charted sources) drive the severity
    // strip along the chart's x axis.
    a.warn.assign(a.buckets, 0);
    a.err.assign(a.buckets, 0);
    for (size_t i = 0; i < n; ++i) {
        const LogLine& l = m.line(i);
        if (!l.tsKey || !PlausibleTsKey(l.tsKey) || l.tsKey < a.firstKey) continue;
        int si = (l.srcFileId < seriesOf.size()) ? seriesOf[l.srcFileId] : -1;
        if (si < 0) continue;
        size_t b = (size_t)((l.tsKey - a.firstKey) / bucket);
        if (b >= a.buckets) continue;
        a.counts[(size_t)si][b]++;
        uint8_t sv = LineSeverity(m, l);
        if (sv == 2) a.err[b]++;
        else if (sv == 1) a.warn[b]++;
    }
    return a;
}

namespace {
// Days since 1970-01-01 for a proleptic Gregorian date (H. Hinnant's algorithm).
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
void CivilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = (int64_t)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
}
uint8_t WeekdayMon0(int64_t days) { return (uint8_t)(((days % 7) + 7 + 3) % 7); }  // 1970-01-01 = Thu
}  // namespace

HeatmapData ComputeHeatmap(const LogModel& m, size_t maxDays) {
    HeatmapData h;
    const auto& srcs = m.sources();
    auto srcOn = [&](uint32_t id) { return id < srcs.size() && srcs[id].visible; };
    auto dayOf = [](uint64_t k) {
        TsParts p = UnpackTsKey(k);
        return DaysFromCivil((int64_t)p.Y, (unsigned)p.M, (unsigned)p.D);
    };
    const size_t n = m.lineCount();
    int64_t lo = INT64_MAX, hi = INT64_MIN;
    for (size_t i = 0; i < n; ++i) {
        const LogLine& l = m.line(i);
        if (!l.tsKey || !PlausibleTsKey(l.tsKey) || !srcOn(l.srcFileId)) continue;
        int64_t d = dayOf(l.tsKey);
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    if (lo > hi) return h;
    h.byWeekday = (uint64_t)(hi - lo + 1) > (maxDays ? maxDays : 31);
    h.rows = h.byWeekday ? 7 : (size_t)(hi - lo + 1);
    for (size_t r = 0; r < h.rows; ++r) {
        if (h.byWeekday) {
            h.rowKey.push_back(r);
            h.rowWeekday.push_back((uint8_t)r);
        } else {
            int64_t y;
            unsigned mo, d;
            CivilFromDays(lo + (int64_t)r, y, mo, d);
            h.rowKey.push_back(PackTsKey((uint64_t)y, mo, d, 0, 0, 0, 0));
            h.rowWeekday.push_back(WeekdayMon0(lo + (int64_t)r));
        }
    }
    const size_t cells = h.rows * 24;
    h.count.assign(cells, 0);
    h.warn.assign(cells, 0);
    h.err.assign(cells, 0);
    h.firstKey.assign(cells, 0);
    for (size_t i = 0; i < n; ++i) {
        const LogLine& l = m.line(i);
        if (!l.tsKey || !PlausibleTsKey(l.tsKey) || !srcOn(l.srcFileId)) continue;
        int64_t d = dayOf(l.tsKey);
        size_t row = h.byWeekday ? WeekdayMon0(d) : (size_t)(d - lo);
        size_t c = row * 24 + (size_t)UnpackTsKey(l.tsKey).h;
        if (c >= cells) continue;
        h.count[c]++;
        if (!h.firstKey[c] || l.tsKey < h.firstKey[c]) h.firstKey[c] = l.tsKey;
        uint8_t sv = LineSeverity(m, l);
        if (sv == 2) h.err[c]++;
        else if (sv == 1) h.warn[c]++;
    }
    for (uint32_t c : h.count) h.maxCount = std::max(h.maxCount, c);
    return h;
}

TagCounts CountTags(const LogModel& m) {
    TagCounts t;
    const auto& srcs = m.sources();
    const auto& styles = m.styleList();
    auto srcOn = [&](uint32_t id) { return id < srcs.size() && srcs[id].visible; };
    std::vector<uint32_t> counts(styles.size(), 0);
    const size_t n = m.lineCount();
    for (size_t i = 0; i < n; ++i) {
        const LogLine& l = m.line(i);
        if (!srcOn(l.srcFileId)) continue;
        ++t.total;
        auto [ids, cnt] = m.lineStyles(l);
        if (!cnt) { ++t.untagged; continue; }
        for (uint16_t k = 0; k < cnt; ++k)
            if (ids[k] < counts.size()) counts[ids[k]]++;
    }
    for (size_t i = 0; i < styles.size(); ++i)
        if (counts[i]) t.tags.push_back({(uint16_t)i, counts[i]});
    std::stable_sort(t.tags.begin(), t.tags.end(),
                     [](const TagCounts::Tag& a, const TagCounts::Tag& b) {
                         return a.count > b.count;
                     });
    return t;
}

void EnsureTemplates(const LogModel& m, Drain& drain, std::vector<int32_t>& lineTpl) {
    const size_t n = m.lineCount();
    if (lineTpl.size() > n) {  // model shrank without a reset — remine
        drain.clear();
        lineTpl.clear();
    }
    lineTpl.reserve(n);
    for (size_t i = lineTpl.size(); i < n; ++i) lineTpl.push_back(drain.feed(m.msg(m.line(i))));
}

std::vector<TemplateCount> RankTemplates(const LogModel& m, const std::vector<int32_t>& lineTpl,
                                         size_t clusterCount, size_t maxRows, uint64_t* total) {
    const auto& srcs = m.sources();
    auto srcOn = [&](uint32_t id) { return id < srcs.size() && srcs[id].visible; };
    std::vector<uint32_t> counts(clusterCount, 0);
    uint64_t tot = 0;
    const size_t n = std::min(m.lineCount(), lineTpl.size());
    for (size_t i = 0; i < n; ++i) {
        if (!srcOn(m.line(i).srcFileId)) continue;
        ++tot;
        if (lineTpl[i] >= 0 && (size_t)lineTpl[i] < counts.size()) counts[(size_t)lineTpl[i]]++;
    }
    if (total) *total = tot;
    std::vector<TemplateCount> out;
    for (size_t c = 0; c < counts.size(); ++c)
        if (counts[c]) out.push_back({(int32_t)c, counts[c]});
    std::stable_sort(out.begin(), out.end(),
                     [](const TemplateCount& a, const TemplateCount& b) { return a.count > b.count; });
    if (maxRows && out.size() > maxRows) out.resize(maxRows);
    return out;
}

std::vector<RareSeverity> RareSeverityTemplates(const LogModel& m, const std::vector<int32_t>& lineTpl,
                                                size_t clusterCount, uint8_t minSeverity,
                                                uint32_t maxCount) {
    // Count severe lines per template; keep the first line and the worst severity.
    std::vector<RareSeverity> acc(clusterCount);
    std::vector<uint32_t> order;  // clusters in first-occurrence order
    for (uint32_t idx : m.visible()) {
        if (idx >= lineTpl.size()) continue;
        int32_t c = lineTpl[idx];
        if (c < 0 || (size_t)c >= clusterCount) continue;
        uint8_t sv = LineSeverity(m, m.line(idx));
        if (sv < minSeverity) continue;
        RareSeverity& r = acc[(size_t)c];
        if (!r.count++) {
            r.cluster = c;
            r.firstLine = idx;
            order.push_back((uint32_t)c);
        }
        r.sev = std::max(r.sev, sv);
    }
    std::vector<RareSeverity> out;
    for (uint32_t c : order)
        if (acc[c].count <= maxCount) out.push_back(acc[c]);
    return out;
}

std::vector<std::string> SplitTemplate(std::string_view text) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < text.size()) {
        size_t sp = text.find(' ', i);
        if (sp == std::string_view::npos) sp = text.size();
        if (sp > i) out.emplace_back(text.substr(i, sp - i));
        i = sp + 1;
    }
    return out;
}

int TemplateMatchScore(const std::vector<std::string>& pattern, const std::vector<std::string>& tpl) {
    if (pattern.size() != tpl.size()) return 0;
    if (pattern == tpl) return (int)pattern.size() + 1;  // identical: beats any partial fit
    int agree = 0;
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (pattern[i] == kSigWildcard || tpl[i] == kSigWildcard) continue;
        if (pattern[i] != tpl[i]) return 0;
        ++agree;
    }
    return agree;  // 0 also for an all-wildcard pattern vs a different template
}

bool TemplateMatchesPattern(const std::vector<std::string>& pattern,
                            const std::vector<std::string>& tpl) {
    return TemplateMatchScore(pattern, tpl) > 0;
}

std::vector<int32_t> BestPatternClusters(const std::vector<std::string>& pattern,
                                         const std::vector<Drain::Cluster>& clusters) {
    std::vector<int32_t> best;
    int bestScore = 0;
    for (size_t c = 0; c < clusters.size(); ++c) {
        int s = TemplateMatchScore(pattern, clusters[c].tokens);
        if (s <= 0 || s < bestScore) continue;
        if (s > bestScore) { best.clear(); bestScore = s; }
        best.push_back((int32_t)c);
    }
    return best;
}

AnomalyInput BuildAnomalyInput(const LogModel& m, const std::vector<int32_t>& lineTpl,
                               size_t clusterCount) {
    const auto& vis = m.visible();
    AnomalyInput in;
    in.line.reserve(vis.size());
    in.tsKey.reserve(vis.size());
    in.cluster.reserve(vis.size());
    in.severity.reserve(vis.size());
    in.thread.reserve(vis.size());
    for (uint32_t idx : vis) {
        in.line.push_back(idx);
        in.tsKey.push_back(m.line(idx).tsKey);
        in.cluster.push_back(idx < lineTpl.size() ? lineTpl[idx] : -1);
        in.severity.push_back(LineSeverity(m, m.line(idx)));
        in.thread.push_back(m.line(idx).threadId);
    }
    in.clusterCount = clusterCount;
    return in;
}

std::string AnomalyReason(const AnomalyFinding& f) {
    switch (f.kind) {
        case AnomalyFinding::Kind::Rare:
            return "seen " + std::to_string(f.count) + "× · most messages repeat ≥ " +
                   std::to_string(f.medianCount) + "×";
        case AnomalyFinding::Kind::Gap:
            return "typical gap " + FormatMs(f.typicalMs);
        case AnomalyFinding::Kind::ThreadGap:
            return std::to_string(f.others) + " lines from other threads meanwhile · its typical gap " +
                   FormatMs(f.typicalMs);
        case AnomalyFinding::Kind::RareError:
            return f.count == 1 ? "error seen once in this log" : "error seen " + std::to_string(f.count) + "× in this log";
        case AnomalyFinding::Kind::Late:
            return "first seen " + std::to_string((int)(f.posPct + 0.5)) + "% into the run · " +
                   std::to_string(f.count) + "×";
        case AnomalyFinding::Kind::Run: {
            // Typical run length: the mean with one decimal when the detector
            // supplied one, else the integer median.
            std::string typicalRun;
            if (f.meanCount != 0.0) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%.1f", f.meanCount);
                typicalRun = buf;
            } else {
                typicalRun = std::to_string(f.medianCount);
            }
            return std::to_string(f.count) + "× in a row · typical run " + typicalRun + "×";
        }
        case AnomalyFinding::Kind::SlowSpan:
            if (f.toEnd)
                return "never finished · " + std::to_string(f.count) + " other runs did" +
                       (f.typicalMs ? " (typical " + FormatMs(f.typicalMs) + ")" : std::string());
            return "typical " + FormatMs(f.typicalMs) + " · " + std::to_string(f.count) + " runs";
    }
    return {};
}

std::string AnomalyGapText(const AnomalyFinding& f) { return FormatMs(f.gapMs) + " of silence"; }

std::string AnomalyThreadGapText(const AnomalyFinding& f, std::string_view threadName) {
    std::string t = "thread " + std::string(threadName.empty() ? "(unnamed)" : threadName);
    return f.toEnd ? t + " went silent — " + FormatMs(f.gapMs) + " until the end"
                   : t + " silent for " + FormatMs(f.gapMs);
}

std::string AnomalyHeadline(const LogModel& m, const AnomalyFinding& f,
                            const std::function<std::string(int32_t)>& tplText) {
    if (f.kind == AnomalyFinding::Kind::Gap) return AnomalyGapText(f);
    if (f.kind == AnomalyFinding::Kind::ThreadGap)
        return AnomalyThreadGapText(
            f, f.thread < m.threads().size() ? std::string_view(m.threads()[f.thread].name) : "");
    if (f.kind == AnomalyFinding::Kind::SlowSpan) return AnomalySlowSpanText(f);
    return tplText ? tplText(f.cluster) : std::string();
}

std::string AnomalySlowSpanText(const AnomalyFinding& f) {
    if (f.toEnd)
        return f.label + " \xE2\x80\x94 never finished" +
               (f.gapMs ? " (" + FormatMs(f.gapMs) + " until the end)" : std::string());
    return f.label + " took " + FormatMs(f.gapMs);
}

std::string PlainText(const Tokenizer& tok, std::string_view msg, size_t cap) {
    std::vector<Run> runs;
    tok.tokenize(msg, runs);
    std::string plain;
    for (const Run& r : runs) {
        plain += r.text;
        if (cap && plain.size() > cap) break;
    }
    return plain;
}

}  // namespace lv
