// lv_report --mcp: a Model Context Protocol server over stdio (newline-delimited
// JSON-RPC 2.0). Parsed logs stay cached (keyed by path + mtime + size + scope),
// so follow-up queries on the same log answer without re-parsing.
#include "report/Mcp.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <list>
#include <string>

#include "io/LogFiles.h"
#include "report/Report.h"

namespace lv::report {

namespace fs = std::filesystem;

namespace {

constexpr const char* kVersion = "1.4.0";
constexpr size_t kCacheEntries = 6;

std::wstring W(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
std::string N(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

struct CacheEntry {
    std::string key;
    std::shared_ptr<LoadedLog> log;
};
std::list<CacheEntry> g_cache;  // front = most recently used

std::string FileStamp(const std::string& path) {
    std::error_code ec;
    fs::path p(W(path));
    auto sz = fs::file_size(p, ec);
    auto t = fs::last_write_time(p, ec);
    return path + "|" + std::to_string(sz) + "|" +
           std::to_string((long long)t.time_since_epoch().count());
}

std::shared_ptr<LoadedLog> Lookup(const std::string& key) {
    for (auto it = g_cache.begin(); it != g_cache.end(); ++it)
        if (it->key == key) {
            g_cache.splice(g_cache.begin(), g_cache, it);
            return g_cache.front().log;
        }
    return nullptr;
}
void Store(const std::string& key, std::shared_ptr<LoadedLog> log) {
    g_cache.push_front({key, std::move(log)});
    while (g_cache.size() > kCacheEntries) g_cache.pop_back();
}

// Arguments -> (resolved files, scope) -> cached LoadedLog (scoped subsets are
// cached separately so template ids stay stable per scope).
std::shared_ptr<LoadedLog> Get(const Json& args, std::string& err) {
    std::vector<std::string> inputs;
    if (const Json* p = args.find("path")) {
        if (p->isArray())
            for (const Json& x : p->items()) inputs.push_back(x.str());
        else
            inputs.push_back(p->str());
    }
    if (inputs.empty() || inputs[0].empty()) {
        err = "missing 'path'";
        return nullptr;
    }
    std::string family = args.find("family") ? args.find("family")->str() : "";
    std::vector<std::string> files;
    for (const std::string& in : inputs) {
        auto r = ResolveInput(in, family, err);
        if (r.empty()) return nullptr;
        files.insert(files.end(), r.begin(), r.end());
    }
    std::string base;
    for (const auto& f : files) base += FileStamp(f) + ";";
    Scope sc;
    if (const Json* v = args.find("from")) sc.from = v->str();
    if (const Json* v = args.find("to")) sc.to = v->str();
    if (const Json* v = args.find("filter")) sc.filter = v->str();
    if (const Json* v = args.find("thread")) {
        if (v->isArray())
            for (const Json& x : v->items()) sc.threads.push_back(x.isString() ? x.str() : std::to_string(x.integer()));
        else
            sc.threads.push_back(v->isString() ? v->str() : std::to_string(v->integer()));
    }
    auto full = Lookup(base);
    if (!full) {
        auto loaded = Load(files, err);
        if (!loaded) return nullptr;
        full = std::shared_ptr<LoadedLog>(std::move(loaded));
        Store(base, full);
    }
    if (sc.empty()) return full;
    std::string skey = base + "#from=" + sc.from + "#to=" + sc.to + "#f=" + sc.filter + "#t=";
    for (const auto& t : sc.threads) skey += t + ",";
    if (auto hit = Lookup(skey)) return hit;
    auto sub = Subset(*full, sc, err);
    if (!sub) return nullptr;
    std::shared_ptr<LoadedLog> s(std::move(sub));
    Store(skey, s);
    return s;
}

size_t Num(const Json& args, const char* k, size_t def) {
    const Json* v = args.find(k);
    if (!v) return def;
    int64_t n = v->integer(-1);
    return n < 0 ? def : (size_t)n;
}

// ---- tool definitions ----------------------------------------------------------

Json Prop(const char* type, const char* desc) {
    Json p = Json::object();
    p["type"] = type;
    p["description"] = desc;
    return p;
}

void ScopeProps(Json& props) {
    props["from"] = Prop("string", "Start time, 'hh:mm:ss[.mmm]' (log's first date) or a full timestamp.");
    props["to"] = Prop("string", "End time (inclusive), same formats as 'from'.");
    props["thread"] = Prop("string", "Only this thread id/name (Pegasus: the numeric thread id).");
    props["filter"] = Prop("string", "Case-insensitive regex the raw message must match.");
}

Json Tool(const char* name, const char* desc, Json props, std::vector<const char*> required,
          bool scope = true) {
    Json pathProp = Prop("string",
                         "Log file (.log/.ulf/.zlf/.zip/.gz/.jsonl/.evtx, UNC ok) or a folder (its newest log of "
                         "'family', default pegasus). An array merges several files.");
    Json all = Json::object();
    all["path"] = std::move(pathProp);
    all["family"] = Prop("string", "When 'path' is a folder: filename family to pick (e.g. pegasus, thread, audit).");
    if (scope) ScopeProps(all);
    for (const auto& kv : props.members()) all[kv.first] = kv.second;
    Json schema = Json::object();
    schema["type"] = "object";
    schema["properties"] = std::move(all);
    Json req = Json::array();
    req.push_back("path");
    for (const char* r : required) req.push_back(r);
    schema["required"] = std::move(req);
    Json t = Json::object();
    t["name"] = name;
    t["description"] = desc;
    t["inputSchema"] = std::move(schema);
    return t;
}

Json ToolList() {
    Json tools = Json::array();
    {
        Json p = Json::object();
        p["top"] = Prop("integer", "Rows in the top-template / anomaly lists (default 20).");
        p["format"] = Prop("string", "'text' (default, compact human-readable) or 'json'.");
        tools.push_back(Tool("log_overview",
                             "Start here before grepping a log. One call: format, time span, threads, "
                             "warning/error counts per thread with first error lines, Pegasus unit-test "
                             "results (failed tests with stack + what the thread logged before), "
                             "CodeGuard checks, anomalies (rare/late messages, silence gaps, stuck "
                             "repeat loops), top message templates (Drain) incl. top error templates, "
                             "tag counts and an activity histogram. Line refs are '#line ts [thread]'.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["max"] = Prop("integer", "Max failures listed (default 50).");
        tools.push_back(Tool("log_tests",
                             "Pegasus unit-test results: 'tests done' summary, every failed test with "
                             "detail, stack frames and the same-thread lines before it, failing classes, "
                             "CodeGuard checks, slowest tests.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["n"] = Prop("integer", "Instances listed per type: failed/unfinished and slowest (default 5).");
        tools.push_back(Tool("log_operations",
                             "Operations found in the log: things that start and end (device commands, "
                             "driver/script macros, init sequences, thread lifetimes — auto-detected from "
                             "start/finish wording, paired per thread) plus Pegasus unit tests. Per type: "
                             "count, median/p95/max duration, failed and never-finished instances, slowest "
                             "instances with their start/end lines.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["n"] = Prop("integer", "Max findings (default 30).");
        tools.push_back(Tool("log_anomalies",
                             "Self-baseline anomalies ranked by score: rare templates, late first "
                             "appearances, silence gaps, run-length outliers (stuck loops), thread stalls, "
                             "slow or never-finished operations. Each has "
                             "the reason and the anchor line. Template ids work with log_template_lines "
                             "under the same scope arguments.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["n"] = Prop("integer", "Rows (default 30).");
        p["severity"] = Prop("string", "'all' (default), 'warning' (warnings+errors) or 'error'.");
        tools.push_back(Tool("log_top",
                             "Most frequent message templates (Drain clustering, <*> = variable part) "
                             "with count, % and first line. Ids work with log_template_lines under the "
                             "same scope arguments.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["id"] = Prop("integer", "Template id from log_top / log_anomalies.");
        p["n"] = Prop("integer", "Max lines (default 50).");
        tools.push_back(Tool("log_template_lines",
                             "The lines belonging to one message template, chronological.",
                             std::move(p), {"id"}));
    }
    {
        Json p = Json::object();
        p["page"] = Prop("integer", "0-based page (default 0).");
        p["pageSize"] = Prop("integer", "Lines per page (default 100, max 1000).");
        p["around"] = Prop("integer", "Show lines around this source line number instead of a page.");
        p["context"] = Prop("integer", "Lines before/after 'around' (default 20).");
        p["src"] = Prop("integer", "Source index for 'around' when several files are merged (default 0).");
        tools.push_back(Tool("log_window",
                             "Read log lines (markup stripped): a page of the scoped log, or the "
                             "context around a line number. Use from/to/thread/filter to narrow.",
                             std::move(p), {}));
    }
    {
        Json p = Json::object();
        p["query"] = Prop("string", "Pattern: regex by default (case-insensitive), or a glob with glob=true.");
        p["glob"] = Prop("boolean", "Treat 'query' as a glob (*, ?) like LogView's glob toggle.");
        p["caseSensitive"] = Prop("boolean", "Case-sensitive match (default false).");
        p["offset"] = Prop("integer", "Skip this many hits (paging; see nextOffset).");
        p["n"] = Prop("integer", "Hits returned (default 50, max 500).");
        tools.push_back(Tool("log_find",
                             "LogView's find-all on one log: count of matching lines, hits per thread, "
                             "first/last hit and a page of hits (markup stripped). Combine with "
                             "from/to/thread/filter to scope.",
                             std::move(p), {"query"}));
    }
    {
        Json p = Json::object();
        p["query"] = Prop("string", "Pattern: regex by default (case-insensitive), or a glob with glob=true.");
        p["glob"] = Prop("boolean", "Treat 'query' as a glob.");
        p["caseSensitive"] = Prop("boolean", "Case-sensitive match (default false).");
        p["n"] = Prop("integer", "Max files listed (default 50).");
        tools.push_back(Tool("log_find_in_files",
                             "LogView's find in files: recursively scan a folder's logs "
                             "(.log/.ulf/.trc/.txt) and list the files with matching lines and their "
                             "counts, most matches first. 'path' must be a folder.",
                             std::move(p), {"query"}, false));
    }
    {
        Json p = Json::object();
        p["n"] = Prop("integer", "Max files (default 30).");
        Json t = Tool("log_list",
                      "List the log files in a folder, newest first, with family, size and "
                      "modification time (e.g. a build-server log folder).",
                      std::move(p), {}, false);
        tools.push_back(std::move(t));
    }
    return tools;
}

Json TextResult(const std::string& text, bool isError = false) {
    Json c = Json::object();
    c["type"] = "text";
    c["text"] = text;
    Json r = Json::object();
    r["content"] = Json::array();
    r["content"].push_back(std::move(c));
    if (isError) r["isError"] = true;
    return r;
}

Json ListFolder(const Json& args) {
    std::string path = args.find("path") ? args.find("path")->str() : "";
    fs::path p(W(path));
    std::error_code ec;
    if (!fs::is_directory(p, ec)) return TextResult("not a folder: " + path, true);
    struct F { fs::path p; fs::file_time_type t; uintmax_t sz; };
    std::vector<F> files;
    for (const auto& e : fs::directory_iterator(p, ec)) {
        std::error_code ec2;
        if (!e.is_regular_file(ec2)) continue;
        files.push_back({e.path(), e.last_write_time(ec2), e.file_size(ec2)});
    }
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return a.t > b.t; });
    size_t n = Num(args, "n", 30);
    Json arr = Json::array();
    for (size_t i = 0; i < files.size() && i < n; ++i) {
        Json f = Json::object();
        f["name"] = N(files[i].p.filename().wstring());
        f["family"] = N(FamilyKey(files[i].p.filename().wstring()));
        f["bytes"] = (uint64_t)files[i].sz;
        // Local wall-clock time, matching the timestamps inside the logs.
        auto st = std::chrono::clock_cast<std::chrono::system_clock>(files[i].t);
        std::time_t tt = std::chrono::system_clock::to_time_t(st);
        std::tm lt{};
        localtime_s(&lt, &tt);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &lt);
        f["modified"] = buf;
        arr.push_back(std::move(f));
    }
    Json o = Json::object();
    o["folder"] = path;
    o["count"] = files.size();
    o["files"] = std::move(arr);
    return TextResult(o.dump());
}

Json CallTool(const std::string& name, const Json& args) {
    if (name == "log_list") return ListFolder(args);
    auto flag = [&](const char* k) { return args.find(k) && args.find(k)->boolean(); };
    std::string query = args.find("query") ? args.find("query")->str() : "";
    if (name == "log_find_in_files") {
        if (query.empty()) return TextResult("missing 'query'", true);
        Json r = FindInFiles(args.find("path") ? args.find("path")->str() : "", query, flag("glob"),
                             flag("caseSensitive"), Num(args, "n", 50));
        return TextResult(r.dump(), r.contains("error"));
    }
    std::string err;
    auto L = Get(args, err);
    if (!L) return TextResult(err, true);
    if (name == "log_overview") {
        Json r = FullReport(*L, Num(args, "top", 20));
        std::string fmt = args.find("format") ? args.find("format")->str() : "text";
        return TextResult(fmt == "json" ? r.dump() : RenderText(r));
    }
    if (name == "log_tests") {
        Json t = Tests(*L, Num(args, "max", 50));
        return TextResult(t.isNull() ? "no unit-test results in this log" : t.dump());
    }
    if (name == "log_anomalies") return TextResult(Anomalies(*L, Num(args, "n", 30)).dump());
    if (name == "log_operations") {
        Json t = Operations(*L, Num(args, "n", 5));
        return TextResult(t.isNull() ? "no start/end operations or unit tests found in this log" : t.dump());
    }
    if (name == "log_top") {
        std::string sv = args.find("severity") ? args.find("severity")->str() : "all";
        int minSev = sv == "error" ? 2 : sv == "warning" ? 1 : 0;
        return TextResult(Top(*L, Num(args, "n", 30), minSev).dump());
    }
    if (name == "log_template_lines") {
        const Json* id = args.find("id");
        if (!id) return TextResult("missing 'id'", true);
        return TextResult(TemplateLines(*L, (int32_t)id->integer(-1), Num(args, "n", 50)).dump());
    }
    if (name == "log_find") {
        if (query.empty()) return TextResult("missing 'query'", true);
        Json r = Find(*L, query, flag("glob"), flag("caseSensitive"), Num(args, "offset", 0),
                      std::min<size_t>(Num(args, "n", 50), 500));
        return TextResult(r.dump(), r.contains("error"));
    }
    if (name == "log_window") {
        const Json* around = args.find("around");
        return TextResult(Window(*L, Num(args, "page", 0), std::min<size_t>(Num(args, "pageSize", 100), 1000),
                                 around ? around->integer(-1) : -1, Num(args, "context", 20),
                                 (uint32_t)Num(args, "src", 0))
                              .dump());
    }
    return TextResult("unknown tool: " + name, true);
}

void Send(const Json& msg) {
    std::string s = msg.dump();
    s += '\n';
    std::fwrite(s.data(), 1, s.size(), stdout);
    std::fflush(stdout);
}

Json Reply(const Json& id, Json result) {
    Json r = Json::object();
    r["jsonrpc"] = "2.0";
    r["id"] = id;
    r["result"] = std::move(result);
    return r;
}

Json Error(const Json& id, int code, const std::string& message) {
    Json e = Json::object();
    e["code"] = code;
    e["message"] = message;
    Json r = Json::object();
    r["jsonrpc"] = "2.0";
    r["id"] = id;
    r["error"] = std::move(e);
    return r;
}

}  // namespace

int RunMcp() {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::string perr;
        Json msg = Json::parse(line, &perr);
        if (!perr.empty() || !msg.isObject()) {
            Send(Error(Json(), -32700, "parse error: " + perr));
            continue;
        }
        const Json* id = msg.find("id");
        std::string method = msg.find("method") ? msg.find("method")->str() : "";
        if (!id) continue;  // notification (notifications/initialized, cancelled, …)
        const Json* params = msg.find("params");
        Json noArgs = Json::object();
        try {
            if (method == "initialize") {
                Json r = Json::object();
                std::string ver = "2025-06-18";
                if (params && params->find("protocolVersion")) ver = params->find("protocolVersion")->str(ver);
                r["protocolVersion"] = ver;
                r["capabilities"] = Json::object();
                r["capabilities"]["tools"] = Json::object();
                r["serverInfo"] = Json::object();
                r["serverInfo"]["name"] = "logview";
                r["serverInfo"]["version"] = kVersion;
                r["instructions"] =
                    "Log analysis from LogViewNG's parsers (Pegasus, EVOware, FluentControl .ulf/.zlf, "
                    "FlowPilot/Director, Zed, BioNex, BuildMonitor, Nimbra, Apache access/error, nginx error, IIS W3C, syslog, JSON lines, logfmt, Android logcat, Windows .evtx, generic timestamped text; .gz and UTF-16 too). Call log_overview first on any log you would "
                    "otherwise grep; then narrow with log_window / log_template_lines. Parsed logs are "
                    "cached, so repeated calls on the same file are fast.";
                Send(Reply(*id, std::move(r)));
            } else if (method == "ping") {
                Send(Reply(*id, Json::object()));
            } else if (method == "tools/list") {
                Json r = Json::object();
                r["tools"] = ToolList();
                Send(Reply(*id, std::move(r)));
            } else if (method == "tools/call") {
                std::string name = params && params->find("name") ? params->find("name")->str() : "";
                const Json* args = params ? params->find("arguments") : nullptr;
                Send(Reply(*id, CallTool(name, args ? *args : noArgs)));
            } else {
                Send(Error(*id, -32601, "method not found: " + method));
            }
        } catch (const std::exception& e) {
            Send(Reply(*id, TextResult(std::string("internal error: ") + e.what(), true)));
        }
    }
    return 0;
}

}  // namespace lv::report
