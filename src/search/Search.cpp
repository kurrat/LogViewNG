#include "search/Search.h"

#include <windows.h>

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
    advanced_ = false;
    conds_.clear();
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

void Searcher::setAdvanced(const QuerySpec& spec) {
    advanced_ = true;
    anyMode_ = spec.anyMode;
    conds_.clear();
    text_.clear();
    error_.clear();
    ok_ = true;
    for (const QueryCond& q : spec.conds) {
        if (q.text.empty()) continue;  // an unfilled builder row is just skipped
        CompiledCond c;
        c.op = q.op;
        c.negate = q.negate;
        c.cs = q.caseSensitive;
        switch (q.op) {
            case QueryOp::Regex:
                try {
                    auto flags = std::regex::ECMAScript;
                    if (!q.caseSensitive) flags |= std::regex::icase;
                    c.re = std::regex(q.text, flags);
                    c.needle = q.text;  // kept for serialization/debug
                } catch (const std::regex_error& e) {
                    error_ = e.what();
                    ok_ = false;
                    continue;
                }
                break;
            case QueryOp::Contains:
            case QueryOp::Glob:
                c.needle = q.caseSensitive ? q.text : upper(q.text);
                break;
        }
        conds_.push_back(std::move(c));
    }
    if (conds_.empty()) ok_ = false;
}

bool Searcher::condMatches(const CompiledCond& c, std::string_view msg) const {
    bool hit = false;
    switch (c.op) {
        case QueryOp::Regex:
            try {
                hit = std::regex_search(msg.begin(), msg.end(), c.re);
            } catch (...) {
                hit = false;
            }
            break;
        case QueryOp::Contains: {
            if (c.cs) {
                hit = msg.find(c.needle) != std::string_view::npos;
            } else {
                std::string h = upper(msg);
                hit = h.find(c.needle) != std::string::npos;
            }
            break;
        }
        case QueryOp::Glob: {
            std::string h(msg);
            if (!c.cs)
                for (char& ch : h) ch = (char)std::toupper((unsigned char)ch);
            try {
                hit = patPos(h.c_str(), c.needle.c_str()) != 0;
            } catch (...) {
                hit = false;
            }
            break;
        }
    }
    return c.negate ? !hit : hit;
}

bool Searcher::matches(std::string_view msg) const {
    if (!ok_) return false;
    if (advanced_) {
        if (anyMode_) {
            for (const CompiledCond& c : conds_)
                if (condMatches(c, msg)) return true;
            return false;
        }
        for (const CompiledCond& c : conds_)
            if (!condMatches(c, msg)) return false;
        return true;
    }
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

void Searcher::matchRangesUtf16(std::string_view plain,
                                std::vector<std::pair<int, int>>& out) const {
    if (!ok_ || plain.empty()) return;
    // Map a byte offset within `plain` (UTF-8) to a UTF-16 code-unit column,
    // which is the unit the canvas measures text in (one cell per code unit).
    auto col = [&](size_t bytes) -> int {
        if (bytes == 0) return 0;
        int n = MultiByteToWideChar(CP_UTF8, 0, plain.data(), (int)bytes, nullptr, 0);
        return n > 0 ? n : (int)bytes;
    };
    auto regexRanges = [&](const std::regex& re) {
        try {
            const char* b = plain.data();
            const char* e = b + plain.size();
            for (std::cregex_iterator it(b, e, re), end; it != end; ++it) {
                const auto& m = *it;
                if (m.length() == 0) continue;  // skip zero-width hits (e.g. `a*`)
                size_t off = (size_t)m.position();
                out.emplace_back(col(off), col(off + (size_t)m.length()));
            }
        } catch (...) {
            // A pathological pattern can throw on huge inputs; just mark nothing.
        }
    };
    if (advanced_) {
        // Mark every *positive* condition's hits: regex via the iterator,
        // contains via a plain find loop. (Glob matches whole lines and negated
        // conditions have no meaningful sub-span, so neither is marked.)
        for (const CompiledCond& c : conds_) {
            if (c.negate) continue;
            if (c.op == QueryOp::Regex) {
                regexRanges(c.re);
            } else if (c.op == QueryOp::Contains && !c.needle.empty()) {
                std::string h = c.cs ? std::string(plain) : upper(plain);
                for (size_t p = h.find(c.needle); p != std::string::npos;
                     p = h.find(c.needle, p + c.needle.size()))
                    out.emplace_back(col(p), col(p + c.needle.size()));
            }
        }
        return;
    }
    if (mode_ != SearchMode::Regex) return;
    regexRanges(re_);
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

std::vector<uint32_t> Searcher::findAllIn(const std::vector<std::string>& msgs,
                                          const std::atomic<bool>& abort) const {
    std::vector<uint32_t> out;
    if (!ok_) return out;
    for (uint32_t r = 0; r < msgs.size(); ++r) {
        // Checking every iteration is cheap (a relaxed atomic load) next to a
        // regex match, and keeps abort latency low even on huge scans.
        if (abort.load(std::memory_order_relaxed)) break;
        if (matches(msgs[r])) out.push_back(r);
    }
    return out;
}

}  // namespace lv
