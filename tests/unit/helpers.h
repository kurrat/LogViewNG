// Shared helpers for the unit tests: parse a text as the app does and read the
// result line by line.
#pragma once

#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>

#include "model/LogModel.h"
#include "model/TimeKey.h"
#include "parse/Detect.h"

namespace lvt {

// A made-up log from tests/samples/ (LV_SAMPLES_DIR is set by CMake).
inline std::string Sample(const char* name) {
    std::ifstream in(std::string(LV_SAMPLES_DIR) + "/" + name, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return std::move(ss).str();
}

// `text` with Unix (LF) or Windows (CRLF) line endings, whichever it has now.
inline std::string WithLineEndings(std::string_view text, bool crlf) {
    std::string out;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n' && crlf) out += '\r';
        out += c;
    }
    return out;
}

struct Parsed {
    lv::LogModel model;
    std::string format;

    size_t size() const { return model.lineCount(); }
    std::string thread(size_t i) const {
        return std::string(model.threadName(model.line(i).threadId));
    }
    std::string ts(size_t i) const { return std::string(model.ts(model.line(i))); }
    // The message as stored: still with its markup tags.
    std::string msg(size_t i) const { return std::string(model.msg(model.line(i))); }
    // The line's first named style ("ERROR", "WARNING", ...), "" when it has none:
    // what the severity of a line is read from.
    std::string style(size_t i) const {
        auto [ids, n] = model.lineStyles(model.line(i));
        return n ? model.styleList()[ids[0]].name : std::string();
    }
};

// Detect the format and parse `text` whole. `fileDate` = {y, m, d} dates a
// format without dates (Nimbra), as the app does from the file.
inline std::unique_ptr<Parsed> Parse(std::string_view text, const int* fileDate = nullptr) {
    auto p = std::make_unique<Parsed>();
    auto parser = lv::MakeParser(text);
    parser->reset();
    if (fileDate) parser->setFileDate(fileDate[0], fileDate[1], fileDate[2]);
    parser->feed(text, p->model, /*final=*/true);
    p->model.applyFilter();
    p->format = parser->name();
    return p;
}

// Parse `text` fed in two parts, cut at byte `split`, as follow-tail does.
inline std::unique_ptr<Parsed> ParseSplit(std::string_view text, size_t split) {
    auto p = std::make_unique<Parsed>();
    auto parser = lv::MakeParser(text);
    parser->reset();
    size_t used = parser->feed(text.substr(0, split), p->model, /*final=*/false);
    parser->feed(text.substr(used), p->model, /*final=*/true);
    p->model.applyFilter();
    p->format = parser->name();
    return p;
}

}  // namespace lvt
