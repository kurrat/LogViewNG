#include "report/Report.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>
#include <unordered_map>

#include "analysis/Analytics.h"
#include "io/LogFiles.h"
#include "io/Zip.h"
#include "model/TimeKey.h"
#include "parse/Detect.h"
#include "search/FileScan.h"
#include "search/Search.h"

namespace lv::report {

namespace fs = std::filesystem;

// ---- small helpers -----------------------------------------------------------

namespace {

std::wstring Widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string Narrow(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

// "2026.10.07-11:57:51.173" from a packed key; empty for implausible keys.
std::string FormatKey(uint64_t k) {
    if (!k || !PlausibleTsKey(k)) return {};
    TsParts p = UnpackTsKey(k);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04u.%02u.%02u-%02u:%02u:%02u.%03u", (unsigned)p.Y,
                  (unsigned)p.M, (unsigned)p.D, (unsigned)p.h, (unsigned)p.m, (unsigned)p.s,
                  (unsigned)p.ms);
    return buf;
}

// Wall-clock ms between two keys (the key is only linear within a month, so
// go through the fields: days are counted from Y/M/D via a civil-day number).
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468;
}
int64_t KeyToMs(uint64_t k) {
    TsParts p = UnpackTsKey(k);
    int64_t days = DaysFromCivil((int64_t)p.Y, (unsigned)p.M, (unsigned)p.D);
    return ((days * 24 + (int64_t)p.h) * 60 + (int64_t)p.m) * 60000 + (int64_t)p.s * 1000 +
           (int64_t)p.ms;
}
int64_t SpanMs(uint64_t a, uint64_t b) { return KeyToMs(b) - KeyToMs(a); }

const char* SevName(uint8_t s) { return s == 2 ? "error" : s == 1 ? "warning" : ""; }

std::string Lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string Trunc(std::string s, size_t cap) {
    if (cap && s.size() > cap) {
        size_t cut = cap;
        while (cut > 0 && ((unsigned char)s[cut] & 0xC0) == 0x80) --cut;  // UTF-8 boundary
        s.resize(cut);
        s += "…";
    }
    return s;
}

std::string ThreadLabel(const LogModel& m, uint32_t id) {
    const auto& t = m.threads()[id];
    return t.key;
}

double Pct(uint64_t part, uint64_t whole) {
    return whole ? (double)((int64_t)(1000.0 * (double)part / (double)whole + 0.5)) / 10.0 : 0.0;
}

// True if the line's text (markup stripped) is only whitespace — e.g. a bare
// "<nok>" marker line, which counts as an error but makes a useless sample.
bool BlankLine(const LoadedLog& L, uint32_t idx) {
    std::string t = PlainText(L.tok, L.model.msg(L.model.line(idx)), 64);
    return t.find_first_not_of(" 	") == std::string::npos;
}

std::string TplText(const LoadedLog& L, int32_t cluster) {
    std::string t = PlainText(L.tok, L.drain.templateText(cluster));
    return t.empty() ? "(empty line)" : Trunc(t, 300);
}

}  // namespace

// ---- loading -----------------------------------------------------------------

void LoadedLog::EnsureMined() { lv::EnsureTemplates(model, drain, lineTpl); }

void LoadedLog::EnsureOps() {
    if (opsDone) return;
    EnsureMined();
    ops = DetectOperations(model, BuildAnomalyInput(model, lineTpl, drain.clusters().size()),
                           [this](int32_t c) -> const std::vector<std::string>* {
                               return (c >= 0 && (size_t)c < drain.clusters().size())
                                          ? &drain.clusters()[(size_t)c].tokens
                                          : nullptr;
                           });
    opsDone = true;
}

void LoadedLog::EnsureAnomalies() {
    if (anomaliesDone) return;
    EnsureMined();
    anomalies = DetectAnomalies(BuildAnomalyInput(model, lineTpl, drain.clusters().size()),
                                [this](int32_t id) { return drain.templateText(id); });
    EnsureOps();
    uint64_t lastKey = 0;
    for (uint32_t idx : model.visible())
        if (PlausibleTsKey(model.line(idx).tsKey)) lastKey = std::max(lastKey, model.line(idx).tsKey);
    MergeFindings(anomalies, SlowSpanFindings(ops, lastKey));
    anomaliesDone = true;
}

std::vector<std::string> ResolveInput(const std::string& input, const std::string& family,
                                      std::string& err) {
    fs::path p(Widen(input));
    std::error_code ec;
    if (!fs::is_directory(p, ec)) {
        if (!fs::exists(p, ec)) {
            err = "not found: " + input;
            return {};
        }
        return {input};
    }
    const std::wstring fam = Widen(Lower(family.empty() ? "pegasus" : family));
    fs::path bestFam, bestAny;
    fs::file_time_type tFam{}, tAny{};
    for (const auto& e : fs::directory_iterator(p, ec)) {
        std::error_code ec2;
        if (!e.is_regular_file(ec2)) continue;
        fs::path f = e.path();
        std::wstring ext = f.extension().wstring();
        for (wchar_t& c : ext) c = (wchar_t)towlower(c);
        if (!IsLogExtension(ext) && ext != L".zlf" && ext != L".zip") continue;
        auto t = e.last_write_time(ec2);
        if (ec2) continue;
        if (bestAny.empty() || t > tAny) { bestAny = f; tAny = t; }
        if (FamilyKey(f.filename().wstring()) == fam && (bestFam.empty() || t > tFam)) {
            bestFam = f;
            tFam = t;
        }
    }
    fs::path pick = bestFam.empty() ? bestAny : bestFam;
    if (pick.empty()) {
        err = "no log files in folder: " + input;
        return {};
    }
    return {Narrow(pick.wstring())};
}

std::unique_ptr<LoadedLog> Load(const std::vector<std::string>& paths, std::string& err) {
    auto L = std::make_unique<LoadedLog>();
    for (const std::string& path : paths) {
        std::ifstream in(fs::path(Widen(path)), std::ios::binary);
        if (!in) {
            err = "cannot open " + path;
            return nullptr;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        std::string data = std::move(ss).str();
        if (IsZip(data)) {
            std::string un, zerr;
            if (!UnzipFirstEntry(data, un, &zerr)) {
                err = "cannot unzip " + path + (zerr.empty() ? "" : ": " + zerr);
                return nullptr;
            }
            data = std::move(un);
        }
        uint32_t sid = L->model.internSource(path);
        L->model.setCurrentSource(sid);
        auto parser = MakeParser(data);
        parser->reset();
        if (int y, m, d; FileLocalDate(Widen(path), y, m, d)) parser->setFileDate(y, m, d);
        parser->feed(data, L->model, /*final=*/true);
        if (L->format.empty()) L->format = parser->name();
        L->bytes += data.size();
        L->paths.push_back(path);
    }
    L->model.setMerged(paths.size() > 1);
    L->model.applyFilter();
    return L;
}

std::unique_ptr<LoadedLog> Subset(const LoadedLog& src, const Scope& scope, std::string& err) {
    const LogModel& m = src.model;
    // Reference date for time-only bounds: the first plausible key.
    uint64_t ref = 0;
    for (size_t i = 0; i < m.lineCount() && !ref; ++i)
        if (PlausibleTsKey(m.line(i).tsKey)) ref = m.line(i).tsKey;
    uint64_t from = 0, to = UINT64_MAX;
    if (!scope.from.empty()) {
        from = ParseUserTime(Widen(scope.from), ref);
        if (!from) { err = "bad --from time: " + scope.from; return nullptr; }
    }
    if (!scope.to.empty()) {
        to = ParseUserTime(Widen(scope.to), ref);
        if (!to) { err = "bad --to time: " + scope.to; return nullptr; }
        if (scope.to.find('.') == std::string::npos) to += 999;  // whole second inclusive
    }
    std::vector<char> threadOn(m.threads().size(), scope.threads.empty() ? 1 : 0);
    for (const std::string& want : scope.threads) {
        std::string w = Lower(want);
        for (size_t t = 0; t < m.threads().size(); ++t)
            if (Lower(m.threads()[t].key) == w || Lower(m.threads()[t].name) == w) threadOn[t] = 1;
    }
    Searcher filt;
    if (!scope.filter.empty()) {
        filt.setQuery(scope.filter, SearchMode::Regex, false);
        if (!filt.ok()) { err = "bad filter regex: " + filt.error(); return nullptr; }
    }

    auto L = std::make_unique<LoadedLog>();
    L->model.styles = m.styles;
    L->paths = src.paths;
    L->format = src.format;
    L->bytes = src.bytes;
    for (const auto& s : m.sources()) L->model.internSource(s.path);
    int64_t curSrc = -1;
    std::vector<std::string> names;
    for (size_t i = 0; i < m.lineCount(); ++i) {
        const LogLine& l = m.line(i);
        if (!threadOn[l.threadId]) continue;
        if (!scope.from.empty() || !scope.to.empty()) {
            if (!PlausibleTsKey(l.tsKey) || l.tsKey < from || l.tsKey > to) continue;
        }
        if (!scope.filter.empty() && !filt.matches(m.msg(l))) continue;
        if ((int64_t)l.srcFileId != curSrc) {
            L->model.setCurrentSource(l.srcFileId);
            curSrc = l.srcFileId;
        }
        const auto& th = m.threads()[l.threadId];
        uint32_t tid = L->model.internThread(th.key);
        if (!th.name.empty() && th.name != th.key) L->model.setThreadName(tid, th.name);
        names.clear();
        auto [ids, cnt] = m.lineStyles(l);
        for (uint16_t k = 0; k < cnt; ++k) names.push_back(m.styleList()[ids[k]].name);
        L->model.addLine(tid, l.srcLineNo, m.ts(l), m.msg(l), l.hasCrc, l.crcOk, names);
    }
    L->model.setMerged(m.merged());
    L->model.applyFilter();
    return L;
}

// ---- line / queries ------------------------------------------------------------

json LineJson(const LoadedLog& L, uint32_t idx, size_t cap) {
    const LogModel& m = L.model;
    const LogLine& l = m.line(idx);
    json j = json::object();
    j["line"] = l.srcLineNo;
    if (m.sources().size() > 1) j["src"] = l.srcFileId;
    j["ts"] = std::string(m.ts(l));
    j["thread"] = ThreadLabel(m, l.threadId);
    uint8_t sv = LineSeverity(m, l);
    if (sv) j["sev"] = SevName(sv);
    j["text"] = Trunc(PlainText(L.tok, m.msg(l), cap ? cap + 64 : 0), cap);
    return j;
}

json Overview(LoadedLog& L) {
    const LogModel& m = L.model;
    json o = json::object();
    o["format"] = L.format;
    json files = json::array();
    for (size_t i = 0; i < m.sources().size(); ++i) {
        json f = json::object();
        if (m.sources().size() > 1) f["src"] = i;
        f["path"] = m.sources()[i].path;
        f["lines"] = m.sources()[i].count;
        files.push_back(std::move(f));
    }
    o["files"] = std::move(files);
    o["bytes"] = L.bytes;
    o["lines"] = m.lineCount();
    uint64_t lo = 0, hi = 0;
    size_t crcBad = 0, warn = 0, err = 0;
    std::vector<uint32_t> tWarn(m.threads().size(), 0), tErr(m.threads().size(), 0);
    for (size_t i = 0; i < m.lineCount(); ++i) {
        const LogLine& l = m.line(i);
        if (PlausibleTsKey(l.tsKey)) {
            if (!lo || l.tsKey < lo) lo = l.tsKey;
            if (l.tsKey > hi) hi = l.tsKey;
        }
        if (l.hasCrc && !l.crcOk) ++crcBad;
        uint8_t sv = LineSeverity(m, l);
        if (sv == 2) { ++err; tErr[l.threadId]++; }
        else if (sv == 1) { ++warn; tWarn[l.threadId]++; }
    }
    o["first"] = FormatKey(lo);
    o["last"] = FormatKey(hi);
    if (lo && hi) {
        o["spanMs"] = SpanMs(lo, hi);
        o["span"] = FormatMs((uint64_t)std::max<int64_t>(0, SpanMs(lo, hi)));
    }
    o["warnings"] = warn;
    o["errors"] = err;
    if (crcBad) o["crcBad"] = crcBad;
    o["threadCount"] = m.threads().size();
    std::vector<uint32_t> order(m.threads().size());
    for (uint32_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return m.threads()[a].count > m.threads()[b].count;
    });
    json th = json::array();
    for (size_t k = 0; k < order.size() && k < 25; ++k) {
        uint32_t t = order[k];
        json r = json::object();
        r["thread"] = m.threads()[t].key;
        if (!m.threads()[t].name.empty() && m.threads()[t].name != m.threads()[t].key)
            r["name"] = m.threads()[t].name;
        r["lines"] = m.threads()[t].count;
        if (tWarn[t]) r["warnings"] = tWarn[t];
        if (tErr[t]) r["errors"] = tErr[t];
        th.push_back(std::move(r));
    }
    o["threads"] = std::move(th);
    if (order.size() > 25) o["threadsOmitted"] = order.size() - 25;
    return o;
}

json Activity(LoadedLog& L, size_t maxBuckets) {
    ActivityData a = ComputeActivity(L.model, maxBuckets);
    json o = json::object();
    if (!a.firstKey) {
        o["note"] = "no plausible timestamps";
        return o;
    }
    o["bucket"] = FormatMs(a.bucketMs);
    o["bucketMs"] = a.bucketMs;
    std::vector<uint32_t> tot(a.buckets, 0);
    for (const auto& s : a.counts)
        for (size_t b = 0; b < a.buckets; ++b) tot[b] += s[b];
    json rows = json::array();
    size_t idle = 0;
    for (size_t b = 0; b < a.buckets; ++b) {
        if (!tot[b]) ++idle;
        json r = json::array();
        r.push_back(FormatTimeOfDay(a.firstKey + b * a.bucketMs));
        r.push_back(tot[b]);
        r.push_back(a.warn[b]);
        r.push_back(a.err[b]);
        rows.push_back(std::move(r));
    }
    o["columns"] = json::array();
    for (const char* c : {"start", "lines", "warnings", "errors"}) o["columns"].push_back(c);
    o["buckets"] = std::move(rows);
    if (idle) o["idleBuckets"] = idle;
    // Bursts: buckets far above the typical (median non-empty) bucket.
    std::vector<uint32_t> nz;
    for (uint32_t v : tot)
        if (v) nz.push_back(v);
    if (nz.size() >= 4) {
        std::nth_element(nz.begin(), nz.begin() + (long)(nz.size() / 2), nz.end());
        uint32_t med = nz[nz.size() / 2];
        std::vector<size_t> burst;
        for (size_t b = 0; b < a.buckets; ++b)
            if (tot[b] >= 4 * (uint64_t)med && tot[b] >= 100) burst.push_back(b);
        std::stable_sort(burst.begin(), burst.end(), [&](size_t x, size_t y) { return tot[x] > tot[y]; });
        json bj = json::array();
        for (size_t k = 0; k < burst.size() && k < 5; ++k) {
            json r = json::object();
            r["start"] = FormatTimeOfDay(a.firstKey + burst[k] * a.bucketMs);
            r["lines"] = tot[burst[k]];
            r["xTypical"] = (double)(int64_t)(10.0 * tot[burst[k]] / std::max<uint32_t>(med, 1)) / 10.0;
            bj.push_back(std::move(r));
        }
        o["typicalPerBucket"] = med;
        if (!bj.empty()) o["bursts"] = std::move(bj);
    }
    // Multi-day runs: lines per (day, hour) — the GUI's heatmap view — so daily
    // rhythms and idle nights show without paging through buckets.
    HeatmapData h = ComputeHeatmap(L.model);
    if (h.rows >= 2) {
        static const char* kWd[7] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
        json hm = json::object();
        hm["rowsAre"] = h.byWeekday ? "weekdays (all weeks summed)" : "days";
        json rows = json::array();
        for (size_t r = 0; r < h.rows; ++r) {
            json row = json::array();
            std::string label = kWd[h.rowWeekday[r] % 7];
            if (!h.byWeekday) {
                TsParts p = UnpackTsKey(h.rowKey[r]);
                char b[16];
                std::snprintf(b, sizeof(b), " %04llu-%02llu-%02llu", (unsigned long long)p.Y,
                              (unsigned long long)p.M, (unsigned long long)p.D);
                label += b;
            }
            row.push_back(label);
            json hours = json::array();
            uint32_t errs = 0;
            for (size_t k = 0; k < 24; ++k) {
                hours.push_back(h.count[r * 24 + k]);
                errs += h.err[r * 24 + k];
            }
            row.push_back(std::move(hours));
            row.push_back(errs);
            rows.push_back(std::move(row));
        }
        hm["columns"] = json::array();
        for (const char* c : {"day", "linesPerHour00to23", "errors"}) hm["columns"].push_back(c);
        hm["rows"] = std::move(rows);
        o["byDayHour"] = std::move(hm);
    }
    return o;
}

json Severity(LoadedLog& L, size_t maxPerThread) {
    const LogModel& m = L.model;
    struct Acc { uint32_t warn = 0, err = 0; std::vector<uint32_t> firstErr; int64_t lastErr = -1; int64_t firstWarn = -1; };
    std::vector<Acc> acc(m.threads().size());
    json firstErrors = json::array();
    for (uint32_t idx : m.visible()) {
        const LogLine& l = m.line(idx);
        uint8_t sv = LineSeverity(m, l);
        if (!sv) continue;
        Acc& a = acc[l.threadId];
        const bool sample = !BlankLine(L, idx);  // still counted, just not shown
        if (sv == 2) {
            ++a.err;
            if (!sample) continue;
            if (a.firstErr.size() < maxPerThread) a.firstErr.push_back(idx);
            a.lastErr = idx;
            if (firstErrors.size() < 15) firstErrors.push_back(LineJson(L, idx, 240));
        } else {
            ++a.warn;
            if (a.firstWarn < 0 && sample) a.firstWarn = idx;
        }
    }
    std::vector<uint32_t> order;
    for (uint32_t t = 0; t < acc.size(); ++t)
        if (acc[t].warn || acc[t].err) order.push_back(t);
    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        return acc[a].err != acc[b].err ? acc[a].err > acc[b].err : acc[a].warn > acc[b].warn;
    });
    json o = json::object();
    json th = json::array();
    for (size_t k = 0; k < order.size() && k < 20; ++k) {
        const Acc& a = acc[order[k]];
        json r = json::object();
        r["thread"] = m.threads()[order[k]].key;
        r["errors"] = a.err;
        r["warnings"] = a.warn;
        if (!a.firstErr.empty()) {
            json fe = json::array();
            for (uint32_t i : a.firstErr) fe.push_back(LineJson(L, i, 200));
            r["firstErrors"] = std::move(fe);
            if (a.lastErr >= 0 && (uint32_t)a.lastErr != a.firstErr.back())
                r["lastError"] = LineJson(L, (uint32_t)a.lastErr, 200);
        } else if (a.firstWarn >= 0) {
            r["firstWarning"] = LineJson(L, (uint32_t)a.firstWarn, 200);
        }
        th.push_back(std::move(r));
    }
    o["threads"] = std::move(th);
    if (order.size() > 20) o["threadsOmitted"] = order.size() - 20;
    o["firstErrors"] = std::move(firstErrors);
    return o;
}

json Tags(LoadedLog& L) {
    TagCounts tc = CountTags(L.model);
    json o = json::object();
    o["total"] = tc.total;
    json t = json::array();
    for (const auto& tag : tc.tags) {
        json r = json::array();
        r.push_back(L.model.styleList()[tag.styleId].name);
        r.push_back(tag.count);
        r.push_back(Pct(tag.count, tc.total));
        t.push_back(std::move(r));
    }
    if (tc.untagged) {
        json r = json::array();
        r.push_back("(no tag)");
        r.push_back(tc.untagged);
        r.push_back(Pct(tc.untagged, tc.total));
        t.push_back(std::move(r));
    }
    o["columns"] = json::array();
    for (const char* c : {"tag", "lines", "pct"}) o["columns"].push_back(c);
    o["tags"] = std::move(t);
    return o;
}

json Top(LoadedLog& L, size_t n, int minSeverity) {
    L.EnsureMined();
    const LogModel& m = L.model;
    uint64_t total = 0;
    std::vector<TemplateCount> ranked;
    if (minSeverity <= 0) {
        ranked = RankTemplates(m, L.lineTpl, L.drain.clusters().size(), n, &total);
    } else {  // same ranking restricted to warning/error lines
        std::vector<uint32_t> counts(L.drain.clusters().size(), 0);
        for (size_t i = 0; i < m.lineCount(); ++i) {
            if (LineSeverity(m, m.line(i)) < minSeverity) continue;
            ++total;
            counts[(size_t)L.lineTpl[i]]++;
        }
        for (size_t c = 0; c < counts.size(); ++c)
            if (counts[c]) ranked.push_back({(int32_t)c, counts[c]});
        std::stable_sort(ranked.begin(), ranked.end(),
                         [](const TemplateCount& a, const TemplateCount& b) { return a.count > b.count; });
        if (ranked.size() > n) ranked.resize(n);
    }
    // First line of each ranked template, chronological.
    std::unordered_map<int32_t, int64_t> first;
    for (const auto& t : ranked) first[t.cluster] = -1;
    size_t open = first.size();
    for (uint32_t idx : m.visible()) {
        if (!open) break;
        auto it = first.find(L.lineTpl[idx]);
        if (it == first.end() || it->second >= 0) continue;
        if (minSeverity > 0 && LineSeverity(m, m.line(idx)) < minSeverity) continue;
        it->second = idx;
        --open;
    }
    json o = json::object();
    o["total"] = total;
    o["templates"] = (uint64_t)L.drain.clusters().size();
    json rows = json::array();
    for (const auto& t : ranked) {
        json r = json::object();
        r["id"] = t.cluster;
        r["count"] = t.count;
        r["pct"] = Pct(t.count, total);
        r["template"] = TplText(L, t.cluster);
        if (first[t.cluster] >= 0) {
            const LogLine& l = m.line((size_t)first[t.cluster]);
            r["firstLine"] = l.srcLineNo;
            r["firstTs"] = std::string(m.ts(l));
            // A concrete instance: templates that are mostly <*> say little alone.
            r["example"] = Trunc(PlainText(L.tok, m.msg(l), 200), 160);
        }
        rows.push_back(std::move(r));
    }
    o["top"] = std::move(rows);
    return o;
}

json RareErrors(LoadedLog& L, size_t n, uint8_t minSeverity, uint32_t maxCount) {
    L.EnsureMined();
    auto rare = RareSeverityTemplates(L.model, L.lineTpl, L.drain.clusters().size(), minSeverity,
                                      maxCount);
    json o = json::object();
    o["found"] = rare.size();
    json rows = json::array();
    for (const auto& r : rare) {
        if (rows.size() >= n) break;
        if (BlankLine(L, r.firstLine)) continue;
        json j = json::object();
        j["id"] = r.cluster;
        j["count"] = r.count;
        j["at"] = LineJson(L, r.firstLine, 300);
        rows.push_back(std::move(j));
    }
    o["templates"] = std::move(rows);
    return o;
}

json Anomalies(LoadedLog& L, size_t n) {
    L.EnsureAnomalies();
    json o = json::object();
    o["analyzed"] = L.model.visible().size();
    o["found"] = L.anomalies.size();
    json rows = json::array();
    static const char* kKind[] = {"rare", "gap", "late", "run", "error", "thread-stall", "slow-span"};
    for (size_t k = 0; k < L.anomalies.size() && k < n; ++k) {
        const AnomalyFinding& f = L.anomalies[k];
        json r = json::object();
        r["kind"] = kKind[(int)f.kind];
        r["what"] = AnomalyHeadline(L.model, f, [&](int32_t c) { return TplText(L, c); });
        r["why"] = AnomalyReason(f);
        if (f.cluster >= 0) r["id"] = f.cluster;
        r["at"] = LineJson(L, f.line, 200);
        rows.push_back(std::move(r));
    }
    o["findings"] = std::move(rows);
    return o;
}

// ---- Pegasus unit tests ------------------------------------------------------------

namespace {

bool IsFrame(std::string_view t) {
    // Pegasus stack frames: "CLASS::METHOD#path\file.pts:123", "ThreadedLambdaCall#",
    // "Object operator#" — a '#' that ends the line or is followed by a path that
    // ends in ":<line>".
    while (!t.empty() && (t.back() == ' ' || t.back() == '	')) t.remove_suffix(1);
    size_t h = t.rfind('#');
    if (h == std::string_view::npos || h == 0) return false;
    if (h + 1 == t.size()) return h <= 60;
    size_t c = t.rfind(':');
    if (c == std::string_view::npos || c < h || c + 1 == t.size()) return false;
    for (size_t i = c + 1; i < t.size(); ++i)
        if (t[i] < '0' || t[i] > '9') return false;
    for (size_t i = 0; i < h; ++i)
        if (t[i] == '<') return false;
    return t.find(' ') == std::string_view::npos || t.find(' ') > h;
}

}  // namespace

json Tests(LoadedLog& L, size_t maxFailures) {
    const LogModel& m = L.model;
    static const std::regex kTest(
        R"(testing <clear>(\S+) \((\d+)\) ?(.*?) <(ok|nok)>(passed|failed)(?: *<clear>(.*))?$)");
    static const std::regex kDone(R"((\d+) tests done, (\d+) passed, (\d+) failed)");
    const auto& vis = m.visible();
    json o = json::object();
    size_t passed = 0, failed = 0;
    int64_t doneIdx = -1;
    std::smatch sm;
    std::string msg;
    struct ClassAcc { uint32_t passed = 0, failed = 0; };
    std::vector<std::pair<std::string, ClassAcc>> classes;
    auto classAcc = [&](const std::string& c) -> ClassAcc& {
        for (auto& kv : classes)
            if (kv.first == c) return kv.second;
        classes.emplace_back(c, ClassAcc{});
        return classes.back().second;
    };
    struct CgAcc { uint32_t passed = 0, failed = 0; };
    std::vector<std::pair<std::string, CgAcc>> codeguard;
    std::vector<int64_t> lastResult(m.threads().size(), -1);  // per thread: previous result row
    struct Slow { int64_t ms; uint32_t idx; std::string name; };
    std::vector<Slow> slow;
    json failures = json::array();
    std::string doneText;

    for (size_t row = 0; row < vis.size(); ++row) {
        uint32_t idx = vis[row];
        const LogLine& l = m.line(idx);
        std::string_view raw = m.msg(l);
        if (raw.find("tests done,") != std::string_view::npos) {
            msg.assign(raw);
            if (std::regex_search(msg, sm, kDone)) { doneIdx = idx; doneText = sm[0].str(); }
            continue;
        }
        if (raw.find("testing <clear>") == std::string_view::npos) continue;
        msg.assign(raw);
        if (!std::regex_search(msg, sm, kTest)) continue;
        const std::string cls = sm[1].str(), num = sm[2].str(), name = sm[3].str();
        const bool ok = sm[4].str() == "ok";
        ok ? ++passed : ++failed;
        ClassAcc& ca = classAcc(cls);
        ok ? ++ca.passed : ++ca.failed;
        if (Lower(cls) == "codeguard") {
            std::string kind = name;
            if (kind.rfind("CodeGuard: ", 0) == 0) kind = kind.substr(11);
            CgAcc* g = nullptr;
            for (auto& kv : codeguard)
                if (kv.first == kind) g = &kv.second;
            if (!g) { codeguard.emplace_back(kind, CgAcc{}); g = &codeguard.back().second; }
            ok ? ++g->passed : ++g->failed;
        }
        // Approximate duration: since this thread's previous test result.
        int64_t prev = lastResult[l.threadId];
        if (prev >= 0) {
            const LogLine& pl = m.line(vis[(size_t)prev]);
            if (PlausibleTsKey(pl.tsKey) && PlausibleTsKey(l.tsKey)) {
                int64_t ms = SpanMs(pl.tsKey, l.tsKey);
                if (ms > 0) slow.push_back({ms, idx, cls + " (" + num + ") " + name});
            }
        }
        if (!ok && failures.size() < maxFailures) {
            json f = json::object();
            f["class"] = cls;
            f["n"] = std::stoll(num);
            f["test"] = name;
            if (sm[6].matched) f["detail"] = Trunc(PlainText(L.tok, sm[6].str(), 0), 400);
            f["at"] = LineJson(L, idx, 400);
            // Stack: the frame lines that follow on the same thread.
            json stack = json::array();
            for (size_t r = row + 1, seen = 0; r < vis.size() && seen < 400 && stack.size() < 15; ++r, ++seen) {
                const LogLine& nl = m.line(vis[r]);
                if (nl.threadId != l.threadId) continue;
                std::string t = PlainText(L.tok, m.msg(nl), 0);
                if (!IsFrame(t)) break;
                stack.push_back(Trunc(t, 200));
            }
            if (!stack.empty()) f["stack"] = std::move(stack);
            // Context: same-thread lines since this thread's previous test result
            // (what the test logged before it failed), last 8.
            std::vector<uint32_t> ctx;
            for (int64_t r = (int64_t)row - 1, seen = 0; r > prev && seen < 5000; --r, ++seen) {
                const LogLine& pl = m.line(vis[(size_t)r]);
                if (pl.threadId != l.threadId) continue;
                std::string t = PlainText(L.tok, m.msg(pl), 0);
                if (t.find_first_not_of(" 	") == std::string::npos || IsFrame(t)) continue;
                ctx.push_back(vis[(size_t)r]);
                if (ctx.size() >= 8) break;
            }
            if (!ctx.empty()) {
                json c = json::array();
                for (auto it = ctx.rbegin(); it != ctx.rend(); ++it) c.push_back(LineJson(L, *it, 200));
                f["before"] = std::move(c);
            }
            failures.push_back(std::move(f));
        }
        lastResult[l.threadId] = (int64_t)row;
    }
    if (!passed && !failed && doneIdx < 0) return json();  // not a unit-test log
    o["passed"] = passed;
    o["failed"] = failed;
    if (doneIdx >= 0) {
        o["summary"] = doneText;
        o["summaryAt"] = LineJson(L, (uint32_t)doneIdx, 200);
    } else {
        o["summary"] = "no 'tests done' line (run incomplete or log rotated)";
    }
    o["failures"] = std::move(failures);
    std::stable_sort(classes.begin(), classes.end(), [](const auto& a, const auto& b) {
        return a.second.failed > b.second.failed;
    });
    json fc = json::array();
    for (const auto& kv : classes) {
        if (!kv.second.failed) break;
        json r = json::object();
        r["class"] = kv.first;
        r["failed"] = kv.second.failed;
        r["passed"] = kv.second.passed;
        fc.push_back(std::move(r));
    }
    if (!fc.empty()) o["failingClasses"] = std::move(fc);
    o["classes"] = classes.size();
    if (!codeguard.empty()) {
        json cg = json::array();
        for (const auto& kv : codeguard) {
            json r = json::object();
            r["check"] = kv.first;
            r["passed"] = kv.second.passed;
            r["failed"] = kv.second.failed;
            cg.push_back(std::move(r));
        }
        o["codeguard"] = std::move(cg);
    }
    std::stable_sort(slow.begin(), slow.end(), [](const Slow& a, const Slow& b) { return a.ms > b.ms; });
    json sj = json::array();
    for (size_t k = 0; k < slow.size() && k < 10; ++k) {
        json r = json::object();
        r["test"] = Trunc(slow[k].name, 160);
        r["ms"] = slow[k].ms;
        r["line"] = m.line(slow[k].idx).srcLineNo;
        sj.push_back(std::move(r));
    }
    if (!sj.empty()) o["slowest"] = std::move(sj);  // time since the thread's previous result
    return o;
}

json Operations(LoadedLog& L, size_t perType) {
    L.EnsureOps();
    if (L.ops.types.empty()) return json();
    json o = json::object();
    o["analyzed"] = L.ops.analyzed;
    json types = json::array();
    for (const OpType& t : L.ops.types) {
        json r = json::object();
        r["type"] = t.source == OpType::Source::UnitTest ? "unit-test" : "auto";
        r["label"] = Trunc(PlainText(L.tok, t.label, 0), 200);
        r["count"] = t.spans.size();
        if (t.medianMs >= 0) {
            r["medianMs"] = t.medianMs;
            r["p95Ms"] = t.p95Ms;
            r["maxMs"] = t.maxMs;
        }
        if (t.failed) r["failed"] = t.failed;
        if (t.unfinished) r["unfinished"] = t.unfinished;
        if (t.withErrors) r["withErrorsInside"] = t.withErrors;
        if (t.crossThread) r["crossThread"] = true;
        auto spanJson = [&](const OpSpan& s) {
            json j = json::object();
            if (!s.name.empty()) j["name"] = Trunc(s.name, 160);
            if (s.ms >= 0) j["ms"] = s.ms;
            if (s.failed) j["failed"] = true;
            if (s.unfinished) j["unfinished"] = true;
            if (s.errorsInside) j["errorsInside"] = s.errorsInside;
            j["start"] = LineJson(L, s.startLine, 200);
            if (!s.unfinished && s.endLine != s.startLine) j["end"] = LineJson(L, s.endLine, 200);
            return j;
        };
        // Failed / unfinished first (chronological), then the slowest.
        json bad = json::array();
        for (const OpSpan& s : t.spans)
            if ((s.failed || s.unfinished) && bad.size() < perType) bad.push_back(spanJson(s));
        if (!bad.empty()) r["failedOrUnfinished"] = std::move(bad);
        std::vector<const OpSpan*> slow;
        for (const OpSpan& s : t.spans)
            if (s.ms >= 0) slow.push_back(&s);
        std::stable_sort(slow.begin(), slow.end(), [](const OpSpan* a, const OpSpan* b) { return a->ms > b->ms; });
        json sj = json::array();
        for (size_t k = 0; k < slow.size() && k < perType; ++k) sj.push_back(spanJson(*slow[k]));
        if (!sj.empty()) r["slowest"] = std::move(sj);
        types.push_back(std::move(r));
    }
    o["types"] = std::move(types);
    return o;
}

json TemplateLines(LoadedLog& L, int32_t cluster, size_t n) {
    L.EnsureMined();
    json o = json::object();
    if (cluster < 0 || (size_t)cluster >= L.drain.clusters().size()) {
        o["error"] = "unknown template id";
        return o;
    }
    o["id"] = cluster;
    o["template"] = TplText(L, cluster);
    json rows = json::array();
    size_t count = 0;
    for (uint32_t idx : L.model.visible()) {
        if (L.lineTpl[idx] != cluster) continue;
        if (count++ < n) rows.push_back(LineJson(L, idx, 400));
    }
    o["count"] = count;
    o["lines"] = std::move(rows);
    return o;
}

json Window(LoadedLog& L, size_t page, size_t pageSize, int64_t around, size_t context, uint32_t src) {
    const auto& vis = L.model.visible();
    json o = json::object();
    size_t b = 0, e = 0;
    if (around >= 0) {
        int64_t row = -1;
        for (size_t r = 0; r < vis.size(); ++r) {
            const LogLine& l = L.model.line(vis[r]);
            if (l.srcFileId == src && (int64_t)l.srcLineNo >= around) { row = (int64_t)r; break; }
        }
        if (row < 0) {
            o["error"] = "line not found";
            return o;
        }
        b = (size_t)std::max<int64_t>(0, row - (int64_t)context);
        e = std::min(vis.size(), (size_t)row + context + 1);
    } else {
        pageSize = std::max<size_t>(1, pageSize);
        b = std::min(vis.size(), page * pageSize);
        e = std::min(vis.size(), b + pageSize);
        o["page"] = page;
        o["pages"] = (vis.size() + pageSize - 1) / pageSize;
    }
    o["totalLines"] = vis.size();
    json rows = json::array();
    for (size_t r = b; r < e; ++r) rows.push_back(LineJson(L, vis[r], 500));
    o["lines"] = std::move(rows);
    return o;
}

json Find(LoadedLog& L, const std::string& query, bool glob, bool caseSensitive, size_t offset,
          size_t n) {
    json o = json::object();
    Searcher s;
    s.setQuery(query, glob ? SearchMode::Glob : SearchMode::Regex, caseSensitive);
    if (!s.ok()) {
        o["error"] = "bad pattern: " + s.error();
        return o;
    }
    const LogModel& m = L.model;
    const auto& vis = m.visible();
    std::vector<uint32_t> rows = s.findAll(m);  // visible-row indices, chronological
    o["query"] = query;
    o["mode"] = glob ? "glob" : "regex";
    o["matches"] = rows.size();
    o["ofLines"] = vis.size();
    if (rows.empty()) return o;
    // Where the hits are: per thread (top 15), then first / last hit.
    std::vector<uint32_t> perThread(m.threads().size(), 0);
    for (uint32_t r : rows) perThread[m.line(vis[r]).threadId]++;
    std::vector<uint32_t> order;
    for (uint32_t t = 0; t < perThread.size(); ++t)
        if (perThread[t]) order.push_back(t);
    std::stable_sort(order.begin(), order.end(),
                     [&](uint32_t a, uint32_t b) { return perThread[a] > perThread[b]; });
    json th = json::array();
    for (size_t k = 0; k < order.size() && k < 15; ++k) {
        json r = json::array();
        r.push_back(m.threads()[order[k]].key);
        r.push_back(perThread[order[k]]);
        th.push_back(std::move(r));
    }
    o["threads"] = std::move(th);
    o["first"] = LineJson(L, vis[rows.front()], 300);
    o["last"] = LineJson(L, vis[rows.back()], 300);
    o["offset"] = offset;
    json hits = json::array();
    for (size_t i = offset; i < rows.size() && hits.size() < n; ++i)
        hits.push_back(LineJson(L, vis[rows[i]], 400));
    o["hits"] = std::move(hits);
    if (offset + n < rows.size()) o["nextOffset"] = offset + n;
    return o;
}

json FindInFiles(const std::string& folder, const std::string& query, bool glob,
                 bool caseSensitive, size_t maxFiles) {
    json o = json::object();
    Searcher s;
    s.setQuery(query, glob ? SearchMode::Glob : SearchMode::Regex, caseSensitive);
    if (!s.ok()) {
        o["error"] = "bad pattern: " + s.error();
        return o;
    }
    fs::path root(Widen(folder));
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        o["error"] = "not a folder: " + folder;
        return o;
    }
    std::vector<std::pair<std::string, int>> found;
    int scanned = 0;
    std::atomic<bool> abort{false};
    ScanFolder(
        root, s, [&](const fs::path& p, int count) { found.emplace_back(Narrow(p.wstring()), count); },
        [&](int n) { scanned = n; }, abort);
    std::stable_sort(found.begin(), found.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    o["query"] = query;
    o["folder"] = folder;
    o["filesWithMatches"] = found.size();
    if (scanned) o["scannedAtLeast"] = scanned;
    json files = json::array();
    for (size_t i = 0; i < found.size() && i < maxFiles; ++i) {
        json f = json::object();
        f["path"] = found[i].first;
        f["matchingLines"] = found[i].second;
        files.push_back(std::move(f));
    }
    o["files"] = std::move(files);
    return o;
}

json FullReport(LoadedLog& L, size_t top) {
    json r = json::object();
    r["overview"] = Overview(L);
    r["activity"] = Activity(L);
    r["severity"] = Severity(L);
    r["tags"] = Tags(L);
    r["top"] = Top(L, top);
    r["topErrors"] = Top(L, std::min<size_t>(top, 15), 2);
    r["rareErrors"] = RareErrors(L, top * 2, 2, 2);
    r["anomalies"] = Anomalies(L, top);
    json t = Tests(L);
    if (!t.isNull()) r["tests"] = std::move(t);
    json ops = Operations(L, 2);
    if (!ops.isNull()) r["operations"] = std::move(ops);
    return r;
}

// ---- text rendering ----------------------------------------------------------

namespace {

void Line(std::string& out, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void Line(std::string& out, const char* fmt, ...) {
    char buf[4096];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    out += buf;
    out += '\n';
}

std::string LineRef(const json& l) {
    std::string s = "#" + std::to_string(l.find("line") ? l.find("line")->integer() : 0);
    if (const json* src = l.find("src")) s += "@" + std::to_string(src->integer());
    std::string ts = l.find("ts") ? l.find("ts")->str() : "";
    size_t dash = ts.find('-');
    if (dash != std::string::npos) ts = ts.substr(dash + 1);
    return s + " " + ts + " [" + (l.find("thread") ? l.find("thread")->str() : "") + "]";
}

}  // namespace

std::string RenderText(const json& r) {
    std::string out;
    const json& ov = *r.find("overview");
    Line(out, "== overview ==");
    Line(out, "format   : %s", ov.find("format")->str().c_str());
    for (const json& f : ov.find("files")->items())
        Line(out, "file     : %s (%lld lines)", f.find("path")->str().c_str(),
             (long long)f.find("lines")->integer());
    Line(out, "lines    : %lld   threads: %lld   warnings: %lld   errors: %lld",
         (long long)ov.find("lines")->integer(), (long long)ov.find("threadCount")->integer(),
         (long long)ov.find("warnings")->integer(), (long long)ov.find("errors")->integer());
    if (const json* s = ov.find("span"))
        Line(out, "span     : %s .. %s (%s)", ov.find("first")->str().c_str(),
             ov.find("last")->str().c_str(), s->str().c_str());
    if (const json* c = ov.find("crcBad")) Line(out, "CRC bad  : %lld", (long long)c->integer());
    out += "threads  :";
    size_t k = 0;
    for (const json& t : ov.find("threads")->items()) {
        if (k++ >= 12) break;
        out += " " + t.find("thread")->str() + "=" + std::to_string(t.find("lines")->integer());
    }
    out += "\n";

    if (const json* t = r.find("tests")) {
        Line(out, "\n== unit tests ==");
        Line(out, "%s   (parsed: %lld passed, %lld failed, %lld classes)",
             t->find("summary")->str().c_str(), (long long)t->find("passed")->integer(),
             (long long)t->find("failed")->integer(), (long long)t->find("classes")->integer());
        for (const json& f : t->find("failures")->items()) {
            Line(out, "FAILED %s (%lld) %s  %s", f.find("class")->str().c_str(),
                 (long long)f.find("n")->integer(), f.find("test")->str().c_str(),
                 LineRef(*f.find("at")).c_str());
            if (const json* d = f.find("detail")) Line(out, "    detail: %s", d->str().c_str());
            if (const json* s = f.find("stack"))
                for (const json& fr : s->items()) Line(out, "    at %s", fr.str().c_str());
            if (const json* b = f.find("before")) {
                Line(out, "    logged before (same thread):");
                for (const json& l : b->items())
                    Line(out, "      %s  %s", LineRef(l).c_str(), l.find("text")->str().c_str());
            }
        }
        if (const json* cg = t->find("codeguard")) {
            out += "codeguard:";
            for (const json& c : cg->items())
                out += " " + c.find("check")->str() + " " + std::to_string(c.find("passed")->integer()) +
                       " ok/" + std::to_string(c.find("failed")->integer()) + " failed;";
            out += "\n";
        }
        if (const json* s = t->find("slowest")) {
            Line(out, "slowest (time since the thread's previous result):");
            for (const json& x : s->items())
                Line(out, "  %8s  #%lld %s", FormatMs((uint64_t)x.find("ms")->integer()).c_str(),
                     (long long)x.find("line")->integer(), x.find("test")->str().c_str());
        }
    }

    const json& sv = *r.find("severity");
    Line(out, "\n== severity by thread ==");
    for (const json& t : sv.find("threads")->items()) {
        Line(out, "[%s] errors %lld, warnings %lld", t.find("thread")->str().c_str(),
             (long long)t.find("errors")->integer(), (long long)t.find("warnings")->integer());
        if (const json* fe = t.find("firstErrors"))
            for (const json& l : fe->items())
                Line(out, "    %s  %s", LineRef(l).c_str(), l.find("text")->str().c_str());
        if (const json* le = t.find("lastError"))
            Line(out, "    last: %s  %s", LineRef(*le).c_str(), le->find("text")->str().c_str());
        if (const json* fw = t.find("firstWarning"))
            Line(out, "    first warning: %s  %s", LineRef(*fw).c_str(), fw->find("text")->str().c_str());
    }

    if (const json* re = r.find("rareErrors")) {
        Line(out, "\n== rare errors (error templates seen <= 2x, chronological; %lld) ==",
             (long long)re->find("found")->integer());
        for (const json& t : re->find("templates")->items())
            Line(out, "%lldx [%lld] %s  %s", (long long)t.find("count")->integer(),
                 (long long)t.find("id")->integer(), LineRef(*t.find("at")).c_str(),
                 t.find("at")->find("text")->str().c_str());
    }

    const json& an = *r.find("anomalies");
    Line(out, "\n== anomalies (%lld found) ==", (long long)an.find("found")->integer());
    for (const json& f : an.find("findings")->items()) {
        if (f.find("kind")->str() == "error") continue;  // listed under rare errors above
        Line(out, "%-4s %s  — %s  %s", f.find("kind")->str().c_str(), f.find("what")->str().c_str(),
             f.find("why")->str().c_str(), LineRef(*f.find("at")).c_str());
    }

    if (const json* ops = r.find("operations")) {
        Line(out, "\n== operations (start/end spans; count, median / p95 / max) ==");
        for (const json& t : ops->find("types")->items()) {
            std::string dur = t.find("medianMs")
                                  ? FormatMs((uint64_t)t.find("medianMs")->integer()) + " / " +
                                        FormatMs((uint64_t)t.find("p95Ms")->integer()) + " / " +
                                        FormatMs((uint64_t)t.find("maxMs")->integer())
                                  : std::string("-");
            std::string extra;
            if (const json* f = t.find("failed")) extra += "  failed " + std::to_string(f->integer());
            if (const json* u = t.find("unfinished")) extra += "  never ended " + std::to_string(u->integer());
            Line(out, "%6lldx  %s  %s%s", (long long)t.find("count")->integer(), dur.c_str(),
                 t.find("label")->str().c_str(), extra.c_str());
            if (const json* bad = t.find("failedOrUnfinished"))
                for (const json& s : bad->items())
                    Line(out, "         %s %s  %s", s.find("unfinished") ? "open" : "FAIL",
                         LineRef(*s.find("start")).c_str(),
                         s.find("name") ? s.find("name")->str().c_str()
                                        : s.find("start")->find("text")->str().c_str());
        }
    }

    auto topBlock = [&](const char* title, const json& tp) {
        Line(out, "\n== %s (%lld lines, %lld templates) ==", title,
             (long long)tp.find("total")->integer(), (long long)tp.find("templates")->integer());
        for (const json& t : tp.find("top")->items()) {
            Line(out, "%7lld %5.1f%%  [%lld] %s  (first #%lld)", (long long)t.find("count")->integer(),
                 t.find("pct")->number(), (long long)t.find("id")->integer(),
                 t.find("template")->str().c_str(),
                 (long long)(t.find("firstLine") ? t.find("firstLine")->integer() : 0));
            // Mostly-wildcard templates: show a concrete instance underneath.
            std::string tpl = t.find("template")->str();
            size_t stars = 0, words = 1;
            for (size_t i = 0; i < tpl.size(); ++i) {
                if (tpl.compare(i, 3, "<*>") == 0) ++stars;
                if (tpl[i] == ' ') ++words;
            }
            if (const json* ex = t.find("example"); ex && stars * 2 >= words)
                Line(out, "                e.g. %s", ex->str().c_str());
        }
    };
    topBlock("top error templates", *r.find("topErrors"));
    topBlock("top templates", *r.find("top"));

    const json& tg = *r.find("tags");
    Line(out, "\n== tags ==");
    out += " ";
    for (const json& t : tg.find("tags")->items())
        out += " " + t.at(0).str() + "=" + std::to_string(t.at(1).integer());
    out += "\n";

    const json& ac = *r.find("activity");
    if (const json* b = ac.find("buckets")) {
        Line(out, "\n== activity (bucket %s; lines / warnings / errors) ==",
             ac.find("bucket")->str().c_str());
        for (const json& x : b->items())
            Line(out, "  %s %7lld %5lld %5lld", x.at(0).str().c_str(), (long long)x.at(1).integer(),
                 (long long)x.at(2).integer(), (long long)x.at(3).integer());
        if (const json* bu = ac.find("bursts"))
            for (const json& x : bu->items())
                Line(out, "  burst at %s: %lld lines (%.1fx typical)", x.find("start")->str().c_str(),
                     (long long)x.find("lines")->integer(), x.find("xTypical")->number());
    }
    return out;
}

}  // namespace lv::report
