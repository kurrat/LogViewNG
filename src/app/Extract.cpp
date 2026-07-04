#include "app/Extract.h"

#include <algorithm>
#include <cctype>

#include "app/DrawUtil.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

char lower(char c) { return (char)std::tolower((unsigned char)c); }

// Case-insensitive find of `needle` in `hay`, from `from`.
size_t ifind(std::string_view hay, std::string_view needle, size_t from) {
    if (needle.empty() || hay.size() < needle.size()) return npos;
    for (size_t i = from; i + needle.size() <= hay.size(); ++i) {
        size_t k = 0;
        while (k < needle.size() && lower(hay[i + k]) == lower(needle[k])) ++k;
        if (k == needle.size()) return i;
    }
    return npos;
}

std::string_view trimWs(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

// Find the start tag of `elem` in `msg`: returns the index of its '<' and sets
// `tagEnd` to the index of the closing '>' (npos if malformed/absent).
size_t findStartTag(std::string_view msg, std::string_view elem, size_t& tagEnd) {
    std::string open = "<";
    open.append(elem);
    size_t p = 0;
    while ((p = ifind(msg, open, p)) != npos) {
        char after = (p + open.size() < msg.size()) ? msg[p + open.size()] : '\0';
        if (after == ' ' || after == '\t' || after == '>' || after == '/') {
            size_t gt = msg.find('>', p);
            if (gt == npos) return npos;
            tagEnd = gt;
            return p;
        }
        p += open.size();
    }
    return npos;
}

// Value of attr="…" inside a start tag (attr name at a word boundary).
std::string attrValue(std::string_view tag, std::string_view attr) {
    std::string needle(attr);
    needle += "=\"";
    size_t p = 0;
    while ((p = ifind(tag, needle, p)) != npos) {
        char before = (p > 0) ? tag[p - 1] : '<';
        if (before == ' ' || before == '\t' || before == '<') {
            size_t vs = p + needle.size();
            size_t ve = tag.find('"', vs);
            if (ve == npos) return {};
            return std::string(tag.substr(vs, ve - vs));
        }
        p += needle.size();
    }
    return {};
}

// Cap + sanitize an extracted value for a one-line column cell.
std::string cell(std::string_view v) {
    std::string s(trimWs(v.substr(0, 400)));
    for (char& c : s)
        if ((unsigned char)c < 0x20) c = ' ';
    return s;
}
}  // namespace

void FieldExtractor::compile(const ExtractField& f) {
    std::string rule = draw::ToUtf8(f.rule);
    std::string_view r = trimWs(rule);
    elem_.clear();
    attr_.clear();
    reOk_ = false;
    if (r.size() > 3 && (r.substr(0, 3) == "re:" || r.substr(0, 3) == "RE:")) {
        kind_ = Rx;
        try {
            re_ = std::regex(std::string(r.substr(3)),
                             std::regex::ECMAScript | std::regex::icase);
            reOk_ = true;
        } catch (const std::regex_error&) {
            reOk_ = false;
        }
        return;
    }
    size_t at = r.find('@');
    if (at == 0) {
        kind_ = AnyAttr;
        attr_ = std::string(r.substr(1));
    } else if (at != npos) {
        kind_ = Attr;
        elem_ = std::string(r.substr(0, at));
        attr_ = std::string(r.substr(at + 1));
    } else {
        kind_ = Elem;
        elem_ = std::string(r);
    }
}

std::string FieldExtractor::extract(std::string_view msg) const {
    switch (kind_) {
        case Rx: {
            if (!reOk_) return {};
            try {
                std::cmatch m;
                if (std::regex_search(msg.data(), msg.data() + msg.size(), m, re_)) {
                    if (m.size() > 1 && m[1].matched)
                        return cell(std::string_view(m[1].first, (size_t)m[1].length()));
                    return cell(std::string_view(m[0].first, (size_t)m[0].length()));
                }
            } catch (...) {
            }
            return {};
        }
        case AnyAttr: {
            if (attr_.empty()) return {};
            std::string needle = attr_ + "=\"";
            size_t p = 0;
            while ((p = ifind(msg, needle, p)) != npos) {
                char before = (p > 0) ? msg[p - 1] : ' ';
                if (before == ' ' || before == '\t' || before == '<') {
                    size_t vs = p + needle.size();
                    size_t ve = msg.find('"', vs);
                    if (ve == npos) return {};
                    return cell(msg.substr(vs, ve - vs));
                }
                p += needle.size();
            }
            return {};
        }
        case Attr: {
            if (elem_.empty() || attr_.empty()) return {};
            size_t tagEnd = npos;
            size_t p = findStartTag(msg, elem_, tagEnd);
            if (p == npos) return {};
            return cell(attrValue(msg.substr(p, tagEnd - p + 1), attr_));
        }
        case Elem:
        default: {
            if (elem_.empty()) return {};
            size_t tagEnd = npos;
            size_t p = findStartTag(msg, elem_, tagEnd);
            if (p == npos) return {};
            if (msg[tagEnd - 1] == '/') return {};  // self-closing: no text content
            size_t ce = ifind(msg, "</" + elem_ + ">", tagEnd + 1);
            std::string_view body =
                msg.substr(tagEnd + 1, (ce == npos ? msg.size() : ce) - (tagEnd + 1));
            // Element with child markup: show the raw inner text up to the first
            // child tag (keeps simple values simple; complex ones stay short).
            size_t lt = body.find('<');
            if (lt != npos) body = body.substr(0, lt);
            return cell(body);
        }
    }
}

}  // namespace lv
