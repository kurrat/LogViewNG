#include "io/LogTimeRange.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "io/LogFiles.h"
#include "io/Zip.h"
#include "model/LogModel.h"
#include "model/TimeKey.h"
#include "parse/Detect.h"

namespace lv {

namespace {

constexpr size_t kHeadBytes = 64 * 1024;
constexpr size_t kTailBytes = 256 * 1024;

// Parse a chunk and report its first and last non-zero tsKey. The throwaway
// model interns no source, so addLine stamps tsKeys straight from the timestamp
// text (continuation lines inherit the previous key, as in the real model).
// `whole` names the file when the chunk is all of it: a format without dates
// (ILogParser::datedByFile) is then dated from the file.
bool ChunkKeys(std::string_view chunk, uint64_t& first, uint64_t& last,
               const std::wstring* whole = nullptr) {
    if (chunk.empty()) return false;
    LogModel m;
    auto p = MakeParser(chunk);
    if (!p) return false;
    p->reset();
    if (int y, mo, d; whole && FileLocalDate(*whole, y, mo, d)) p->setFileDate(y, mo, d);
    p->feed(chunk, m, /*final=*/true);
    if (m.lineCount() == 0) return false;
    // Only trust plausibly-dated keys: a chunk parsed without its file's date
    // header (notably an EVOware tail) yields garbage keys that would otherwise
    // become a wildly wrong span.
    first = last = 0;
    for (size_t i = 0; i < m.lineCount(); ++i)
        if (PlausibleTsKey(m.line(i).tsKey)) { first = m.line(i).tsKey; break; }
    for (size_t i = m.lineCount(); i-- > 0;)
        if (PlausibleTsKey(m.line(i).tsKey)) { last = m.line(i).tsKey; break; }
    return first != 0 || last != 0;
}

struct CacheEntry {
    uint64_t mtime = 0;
    uintmax_t size = 0;
    LogTimeRange range;
};

std::mutex g_mutex;
std::map<std::wstring, CacheEntry> g_cache;

LogTimeRange Compute(const std::wstring& path, uintmax_t size) {
    LogTimeRange r;
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    if (!in) return r;

    // Small enough to read whole (also the only correct path for zips, which we
    // must fully inflate): one parse yields both ends.
    if (size <= kHeadBytes) {
        std::string all((size_t)size, '\0');
        in.read(all.data(), (std::streamsize)size);
        all.resize((size_t)in.gcount());
        if (IsZip(all)) {
            std::string un;
            if (UnzipFirstEntry(all, un)) all = std::move(un);
        }
        uint64_t f = 0, l = 0;
        if (ChunkKeys(all, f, l, &path)) { r.valid = true; r.firstKey = f; r.lastKey = l; }
        return r;
    }

    // Read the head; if it's a zip, inflate the whole file (can't seek a stream).
    std::string head(kHeadBytes, '\0');
    in.read(head.data(), (std::streamsize)kHeadBytes);
    head.resize((size_t)in.gcount());
    if (IsZip(head)) {
        in.clear();
        in.seekg(0);
        std::string all((size_t)size, '\0');
        in.read(all.data(), (std::streamsize)size);
        all.resize((size_t)in.gcount());
        std::string un;
        if (UnzipFirstEntry(all, un)) {
            uint64_t f = 0, l = 0;
            if (ChunkKeys(un, f, l, &path)) { r.valid = true; r.firstKey = f; r.lastKey = l; }
        }
        return r;
    }

    // A format without dates is dated from the whole file (such logs are small).
    if (auto p = MakeParser(head); p && p->datedByFile()) {
        in.clear();
        in.seekg(0);
        std::string all((size_t)size, '\0');
        in.read(all.data(), (std::streamsize)size);
        all.resize((size_t)in.gcount());
        uint64_t f = 0, l = 0;
        if (ChunkKeys(all, f, l, &path)) { r.valid = true; r.firstKey = f; r.lastKey = l; }
        return r;
    }

    uint64_t hf = 0, hl = 0;
    bool okHead = ChunkKeys(head, hf, hl);

    // Read the tail and resume at the first line boundary inside it.
    std::string tail(kTailBytes, '\0');
    in.clear();
    in.seekg((std::streamoff)(size - kTailBytes));
    in.read(tail.data(), (std::streamsize)kTailBytes);
    tail.resize((size_t)in.gcount());
    std::string_view tv(tail);
    if (size_t nl = tv.find('\n'); nl != std::string_view::npos) tv.remove_prefix(nl + 1);
    uint64_t tf = 0, tl = 0;
    bool okTail = ChunkKeys(tv, tf, tl);

    if (okHead) r.firstKey = hf;
    if (okTail) {
        r.lastKey = tl;
    } else if (okHead) {
        r.lastKey = hl;  // tail unparseable: fall back to the head's last key
    }
    r.valid = okHead;
    return r;
}

}  // namespace

LogTimeRange FileTimeRange(const std::wstring& path) {
    std::error_code ec;
    std::filesystem::path p(path);
    uintmax_t size = std::filesystem::file_size(p, ec);
    if (ec) return {};
    auto wt = std::filesystem::last_write_time(p, ec);
    if (ec) return {};
    uint64_t mtime = (uint64_t)wt.time_since_epoch().count();

    {
        std::lock_guard<std::mutex> lk(g_mutex);
        auto it = g_cache.find(path);
        if (it != g_cache.end() && it->second.mtime == mtime && it->second.size == size)
            return it->second.range;
    }

    LogTimeRange r = Compute(path, size);

    {
        std::lock_guard<std::mutex> lk(g_mutex);
        g_cache[path] = CacheEntry{mtime, size, r};
    }
    return r;
}

}  // namespace lv
