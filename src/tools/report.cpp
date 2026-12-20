// lv_report — headless log overview from LogViewNG's parsers + analytics.
//   lv_report <file|folder> [more files…] [--json] [--pretty] [--top N]
//             [--from T] [--to T] [--thread ID]… [--filter REGEX] [--family NAME]
//   lv_report --mcp        (stdio Model Context Protocol server)
// A folder resolves to its newest log of --family (default pegasus); several
// files are merged chronologically like the GUI's merge.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <shellapi.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "report/Mcp.h"
#include "report/Report.h"

namespace {

std::string Narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

void Usage() {
    std::fputs(
        "usage: lv_report <file|folder> [more files...] [options]\n"
        "       lv_report --mcp\n"
        "options:\n"
        "  --json          JSON instead of text      --pretty   indented JSON\n"
        "  --top N         rows in top/anomaly lists (default 20)\n"
        "  --from T --to T time window: hh:mm:ss[.mmm] or a full timestamp\n"
        "  --thread ID     only this thread (repeatable)\n"
        "  --filter REGEX  only lines whose message matches (case-insensitive)\n"
        "  --family NAME   folder input: which log family (default pegasus)\n"
        "  --section S     only one section: overview|tests|operations|severity|anomalies|top|tags|activity\n",
        stderr);
}

}  // namespace

int main() {
    int argc = 0;
    wchar_t** wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(Narrow(wargv[i]));
    LocalFree(wargv);

    if (args.size() == 1 && args[0] == "--mcp") {
        _setmode(_fileno(stdin), _O_BINARY);
        _setmode(_fileno(stdout), _O_BINARY);
        return lv::report::RunMcp();
    }

    std::vector<std::string> inputs;
    lv::report::Scope scope;
    bool asJson = false, pretty = false;
    size_t top = 20;
    std::string family, section, find;
    bool glob = false;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto next = [&](std::string& out) {
            if (i + 1 >= args.size()) { std::fprintf(stderr, "%s needs a value\n", a.c_str()); std::exit(2); }
            out = args[++i];
        };
        std::string v;
        if (a == "--json") asJson = true;
        else if (a == "--pretty") asJson = pretty = true;
        else if (a == "--top") { next(v); top = (size_t)std::max(1, std::atoi(v.c_str())); }
        else if (a == "--from") next(scope.from);
        else if (a == "--to") next(scope.to);
        else if (a == "--thread") { next(v); scope.threads.push_back(v); }
        else if (a == "--filter") next(scope.filter);
        else if (a == "--family") next(family);
        else if (a == "--section") next(section);
        else if (a == "--find") next(find);
        else if (a == "--glob") glob = true;
        else if (a == "-h" || a == "--help") { Usage(); return 0; }
        else if (a.rfind("--", 0) == 0) { std::fprintf(stderr, "unknown option %s\n", a.c_str()); Usage(); return 2; }
        else inputs.push_back(a);
    }
    if (inputs.empty()) { Usage(); return 2; }

    auto t0 = std::chrono::steady_clock::now();
    std::string err;
    std::vector<std::string> files;
    for (const auto& in : inputs) {
        auto r = lv::report::ResolveInput(in, family, err);
        if (r.empty()) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        files.insert(files.end(), r.begin(), r.end());
    }
    auto L = lv::report::Load(files, err);
    if (!L) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    if (!scope.empty()) {
        L = lv::report::Subset(*L, scope, err);
        if (!L) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    }

    lv::Json out;
    if (!find.empty()) { out = lv::report::Find(*L, find, glob, false, 0, top); section = "find"; }
    else if (section.empty()) out = lv::report::FullReport(*L, top);
    else if (section == "overview") out = lv::report::Overview(*L);
    else if (section == "tests") out = lv::report::Tests(*L);
    else if (section == "operations") out = lv::report::Operations(*L, top);
    else if (section == "severity") out = lv::report::Severity(*L);
    else if (section == "anomalies") out = lv::report::Anomalies(*L, top);
    else if (section == "rare") out = lv::report::RareErrors(*L, top * 2);
    else if (section == "top") out = lv::report::Top(*L, top);
    else if (section == "tags") out = lv::report::Tags(*L);
    else if (section == "activity") out = lv::report::Activity(*L);
    else { std::fprintf(stderr, "unknown section %s\n", section.c_str()); return 2; }

    std::string text = (asJson || !section.empty()) ? out.dump(pretty || !asJson ? 2 : -1)
                                                   : lv::report::RenderText(out);
    if (!text.empty() && text.back() != '\n') text += '\n';
    _setmode(_fileno(stdout), _O_BINARY);  // UTF-8 bytes as-is
    std::fwrite(text.data(), 1, text.size(), stdout);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "lv_report: %zu lines in %lld ms\n", L->model.lineCount(), (long long)ms);
    return 0;
}
