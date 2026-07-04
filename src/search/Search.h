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

// ---- Advanced (multi-condition) queries -------------------------------------
// Built by the visual query builder. Each condition tests the raw message text;
// conditions combine as ALL (AND) or ANY (OR), each optionally negated.
enum class QueryOp { Contains, Regex, Glob };

struct QueryCond {
    QueryOp op = QueryOp::Contains;
    bool negate = false;         // true = the line must NOT match this condition
    bool caseSensitive = false;
    std::string text;
};

struct QuerySpec {
    bool anyMode = false;  // false = all conditions must hold; true = any suffices
    std::vector<QueryCond> conds;
};

class Searcher {
public:
    // Compile the query. After this, ok() reports whether it is usable.
    void setQuery(const std::string& text, SearchMode mode, bool caseSensitive);

    // Compile an advanced multi-condition query (replaces any simple query).
    // Conditions with empty text are skipped. ok()/error() report the first
    // regex compile failure; empty() is true when no usable condition remains.
    void setAdvanced(const QuerySpec& spec);
    bool advanced() const { return advanced_; }

    bool ok() const { return ok_; }
    bool empty() const { return advanced_ ? conds_.empty() : text_.empty(); }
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
    struct CompiledCond {
        QueryOp op = QueryOp::Contains;
        bool negate = false;
        bool cs = false;
        std::string needle;   // as typed (Contains/Glob; uppercased when !cs)
        std::regex re;        // compiled pattern (Regex only)
    };
    bool condMatches(const CompiledCond& c, std::string_view msg) const;

    SearchMode mode_ = SearchMode::Regex;
    bool cs_ = false;
    bool ok_ = false;
    std::string text_;
    std::string error_;
    std::regex re_;
    std::string glob_;  // uppercased when case-insensitive

    bool advanced_ = false;
    bool anyMode_ = false;
    std::vector<CompiledCond> conds_;
};

}  // namespace lv
