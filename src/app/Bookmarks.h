// Bookmarks: troubleshooting snapshots. A bookmark records the set of loaded
// log files plus the scroll position, character-granular selection, search
// term, and thread/tag/source filters, so clicking it later restores that exact
// view. Persisted as one JSON file per bookmark under
//   %LOCALAPPDATA%\Tecan\LogView\bookmarks\<id>.json
// (one file each so "export" is a plain copy and one corrupt file never takes
// down the rest). Line positions are stored by *identity* (source path +
// source line number + packed timestamp), not by volatile row index, so a
// bookmark survives the log growing, rotating, or being re-merged.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "search/Search.h"  // SearchMode

namespace lv {

// Availability of a bookmark's source files, computed at runtime (not stored).
enum class BmAvail { Unknown, Green, Yellow, Red };  // all / some / none present

// One source log referenced by a bookmark.
struct BmSource {
    std::wstring path;
    unsigned long long size = 0;   // bytes at capture time (for "changed?" hints)
    long long          mtime = 0;  // FILETIME as int64 at capture time
    bool present = false;          // filled by RefreshAvailability()
};

// A stable pointer to a single log line. srcLineNo is exact for the file it came
// from; tsKey is the robust fallback when lines shifted (merge/growth). col is
// the message-area UTF-16 column (used only by the selection anchors).
struct BmAnchor {
    std::wstring srcPath;
    uint32_t     srcLineNo = 0;
    uint64_t     tsKey = 0;
    int          col = 0;
    bool         valid = false;
};

struct Bookmark {
    std::string  id;            // "bm_YYYYMMDD_HHMMSS_mmm"; also the file stem + sort key
    std::wstring name;
    std::wstring description;
    std::string  created;       // "YYYY-MM-DD HH:MM:SS" for display
    std::vector<BmSource> sources;

    BmAnchor top;               // first visible line (scroll position)
    bool     hasSelection = false;
    BmAnchor selA, selB;        // selection anchor + caret

    std::string searchTerm;
    SearchMode  searchMode = SearchMode::Regex;
    bool        searchCase = false;

    // We store the *unchecked* sets so the common "everything checked" case is an
    // empty list (compact + forward-compatible as new threads/tags appear).
    std::vector<std::string>  hiddenSources;  // by source path (UTF-8)
    std::vector<std::string>  hiddenThreads;  // by thread name
    std::vector<std::string>  hiddenTags;     // by style/tag name

    BmAvail avail = BmAvail::Unknown;  // runtime only

    std::string ToJson() const;                 // pretty JSON for the .json file
    static bool FromJson(const std::string& s, Bookmark& out);  // false on parse error
};

class BookmarkStore {
public:
    bool Load();                 // enumerate + parse the bookmarks folder
    std::vector<Bookmark>& items() { return items_; }
    const std::vector<Bookmark>& items() const { return items_; }

    // Add (assigns id+created if empty), persist, return a reference to the stored
    // copy. Save errors are swallowed (best-effort persistence).
    Bookmark& add(Bookmark b);
    bool saveOne(const Bookmark& b) const;  // atomic write of one file
    void remove(const std::string& id);     // also deletes the file
    void clear();                           // deletes every bm_*.json
    int  pruneNonGreen();                   // drop Yellow + Red; returns # removed
    Bookmark* find(const std::string& id);

    // Stat every source of every bookmark: set per-source .present + each
    // bookmark's .avail. Safe to call off the UI thread (touches only items_).
    void RefreshAvailability();

    static std::wstring FolderPath();  // %LOCALAPPDATA%\Tecan\LogView\bookmarks
    static std::wstring FilePath(const std::string& id);

private:
    std::vector<Bookmark> items_;
};

}  // namespace lv
