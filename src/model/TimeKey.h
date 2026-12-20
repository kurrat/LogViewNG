// Packs a textual timestamp into a single monotonically-sortable integer so the
// multi-source merge can order lines from different files by time. Header-only.
#pragma once

#include <cstdint>
#include <string_view>

namespace lv {

// Pack date/time fields into the sortable key. Mixed-radix but monotonic, and
// each unit's delta is constant (1 s == 1000, 1 min == 60000, …) as long as the
// fields stay within their natural ranges — so time arithmetic on the key works.
inline uint64_t PackTsKey(uint64_t Y, uint64_t M, uint64_t D, uint64_t h, uint64_t m,
                          uint64_t s, uint64_t ms) {
    return ((((((Y * 13 + M) * 32 + D) * 24 + h) * 60 + m) * 60 + s) * 1000 + ms);
}

struct TsParts { uint64_t Y, M, D, h, m, s, ms; };

inline TsParts UnpackTsKey(uint64_t k) {
    TsParts p{};
    p.ms = k % 1000; k /= 1000;
    p.s = k % 60;     k /= 60;
    p.m = k % 60;     k /= 60;
    p.h = k % 24;     k /= 24;
    p.D = k % 32;     k /= 32;
    p.M = k % 13;     k /= 13;
    p.Y = k;
    return p;
}

// True if a packed key lands in a sane calendar range. ParseTsKey blindly grabs
// the first numeric groups it sees, so a message digit run, or a tail chunk read
// without its file's date header (e.g. EVOware, whose date lives only in the head
// line), can pack into an absurd key — a tiny year (a bare "hh:mm:ss" → Y=hh) or a
// gigantic one (a long id → Y=999999). Such keys must not be used to size a
// file's time span or the "related logs" overlap window, or they pull in months
// of unrelated logs. Real logs here are dated ~2018+, so [2000,2200] is generous.
inline bool PlausibleTsKey(uint64_t k) {
    TsParts p = UnpackTsKey(k);
    return p.Y >= 2000 && p.Y <= 2200 && p.M >= 1 && p.M <= 12 && p.D >= 1 && p.D <= 31;
}

// Wall-clock milliseconds since 1970-01-01 for a packed key. The key itself is
// only linear within a month, so differences across a month boundary must go
// through the calendar (civil-day number) — use TsSpanMs for durations.
inline int64_t TsKeyToMs(uint64_t k) {
    TsParts p = UnpackTsKey(k);
    int64_t y = (int64_t)p.Y - (p.M <= 2);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned mm = (unsigned)p.M, dd = (unsigned)p.D;
    const unsigned doy = (153 * (mm + (mm > 2 ? -3 : 9)) + 2) / 5 + dd - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days = era * 146097 + (int64_t)doe - 719468;
    return ((days * 24 + (int64_t)p.h) * 60 + (int64_t)p.m) * 60000 + (int64_t)p.s * 1000 +
           (int64_t)p.ms;
}
// Milliseconds from key a to key b (negative if b is earlier).
inline int64_t TsSpanMs(uint64_t a, uint64_t b) { return TsKeyToMs(b) - TsKeyToMs(a); }

// Scan up to 7 numeric groups (Y, M, D, h, m, s, ms) in order and pack them into
// a sortable uint64_t. This works uniformly across all supported formats because
// they differ only in their separators:
//   Pegasus          2026.05.28-20:40:10.132
//   Fluent / Director 2026-05-28 20:40:10.132
// Older Pegasus/Audit logs put the day first (05.09.2018-18:07:07), so when the
// first group looks like a day (<=31) and the third like a year (>31), treat it as
// dd.mm.yyyy and swap to year-first before packing — otherwise the year lands at 5,
// the key is implausible, and merge / go-to-time / related-logs all skip the line.
// All sample timestamps carry a full date + millisecond. Returns 0 when the
// string holds no digits (e.g. a continuation line) — the caller substitutes the
// previous line's key so such lines stay next to their parent.
inline uint64_t ParseTsKey(std::string_view ts) {
    uint32_t parts[7] = {0, 0, 0, 0, 0, 0, 0};
    int n = 0;
    size_t i = 0;
    while (i < ts.size() && n < 7) {
        unsigned char c = (unsigned char)ts[i];
        if (c >= '0' && c <= '9') {
            uint32_t v = 0;
            while (i < ts.size() && ts[i] >= '0' && ts[i] <= '9') {
                v = v * 10 + (uint32_t)(ts[i] - '0');
                ++i;
            }
            parts[n++] = v;
        } else {
            ++i;
        }
    }
    if (n == 0) return 0;
    uint32_t Y = parts[0], D = parts[2];
    if (Y <= 31 && D > 31) { Y = parts[2]; D = parts[0]; }  // dd.mm.yyyy -> yyyy.mm.dd
    return PackTsKey(Y, parts[1], D, parts[3], parts[4], parts[5], parts[6]);
}

}  // namespace lv
