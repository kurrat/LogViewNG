#include "search/Search.h"

#include <cctype>

#include "model/LogModel.h"
#include "search/PatMatch.h"

namespace lv {

namespace {
std::string upper(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = (char)std::toupper((unsigned char)c);
    return r;
}
}  // namespace

void Searcher::setQuery(const std::string& text, SearchMode mode, bool cs) {
    text_ = text;
    mode_ = mode;
    cs_ = cs;
    error_.clear();
    ok_ = false;
    if (text.empty()) return;

    if (mode_ == SearchMode::Regex) {
        try {
            auto flags = std::regex::ECMAScript;
            if (!cs_) flags |= std::regex::icase;
            re_ = std::regex(text, flags);
            ok_ = true;
        } catch (const std::regex_error& e) {
            error_ = e.what();
            ok_ = false;
        }
    } else {
        glob_ = cs_ ? text : upper(text);
        ok_ = true;
    }
}

bool Searcher::matches(std::string_view msg) const {
    if (!ok_) return false;
    if (mode_ == SearchMode::Regex) {
        try {
            return std::regex_search(msg.begin(), msg.end(), re_);
        } catch (...) {
            return false;
        }
    }
    // Glob: patMatch needs a null-terminated buffer; uppercase to match the
    // (already uppercased) pattern when case-insensitive.
    std::string h(msg);
    if (!cs_)
        for (char& c : h) c = (char)std::toupper((unsigned char)c);
    try {
        return patPos(h.c_str(), glob_.c_str()) != 0;
    } catch (...) {
        return false;  // malformed glob
    }
}

int Searcher::findFrom(const LogModel& model, int startRow, bool forward) const {
    const auto& vis = model.visible();
    int n = (int)vis.size();
    if (!ok_ || n == 0) return -1;
    if (forward) {
        for (int r = std::max(0, startRow); r < n; ++r)
            if (matches(model.msg(model.line(vis[r])))) return r;
    } else {
        for (int r = std::min(startRow, n - 1); r >= 0; --r)
            if (matches(model.msg(model.line(vis[r])))) return r;
    }
    return -1;
}

std::vector<uint32_t> Searcher::findAll(const LogModel& model) const {
    std::vector<uint32_t> out;
    if (!ok_) return out;
    const auto& vis = model.visible();
    for (uint32_t r = 0; r < vis.size(); ++r)
        if (matches(model.msg(model.line(vis[r]))))
            out.push_back(r);
    return out;
}

}  // namespace lv
