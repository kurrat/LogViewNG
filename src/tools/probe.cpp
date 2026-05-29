// Console probe for verifying parsers/model against real log files.
//   lv_probe <logfile> [maxLinesToDump]
// Not shipped with the GUI app; a Phase-2 verification harness.

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "export/ClipboardExport.h"
#include "io/Zip.h"
#include "model/LogModel.h"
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
    if (lv::IsZip(data)) {
        std::string un;
        if (lv::UnzipFirstEntry(data, un)) {
            std::printf("unzipped    : %zu -> %zu bytes\n", data.size(), un.size());
            data = std::move(un);
        } else {
            std::printf("unzip FAILED\n");
        }
    }
    const char* fmt = lv::ParseAuto(data, model);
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
