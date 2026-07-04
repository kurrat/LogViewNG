#include "model/LogModel.h"

#include <algorithm>
#include <filesystem>

#include "model/TimeKey.h"

namespace lv {

void LogModel::clear() {
    pool_.clear();
    lines_.clear();
    threads_.clear();
    threadIndex_.clear();
    styleInfo_.clear();
    styleIndex_.clear();
    styleSetPool_.clear();
    visible_.clear();
    sources_.clear();
    sourceIndex_.clear();
    currentSourceId_ = 0;
    lastTsKey_ = 0;
    merged_ = false;
    maxLineLen_ = 0;
    maxSrcLineNo_ = 1;
    ++gen_;
}

uint32_t LogModel::internSource(std::string_view path) {
    std::string k(path);
    auto it = sourceIndex_.find(k);
    if (it != sourceIndex_.end()) return it->second;
    uint32_t id = static_cast<uint32_t>(sources_.size());
    std::string leaf = std::filesystem::path(k).filename().string();
    sources_.push_back(Source{k, leaf.empty() ? k : leaf, 0, true});
    sourceIndex_.emplace(std::move(k), id);
    return id;
}

uint32_t LogModel::internThread(std::string_view key) {
    std::string k(key);
    auto it = threadIndex_.find(k);
    if (it != threadIndex_.end()) return it->second;
    uint32_t id = static_cast<uint32_t>(threads_.size());
    threads_.push_back(Thread{k, k, 0, true});
    threadIndex_.emplace(std::move(k), id);
    return id;
}

void LogModel::setThreadName(uint32_t id, std::string_view name) {
    if (id < threads_.size() && !name.empty())
        threads_[id].name.assign(name);
}

uint16_t LogModel::internStyle(std::string_view upperName) {
    std::string k(upperName);
    auto it = styleIndex_.find(k);
    if (it != styleIndex_.end()) return it->second;
    uint16_t id = static_cast<uint16_t>(styleInfo_.size());
    styleInfo_.push_back(StyleInfo{k, 0, true});
    styleIndex_.emplace(std::move(k), id);
    return id;
}

void LogModel::addLine(uint32_t threadId, uint32_t srcLineNo,
                       std::string_view ts, std::string_view msg,
                       bool hasCrc, bool crcOk,
                       const std::vector<std::string>& styleNamesUsed) {
    LogLine l;
    l.threadId = threadId;
    l.srcFileId = currentSourceId_;
    l.srcLineNo = srcLineNo;
    l.hasCrc = hasCrc;
    l.crcOk = crcOk;

    // Chronological key for the merge: fall back to the previous line's key on
    // continuation lines (no digits in their timestamp) so they stay adjacent.
    uint64_t key = ParseTsKey(ts);
    if (key == 0) key = lastTsKey_;
    else lastTsKey_ = key;
    l.tsKey = key;

    l.tsOff = static_cast<uint32_t>(pool_.size());
    l.tsLen = static_cast<uint32_t>(ts.size());
    pool_.append(ts);

    l.msgOff = static_cast<uint32_t>(pool_.size());
    l.msgLen = static_cast<uint32_t>(msg.size());
    pool_.append(msg);

    // Dedup the style ids carried by this line.
    l.styleOff = static_cast<uint32_t>(styleSetPool_.size());
    for (const std::string& name : styleNamesUsed) {
        uint16_t id = internStyle(name);
        bool dup = false;
        for (uint32_t i = l.styleOff; i < styleSetPool_.size(); ++i)
            if (styleSetPool_[i] == id) { dup = true; break; }
        if (!dup) {
            styleSetPool_.push_back(id);
            styleInfo_[id].count++;
        }
    }
    l.styleCount = static_cast<uint16_t>(styleSetPool_.size() - l.styleOff);

    if (threadId < threads_.size()) threads_[threadId].count++;
    if (currentSourceId_ < sources_.size()) sources_[currentSourceId_].count++;
    if (msg.size() > maxLineLen_) maxLineLen_ = static_cast<uint32_t>(msg.size());
    if (srcLineNo > maxSrcLineNo_) maxSrcLineNo_ = srcLineNo;

    lines_.push_back(l);
}

bool LogModel::passesFilter(const LogLine& l, bool tagFilterActive) const {
    if (l.srcFileId < sources_.size() && !sources_[l.srcFileId].visible) return false;
    if (!threads_[l.threadId].visible) return false;
    // Tag filter is *include*: when active (not every tag checked), a line is
    // shown only if it carries at least one checked tag. So checking just "NOK"
    // shows only NOK lines; untagged lines (styleCount == 0) are hidden while a
    // tag filter is active. When every tag is checked, nothing is filtered.
    if (tagFilterActive) {
        bool anyVisible = false;
        for (uint16_t k = 0; k < l.styleCount; ++k) {
            uint16_t id = styleSetPool_[l.styleOff + k];
            if (styleInfo_[id].visible) { anyVisible = true; break; }
        }
        if (!anyVisible) return false;
    }
    if (textFilter_ && !textFilter_(msg(l))) return false;
    return true;
}

// Total order for the merged view: by timestamp key, tie-broken by the line's
// original append index. Within one source the append index is monotonic with
// real time, so same-millisecond lines keep that file's exact order; across
// sources (separate clocks, ms resolution) the index gives a deterministic,
// reproducible order. A unique key means plain std::sort / inplace_merge are
// fully determined regardless of algorithm stability.
bool LogModel::mergeLess(uint32_t a, uint32_t b) const {
    uint64_t ka = lines_[a].tsKey, kb = lines_[b].tsKey;
    if (ka != kb) return ka < kb;
    return a < b;
}

void LogModel::applyFilter() {
    visible_.clear();
    visible_.reserve(lines_.size());

    bool tagFilterActive = false;
    for (const auto& s : styleInfo_)
        if (!s.visible) { tagFilterActive = true; break; }

    for (uint32_t i = 0; i < lines_.size(); ++i)
        if (passesFilter(lines_[i], tagFilterActive))
            visible_.push_back(i);

    if (merged_)
        std::sort(visible_.begin(), visible_.end(),
                  [this](uint32_t a, uint32_t b) { return mergeLess(a, b); });
    ++gen_;
}

void LogModel::filterNewLines(size_t fromIndex) {
    bool tagFilterActive = false;
    for (const auto& s : styleInfo_)
        if (!s.visible) { tagFilterActive = true; break; }

    size_t oldSize = visible_.size();
    for (uint32_t i = (uint32_t)fromIndex; i < lines_.size(); ++i)
        if (passesFilter(lines_[i], tagFilterActive))
            visible_.push_back(i);

    if (merged_ && visible_.size() > oldSize) {
        auto less = [this](uint32_t a, uint32_t b) { return mergeLess(a, b); };
        // The appended tail is in append order, not necessarily sorted (sources
        // are polled round-robin), so sort it, then merge the two sorted runs.
        std::sort(visible_.begin() + oldSize, visible_.end(), less);
        std::inplace_merge(visible_.begin(), visible_.begin() + oldSize,
                           visible_.end(), less);
    }
}

}  // namespace lv
