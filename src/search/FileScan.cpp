#include "search/FileScan.h"

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "io/Decode.h"
#include "io/Zip.h"
#include "search/Search.h"

namespace lv {

namespace fs = std::filesystem;

namespace {

bool IsScannableExt(const fs::path& p, bool includeZlf) {
    std::wstring ext = p.extension().wstring();
    for (auto& c : ext) c = (wchar_t)towlower(c);
    return ext == L".log" || ext == L".ulf" || ext == L".trc" || ext == L".txt" ||
           ext == L".jsonl" || (includeZlf && (ext == L".zlf" || ext == L".gz"));  // .zlf = a zipped (rotated) log; inflated first
}

// Count the lines of `content` that match. `content` is already decompressed.
// Bails out (returning what it has) if `abort` is raised, so a stop request is
// honored mid-file — a single huge log otherwise keeps a worker busy for
// seconds after the user clicked stop.
int CountMatches(const std::string& content, const Searcher& s, const std::atomic<bool>& abort) {
    int hits = 0;
    size_t p = 0;
    int sinceCheck = 0;
    std::string_view all(content);
    while (p < content.size()) {
        if (++sinceCheck >= 4096) { sinceCheck = 0; if (abort) return hits; }
        size_t nl = content.find('\n', p);
        std::string_view line = all.substr(p, (nl == std::string::npos ? content.size() : nl) - p);
        if (s.matches(line)) ++hits;
        p = (nl == std::string::npos) ? content.size() : nl + 1;
    }
    return hits;
}

}  // namespace

void ScanFolder(const fs::path& root, const Searcher& s,
                const std::function<void(const fs::path&, int)>& onMatch,
                const std::function<void(int)>& onProgress,
                const std::atomic<bool>& abort, bool includeZlf) {
    if (!s.ok()) return;

    // Phase 1: gather candidate files. The directory walk is cheap (metadata
    // only) and inherently serial, so we do it up front, then fan the expensive
    // part (read + decompress + match) out across threads.
    std::vector<fs::path> files;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (abort) return;
        if (ec) { ec.clear(); continue; }
        if (!it->is_regular_file(ec)) continue;
        if (IsScannableExt(it->path(), includeZlf)) files.push_back(it->path());
    }
    // Stable assignment order (the directory walk order is filesystem-dependent).
    std::sort(files.begin(), files.end());

    // Phase 2: search the files across a CPU-bounded pool. Each worker claims the
    // next file via an atomic index; reading/inflating/matching is independent
    // per file, and the callbacks only PostMessage to the UI (thread-safe), so no
    // locking is needed. Searcher::matches is const and reentrant (regex_search /
    // the stack-only patMatch), so the shared `s` is safe to hit concurrently.
    std::atomic<size_t> next{0};
    std::atomic<int> scanned{0};

    auto worker = [&]() {
        std::string content;
        std::stringstream ss;
        for (;;) {
            if (abort) return;
            size_t i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= files.size()) return;
            const fs::path& path = files[i];

            int done = scanned.fetch_add(1, std::memory_order_relaxed) + 1;
            if (onProgress && (done % 25) == 0) onProgress(done);

            std::ifstream in(path, std::ios::binary);
            if (!in) continue;
            ss.str(std::string());
            ss.clear();
            ss << in.rdbuf();
            content = ss.str();

            // Transparently inflate a zipped (.zlf) log before searching.
            // (also a gzip, and UTF-16 text; an event log is not text: skipped)
            if (!DecodeLogBytes(content)) continue;  // corrupt zip: skip
            if (content.starts_with("ElfFile")) continue;

            int hits = CountMatches(content, s, abort);
            if (abort) return;  // don't report a partial count from an aborted file
            if (hits > 0) onMatch(path, hits);
        }
    };

    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 4;  // unknown: a sensible default
    unsigned n = (unsigned)std::min<size_t>(hw, std::max<size_t>(files.size(), 1));

    std::vector<std::thread> pool;
    pool.reserve(n > 0 ? n - 1 : 0);
    for (unsigned t = 1; t < n; ++t) pool.emplace_back(worker);
    worker();  // also use the calling (already-background) thread
    for (std::thread& th : pool) th.join();

    if (onProgress) onProgress(scanned.load());
}

}  // namespace lv
