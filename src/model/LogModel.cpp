#include "model/LogModel.h"

#include <algorithm>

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
    maxLineLen_ = 0;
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
    l.srcLineNo = srcLineNo;
    l.hasCrc = hasCrc;
    l.crcOk = crcOk;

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
    if (msg.size() > maxLineLen_) maxLineLen_ = static_cast<uint32_t>(msg.size());

    lines_.push_back(l);
}

bool LogModel::passesFilter(const LogLine& l, bool tagFilterActive) const {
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
    return true;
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
}

void LogModel::filterNewLines(size_t fromIndex) {
    bool tagFilterActive = false;
    for (const auto& s : styleInfo_)
        if (!s.visible) { tagFilterActive = true; break; }

    for (uint32_t i = (uint32_t)fromIndex; i < lines_.size(); ++i)
        if (passesFilter(lines_[i], tagFilterActive))
            visible_.push_back(i);
}

}  // namespace lv
