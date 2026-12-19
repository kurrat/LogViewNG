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
struct LogLine;

enum class SearchMode { Regex, Glob };

// ---- Advanced (multi-condition) queries -------------------------------------
// Built by the visual query builder. Text conditions (Contains/Regex/Glob) test
// the raw message text; field conditions (Thread/Tag) test the line's thread
// name or its tag names against a comma-separated list of glob alternatives
// ("8180, 5380", "GIO*", "ERROR,EXCEPTION"). Conditions combine as ALL (AND) or
// ANY (OR), each optionally negated. The numeric values are stored in presets.
enum class QueryOp { Contains, Regex, Glob, Thread, Tag };
inline bool IsFieldOp(QueryOp op) { return op == QueryOp::Thread || op == QueryOp::Tag; }

// A line's metadata for Thread/Tag conditions.
struct LineFields {
    std::string_view thread;  // thread display name
    std::string_view tags;    // tag (named style) names, '\n'-separated; empty = untagged
};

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

    // Test a single (raw, tag-bearing) message. Without `fields` (find-in-files
    // scans raw text, the simple search box has none) Thread/Tag conditions are
    // skipped; a query made only of them then matches nothing.
    bool matches(std::string_view msg, const LineFields* fields = nullptr) const;
    // Test a model line: message plus its thread/tag fields when the query has
    // field conditions.
    bool matchesLine(const LogModel& model, const LogLine& line) const;
    // True when the compiled query has Thread/Tag conditions (callers that
    // snapshot lines for a worker must then snapshot the fields too).
    bool usesFields() const { return usesFields_; }
    // A line's tag names joined with '\n' (the LineFields::tags format).
    static void LineTagNames(const LogModel& model, const LogLine& line, std::string& out);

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
    // `threads`/`tags` (parallel to msgs, LineFields format) are needed only
    // when usesFields(); pass null otherwise.
    std::vector<uint32_t> findAllIn(const std::vector<std::string>& msgs,
                                    const std::atomic<bool>& abort,
                                    const std::vector<std::string>* threads = nullptr,
                                    const std::vector<std::string>* tags = nullptr) const;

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
        std::vector<std::string> alts;  // Thread/Tag: glob alternatives (uppercased when !cs)
    };
    bool condMatches(const CompiledCond& c, std::string_view msg) const;
    bool fieldMatches(const CompiledCond& c, const LineFields& f) const;

    SearchMode mode_ = SearchMode::Regex;
    bool cs_ = false;
    bool ok_ = false;
    std::string text_;
    std::string error_;
    std::regex re_;
    std::string glob_;  // uppercased when case-insensitive

    bool advanced_ = false;
    bool anyMode_ = false;
    bool usesFields_ = false;
    std::vector<CompiledCond> conds_;
};

}  // namespace lv
