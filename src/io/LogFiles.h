// Log-file helpers shared by the GUI (load logs around now, rotation monitor,
// go to time) and the headless lv_report: filename families, the log-extension
// check, and user-typed time parsing. Header-only, STL + <cwctype>.
#pragma once

#include <cstdint>
#include <ctime>
#include <cwctype>
#include <filesystem>
#include <string>

#include <sys/stat.h>

#include "model/TimeKey.h"

namespace lv {

inline bool IsSep(wchar_t c) { return c == L'_' || c == L'-' || c == L' ' || c == L'.'; }

// Parse a user-typed time into a tsKey. A full timestamp (>=6 groups, or a
// 4-digit leading year) is taken as Y/M/D/h/m/s/ms; a short time-only entry
// (e.g. "20:40:10") borrows Y/M/D from `refKey` (what the user is looking at).
inline uint64_t ParseUserTime(const std::wstring& text, uint64_t refKey) {
    uint64_t g[7] = {0, 0, 0, 0, 0, 0, 0};
    int n = 0, firstLen = 0;
    for (size_t i = 0; i < text.size() && n < 7;) {
        if (iswdigit(text[i])) {
            uint64_t v = 0;
            int len = 0;
            while (i < text.size() && iswdigit(text[i])) {
                v = v * 10 + (uint64_t)(text[i] - L'0');
                ++i;
                ++len;
            }
            if (n == 0) firstLen = len;
            g[n++] = v;
        } else {
            ++i;
        }
    }
    if (n == 0) return 0;
    if (n >= 6 || firstLen >= 4) return PackTsKey(g[0], g[1], g[2], g[3], g[4], g[5], g[6]);
    TsParts p = UnpackTsKey(refKey);  // time-only: keep the reference date
    return PackTsKey(p.Y, p.M, p.D, g[0], g[1], g[2], g[3]);
}

// Reduce a log filename to its "family": the stem with the trailing date/sequence
// token removed, so e.g. "Pegasus_2026.05.28-20.40.10#001.log",
// "Audit_2026.05.28.log" and "DataStore_2026.05.28.log" group as pegasus / audit
// / datastore. The variable token starts at the first long (>=4) digit run or at
// a separator immediately followed by a digit (so "Net2CAN_A" keeps its inner 2).
inline std::wstring FamilyKey(const std::wstring& filename) {
    std::wstring stem = std::filesystem::path(filename).stem().wstring();
    size_t cut = stem.size();
    for (size_t i = 0; i < stem.size(); ++i) {
        if (iswdigit(stem[i])) {
            size_t j = i;
            while (j < stem.size() && iswdigit(stem[j])) ++j;
            if (j - i >= 4) { cut = i; break; }  // a date/year -> token start
            i = j - 1;                            // skip a short run (e.g. the 2 in Net2CAN)
        } else if (IsSep(stem[i])) {
            size_t j = i;
            while (j < stem.size() && IsSep(stem[j])) ++j;
            if (j < stem.size() && iswdigit(stem[j])) { cut = i; break; }
        }
    }
    std::wstring key = stem.substr(0, cut);
    while (!key.empty() && IsSep(key.back())) key.pop_back();
    for (wchar_t& c : key) c = (wchar_t)towlower(c);
    return key.empty() ? stem : key;
}

inline bool IsLogExtension(const std::wstring& ext) {
    std::wstring e;
    for (wchar_t c : ext) e += (wchar_t)towlower(c);
    return e == L".log" || e == L".ulf" || e == L".trc" || e == L".txt" || e == L".jsonl" ||
           e == L".evtx";
}

// The local date `path` was last written (a log with times but no dates is
// dated from it, ILogParser::setFileDate). False when the file cannot be read.
inline bool FileLocalDate(const std::wstring& path, int& year, int& month, int& day) {
    struct _stat64 st;
    if (_wstat64(path.c_str(), &st) != 0) return false;
    std::tm tm{};
    if (localtime_s(&tm, &st.st_mtime) != 0) return false;
    year = tm.tm_year + 1900;
    month = tm.tm_mon + 1;
    day = tm.tm_mday;
    return true;
}

}  // namespace lv
