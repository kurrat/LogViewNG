#include "analysis/Anomaly.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <tuple>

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
constexpr size_t kRunMinRuns = 5;        // "typical run" needs several runs to exist
constexpr size_t kRunGapLines = 3;       // foreign lines tolerated inside a run before it breaks
constexpr uint32_t kRunLenFloor = 20;    // short bursts are never outliers
constexpr double kRunFactor = 10.0;      // run must dwarf the template's median run
constexpr size_t kRunCap = 10;
constexpr uint32_t kRareErrorMax = 2;    // error template seen at most this often
constexpr size_t kRareErrorCap = 25;
constexpr size_t kThreadMinGaps = 30;     // a thread needs a rhythm of its own
constexpr uint32_t kThreadMinOthers = 20; // other threads must keep logging meanwhile
constexpr size_t kThreadGapCap = 10;
constexpr double kThreadStandOut = 3.0;   // silence vs the thread's next-longest pause
constexpr double kThreadMinSpanPct = 25.0;  // "stopped for good" needs a long-lived thread
constexpr double kRareErrorScore = 3.0;  // above the statistical kinds: a one-off
                                         // error is the likeliest root cause

// Template text with markup tags (<note>, <*>, …) removed — a bare "<nok>"
// marker line has an error style but nothing to show.
bool BlankTemplate(const std::string& t) {
    bool inTag = false;
    for (char ch : t) {
        if (ch == '<') inTag = true;
        else if (ch == '>') inTag = false;
        else if (!inTag && ch != ' ' && ch != '\t') return false;
    }
    return true;
}

// Use mean instead of median for typical run calculation (experimental)
constexpr bool kUseMeanForTypicalRun = true;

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

    // ---- Run-length outliers ------------------------------------------------
    // A template that normally repeats a few times in a row suddenly repeating
    // far longer (stuck retry loop). A "run" is gap-tolerant: occurrences of
    // the same cluster with ≤ kRunGapLines foreign lines between them belong
    // to one run (a burst interleaved with sibling templates or other threads
    // would otherwise shatter into hundreds of length-1 runs, faking a "typical
    // run 1×" baseline). Run length counts only the template's own lines. A run
    // flags when it dwarfs the template's *own* median run length; templates
    // seen as a single run have no baseline (progress spam is one long run by
    // nature) and never flag.
    {
        struct RunRec {
            int32_t c;
            size_t start;   // input index of the run's first line
            size_t end;     // input index of the run's last line
            uint32_t len;   // occurrences in the run (tolerated foreign lines excluded)
        };
        std::vector<RunRec> runs;
        std::vector<std::vector<uint32_t>> lens(nc);  // per-cluster run lengths
        constexpr size_t kNone = (size_t)-1;
        std::vector<size_t> lastIdx(nc, kNone), curStart(nc, 0);
        std::vector<uint32_t> curLen(nc, 0);
        auto close = [&](size_t c) {
            runs.push_back({(int32_t)c, curStart[c], lastIdx[c], curLen[c]});
            lens[c].push_back(curLen[c]);
        };
        for (size_t i = 0; i < n; ++i) {
            int32_t c = in.cluster[i];
            if (c < 0 || (size_t)c >= nc) continue;
            size_t ci = (size_t)c;
            if (lastIdx[ci] != kNone && i - lastIdx[ci] - 1 <= kRunGapLines) {
                ++curLen[ci];
            } else {
                if (lastIdx[ci] != kNone) close(ci);
                curStart[ci] = i;
                curLen[ci] = 1;
            }
            lastIdx[ci] = i;
        }
        for (size_t c = 0; c < nc; ++c)
            if (lastIdx[c] != kNone) close(c);
        std::vector<uint32_t> medianLen(nc, 0);
        std::vector<double> meanLen(nc, 0.0);
        for (size_t c = 0; c < nc; ++c) {
            if (lens[c].size() < kRunMinRuns) continue;  // 0 = no baseline
            std::sort(lens[c].begin(), lens[c].end());
            medianLen[c] = std::max<uint32_t>(1, lens[c][lens[c].size() / 2]);
            
            // Trimmed mean: drop the lowest and highest 10% of the sorted run
            // lengths so a single outlier run can't inflate its own baseline.
            size_t trim = lens[c].size() / 10;
            size_t lo = trim, hi = lens[c].size() - trim;
            uint64_t sum = 0;
            for (size_t i = lo; i < hi; ++i) {
                sum += lens[c][i];
            }
            meanLen[c] = std::max(1.0, static_cast<double>(sum) / (double)(hi - lo));
        }
        std::vector<std::pair<double, size_t>> cand;  // (len/ratio ratio, run index)
        for (size_t r = 0; r < runs.size(); ++r) {
            double typicalLen = kUseMeanForTypicalRun ? meanLen[(size_t)runs[r].c] : medianLen[(size_t)runs[r].c];
            if (!typicalLen) continue;
            uint32_t thr = std::max(kRunLenFloor, (uint32_t)(kRunFactor * typicalLen));
            if (runs[r].len >= thr)
                cand.emplace_back((double)runs[r].len / typicalLen, r);
        }
        std::stable_sort(cand.begin(), cand.end(),
                         [](const auto& a, const auto& b) { return a.first > b.first; });
        size_t kept = 0;
        for (const auto& [ratio, r] : cand) {
            if (kept++ >= kRunCap) break;
            const RunRec& run = runs[r];
            AnomalyFinding f;
            f.kind = AnomalyFinding::Kind::Run;
            f.cluster = run.c;
            f.line = in.line[run.start];
            f.count = run.len;
            f.medianCount = medianLen[(size_t)run.c];
            f.meanCount = meanLen[(size_t)run.c];
            for (size_t i = run.start; i <= run.end; ++i)
                if (PlausibleTsKey(in.tsKey[i])) { f.atKey = in.tsKey[i]; break; }
            f.score = std::log10(1.0 + ratio);
            out.push_back(f);
        }
    }

    // ---- Per-thread silences -------------------------------------------------
    // One thread going quiet while the rest of the log stays busy (a hung
    // worker the whole-log Gap detector can't see). A candidate silence must
    //   - beat the thread's own gap distribution (same rule as Gap),
    //   - stand out from the thread's other pauses (≥ kThreadStandOut × its
    //     next-longest), so threads that routinely pause don't flag,
    //   - have ≥ kThreadMinOthers lines logged by other threads meanwhile;
    // and a trailing silence ("never logged again") only counts for a thread
    // that was active over ≥ kThreadMinSpanPct of the run (init/one-shot
    // threads simply finish). Silences that overlap other threads' silences
    // are a phase change (everyone waiting on one step), not a stall: dropped.
    if (in.thread.size() == n) {
        struct T {
            std::vector<std::tuple<uint64_t, size_t, size_t>> at;  // (gap, prev idx, idx)
            uint64_t firstKey = 0, lastKey = 0;
            size_t lastIdx = 0;
        };
        std::vector<T> th;
        uint64_t beginKey = 0, endKey = 0;
        size_t endIdx = 0;
        size_t distinct = 0;
        for (size_t i = 0; i < n; ++i) {
            uint64_t k = in.tsKey[i];
            if (!PlausibleTsKey(k)) continue;
            uint32_t t = in.thread[i];
            if (t >= th.size()) th.resize(t + 1);
            T& s = th[t];
            if (!s.lastKey) {
                ++distinct;
                s.firstKey = k;
            } else if (k >= s.lastKey) {
                s.at.emplace_back(k - s.lastKey, s.lastIdx, i);
            }
            s.lastKey = k;
            s.lastIdx = i;
            if (!beginKey) beginKey = k;
            if (k >= endKey) { endKey = k; endIdx = i; }
        }
        const uint64_t span = endKey > beginKey ? endKey - beginKey : 0;
        struct Cand { AnomalyFinding f; uint64_t from, to; };
        std::vector<Cand> cand;
        for (size_t t = 0; distinct > 1 && span && t < th.size(); ++t) {
            T& s = th[t];
            if (s.at.size() < kThreadMinGaps) continue;
            std::vector<uint64_t> sorted;
            sorted.reserve(s.at.size());
            for (const auto& g : s.at) sorted.push_back(std::get<0>(g));
            std::sort(sorted.begin(), sorted.end());
            uint64_t p50 = std::max<uint64_t>(1, Percentile(sorted, 0.5));
            uint64_t thr = std::max(kGapFloorMs, (uint64_t)(kGapP99Factor * (double)Percentile(sorted, 0.99)));
            // Stand-out baseline: only the thread's *own* pauses — those during
            // which the others kept logging. A pause everyone shared (a phase
            // change) says nothing about this thread's rhythm.
            uint64_t longest = 0, second = 0;
            size_t longestAt = (size_t)-1;
            for (size_t g = 0; g < s.at.size(); ++g) {
                const auto& [d, pi, i] = s.at[g];
                if (i - pi - 1 < kThreadMinOthers) continue;
                if (d > longest) { second = longest; longest = d; longestAt = g; }
                else if (d > second) second = d;
            }
            auto add = [&](uint64_t d, size_t anchor, uint32_t others, bool toEnd, uint64_t from) {
                AnomalyFinding f;
                f.kind = AnomalyFinding::Kind::ThreadGap;
                f.line = in.line[anchor];
                f.thread = (uint32_t)t;
                f.gapMs = d;
                f.typicalMs = p50;
                f.others = others;
                f.toEnd = toEnd;
                f.atKey = in.tsKey[anchor];
                f.score = std::log10(1.0 + (double)d / (double)p50);
                cand.push_back({f, from, from + d});
            };
            // Internal silence: only the thread's longest own pause can stand out.
            if (longestAt != (size_t)-1) {
                const auto& [d, pi, i] = s.at[longestAt];
                if (d > thr && (double)d >= kThreadStandOut * (double)second)
                    add(d, i, (uint32_t)(i - pi - 1), false, in.tsKey[pi]);  // input is chronological
            }
            // Trailing silence: the thread stopped for good.
            if (endKey > s.lastKey) {
                uint64_t d = endKey - s.lastKey;
                uint32_t others = (uint32_t)(endIdx - s.lastIdx);
                double activePct = 100.0 * (double)(s.lastKey - s.firstKey) / (double)span;
                if (d > thr && (double)d >= kThreadStandOut * (double)longest &&
                    others >= kThreadMinOthers && activePct >= kThreadMinSpanPct)
                    add(d, s.lastIdx, others, true, s.lastKey);
            }
        }
        // Phase-change filter: drop silences that overlap ≥ half of another
        // thread's candidate silence.
        std::vector<bool> drop(cand.size(), false);
        for (size_t a = 0; a < cand.size(); ++a)
            for (size_t b = 0; b < cand.size(); ++b) {
                if (a == b || cand[a].f.thread == cand[b].f.thread) continue;
                uint64_t lo = std::max(cand[a].from, cand[b].from);
                uint64_t hi = std::min(cand[a].to, cand[b].to);
                if (hi > lo && 2 * (hi - lo) >= std::min(cand[a].to - cand[a].from, cand[b].to - cand[b].from)) {
                    drop[a] = true;
                    break;
                }
            }
        std::vector<AnomalyFinding> keep;
        for (size_t a = 0; a < cand.size(); ++a)
            if (!drop[a]) keep.push_back(cand[a].f);
        std::stable_sort(keep.begin(), keep.end(),
                         [](const auto& a, const auto& b) { return a.score > b.score; });
        if (keep.size() > kThreadGapCap) keep.resize(kThreadGapCap);
        out.insert(out.end(), keep.begin(), keep.end());
    }

    // ---- Rare error templates ----------------------------------------------
    // Error lines per template; templates with ≤ kRareErrorMax error lines are
    // flagged, chronologically by their first error. They supersede a plain
    // Rare finding for the same template (one row per template).
    if (in.severity.size() == n) {
        std::vector<uint32_t> errCount(nc, 0), errFirst(nc, 0);
        std::vector<int32_t> order;
        for (size_t i = 0; i < n; ++i) {
            int32_t c = in.cluster[i];
            if (c < 0 || (size_t)c >= nc || in.severity[i] < 2) continue;
            if (errCount[(size_t)c]++ == 0) {
                errFirst[(size_t)c] = (uint32_t)i;
                order.push_back(c);
            }
        }
        std::set<int32_t> flagged;
        for (int32_t c : order) {
            if (flagged.size() >= kRareErrorCap) break;
            if (errCount[(size_t)c] > kRareErrorMax) continue;
            if (tplText && BlankTemplate(tplText(c))) continue;
            uint32_t i = errFirst[(size_t)c];
            AnomalyFinding f;
            f.kind = AnomalyFinding::Kind::RareError;
            f.cluster = c;
            f.line = in.line[i];
            f.count = errCount[(size_t)c];
            f.atKey = PlausibleTsKey(in.tsKey[i]) ? in.tsKey[i] : 0;
            f.score = kRareErrorScore + (f.count == 1 ? 0.5 : 0.0);  // ties keep time order
            out.push_back(f);
            flagged.insert(c);
        }
        std::erase_if(out, [&](const AnomalyFinding& f) {
            return f.kind == AnomalyFinding::Kind::Rare && flagged.count(f.cluster);
        });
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
