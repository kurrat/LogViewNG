#include "app/Bookmarks.h"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <utility>

#include "app/DrawUtil.h"  // draw::Widen / draw::ToUtf8
#include "io/json.hpp"

namespace fs = std::filesystem;
using json::JSON;
using lv::draw::ToUtf8;
using lv::draw::Widen;

namespace lv {

namespace {

const char* ModeStr(SearchMode m) { return m == SearchMode::Glob ? "glob" : "regex"; }
SearchMode ModeFromStr(const std::string& s) {
    return s == "glob" ? SearchMode::Glob : SearchMode::Regex;
}

JSON AnchorToJson(const BmAnchor& a) {
    JSON o = JSON::Make(JSON::Class::Object);
    o["srcPath"] = ToUtf8(a.srcPath);
    o["srcLineNo"] = (long long)a.srcLineNo;
    o["tsKey"] = (long long)a.tsKey;
    o["col"] = (long long)a.col;
    return o;
}

BmAnchor AnchorFromJson(const JSON& o) {
    BmAnchor a;
    if (o.JSONType() != JSON::Class::Object) return a;
    a.srcPath = Widen(o.hasKey("srcPath") ? o.at("srcPath").ToString() : std::string());
    a.srcLineNo = (uint32_t)(o.hasKey("srcLineNo") ? o.at("srcLineNo").ToInt() : 0);
    a.tsKey = (uint64_t)(o.hasKey("tsKey") ? o.at("tsKey").ToInt() : 0);
    a.col = (int)(o.hasKey("col") ? o.at("col").ToInt() : 0);
    a.valid = !a.srcPath.empty();
    return a;
}

JSON StrArray(const std::vector<std::string>& v) {
    JSON a = JSON::Make(JSON::Class::Array);
    for (const std::string& s : v) a.append(s);
    return a;
}

void StrArrayInto(const JSON& a, std::vector<std::string>& out) {
    if (a.JSONType() != JSON::Class::Array) return;
    for (auto& e : a.ArrayRange()) out.push_back(e.ToString());
}

// Read a whole file as bytes. Returns false if it can't be opened.
bool ReadFileText(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

std::string Bookmark::ToJson() const {
    JSON root = JSON::Make(JSON::Class::Object);
    root["schema"] = (long long)1;
    root["id"] = id;
    root["name"] = ToUtf8(name);
    root["description"] = ToUtf8(description);
    root["created"] = created;

    JSON srcs = JSON::Make(JSON::Class::Array);
    for (const BmSource& s : sources) {
        JSON o = JSON::Make(JSON::Class::Object);
        o["path"] = ToUtf8(s.path);
        o["size"] = (long long)s.size;
        o["mtime"] = (long long)s.mtime;
        srcs.append(o);
    }
    root["sources"] = srcs;

    root["top"] = AnchorToJson(top);

    JSON sel = JSON::Make(JSON::Class::Object);
    sel["has"] = hasSelection;
    sel["a"] = AnchorToJson(selA);
    sel["b"] = AnchorToJson(selB);
    root["selection"] = sel;

    JSON search = JSON::Make(JSON::Class::Object);
    search["term"] = searchTerm;
    search["mode"] = std::string(ModeStr(searchMode));
    search["case"] = searchCase;
    root["search"] = search;

    JSON filter = JSON::Make(JSON::Class::Object);
    filter["hiddenSources"] = StrArray(hiddenSources);
    filter["hiddenThreads"] = StrArray(hiddenThreads);
    filter["hiddenTags"] = StrArray(hiddenTags);
    root["filter"] = filter;

    return root.dump();
}

bool Bookmark::FromJson(const std::string& s, Bookmark& out) {
    JSON root = JSON::Load(s);
    if (root.JSONType() != JSON::Class::Object || !root.hasKey("id")) return false;

    out = Bookmark{};
    out.id = root.at("id").ToString();
    if (root.hasKey("name")) out.name = Widen(root.at("name").ToString());
    if (root.hasKey("description")) out.description = Widen(root.at("description").ToString());
    if (root.hasKey("created")) out.created = root.at("created").ToString();

    if (root.hasKey("sources")) {
        const JSON& srcs = root.at("sources");
        if (srcs.JSONType() == JSON::Class::Array) {
            for (auto& e : srcs.ArrayRange()) {
                BmSource bs;
                bs.path = Widen(e.hasKey("path") ? e.at("path").ToString() : std::string());
                bs.size = (unsigned long long)(e.hasKey("size") ? e.at("size").ToInt() : 0);
                bs.mtime = e.hasKey("mtime") ? e.at("mtime").ToInt() : 0;
                if (!bs.path.empty()) out.sources.push_back(bs);
            }
        }
    }

    if (root.hasKey("top")) out.top = AnchorFromJson(root.at("top"));

    if (root.hasKey("selection")) {
        const JSON& sel = root.at("selection");
        if (sel.JSONType() == JSON::Class::Object) {
            out.hasSelection = sel.hasKey("has") && sel.at("has").ToBool();
            if (sel.hasKey("a")) out.selA = AnchorFromJson(sel.at("a"));
            if (sel.hasKey("b")) out.selB = AnchorFromJson(sel.at("b"));
        }
    }

    if (root.hasKey("search")) {
        const JSON& se = root.at("search");
        if (se.JSONType() == JSON::Class::Object) {
            if (se.hasKey("term")) out.searchTerm = se.at("term").ToString();
            if (se.hasKey("mode")) out.searchMode = ModeFromStr(se.at("mode").ToString());
            if (se.hasKey("case")) out.searchCase = se.at("case").ToBool();
        }
    }

    if (root.hasKey("filter")) {
        const JSON& f = root.at("filter");
        if (f.JSONType() == JSON::Class::Object) {
            if (f.hasKey("hiddenSources")) StrArrayInto(f.at("hiddenSources"), out.hiddenSources);
            if (f.hasKey("hiddenThreads")) StrArrayInto(f.at("hiddenThreads"), out.hiddenThreads);
            if (f.hasKey("hiddenTags")) StrArrayInto(f.at("hiddenTags"), out.hiddenTags);
        }
    }
    return true;
}

// ----------------------------------------------------------------------------

std::wstring BookmarkStore::FolderPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(buf) : std::wstring(L"C:\\");
    return base + L"\\Tecan\\LogView\\bookmarks";
}

std::wstring BookmarkStore::FilePath(const std::string& id) {
    return FolderPath() + L"\\" + Widen(id) + L".json";
}

bool BookmarkStore::Load() {
    items_.clear();
    std::error_code ec;
    fs::path dir = FolderPath();
    if (!fs::is_directory(dir, ec)) return true;  // nothing yet is fine
    std::vector<std::pair<std::string, Bookmark>> loaded;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path& p = it->path();
        if (p.extension() != L".json") continue;
        std::string text;
        if (!ReadFileText(p, text)) continue;
        Bookmark b;
        if (Bookmark::FromJson(text, b)) loaded.push_back({b.id, std::move(b)});
        // Files that fail to parse are simply skipped (robust against corruption).
    }
    // Sort by id (= creation timestamp) so the list is chronological.
    std::sort(loaded.begin(), loaded.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& pr : loaded) items_.push_back(std::move(pr.second));
    return true;
}

bool BookmarkStore::saveOne(const Bookmark& b) const {
    std::error_code ec;
    fs::path dir = FolderPath();
    fs::create_directories(dir, ec);
    std::wstring finalPath = FilePath(b.id);
    std::wstring tmpPath = finalPath + L".tmp";
    {
        std::ofstream f(fs::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!f) return false;
        std::string text = b.ToJson();
        f.write(text.data(), (std::streamsize)text.size());
        if (!f) return false;
    }
    // Atomic replace: a crash mid-write never corrupts the live file.
    return MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

Bookmark& BookmarkStore::add(Bookmark b) {
    if (b.id.empty()) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char id[64], created[32];
        wsprintfA(id, "bm_%04u%02u%02u_%02u%02u%02u_%03u", st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        wsprintfA(created, "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond);
        b.id = id;
        if (b.created.empty()) b.created = created;
    }
    saveOne(b);
    items_.push_back(std::move(b));
    return items_.back();
}

void BookmarkStore::remove(const std::string& id) {
    std::error_code ec;
    fs::remove(fs::path(FilePath(id)), ec);
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [&](const Bookmark& b) { return b.id == id; }),
                 items_.end());
}

void BookmarkStore::clear() {
    for (const Bookmark& b : items_) {
        std::error_code ec;
        fs::remove(fs::path(FilePath(b.id)), ec);
    }
    items_.clear();
}

int BookmarkStore::pruneNonGreen() {
    int removed = 0;
    for (auto it = items_.begin(); it != items_.end();) {
        if (it->avail != BmAvail::Green) {
            std::error_code ec;
            fs::remove(fs::path(FilePath(it->id)), ec);
            it = items_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}

Bookmark* BookmarkStore::find(const std::string& id) {
    for (Bookmark& b : items_)
        if (b.id == id) return &b;
    return nullptr;
}

void BookmarkStore::RefreshAvailability() {
    for (Bookmark& b : items_) {
        int present = 0;
        for (BmSource& s : b.sources) {
            WIN32_FILE_ATTRIBUTE_DATA fa;
            s.present = GetFileAttributesExW(s.path.c_str(), GetFileExInfoStandard, &fa) != 0 &&
                        !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
            if (s.present) ++present;
        }
        const int total = (int)b.sources.size();
        if (total == 0)
            b.avail = BmAvail::Red;
        else if (present == total)
            b.avail = BmAvail::Green;
        else if (present == 0)
            b.avail = BmAvail::Red;
        else
            b.avail = BmAvail::Yellow;
    }
}

}  // namespace lv
