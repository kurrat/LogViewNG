// In-memory store of a parsed log. Contiguous arrays + a single text pool keep
// it cache-friendly and fast to scroll (replaces the legacy per-line linked
// list and the DataStore collections).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "parse/Tokenizer.h"

namespace lv {

// A single log record. Text fields are (offset,length) spans into LogModel's
// shared text pool to avoid per-line heap allocations.
struct LogLine {
    uint32_t threadId = 0;
    uint32_t srcLineNo = 0;     // 1-based line number in the source file
    uint32_t tsOff = 0, tsLen = 0;     // timestamp text
    uint32_t msgOff = 0, msgLen = 0;   // raw message text (still contains tags)
    uint32_t styleOff = 0;             // into styleSetPool_
    uint16_t styleCount = 0;
    bool hasCrc = false;
    bool crcOk = false;
};

class LogModel {
public:
    StyleTable styles;  // defaults + any <logstyledef> additions

    // ---- building API (used by parsers) -------------------------------
    uint32_t internThread(std::string_view key);
    void setThreadName(uint32_t threadId, std::string_view name);
    void addLine(uint32_t threadId, uint32_t srcLineNo,
                 std::string_view ts, std::string_view msg,
                 bool hasCrc, bool crcOk,
                 const std::vector<std::string>& styleNamesUsed);
    void clear();

    // ---- queries -------------------------------------------------------
    size_t lineCount() const { return lines_.size(); }
    const LogLine& line(size_t i) const { return lines_[i]; }

    std::string_view text(uint32_t off, uint32_t len) const {
        return std::string_view(pool_).substr(off, len);
    }
    std::string_view msg(const LogLine& l) const { return text(l.msgOff, l.msgLen); }
    std::string_view ts(const LogLine& l) const { return text(l.tsOff, l.tsLen); }

    struct Thread { std::string key; std::string name; uint32_t count = 0; bool visible = true; };
    struct StyleInfo { std::string name; uint32_t count = 0; bool visible = true; };

    const std::vector<Thread>& threads() const { return threads_; }
    const std::vector<StyleInfo>& styleList() const { return styleInfo_; }
    std::string_view threadName(uint32_t id) const { return threads_[id].name; }

    // The recognised style ids carried by a line (for tag filtering).
    std::pair<const uint16_t*, uint16_t> lineStyles(const LogLine& l) const {
        return {styleSetPool_.data() + l.styleOff, l.styleCount};
    }

    uint32_t maxLineLength() const { return maxLineLen_; }

    // ---- filtering -----------------------------------------------------
    // Rebuilds visible_ from the current thread/style visibility flags.
    // Thread filter is include (only checked threads). Tag filter is include
    // too: if every tag is checked nothing is filtered, otherwise a line shows
    // only if it carries at least one checked tag (untagged lines are hidden
    // while a tag filter is active). Thread and tag filters combine with AND.
    void applyFilter();
    // Append lines [fromIndex, lineCount()) that pass the current filter to the
    // visible set without rescanning earlier lines (used by follow-tail).
    void filterNewLines(size_t fromIndex);
    const std::vector<uint32_t>& visible() const { return visible_; }

    void setThreadVisible(uint32_t id, bool v) { threads_[id].visible = v; }
    void setStyleVisible(uint16_t id, bool v) { styleInfo_[id].visible = v; }

private:
    uint16_t internStyle(std::string_view upperName);
    bool passesFilter(const LogLine& l, bool tagFilterActive) const;

    std::string pool_;
    std::vector<LogLine> lines_;

    std::vector<Thread> threads_;
    std::unordered_map<std::string, uint32_t> threadIndex_;

    std::vector<StyleInfo> styleInfo_;
    std::unordered_map<std::string, uint16_t> styleIndex_;
    std::vector<uint16_t> styleSetPool_;

    std::vector<uint32_t> visible_;
    uint32_t maxLineLen_ = 0;
};

}  // namespace lv
