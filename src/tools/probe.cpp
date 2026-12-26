// Console probe for verifying parsers/model against real log files.
//   lv_probe <logfile> [maxLinesToDump]
// Not shipped with the GUI app; a Phase-2 verification harness.

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "analysis/Analytics.h"
#include "analysis/Anomaly.h"
#include "analysis/Operations.h"
#include "app/Bookmarks.h"
#include "export/ClipboardExport.h"
#include "model/Drain.h"
#include "io/LogFiles.h"
#include "io/LogTimeRange.h"
#include "io/Decode.h"
#include "io/Zip.h"
#include "model/LogModel.h"
#include "model/TimeKey.h"
#include "parse/Detect.h"
#include "parse/Tokenizer.h"
#include "search/FileScan.h"
#include "search/Search.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: lv_probe <logfile> [dumpLines]\n");
        return 2;
    }
    int dumpLines = (argc >= 3) ? std::atoi(argv[2]) : 5;

    std::ifstream in(argv[1], std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "cannot open %s\n", argv[1]);
        return 1;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    std::string data = ss.str();

    lv::LogModel model;
    std::printf("file        : %s (%zu bytes)\n", argv[1], data.size());
    {
        const size_t rawSize = data.size();
        lv::DecodeInfo info;
        if (!lv::DecodeLogBytes(data, &info)) std::printf("unzip FAILED\n");
        else if (info.compressed) std::printf("unzipped    : %zu -> %zu bytes\n", rawSize, data.size());
        if (info.encoding != lv::TextEncoding::Utf8) std::printf("encoding    : UTF-16\n");
    }
    // One source, as the GUI interns it (activity/heatmap count checked sources).
    model.setCurrentSource(model.internSource(argv[1]));
    auto mainParser = lv::MakeParser(data);
    mainParser->reset();
    if (int y, mo, d; lv::FileLocalDate(std::filesystem::path(argv[1]).wstring(), y, mo, d))
        mainParser->setFileDate(y, mo, d);  // as the GUI dates a log without dates
    mainParser->feed(data, model, /*final=*/true);
    model.applyFilter();
    const char* fmt = mainParser->name();
    std::printf("format      : %s\n", fmt);

    size_t crcOk = 0, crcBad = 0, crcNone = 0;
    for (size_t i = 0; i < model.lineCount(); ++i) {
        const auto& l = model.line(i);
        if (!l.hasCrc) crcNone++;
        else if (l.crcOk) crcOk++;
        else crcBad++;
    }

    std::printf("\n== summary ==\n");
    std::printf("lines       : %zu\n", model.lineCount());
    std::printf("threads     : %zu\n", model.threads().size());
    std::printf("styles seen : %zu\n", model.styleList().size());
    std::printf("crc ok/bad/none: %zu / %zu / %zu\n", crcOk, crcBad, crcNone);
    std::printf("maxLineLen  : %u\n", model.maxLineLength());
    std::printf("visible     : %zu\n", model.visible().size());

    std::printf("\n== threads ==\n");
    for (const auto& t : model.threads())
        std::printf("  [%6u]  key=%-12s name=%s\n", t.count, t.key.c_str(), t.name.c_str());

    std::printf("\n== styles ==\n");
    for (const auto& s : model.styleList())
        std::printf("  [%6u]  %s\n", s.count, s.name.c_str());

    // Deterministic filter check: hiding a thread and a style must shrink the
    // visible set; restoring must return it to the full count.
    if (!model.threads().empty() && !model.styleList().empty()) {
        size_t full = model.visible().size();
        model.setThreadVisible(0, false);
        model.applyFilter();
        size_t noThread0 = model.visible().size();
        model.setThreadVisible(0, true);
        model.setStyleVisible(0, false);
        model.applyFilter();
        size_t noStyle0 = model.visible().size();
        model.setStyleVisible(0, true);
        model.applyFilter();
        size_t restored = model.visible().size();
        std::printf("\n== filter check ==\n");
        std::printf("full=%zu  hideThread[%s]=%zu  hideStyle[%s]=%zu  restored=%zu\n",
                    full, model.threads()[0].name.c_str(), noThread0,
                    model.styleList()[0].name.c_str(), noStyle0, restored);
    }

    // Search check: a regex and an equivalent glob should return the same hits.
    {
        lv::Searcher re, gl;
        re.setQuery("Profiler", lv::SearchMode::Regex, false);
        gl.setQuery("*profiler*", lv::SearchMode::Glob, false);
        size_t nRe = re.findAll(model).size();
        size_t nGl = gl.findAll(model).size();
        lv::Searcher bad;
        bad.setQuery("(unterminated", lv::SearchMode::Regex, false);
        std::printf("\n== search check ==\n");
        std::printf("regex 'Profiler'=%zu  glob '*profiler*'=%zu  match=%s  badRegexOk=%s\n",
                    nRe, nGl, nRe == nGl ? "yes" : "NO",
                    bad.ok() ? "ok(unexpected)" : "rejected");
    }

    // Glob hit marks: the core of the pattern is boxed, not the whole line.
    {
        auto marks = [](const char* pat, const char* line) {
            lv::Searcher s;
            s.setQuery(pat, lv::SearchMode::Glob, false);
            std::vector<std::pair<int, int>> r;
            s.matchRangesUtf16(line, r);
            std::string o;
            for (auto [a, b] : r) o += "[" + std::to_string(a) + "," + std::to_string(b) + ")";
            return o;
        };
        std::string a = marks("*profiler*", "Start PROFILER; profiler done");
        std::string b = marks("tip ?", "tip 1 and tip 2");
        std::string c = marks("*", "anything");
        std::string d = marks("*a\\*", "x a* y");
        bool ok = a == "[6,14)[16,24)" && b == "[0,5)[10,15)" && c.empty() && d == "[2,4)";
        std::printf("\n== glob marks ==\n%s %s '%s' %s  -> %s\n", a.c_str(), b.c_str(), c.c_str(),
                    d.c_str(), ok ? "OK" : "MISMATCH");
    }

    // Query field check: thread/tag conditions must agree with direct counts,
    // NOT must complement, and the text filter must honor them.
    if (!model.threads().empty() && model.lineCount()) {
        const std::string thr = model.threads()[0].name;
        size_t direct = 0, directTag = 0;
        std::string tagName = model.styleList().empty() ? "" : model.styleList()[0].name;
        for (uint32_t idx : model.visible()) {
            const lv::LogLine& l = model.line(idx);
            if (model.threadName(l.threadId) == thr) ++direct;
            auto [ids, cnt] = model.lineStyles(l);
            for (uint16_t k = 0; k < cnt; ++k)
                if (model.styleList()[ids[k]].name == tagName) { ++directTag; break; }
        }
        auto run = [&](lv::QueryOp op, bool neg, const std::string& text) {
            lv::QuerySpec q;
            q.conds.push_back({op, neg, false, text});
            lv::Searcher s;
            s.setAdvanced(q);
            return s.findAll(model).size();
        };
        size_t nThr = run(lv::QueryOp::Thread, false, " zz_nope , " + thr);  // list + blanks
        size_t nNot = run(lv::QueryOp::Thread, true, thr);
        size_t nTag = tagName.empty() ? 0 : run(lv::QueryOp::Tag, false, tagName);
        // Field-only query without fields (find-in-files path) matches nothing.
        lv::QuerySpec q;
        q.conds.push_back({lv::QueryOp::Thread, false, false, thr});
        lv::Searcher s;
        s.setAdvanced(q);
        bool rawNone = !s.matches(model.msg(model.line(model.visible()[0])));
        model.setTextFilter([&](const lv::LogLine& l) { return s.matchesLine(model, l); });
        model.applyFilter();
        size_t filtered = model.visible().size();
        model.setTextFilter(nullptr);
        model.applyFilter();
        bool ok = nThr == direct && nThr + nNot == model.visible().size() && nTag == directTag &&
                  rawNone && filtered == direct;
        std::printf("\n== query field check ==\n");
        std::printf("thread[%s]=%zu (direct %zu)  NOT=%zu  tag[%s]=%zu (direct %zu)  "
                    "filter=%zu  raw=%s  -> %s\n",
                    thr.c_str(), nThr, direct, nNot, tagName.c_str(), nTag, directTag, filtered,
                    rawNone ? "none" : "HIT", ok ? "OK" : "MISMATCH");
    }

    // Clipboard builders: tokenize a couple of styled lines and dump the
    // generated HTML/RTF so the formatting can be eyeballed.
    if (model.lineCount() >= 5) {
        lv::Tokenizer tk(model.styles);
        lv::ExportLines lines;
        for (size_t i : {1u, 4u}) {  // a <nok> line and a <mark>/<clear> line
            std::vector<lv::Run> runs;
            tk.tokenize(model.msg(model.line(i)), runs);
            lines.push_back(runs);
        }
        std::string html = lv::BuildHtmlDocument(lines);
        std::string rtf = lv::BuildRtf(lines);
        std::printf("\n== clipboard builders ==\n");
        std::printf("plain: %s\n", lv::BuildPlain(lines).c_str());
        std::printf("html bytes=%zu  rtf bytes=%zu\n", html.size(), rtf.size());
        std::printf("html(frag): %.260s...\n", html.c_str() + html.find("<pre"));
        std::printf("rtf : %.200s...\n", rtf.c_str());
        if (std::FILE* f = std::fopen("build/clip.rtf", "wb")) {
            std::fwrite(rtf.data(), 1, rtf.size(), f);
            std::fclose(f);
        }
        if (std::FILE* f = std::fopen("build/clip.html", "wb")) {
            std::fwrite(html.data(), 1, html.size(), f);
            std::fclose(f);
        }
    }

    // Find-in-files: scan the log-samples folder for "Pegasus".
    {
        lv::Searcher s;
        s.setQuery("Pegasus", lv::SearchMode::Regex, false);
        std::atomic<bool> abort{false};
        int n = 0;
        lv::ScanFolder("log-samples", s,
                       [&](const std::filesystem::path& p, int hits) {
                           ++n;
                           std::printf("  match: %ls (%d lines)\n", p.filename().wstring().c_str(), hits);
                       },
                       {}, abort);
        std::printf("\n== find-in-files (log-samples, 'Pegasus') ==\nmatched %d file(s)\n", n);
    }

    // Incremental feed (follow-tail): split the file and feed it in two chunks;
    // the result must match a single full parse, incl. the running CRC.
    {
        lv::LogModel m2;
        auto p = lv::MakeParser(data);
        p->reset();
        std::string_view dv(data);
        size_t split = dv.size() * 3 / 5;
        size_t c1 = p->feed(dv.substr(0, split), m2, /*final=*/false);
        p->feed(dv.substr(c1), m2, /*final=*/true);
        m2.applyFilter();
        size_t ok = 0;
        for (size_t i = 0; i < m2.lineCount(); ++i)
            if (m2.line(i).hasCrc && m2.line(i).crcOk) ++ok;
        std::printf("\n== incremental feed (2 chunks) ==\n");
        std::printf("lines=%zu (full=%zu)  crcOk=%zu  %s\n", m2.lineCount(), model.lineCount(),
                    ok, m2.lineCount() == model.lineCount() ? "MATCH" : "MISMATCH");
    }

    // Per-line timestamp keys should be monotonically non-decreasing within a
    // single source (the file is already in chronological order).
    {
        uint64_t prev = 0;
        size_t regress = 0, withKey = 0;
        for (size_t i = 0; i < model.lineCount(); ++i) {
            uint64_t k = model.line(i).tsKey;
            if (k) ++withKey;
            if (k && prev && k < prev) ++regress;
            if (k) prev = k;
        }
        std::printf("\n== tsKey check ==\n");
        std::printf("withKey=%zu/%zu  regressions=%zu  %s\n", withKey, model.lineCount(),
                    regress, regress == 0 ? "monotonic" : "OUT-OF-ORDER");
    }

    // Multi-source merge: load the same file under two source ids and confirm
    // the merged visible set is fully sorted by (tsKey, append-index) and that
    // an incremental merge (filterNewLines) preserves that order.
    {
        lv::LogModel mm;
        mm.internSource("A");
        mm.setCurrentSource(0);
        auto pa = lv::MakeParser(data);
        pa->reset();
        pa->feed(data, mm, /*final=*/true);
        size_t after1 = mm.lineCount();

        mm.internSource("B");
        mm.setCurrentSource(1);
        auto pb = lv::MakeParser(data);
        pb->reset();
        pb->feed(data, mm, /*final=*/true);
        mm.setMerged(true);
        mm.applyFilter();

        const auto& vis = mm.visible();
        bool sorted = true;
        for (size_t i = 1; i < vis.size(); ++i) {
            const auto& a = mm.line(vis[i - 1]);
            const auto& b = mm.line(vis[i]);
            if (a.tsKey > b.tsKey || (a.tsKey == b.tsKey && vis[i - 1] > vis[i])) {
                sorted = false;
                break;
            }
        }
        std::printf("\n== merge check ==\n");
        std::printf("sources=%zu  src0=%u src1=%u  merged lines=%zu  visible=%zu  totalOrder=%s\n",
                    mm.sources().size(), mm.sources()[0].count, mm.sources()[1].count,
                    mm.lineCount(), vis.size(), sorted ? "yes" : "NO");

        // Incremental (mirrors the real follow-tail flow): start from an
        // already-sorted merged baseline (A+B, applyFilter), then append a third
        // source C via filterNewLines and confirm it equals a full re-sort of the
        // same three sources line-for-line. (filterNewLines requires the existing
        // run to be sorted, which applyFilter/MergeFile always guarantee.)
        auto build3 = [&](bool incremental) {
            auto m = std::make_unique<lv::LogModel>();
            for (int s = 0; s < 2; ++s) {  // A + B baseline
                m->internSource(s == 0 ? "A" : "B");
                m->setCurrentSource((uint32_t)s);
                auto p = lv::MakeParser(data);
                p->reset();
                p->feed(data, *m, /*final=*/true);
            }
            m->setMerged(true);
            m->applyFilter();
            size_t base = m->lineCount();
            m->internSource("C");  // a third source = "tail"
            m->setCurrentSource(2);
            auto p = lv::MakeParser(data);
            p->reset();
            p->feed(data, *m, /*final=*/true);
            if (incremental) m->filterNewLines(base);
            else m->applyFilter();
            return m;
        };
        auto incM = build3(true);
        auto refM = build3(false);
        bool incOk = incM->visible() == refM->visible();
        std::printf("incremental(3-src) visible=%zu (full-resort=%zu) %s\n",
                    incM->visible().size(), refM->visible().size(), incOk ? "MATCH" : "MISMATCH");
        (void)after1;
    }

    // Time-range engine: the head+tail range must bracket the full-parse range
    // (which we already have from `model`, in parse order = chronological).
    {
        std::wstring wpath = std::filesystem::path(argv[1]).wstring();
        lv::LogTimeRange r = lv::FileTimeRange(wpath);
        uint64_t fullFirst = 0, fullLast = 0;
        for (size_t i = 0; i < model.lineCount(); ++i)
            if (model.line(i).tsKey) { fullFirst = model.line(i).tsKey; break; }
        for (size_t i = model.lineCount(); i-- > 0;)
            if (model.line(i).tsKey) { fullLast = model.line(i).tsKey; break; }
        bool ok = r.valid && r.firstKey == fullFirst && r.lastKey <= fullLast &&
                  r.firstKey <= r.lastKey;
        std::printf("\n== time-range engine ==\n");
        std::printf("range first=%llu last=%llu  full first=%llu last=%llu  %s\n",
                    (unsigned long long)r.firstKey, (unsigned long long)r.lastKey,
                    (unsigned long long)fullFirst, (unsigned long long)fullLast,
                    ok ? "ok" : "CHECK");
    }

    // Bookmark JSON round-trip: a fully-populated bookmark must serialize and
    // parse back field-for-field (the persistence path is otherwise GUI-only).
    {
        lv::Bookmark b;
        b.id = "bm_20260531_120000_123";
        b.name = L"Crash window";
        b.description = L"two sources, filtered\nmulti-line note";
        b.created = "2026-05-31 12:00:00";
        b.sources.push_back({L"C:\\logs\\Pegasus_1.log", 12345, 130000000000LL, false});
        b.sources.push_back({L"C:\\logs\\Audit_1.log", 6789, 130000000001LL, false});
        b.top = {L"C:\\logs\\Pegasus_1.log", 4200, 0xABCDEF12u, 0, true};
        b.hasSelection = true;
        b.selA = {L"C:\\logs\\Pegasus_1.log", 4200, 0xABCDEF12u, 3, true};
        b.selB = {L"C:\\logs\\Pegasus_1.log", 4205, 0xABCDEF99u, 17, true};
        b.searchTerm = "error|warning";
        b.searchMode = lv::SearchMode::Glob;
        b.searchCase = true;
        b.hiddenThreads = {"Worker", "GUI"};
        b.hiddenTags = {"DEBUG"};

        std::string js = b.ToJson();
        lv::Bookmark r;
        bool parsed = lv::Bookmark::FromJson(js, r);
        bool ok = parsed && r.id == b.id && r.name == b.name && r.description == b.description &&
                  r.created == b.created && r.sources.size() == b.sources.size() &&
                  (!r.sources.empty() && r.sources[0].path == b.sources[0].path &&
                   r.sources[0].size == b.sources[0].size) &&
                  r.top.srcLineNo == b.top.srcLineNo && r.top.tsKey == b.top.tsKey &&
                  r.hasSelection == b.hasSelection && r.selB.col == b.selB.col &&
                  r.searchTerm == b.searchTerm && r.searchMode == b.searchMode &&
                  r.searchCase == b.searchCase && r.hiddenThreads == b.hiddenThreads &&
                  r.hiddenTags == b.hiddenTags;
        std::printf("\n== bookmark round-trip ==\n");
        std::printf("json bytes=%zu  parsed=%s  fields=%s\n", js.size(), parsed ? "yes" : "NO",
                    ok ? "MATCH" : "MISMATCH");
    }

    // Heatmap: cell totals must equal the activity chart's (same scope), and
    // every non-empty cell's jump key must lie in that cell's hour.
    {
        lv::ActivityData a = lv::ComputeActivity(model);
        lv::HeatmapData h = lv::ComputeHeatmap(model);
        uint64_t actTot = 0, heatTot = 0, heatErr = 0, actErr = 0;
        for (const auto& s : a.counts)
            for (uint32_t c : s) actTot += c;
        for (uint32_t c : a.err) actErr += c;
        bool keysOk = true;
        for (size_t c = 0; c < h.count.size(); ++c) {
            heatTot += h.count[c];
            heatErr += h.err[c];
            if (h.count[c] && lv::UnpackTsKey(h.firstKey[c]).h != c % 24) keysOk = false;
        }
        std::printf("\n== heatmap check ==\n");
        std::printf("%zu %s x 24h  lines=%llu (activity %llu)  errors=%llu (activity %llu)  "
                    "max/cell=%u  keys=%s  -> %s\n",
                    h.rows, h.byWeekday ? "weekdays" : "days", (unsigned long long)heatTot,
                    (unsigned long long)actTot, (unsigned long long)heatErr,
                    (unsigned long long)actErr, h.maxCount, keysOk ? "ok" : "BAD",
                    heatTot == actTot && heatErr == actErr && keysOk ? "OK" : "MISMATCH");
    }

    // Persisted mutes: a template remembered by text must re-find its cluster in
    // a fresh mine of the same file (reload), and patterns taken from a
    // half-mined file must still find their (meanwhile generalized) template in
    // the full mine (mute during follow-tail, then reload).
    {
        lv::Drain full, again, half;
        const size_t n = model.lineCount();
        std::vector<int32_t> tplFull(n);
        for (size_t i = 0; i < n; ++i) {
            tplFull[i] = full.feed(model.msg(model.line(i)));
            again.feed(model.msg(model.line(i)));
            if (i < n / 2) half.feed(model.msg(model.line(i)));
        }
        size_t self = 0, selfMiss = 0, selfDup = 0;
        for (size_t c = 0; c < full.clusters().size(); ++c) {
            auto pat = lv::SplitTemplate(full.templateText((int32_t)c));
            if (pat.empty()) continue;
            ++self;
            auto best = lv::BestPatternClusters(pat, again.clusters());
            if (std::find(best.begin(), best.end(), (int32_t)c) == best.end()) ++selfMiss;
            if (best.size() > 1) ++selfDup;  // Drain kept identical templates in two leaves
        }
        // Each half-mined cluster's pattern vs the full-mine cluster its first
        // line ended up in.
        std::vector<int32_t> firstLine(half.clusters().size(), -1);
        {
            lv::Drain h2;
            for (size_t i = 0; i < n / 2; ++i) {
                int32_t c = h2.feed(model.msg(model.line(i)));
                if (firstLine[(size_t)c] < 0) firstLine[(size_t)c] = (int32_t)i;
            }
        }
        size_t halfN = 0, halfMiss = 0, halfOver = 0;
        for (size_t c = 0; c < half.clusters().size(); ++c) {
            auto pat = lv::SplitTemplate(half.templateText((int32_t)c));
            if (pat.empty() || firstLine[c] < 0) continue;
            ++halfN;
            int32_t target = tplFull[(size_t)firstLine[c]];
            auto best = lv::BestPatternClusters(pat, full.clusters());
            bool inBest = std::find(best.begin(), best.end(), target) != best.end();
            if (!inBest) ++halfMiss;
            if (best.size() > 1) ++halfOver;
        }
        std::printf("\n== persisted mute check ==\n");
        std::printf("reload: %zu templates, %zu missed, %zu duplicate texts  half->full: %zu patterns, %zu missed, "
                    "%zu mute >1 template  -> %s\n",
                    self, selfMiss, selfDup, halfN, halfMiss, halfOver, selfMiss == 0 ? "OK" : "MISMATCH");
    }

    // Anomaly detectors (analysis/Anomaly.h): mine templates with Drain (same
    // path as the GUI's Top-messages tab), run the detectors over the full line
    // set, and print the top findings so thresholds can be sanity-checked
    // against every log-samples file.
    {
        lv::Drain drain;
        lv::AnomalyInput in;
        const size_t n = model.lineCount();
        in.line.reserve(n);
        in.tsKey.reserve(n);
        in.cluster.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const auto& l = model.line(i);
            in.line.push_back((uint32_t)i);
            in.tsKey.push_back(l.tsKey);
            in.cluster.push_back(drain.feed(model.msg(l)));
            in.severity.push_back(lv::LineSeverity(model, l));
            in.thread.push_back(l.threadId);
        }
        in.clusterCount = drain.clusters().size();
        auto findings = lv::DetectAnomalies(
            in, [&](int32_t id) { return drain.templateText(id); });
        {
            // Operations (analysis/Operations.h): auto-detected start/end spans +
            // the unit-test recognizer, and the slow-span findings they feed.
            auto ops = lv::DetectOperations(model, in, [&](int32_t c) -> const std::vector<std::string>* {
                return (c >= 0 && (size_t)c < drain.clusters().size()) ? &drain.clusters()[(size_t)c].tokens
                                                                       : nullptr;
            });
            uint64_t lastKey = 0;
            for (uint64_t k : in.tsKey)
                if (lv::PlausibleTsKey(k)) lastKey = std::max(lastKey, k);
            auto slow = lv::SlowSpanFindings(ops, lastKey);
            std::printf("\n== operations ==\n");
            std::printf("types=%zu slowFindings=%zu\n", ops.types.size(), slow.size());
            for (size_t t = 0; t < ops.types.size() && t < 12; ++t) {
                const auto& ty = ops.types[t];
                std::printf("  %-4s n=%-5zu failed=%u open=%u errIn=%u med=%lldms p95=%lldms max=%lldms%s  %.110s\n",
                            ty.source == lv::OpType::Source::UnitTest ? "test" : "auto", ty.spans.size(),
                            ty.failed, ty.unfinished, ty.withErrors, (long long)ty.medianMs,
                            (long long)ty.p95Ms, (long long)ty.maxMs, ty.crossThread ? " xthr" : "",
                            ty.label.c_str());
            }
            for (size_t k = 0; k < slow.size() && k < 5; ++k)
                std::printf("  slow: #%u %s · %s\n", model.line(slow[k].line).srcLineNo,
                            lv::AnomalySlowSpanText(slow[k]).substr(0, 110).c_str(),
                            lv::AnomalyReason(slow[k]).c_str());
        }
        size_t nRare = 0, nGap = 0, nLate = 0, nRun = 0, nErr = 0, nStall = 0;
        for (const auto& f : findings) {
            if (f.kind == lv::AnomalyFinding::Kind::Rare) ++nRare;
            else if (f.kind == lv::AnomalyFinding::Kind::Gap) ++nGap;
            else if (f.kind == lv::AnomalyFinding::Kind::Late) ++nLate;
            else if (f.kind == lv::AnomalyFinding::Kind::RareError) ++nErr;
            else if (f.kind == lv::AnomalyFinding::Kind::ThreadGap) ++nStall;
            else ++nRun;
        }
        std::printf("\n== anomaly check ==\n");
        std::printf("templates=%zu  findings=%zu (rare=%zu gap=%zu late=%zu run=%zu error=%zu "
                    "stall=%zu)\n",
                    in.clusterCount, findings.size(), nRare, nGap, nLate, nRun, nErr, nStall);
        for (size_t i = 0; i < findings.size() && i < 8; ++i) {
            const auto& f = findings[i];
            std::string at = lv::FormatTimeOfDay(f.atKey);
            if (f.kind == lv::AnomalyFinding::Kind::ThreadGap) {
                std::printf("  [stal] line %u at %s: %s (%s)\n", model.line(f.line).srcLineNo,
                            at.c_str(), lv::AnomalyHeadline(model, f, nullptr).c_str(),
                            lv::AnomalyReason(f).c_str());
            } else if (f.kind == lv::AnomalyFinding::Kind::Gap) {
                std::printf("  [gap ] line %u at %s: %s silence (typical %s)\n",
                            model.line(f.line).srcLineNo, at.c_str(),
                            lv::FormatMs(f.gapMs).c_str(), lv::FormatMs(f.typicalMs).c_str());
            } else {
                std::string tpl = drain.templateText(f.cluster);
                if (tpl.size() > 60) tpl.resize(60);
                if (f.kind == lv::AnomalyFinding::Kind::Rare)
                    std::printf("  [rare] %ux (median %ux) at %s: %s\n", f.count,
                                f.medianCount, at.c_str(), tpl.c_str());
                else if (f.kind == lv::AnomalyFinding::Kind::RareError)
                    std::printf("  [err ] %ux at %s: %s\n", f.count, at.c_str(), tpl.c_str());
                else if (f.kind == lv::AnomalyFinding::Kind::Late)
                    std::printf("  [late] first at %.0f%% (%ux) at %s: %s\n", f.posPct,
                                f.count, at.c_str(), tpl.c_str());
                else
                    std::printf("  [run ] %ux in a row (typical %ux) at %s: %s\n", f.count,
                                f.medianCount, at.c_str(), tpl.c_str());
            }
        }
    }

    // Stall detector on synthetic input (no sample has a real hang): threads
    // 0-2 tick every 200 ms for 20 min; thread 1 hangs 60 s at minute 5;
    // thread 2 stops for good at minute 15; at minute 10 every thread pauses
    // 40 s together (a phase change, must not flag).
    {
        lv::AnomalyInput in;
        const uint64_t base = lv::PackTsKey(2026, 1, 5, 10, 0, 0, 0);
        uint32_t id = 0;
        for (uint64_t ms = 0; ms < 20 * 60000; ms += 200) {
            bool phase = ms >= 10 * 60000 && ms < 10 * 60000 + 40000;
            for (uint32_t t = 0; t < 3; ++t) {
                if (phase) continue;
                if (t == 1 && ms >= 5 * 60000 && ms < 6 * 60000) continue;
                if (t == 2 && ms >= 15 * 60000) continue;
                in.line.push_back(id++);
                in.tsKey.push_back(base + ms + t);
                in.cluster.push_back((int32_t)t);
                in.thread.push_back(t);
            }
        }
        in.clusterCount = 3;
        auto f = lv::DetectAnomalies(in, nullptr);
        int hang = 0, gone = 0, other = 0;
        for (const auto& x : f) {
            if (x.kind != lv::AnomalyFinding::Kind::ThreadGap) continue;
            if (x.thread == 1 && !x.toEnd && x.gapMs >= 59000 && x.gapMs <= 61000) ++hang;
            else if (x.thread == 2 && x.toEnd) ++gone;
            else ++other;
        }
        std::printf("\n== stall detector (synthetic) ==\n");
        std::printf("hang=%d stopped=%d unexpected=%d  -> %s\n", hang, gone, other,
                    hang == 1 && gone == 1 && other == 0 ? "OK" : "MISMATCH");
    }

    std::printf("\n== first %d lines ==\n", dumpLines);
    lv::Tokenizer tok(model.styles);
    for (size_t i = 0; i < model.lineCount() && i < static_cast<size_t>(dumpLines); ++i) {
        const auto& l = model.line(i);
        std::printf("#%u thr=%.*s ts=[%.*s] crc=%s\n", l.srcLineNo,
                    (int)model.threadName(l.threadId).size(), model.threadName(l.threadId).data(),
                    (int)model.ts(l).size(), model.ts(l).data(),
                    l.hasCrc ? (l.crcOk ? "ok" : "BAD") : "-");
        std::printf("   msg : %.*s\n", (int)model.msg(l).size(), model.msg(l).data());

        std::vector<lv::Run> runs;
        tok.tokenize(model.msg(l), runs);
        std::printf("   runs: %zu  ", runs.size());
        for (const auto& r : runs) {
            std::printf("[");
            if (r.fg.set) std::printf("fg#%02x%02x%02x ", r.fg.r, r.fg.g, r.fg.b);
            if (r.bg.set) std::printf("bg#%02x%02x%02x ", r.bg.r, r.bg.g, r.bg.b);
            if (r.flags) std::printf("f%u ", r.flags);
            std::printf("'%.*s']", (int)r.text.size(), r.text.data());
        }
        std::printf("\n");
    }
    return 0;
}
