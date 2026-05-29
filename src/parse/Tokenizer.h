// Inline-markup tokenizer: turns a raw log message into styled runs.
//
// This is the single source of truth for tag handling, shared by the Direct2D
// view (rendering) and the clipboard/file exporters, so screen output and
// copied output can never drift apart (a problem in the legacy viewer, which
// had separate LogListDrawItem and FormatMessage tag parsers).
#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "parse/Style.h"

namespace lv {

// Named log styles (e.g. NOTE, NOK, MARK) mapping to a ';'-separated attribute
// definition such as "color=gray;style=italic". Seeded with the legacy
// defaults; log files may add/override entries via <logstyledef>.
class StyleTable {
public:
    StyleTable();

    // name is matched case-insensitively. Returns nullptr if undefined.
    const std::string* find(std::string_view name) const;

    // Define/override a style (used for <logstyledef> and tests).
    void define(std::string_view name, std::string_view definition);

private:
    std::unordered_map<std::string, std::string> defs_;  // UPPERCASE name -> def
};

class Tokenizer {
public:
    explicit Tokenizer(const StyleTable& styles) : styles_(styles) {}

    // Split `msg` into styled runs (appended to `out`). If `stylesUsed` is
    // non-null, the UPPERCASE names of every recognised named style tag
    // encountered are appended (deduplication is the caller's job) — used to
    // build the per-line style set for tag filtering.
    void tokenize(std::string_view msg,
                  std::vector<Run>& out,
                  std::vector<std::string>* stylesUsed = nullptr) const;

private:
    const StyleTable& styles_;
};

}  // namespace lv
