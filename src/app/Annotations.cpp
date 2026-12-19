#include "app/Annotations.h"

#include <windows.h>

#include <algorithm>
#include <ctime>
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

// Anchor (de)serialization — kept local (the bookmark unit has an equivalent
// pair, but sharing it would force io/json.hpp into the widely-included
// Bookmarks.h). The two must stay field-compatible.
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

bool ReadFileText(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

std::string Annotation::ToJson() const {
    JSON root = JSON::Make(JSON::Class::Object);
    root["schema"] = (long long)1;
    root["id"] = id;
    root["created"] = created;
    root["text"] = ToUtf8(text);
    root["description"] = ToUtf8(description);
    root["missingSince"] = (long long)missingSince;
    root["anchor"] = AnchorToJson(anchor);
    return root.dump();
}

bool Annotation::FromJson(const std::string& s, Annotation& out) {
    JSON root = JSON::Load(s);
    if (root.JSONType() != JSON::Class::Object || !root.hasKey("id")) return false;
    out = Annotation{};
    out.id = root.at("id").ToString();
    if (root.hasKey("created")) out.created = root.at("created").ToString();
    if (root.hasKey("text")) out.text = Widen(root.at("text").ToString());
    if (root.hasKey("description")) out.description = Widen(root.at("description").ToString());
    if (root.hasKey("missingSince")) out.missingSince = root.at("missingSince").ToInt();
    if (root.hasKey("anchor")) out.anchor = AnchorFromJson(root.at("anchor"));
    return out.anchor.valid;
}

// ----------------------------------------------------------------------------

std::wstring AnnotationStore::FolderPath() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    std::wstring base = (n > 0 && n < MAX_PATH) ? std::wstring(buf) : std::wstring(L"C:\\");
    return base + L"\\LogViewNG\\annotations";
}

std::wstring AnnotationStore::FilePath(const std::string& id) {
    return FolderPath() + L"\\" + Widen(id) + L".json";
}

bool AnnotationStore::Load() {
    items_.clear();
    std::error_code ec;
    fs::path dir = FolderPath();
    if (!fs::is_directory(dir, ec)) return true;  // nothing yet is fine
    std::vector<std::pair<std::string, Annotation>> loaded;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const fs::path& p = it->path();
        if (p.extension() != L".json") continue;
        std::string text;
        if (!ReadFileText(p, text)) continue;
        Annotation a;
        if (Annotation::FromJson(text, a)) loaded.push_back({a.id, std::move(a)});
        // Files that fail to parse are simply skipped (robust against corruption).
    }
    std::sort(loaded.begin(), loaded.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    for (auto& pr : loaded) items_.push_back(std::move(pr.second));
    return true;
}

bool AnnotationStore::saveOne(const Annotation& a) const {
    std::error_code ec;
    fs::path dir = FolderPath();
    fs::create_directories(dir, ec);
    std::wstring finalPath = FilePath(a.id);
    std::wstring tmpPath = finalPath + L".tmp";
    {
        std::ofstream f(fs::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!f) return false;
        std::string text = a.ToJson();
        f.write(text.data(), (std::streamsize)text.size());
        if (!f) return false;
    }
    return MoveFileExW(tmpPath.c_str(), finalPath.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
}

Annotation& AnnotationStore::add(Annotation a) {
    if (a.id.empty()) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        char id[64], created[32];
        wsprintfA(id, "an_%04u%02u%02u_%02u%02u%02u_%03u", st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        wsprintfA(created, "%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay,
                  st.wHour, st.wMinute, st.wSecond);
        a.id = id;
        if (a.created.empty()) a.created = created;
    }
    saveOne(a);
    items_.push_back(std::move(a));
    return items_.back();
}

void AnnotationStore::remove(const std::string& id) {
    std::error_code ec;
    fs::remove(fs::path(FilePath(id)), ec);
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [&](const Annotation& a) { return a.id == id; }),
                 items_.end());
}

void AnnotationStore::clear() {
    for (const Annotation& a : items_) {
        std::error_code ec;
        fs::remove(fs::path(FilePath(a.id)), ec);
    }
    items_.clear();
}

Annotation* AnnotationStore::find(const std::string& id) {
    for (Annotation& a : items_)
        if (a.id == id) return &a;
    return nullptr;
}

std::vector<std::pair<std::string, std::wstring>> AnnotationStore::SourcePaths() const {
    std::vector<std::pair<std::string, std::wstring>> out;
    out.reserve(items_.size());
    for (const Annotation& a : items_) out.emplace_back(a.id, a.anchor.srcPath);
    return out;
}

std::vector<AnnotationStore::Presence> AnnotationStore::ProbeSources(
    const std::vector<std::pair<std::string, std::wstring>>& idPaths) {
    std::vector<Presence> out;
    out.reserve(idPaths.size());
    for (const auto& [id, path] : idPaths) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        bool present = GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa) != 0 &&
                       !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
        out.push_back({id, present});
    }
    return out;
}

int AnnotationStore::ApplyPresence(const std::vector<Presence>& probe, int graceDays) {
    int removed = 0;
    long long now = (long long)std::time(nullptr);
    long long grace = (long long)graceDays * 86400;
    for (const Presence& p : probe) {
        auto it = std::find_if(items_.begin(), items_.end(),
                               [&](const Annotation& a) { return a.id == p.id; });
        if (it == items_.end()) continue;  // removed while the probe ran
        if (p.present) {
            if (it->missingSince != 0) { it->missingSince = 0; saveOne(*it); }  // log came back
        } else if (it->missingSince == 0) {
            it->missingSince = now;  // first time seen gone — start the grace clock
            saveOne(*it);
        } else if (graceDays > 0 && now - it->missingSince >= grace) {
            std::error_code ec;
            fs::remove(fs::path(FilePath(it->id)), ec);
            items_.erase(it);
            ++removed;
        }
        // else: gone, but still within the grace period (or never delete)
    }
    return removed;
}

}  // namespace lv
