#include "io/LogTimeRange.h"

#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>

#include "io/Decode.h"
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
// The file's date goes to the parser (formats without a year, or without any
// date); a format dated by counting back through the whole file
// (ILogParser::datedByFile) gets it only when the chunk is all of the file (`whole`).
bool ChunkKeys(std::string_view chunk, uint64_t& first, uint64_t& last,
               const std::wstring& path, bool whole) {
    if (chunk.empty()) return false;
    LogModel m;
    auto p = MakeParser(chunk);
    if (!p) return false;
    p->reset();
    if (int y, mo, d; (whole || !p->datedByFile()) && FileLocalDate(path, y, mo, d))
        p->setFileDate(y, mo, d);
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

    // One parse of the whole file yields both ends.
    auto wholeFile = [&]() {
        in.clear();
        in.seekg(0);
        std::string all((size_t)size, '\0');
        in.read(all.data(), (std::streamsize)size);
        all.resize((size_t)in.gcount());
        uint64_t f = 0, l = 0;
        if (DecodeLogBytes(all) && ChunkKeys(all, f, l, path, /*whole=*/true)) {
            r.valid = true;
            r.firstKey = f;
            r.lastKey = l;
        }
        return r;
    };
    if (size <= kHeadBytes) return wholeFile();

    std::string head(kHeadBytes, '\0');
    in.read(head.data(), (std::streamsize)kHeadBytes);
    head.resize((size_t)in.gcount());
    // A zip or gzip must be inflated whole (a stream cannot be entered midway).
    if (IsZip(head) || IsGzip(head)) return wholeFile();

    // UTF-16: the head becomes UTF-8 here, the tail below (it has no mark).
    const TextEncoding enc = SniffEncoding(head);
    if (enc != TextEncoding::Utf8) {
        std::string utf8;
        Utf16ToUtf8(head, enc == TextEncoding::Utf16BE, utf8);
        head = std::move(utf8);
    }

    // A format without dates is dated from the whole file (such logs are small);
    // an event log is no text to cut a tail from.
    if (auto p = MakeParser(head); p && (p->datedByFile() || p->wholeFile())) return wholeFile();

    uint64_t hf = 0, hl = 0;
    bool okHead = ChunkKeys(head, hf, hl, path, /*whole=*/false);

    // Read the tail and resume at the first line boundary inside it.
    std::string tail(kTailBytes, '\0');
    in.clear();
    in.seekg((std::streamoff)((size - kTailBytes) & ~(uintmax_t)1));  // even: UTF-16 units
    in.read(tail.data(), (std::streamsize)kTailBytes);
    tail.resize((size_t)in.gcount());
    if (enc != TextEncoding::Utf8) {
        std::string utf8;
        Utf16ToUtf8(tail, enc == TextEncoding::Utf16BE, utf8);
        tail = std::move(utf8);
    }
    std::string_view tv(tail);
    if (size_t nl = tv.find('\n'); nl != std::string_view::npos) tv.remove_prefix(nl + 1);
    uint64_t tf = 0, tl = 0;
    bool okTail = ChunkKeys(tv, tf, tl, path, /*whole=*/false);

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
