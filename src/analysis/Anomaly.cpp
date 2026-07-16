#include "analysis/Anomaly.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

#include "model/TimeKey.h"

namespace lv {

namespace {

// Constants tuned on the log-samples/ files (per the design: no thresholds UI
// in v1 — revisit only with real counter-examples).
constexpr size_t kMinLines = 50;         // below this no distribution is meaningful
constexpr uint32_t kRareCountFloor = 3;  // "kMinCount": rare even if p1 is smaller
constexpr uint32_t kRareMedianMin = 8;   // rare only means something if most templates repeat
constexpr size_t kRareMinTemplates = 10; // …and there are enough templates to have a median
constexpr size_t kRareCap = 50;
constexpr size_t kDedupePrefix = 32;     // template-text prefix bytes for near-dupe folding
constexpr size_t kMinGaps = 30;          // gap distribution needs some support
constexpr uint64_t kGapFloorMs = 5000;   // "suspicious silence" floor (design open-question 3)
constexpr double kGapP99Factor = 20.0;   // gap must also dwarf the log's own p99
constexpr size_t kGapCap = 20;
constexpr double kLatePctFloor = 90.0;   // first seen in the last 10% of the run
constexpr uint64_t kLateMinSpanMs = 60000;  // runs shorter than 1 min have no "late"
constexpr size_t kLateCap = 20;

// v must be sorted ascending. Nearest-rank percentile, p in [0,1].
uint64_t Percentile(const std::vector<uint64_t>& v, double p) {
    if (v.empty()) return 0;
    double idx = p * (double)(v.size() - 1);
    size_t i = (size_t)(idx + 0.5);
    if (i >= v.size()) i = v.size() - 1;
    return v[i];
}

}  // namespace

std::vector<AnomalyFinding> DetectAnomalies(
    const AnomalyInput& in, const std::function<std::string(int32_t)>& tplText) {
    std::vector<AnomalyFinding> out;
    const size_t n = in.line.size();
    if (n < kMinLines) return out;

    // One pass of per-cluster stats: count, first occurrence, and the first
    // plausible timestamp at/after the first occurrence (its "birth" time).
    const size_t nc = in.clusterCount;
    std::vector<uint32_t> count(nc, 0);
    std::vector<uint32_t> firstIdx(nc, 0);
    std::vector<uint64_t> firstKey(nc, 0);
    for (size_t i = 0; i < n; ++i) {
        int32_t c = in.cluster[i];
        if (c < 0 || (size_t)c >= nc) continue;
        if (count[(size_t)c]++ == 0) firstIdx[(size_t)c] = (uint32_t)i;
        if (!firstKey[(size_t)c] && PlausibleTsKey(in.tsKey[i]))
            firstKey[(size_t)c] = in.tsKey[i];
    }

    // Fold near-identical templates (Drain over-splitting): keep only the first
    // candidate whose text prefix hasn't been seen yet. Shared by Rare and Late.
    std::set<std::string> seenPrefix;
    auto dedupe = [&](int32_t c) {
        if (!tplText) return true;  // no text source: keep everything
        std::string t = tplText(c);
        if (t.size() > kDedupePrefix) t.resize(kDedupePrefix);
        return seenPrefix.insert(std::move(t)).second;
    };

    // ---- Rare templates ----------------------------------------------------
    // Flag counts ≤ max(kRareCountFloor, p1 of template counts), but only when
    // the log's median template count is high — in a log where nothing repeats,
    // "seen once" is not a signal.
    std::set<int32_t> flaggedTpl;  // rare clusters, so Late doesn't re-flag them
    {
        std::vector<uint64_t> counts;
        counts.reserve(nc);
        for (size_t c = 0; c < nc; ++c)
            if (count[c]) counts.push_back(count[c]);
        std::sort(counts.begin(), counts.end());
        if (counts.size() >= kRareMinTemplates) {
            uint32_t median = (uint32_t)Percentile(counts, 0.5);
            uint32_t thr = std::max(kRareCountFloor, (uint32_t)Percentile(counts, 0.01));
            if (median >= kRareMedianMin) {
                std::vector<int32_t> cand;
                for (size_t c = 0; c < nc; ++c)
                    if (count[c] && count[c] <= thr) cand.push_back((int32_t)c);
                // Rarest first; ties in first-appearance order (stable).
                std::stable_sort(cand.begin(), cand.end(), [&](int32_t a, int32_t b) {
                    return count[(size_t)a] < count[(size_t)b];
                });
                size_t kept = 0;
                for (int32_t c : cand) {
                    if (kept >= kRareCap) break;
                    if (!dedupe(c)) continue;
                    ++kept;
                    flaggedTpl.insert(c);
                    AnomalyFinding f;
                    f.kind = AnomalyFinding::Kind::Rare;
                    f.cluster = c;
                    f.line = in.line[firstIdx[(size_t)c]];
                    f.count = count[(size_t)c];
                    f.medianCount = median;
                    f.atKey = firstKey[(size_t)c];
                    f.score = std::log10(1.0 + (double)median / (double)f.count);
                    out.push_back(f);
                }
            }
        }
    }

    // ---- Silence gaps --------------------------------------------------------
    // Inter-line gaps far outside the log's own distribution. Only pairs with
    // plausible, non-decreasing keys count (merged views are sorted; a stray
    // regression or an undated line must not fabricate a gap).
    {
        std::vector<uint64_t> gaps;          // for the distribution
        std::vector<std::pair<uint64_t, size_t>> gapAt;  // (gap, index of the line after it)
        gaps.reserve(n);
        uint64_t prev = 0;
        for (size_t i = 0; i < n; ++i) {
            uint64_t k = in.tsKey[i];
            if (!PlausibleTsKey(k)) continue;
            if (prev && k >= prev) {
                uint64_t d = k - prev;
                gaps.push_back(d);
                gapAt.emplace_back(d, i);
            }
            prev = k;
        }
        if (gaps.size() >= kMinGaps) {
            std::sort(gaps.begin(), gaps.end());
            uint64_t p50 = std::max<uint64_t>(1, Percentile(gaps, 0.5));
            uint64_t p99 = Percentile(gaps, 0.99);
            uint64_t thr = std::max(kGapFloorMs, (uint64_t)(kGapP99Factor * (double)p99));
            std::stable_sort(gapAt.begin(), gapAt.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            size_t kept = 0;
            for (const auto& [d, i] : gapAt) {
                if (d <= thr || kept >= kGapCap) break;  // sorted descending
                ++kept;
                AnomalyFinding f;
                f.kind = AnomalyFinding::Kind::Gap;
                f.line = in.line[i];
                f.gapMs = d;
                f.typicalMs = p50;
                f.atKey = in.tsKey[i];
                f.score = std::log10(1.0 + (double)d / (double)p50);
                out.push_back(f);
            }
        }
    }

    // ---- Late first appearance ----------------------------------------------
    // Templates born in the last (100 - kLatePctFloor)% of the run's time span:
    // new behavior shortly before the end is suspicious. Clusters already
    // flagged Rare are skipped (one finding per story).
    {
        uint64_t runFirst = 0, runLast = 0;
        for (size_t i = 0; i < n && !runFirst; ++i)
            if (PlausibleTsKey(in.tsKey[i])) runFirst = in.tsKey[i];
        for (size_t i = n; i-- > 0 && !runLast;)
            if (PlausibleTsKey(in.tsKey[i])) runLast = in.tsKey[i];
        uint64_t span = (runLast > runFirst) ? runLast - runFirst : 0;
        if (span >= kLateMinSpanMs) {
            std::vector<std::pair<double, int32_t>> cand;  // (posPct, cluster)
            for (size_t c = 0; c < nc; ++c) {
                if (!count[c] || !firstKey[c] || flaggedTpl.count((int32_t)c)) continue;
                if (firstKey[c] <= runFirst) continue;
                double pos = 100.0 * (double)(firstKey[c] - runFirst) / (double)span;
                if (pos >= kLatePctFloor) cand.emplace_back(pos, (int32_t)c);
            }
            std::stable_sort(cand.begin(), cand.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            size_t kept = 0;
            for (const auto& [pos, c] : cand) {
                if (kept >= kLateCap) break;
                if (!dedupe(c)) continue;
                ++kept;
                AnomalyFinding f;
                f.kind = AnomalyFinding::Kind::Late;
                f.cluster = c;
                f.line = in.line[firstIdx[(size_t)c]];
                f.count = count[(size_t)c];
                f.posPct = pos;
                f.atKey = firstKey[(size_t)c];
                f.score = 1.0 + (pos - kLatePctFloor) / (100.0 - kLatePctFloor);
                out.push_back(f);
            }
        }
    }

    std::stable_sort(out.begin(), out.end(),
                     [](const AnomalyFinding& a, const AnomalyFinding& b) {
                         return a.score > b.score;
                     });
    return out;
}

std::string FormatMs(uint64_t ms) {
    char b[32];
    if (ms < 1000)
        std::snprintf(b, sizeof(b), "%llu ms", (unsigned long long)ms);
    else if (ms < 60000)
        std::snprintf(b, sizeof(b), "%.1f s", (double)ms / 1000.0);
    else if (ms < 3600000)
        std::snprintf(b, sizeof(b), "%.1f min", (double)ms / 60000.0);
    else
        std::snprintf(b, sizeof(b), "%.1f h", (double)ms / 3600000.0);
    return b;
}

std::string FormatTimeOfDay(uint64_t tsKey) {
    if (!PlausibleTsKey(tsKey)) return {};
    TsParts p = UnpackTsKey(tsKey);
    char b[16];
    std::snprintf(b, sizeof(b), "%02u:%02u:%02u", (unsigned)p.h, (unsigned)p.m, (unsigned)p.s);
    return b;
}

}  // namespace lv
