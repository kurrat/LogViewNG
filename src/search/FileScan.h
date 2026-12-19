// Recursive log-file content search (the engine behind "Find in Files").
// Kept free of Win32 so it can be unit-tested; MainWindow runs it on a worker
// thread and posts each match to the UI.
#pragma once

#include <atomic>
#include <filesystem>
#include <functional>

namespace lv {

class Searcher;

// Walk `root` recursively; for every log file (.log/.ulf/.trc/.txt) with at
// least one matching line, invoke onMatch(path, matchingLineCount). onProgress
// (may be empty) is called periodically with the number of files scanned so
// far. Stops early if `abort` becomes true. `includeZlf` = false skips the
// zipped rotated logs (.zlf), the costliest files to scan (inflate first).
void ScanFolder(const std::filesystem::path& root, const Searcher& s,
                const std::function<void(const std::filesystem::path&, int)>& onMatch,
                const std::function<void(int)>& onProgress,
                const std::atomic<bool>& abort, bool includeZlf = true);

}  // namespace lv
