// Determines a log file's [first, last] timestamp span (as packed tsKeys) so the
// unified view can discover which logs overlap a time range — without parsing
// the whole file: a small head chunk gives the first record, a small tail chunk
// the last. Results are cached per (path, mtime, size).
#pragma once

#include <cstdint>
#include <string>

namespace lv {

struct LogTimeRange {
    bool valid = false;
    uint64_t firstKey = 0;  // packed tsKey of the first record (see model/TimeKey.h)
    uint64_t lastKey = 0;   // packed tsKey of the last record
};

// Compute (or fetch from cache) the time span of a log file. Transparently
// inflates a zipped (.zlf) log. Returns an invalid range if no timestamps are
// found or the file can't be read.
LogTimeRange FileTimeRange(const std::wstring& path);

// True if a file's span overlaps [lo, hi] (all in tsKey units). Invalid ranges
// never overlap. tsKey deltas are linear in real time (1 min == 60000), so a
// minute window is simply windowMinutes * 60000.
inline bool RangeOverlaps(const LogTimeRange& r, uint64_t lo, uint64_t hi) {
    return r.valid && r.lastKey >= lo && r.firstKey <= hi;
}

}  // namespace lv
