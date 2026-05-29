#include "search/FileScan.h"

#include <cwctype>
#include <fstream>
#include <sstream>
#include <string>

#include "search/Search.h"

namespace lv {

namespace fs = std::filesystem;

void ScanFolder(const fs::path& root, const Searcher& s,
                const std::function<void(const fs::path&, int)>& onMatch,
                const std::function<void(int)>& onProgress,
                const std::atomic<bool>& abort) {
    if (!s.ok()) return;
    int scanned = 0;
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (abort) break;
        if (ec) { ec.clear(); continue; }
        if (!it->is_regular_file(ec)) continue;

        std::wstring ext = it->path().extension().wstring();
        for (auto& c : ext) c = (wchar_t)towlower(c);
        if (ext != L".log" && ext != L".ulf" && ext != L".trc" && ext != L".txt")
            continue;

        if (onProgress && (++scanned % 25) == 0) onProgress(scanned);

        std::ifstream in(it->path(), std::ios::binary);
        if (!in) continue;
        std::stringstream ss;
        ss << in.rdbuf();
        std::string content = ss.str();

        // Count lines that match (so the UI can show a per-file hit count).
        int hits = 0;
        size_t p = 0;
        while (p < content.size()) {
            size_t nl = content.find('\n', p);
            std::string_view line =
                std::string_view(content).substr(p, (nl == std::string::npos ? content.size() : nl) - p);
            if (s.matches(line)) ++hits;
            p = (nl == std::string::npos) ? content.size() : nl + 1;
        }
        if (hits > 0) onMatch(it->path(), hits);
    }
    if (onProgress) onProgress(scanned);
}

}  // namespace lv
