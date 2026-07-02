// Search over the model's visible lines. Two modes: std::regex (default) and
// the ported patmatch glob. Case-insensitive by default.
#pragma once

#include <atomic>
#include <cstdint>
#include <regex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lv {

class LogModel;

enum class SearchMode { Regex, Glob };

class Searcher {
public:
    // Compile the query. After this, ok() reports whether it is usable.
    void setQuery(const std::string& text, SearchMode mode, bool caseSensitive);

    bool ok() const { return ok_; }
    bool empty() const { return text_.empty(); }
    const std::string& error() const { return error_; }

    // Test a single (raw, tag-bearing) message.
    bool matches(std::string_view msg) const;

    // Scan visible rows for the next match. `startRow` is an index into
    // model.visible(); the scan includes startRow. Returns the matching visible
    // row index, or -1 if none in the given direction.
    int findFrom(const LogModel& model, int startRow, bool forward) const;

    // All matching visible-row indices, in order.
    std::vector<uint32_t> findAll(const LogModel& model) const;

    // Same matching as findAll, but over a pre-copied message list rather than a
    // live LogModel, and cancellable. Used to run a find-all on a worker thread:
    // the caller snapshots the visible rows' text on the UI thread (so the scan
    // never touches the model, which follow-tail may be mutating concurrently),
    // then hands the copy here. `abort` is polled periodically so a huge scan can
    // be stopped promptly.
    std::vector<uint32_t> findAllIn(const std::vector<std::string>& msgs,
                                    const std::atomic<bool>& abort) const;

    // Locate the hits within an already-displayed (tag-stripped) line so the
    // canvas can mark them. Appends [startCol,endCol) ranges in UTF-16 code
    // units (the same column space the canvas/selection use). Regex mode only;
    // glob matches the whole line and yields no meaningful sub-span (returns
    // nothing). Zero-width matches are skipped.
    void matchRangesUtf16(std::string_view plain,
                          std::vector<std::pair<int, int>>& out) const;

private:
    SearchMode mode_ = SearchMode::Regex;
    bool cs_ = false;
    bool ok_ = false;
    std::string text_;
    std::string error_;
    std::regex re_;
    std::string glob_;  // uppercased when case-insensitive
};

}  // namespace lv
