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

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

// Whole-string glob test (patMatch without openend must consume the name).
bool globWhole(const std::string& name, const std::string& pat) {
    try {
        return patMatch(name.c_str(), pat.c_str()) != 0;
    } catch (...) {
        return false;  // malformed glob
    }
}
}  // namespace

void Searcher::setQuery(const std::string& text, SearchMode mode, bool cs) {
    advanced_ = false;
    usesFields_ = false;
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
    usesFields_ = false;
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
            case QueryOp::Thread:
            case QueryOp::Tag: {
                std::string_view rest = q.text;
                while (!rest.empty()) {
                    size_t comma = rest.find(',');
                    std::string_view a = trim(rest.substr(0, comma));
                    if (!a.empty()) c.alts.push_back(q.caseSensitive ? std::string(a) : upper(a));
                    if (comma == std::string_view::npos) break;
                    rest.remove_prefix(comma + 1);
                }
                if (c.alts.empty()) continue;  // only commas/blanks typed
                usesFields_ = true;
                break;
            }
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
        case QueryOp::Thread:
        case QueryOp::Tag:
            return false;  // field conditions go through fieldMatches
    }
    return c.negate ? !hit : hit;
}

bool Searcher::fieldMatches(const CompiledCond& c, const LineFields& f) const {
    auto anyAlt = [&](std::string_view name) {
        std::string n = c.cs ? std::string(name) : upper(name);
        for (const std::string& a : c.alts)  // exact name first: names may hold [ ] ? *
            if (n == a || globWhole(n, a)) return true;
        return false;
    };
    bool hit = false;
    if (c.op == QueryOp::Thread) {
        hit = anyAlt(f.thread);
    } else {  // Tag: any of the line's tags matches any alternative
        std::string_view rest = f.tags;
        while (!rest.empty() && !hit) {
            size_t nl = rest.find('\n');
            hit = anyAlt(rest.substr(0, nl));
            if (nl == std::string_view::npos) break;
            rest.remove_prefix(nl + 1);
        }
    }
    return c.negate ? !hit : hit;
}

bool Searcher::matches(std::string_view msg, const LineFields* fields) const {
    if (!ok_) return false;
    if (advanced_) {
        // Field conditions without fields (raw-text scans) are skipped; a query
        // with nothing left to evaluate matches nothing.
        bool evaluated = false;
        for (const CompiledCond& c : conds_) {
            bool field = IsFieldOp(c.op);
            if (field && !fields) continue;
            evaluated = true;
            bool hit = field ? fieldMatches(c, *fields) : condMatches(c, msg);
            if (anyMode_ && hit) return true;
            if (!anyMode_ && !hit) return false;
        }
        return evaluated && !anyMode_;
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

void Searcher::LineTagNames(const LogModel& model, const LogLine& line, std::string& out) {
    out.clear();
    auto [ids, cnt] = model.lineStyles(line);
    const auto& styles = model.styleList();
    for (uint16_t k = 0; k < cnt; ++k) {
        if (ids[k] >= styles.size()) continue;
        if (!out.empty()) out += '\n';
        out += styles[ids[k]].name;
    }
}

bool Searcher::matchesLine(const LogModel& model, const LogLine& line) const {
    if (!usesFields_) return matches(model.msg(line));
    thread_local std::string tags;  // reused: no allocation per line
    LineTagNames(model, line, tags);
    LineFields f{model.threadName(line.threadId), tags};
    return matches(model.msg(line), &f);
}

int Searcher::findFrom(const LogModel& model, int startRow, bool forward) const {
    const auto& vis = model.visible();
    int n = (int)vis.size();
    if (!ok_ || n == 0) return -1;
    if (forward) {
        for (int r = std::max(0, startRow); r < n; ++r)
            if (matchesLine(model, model.line(vis[r]))) return r;
    } else {
        for (int r = std::min(startRow, n - 1); r >= 0; --r)
            if (matchesLine(model, model.line(vis[r]))) return r;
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
    // Glob hits: a glob tests the whole line, but its *core* (the pattern with
    // leading/trailing '*' stripped — they only say "anything around it") still
    // marks where the line matched. `pat` is uppercased already when !cs.
    auto globRanges = [&](const std::string& pat, bool cs) {
        size_t b = 0, e = pat.size();
        while (b < e && pat[b] == '*') ++b;
        while (e > b && pat[e - 1] == '*') {
            size_t bs = 0;  // an escaped trailing star (\*) is literal: keep it
            for (size_t k = e - 1; k > b && pat[k - 1] == '\\'; --k) ++bs;
            if (bs % 2) break;
            --e;
        }
        if (b >= e) return;
        std::string core = pat.substr(b, e - b);
        std::string h = cs ? std::string(plain) : upper(plain);
        try {
            size_t off = 0;
            while (off < h.size()) {
                size_t len = 0;
                size_t pos = patPos(h.c_str() + off, core.c_str(), &len);
                if (!pos) break;
                size_t start = off + pos - 1;
                size_t n = len ? len - 1 : 0;  // patPos reports length + 1
                if (n == 0) { off = start + 1; continue; }
                out.emplace_back(col(start), col(start + n));
                off = start + n;
            }
        } catch (...) {
            // malformed glob: mark nothing
        }
    };
    if (advanced_) {
        // Mark every *positive* condition's hits: regex via the iterator,
        // contains via a plain find loop, glob via its core. (Negated and
        // thread/tag conditions have no sub-span in the text.)
        for (const CompiledCond& c : conds_) {
            if (c.negate) continue;
            if (c.op == QueryOp::Glob) {
                globRanges(c.needle, c.cs);
            } else if (c.op == QueryOp::Regex) {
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
    if (mode_ == SearchMode::Glob) {
        globRanges(glob_, cs_);
        return;
    }
    regexRanges(re_);
}

std::vector<uint32_t> Searcher::findAll(const LogModel& model) const {
    std::vector<uint32_t> out;
    if (!ok_) return out;
    const auto& vis = model.visible();
    for (uint32_t r = 0; r < vis.size(); ++r)
        if (matchesLine(model, model.line(vis[r])))
            out.push_back(r);
    return out;
}

std::vector<uint32_t> Searcher::findAllIn(const std::vector<std::string>& msgs,
                                          const std::atomic<bool>& abort,
                                          const std::vector<std::string>* threads,
                                          const std::vector<std::string>* tags) const {
    std::vector<uint32_t> out;
    if (!ok_) return out;
    for (uint32_t r = 0; r < msgs.size(); ++r) {
        // Checking every iteration is cheap (a relaxed atomic load) next to a
        // regex match, and keeps abort latency low even on huge scans.
        if (abort.load(std::memory_order_relaxed)) break;
        if (threads && tags && r < threads->size() && r < tags->size()) {
            LineFields f{(*threads)[r], (*tags)[r]};
            if (matches(msgs[r], &f)) out.push_back(r);
        } else if (matches(msgs[r])) {
            out.push_back(r);
        }
    }
    return out;
}

}  // namespace lv
