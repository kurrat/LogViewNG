// In-memory store of a parsed log. Contiguous arrays + a single text pool keep
// it cache-friendly and fast to scroll (replaces the legacy per-line linked
// list and the DataStore collections).
#pragma once

#include <cstdint>
#include <functional>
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
    uint32_t srcFileId = 0;     // source (merged file) this line came from
    uint64_t tsKey = 0;         // packed timestamp for chronological merge order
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

    // ---- source axis (multi-file merge) --------------------------------
    // A source mirrors a Thread: it is interned by path, counts its lines, and
    // carries a visibility flag. The "current" source is stamped onto every
    // subsequent addLine() so parsers stay untouched (the id is model state set
    // before each feed()). When >1 source is loaded the model is "merged" and
    // visible_ is kept sorted chronologically.
    struct Source { std::string path; std::string name; uint32_t count = 0; bool visible = true; };
    const std::vector<Source>& sources() const { return sources_; }
    uint32_t internSource(std::string_view path);  // returns id; name = filename leaf
    void setSourceVisible(uint32_t id, bool v) { if (id < sources_.size()) sources_[id].visible = v; }
    void setCurrentSource(uint32_t id) { currentSourceId_ = id; lastTsKey_ = 0; }
    void setMerged(bool m) { merged_ = m; }
    bool merged() const { return merged_; }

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
    // Largest source line number across *all* lines. In a merged view each source
    // restarts numbering at 1, so the last appended line is not necessarily the
    // highest-numbered one — the line-number column must be sized from this.
    uint32_t maxSrcLineNo() const { return maxSrcLineNo_; }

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

    // Optional line predicate ANDed into the filter (the toolbar's "filter by
    // search", incl. the query builder's thread/tag conditions). Applies to applyFilter() *and* filterNewLines(), so a
    // follow-tail view keeps extending live with matching lines only. Pass an
    // empty function to clear. Survives clear()/reloads — the host owns it.
    void setTextFilter(std::function<bool(const LogLine&)> f) { textFilter_ = std::move(f); }
    bool hasTextFilter() const { return (bool)textFilter_; }

    // Bumped by clear() and applyFilter() (i.e. any load/reload/re-filter that
    // rebuilds visible_ from scratch) but not by filterNewLines() (ordinary
    // follow-tail growth). Lets a caller that captured row indices from
    // visible() — e.g. a background find-all snapshot — tell whether those
    // indices still mean anything by the time it's done.
    uint64_t generation() const { return gen_; }

private:
    uint16_t internStyle(std::string_view upperName);
    bool passesFilter(const LogLine& l, bool tagFilterActive) const;
    bool mergeLess(uint32_t a, uint32_t b) const;  // chronological total order

    std::string pool_;
    std::vector<LogLine> lines_;

    std::vector<Thread> threads_;
    std::unordered_map<std::string, uint32_t> threadIndex_;

    std::vector<Source> sources_;
    std::unordered_map<std::string, uint32_t> sourceIndex_;
    uint32_t currentSourceId_ = 0;
    uint64_t lastTsKey_ = 0;     // last non-zero ts key (for continuation lines)
    bool merged_ = false;

    std::vector<StyleInfo> styleInfo_;
    std::unordered_map<std::string, uint16_t> styleIndex_;
    std::vector<uint16_t> styleSetPool_;

    std::vector<uint32_t> visible_;
    std::function<bool(const LogLine&)> textFilter_;  // see setTextFilter
    uint32_t maxLineLen_ = 0;
    uint32_t maxSrcLineNo_ = 1;
    uint64_t gen_ = 0;
};

}  // namespace lv
