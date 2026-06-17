#include "app/DetailRender.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "parse/Tokenizer.h"

namespace lv {

namespace {

constexpr size_t npos = std::string_view::npos;

// A theme-aware syntax palette. Element/attribute/value hues mirror the common
// editor convention (and VS Code's light/dark XML tokens) so the structure
// reads at a glance.
struct Pal {
    Color punct, tag, attrName, attrValue, text, comment, num;
};

Pal palette(const Theme& th) {
    Pal p;
    p.text = th.text;
    p.punct = th.muted;
    if (th.dark) {
        p.tag = {0x56, 0x9c, 0xd6};
        p.attrName = {0x9c, 0xdc, 0xfe};
        p.attrValue = {0xce, 0x91, 0x78};
        p.comment = {0x6a, 0x99, 0x55};
        p.num = {0xb5, 0xce, 0xa8};
    } else {
        p.tag = {0x00, 0x00, 0xcc};
        p.attrName = {0x9a, 0x4d, 0x00};
        p.attrValue = {0x0a, 0x7d, 0x2c};
        p.comment = {0x6a, 0x73, 0x7d};
        p.num = {0x00, 0x70, 0xc1};
    }
    return p;
}

Run mk(std::string text, Color c) {
    Run r;
    r.text = std::move(text);
    r.fg = c;
    return r;
}

bool isWs(char c) { return (unsigned char)c <= ' '; }

// Brighten a dark authored color so it stays legible on the dark detail
// background — identical rule to the canvas (LogView::adaptFg).
Color adaptFg(Color c, const Theme& th) {
    if (!th.dark || !c.set) return c;
    int mx = std::max({(int)c.r, (int)c.g, (int)c.b});
    if (mx >= 150) return c;
    if (mx == 0) return th.text;
    float scale = 170.0f / mx;
    auto up = [&](uint8_t v) { return (uint8_t)std::min(255.0f, v * scale); };
    return Color{up(c.r), up(c.g), up(c.b)};
}

// Resolve a tokenizer run's colors to concrete values readable on the detail
// background, mirroring the canvas: ctrl chips are gray, a run with its own
// background keeps/derives a contrasting fg, otherwise dark colors are
// brightened in dark mode and an unset fg falls back to the theme text color
// (rather than RTF's default black, which would vanish on a dark background).
Run resolveRun(const Run& in, const Theme& th) {
    Run r = in;
    if (in.ctrlChip) {
        r.bg = Color{128, 128, 128};
        r.fg = Color{255, 255, 255};
    } else if (in.bg.set) {
        if (!in.fg.set) {
            int lum = (in.bg.r * 299 + in.bg.g * 587 + in.bg.b * 114) / 1000;
            r.fg = (lum >= 140) ? Color{0, 0, 0} : Color{255, 255, 255};
        }
    } else {
        r.fg = in.fg.set ? adaptFg(in.fg, th) : th.text;
    }
    for (char& c : r.text)  // stray control chars must not break the RTF line
        if ((unsigned char)c < 0x20 && c != '\t') c = ' ';
    return r;
}

// Render `text` carrying inline Pegasus/Fluent markup (named styles, <color=…>,
// <chr=nn> chips, …) as one styled detail line — the same Tokenizer the canvas
// uses, so the Detail tab reads like the log.
void emitMarkup(ExportLines& out, std::string_view text, const StyleTable& styles,
                const Theme& th) {
    std::vector<Run> raw;
    Tokenizer(styles).tokenize(text, raw);
    std::vector<Run> line;
    line.reserve(raw.size());
    for (const Run& r : raw) line.push_back(resolveRun(r, th));
    out.push_back(std::move(line));
}

// Index where an embedded XML body begins — the first start tag `<Name …>` that
// actually closes again (`</Name>` appears later). npos when the text carries no
// such markup. This lets a message like `Sending command<FunctionID>…</FunctionID>`
// split into a plain prefix line + a pretty-printed body, while a stray markup-ish
// token in plain text (e.g. a decoded "<BR>") leaves the message plain.
size_t firstTag(std::string_view s) {
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i] != '<') continue;
        char c = s[i + 1];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'))) continue;  // need a name
        size_t ns = i + 1, ne = ns;
        while (ne < s.size() && s[ne] != '>' && s[ne] != '/' && !isWs(s[ne])) ++ne;
        std::string close = "</";
        close.append(s.substr(ns, ne - ns));
        if (s.find(close, ne) != npos) return i;
    }
    return npos;
}

std::string indent(int depth) { return std::string((size_t)depth * 2, ' '); }

// Color a tag's interior attributes ("name=\"value\" name2='v2' ...").
void emitAttributes(std::vector<Run>& runs, std::string_view in, const Pal& p) {
    size_t i = 0, n = in.size();
    while (i < n) {
        if (isWs(in[i])) {  // collapse a run of whitespace to a single separator
            while (i < n && isWs(in[i])) ++i;
            runs.push_back(mk(" ", p.punct));
            continue;
        }
        size_t s = i;  // attribute name
        while (i < n && in[i] != '=' && !isWs(in[i])) ++i;
        runs.push_back(mk(std::string(in.substr(s, i - s)), p.attrName));
        if (i < n && in[i] == '=') {
            runs.push_back(mk("=", p.punct));
            ++i;
            if (i < n && (in[i] == '"' || in[i] == '\'')) {
                char q = in[i];
                size_t vs = i++;
                while (i < n && in[i] != q) ++i;
                if (i < n) ++i;  // include the closing quote
                runs.push_back(mk(std::string(in.substr(vs, i - vs)), p.attrValue));
            } else {  // unquoted value
                size_t vs = i;
                while (i < n && !isWs(in[i]) && in[i] != '/' && in[i] != '>') ++i;
                runs.push_back(mk(std::string(in.substr(vs, i - vs)), p.attrValue));
            }
        }
    }
}

// Tokenize one whole tag (leading '<' .. trailing '>') into colored runs.
void emitTag(std::vector<Run>& runs, std::string_view tag, const Pal& p) {
    size_t n = tag.size();
    size_t openLen = (n >= 2 && (tag[1] == '/' || tag[1] == '?' || tag[1] == '!')) ? 2 : 1;
    runs.push_back(mk(std::string(tag.substr(0, openLen)), p.punct));
    size_t i = openLen;
    size_t ns = i;  // tag name
    while (i < n && tag[i] != '>' && tag[i] != '/' && tag[i] != '?' && !isWs(tag[i])) ++i;
    if (i > ns) runs.push_back(mk(std::string(tag.substr(ns, i - ns)), p.tag));
    // Closing punctuation: the trailing '>' plus an optional preceding '/' or '?'.
    size_t closeStart = n - 1;
    if (closeStart > i && (tag[closeStart - 1] == '/' || tag[closeStart - 1] == '?')) --closeStart;
    if (closeStart > i) emitAttributes(runs, tag.substr(i, closeStart - i), p);
    runs.push_back(mk(std::string(tag.substr(closeStart)), p.punct));
}

std::string_view trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && isWs(s[a])) ++a;
    while (b > a && isWs(s[b - 1])) --b;
    return s.substr(a, b - a);
}

// The element name of a start/end tag ("<FunctionID type=…>" -> "FunctionID").
std::string_view tagName(std::string_view tag) {
    size_t i = (tag.size() >= 2 && (tag[1] == '/' || tag[1] == '?' || tag[1] == '!')) ? 2 : 1;
    size_t s = i;
    while (i < tag.size() && tag[i] != '>' && tag[i] != '/' && tag[i] != '?' && !isWs(tag[i])) ++i;
    return tag.substr(s, i - s);
}

// If a matching end tag </name> begins at s[pos] (trailing whitespace allowed),
// return the index just past its '>'; otherwise npos.
size_t endTagAt(std::string_view s, size_t pos, std::string_view name) {
    if (pos + 2 + name.size() > s.size() || s[pos] != '<' || s[pos + 1] != '/') return npos;
    if (s.compare(pos + 2, name.size(), name) != 0) return npos;
    size_t i = pos + 2 + name.size();
    while (i < s.size() && isWs(s[i])) ++i;
    return (i < s.size() && s[i] == '>') ? i + 1 : npos;
}

void appendXml(ExportLines& out, std::string_view s, const Pal& p) {
    int depth = 0;
    size_t i = 0, n = s.size();
    while (i < n) {
        while (i < n && isWs(s[i])) ++i;  // skip insignificant inter-node whitespace
        if (i >= n) break;
        if (s[i] == '<') {
            if (s.compare(i, 4, "<!--") == 0) {  // comment
                size_t e = s.find("-->", i + 4);
                size_t end = (e == std::string_view::npos) ? n : e + 3;
                std::vector<Run> runs;
                runs.push_back(mk(indent(depth), p.text));
                runs.push_back(mk(std::string(s.substr(i, end - i)), p.comment));
                out.push_back(std::move(runs));
                i = end;
                continue;
            }
            // Find the closing '>', honoring quoted attribute values.
            size_t j = i + 1;
            char q = 0;
            for (; j < n; ++j) {
                char c = s[j];
                if (q) {
                    if (c == q) q = 0;
                } else if (c == '"' || c == '\'') {
                    q = c;
                } else if (c == '>') {
                    break;
                }
            }
            size_t end = (j < n) ? j + 1 : n;  // one past '>'
            std::string_view tag = s.substr(i, end - i);
            bool isEnd = tag.size() >= 2 && tag[1] == '/';
            bool isDecl = tag.size() >= 2 && (tag[1] == '?' || tag[1] == '!');
            bool selfClose = tag.size() >= 2 && tag[tag.size() - 2] == '/';

            // Fold a short, text-only element onto one line for readability:
            //   <FunctionID type="byte">4</FunctionID>
            if (!isEnd && !isDecl && !selfClose) {
                std::string_view name = tagName(tag);
                size_t t = end;
                while (t < n && isWs(s[t])) ++t;
                size_t te = t;
                while (te < n && s[te] != '<') ++te;
                std::string_view body = trim(s.substr(t, te - t));
                size_t ee = endTagAt(s, te, name);
                if (!name.empty() && ee != npos && body.size() < 30 && body.find('\n') == npos) {
                    std::vector<Run> runs;
                    runs.push_back(mk(indent(depth), p.text));
                    emitTag(runs, tag, p);
                    if (!body.empty()) runs.push_back(mk(std::string(body), p.text));
                    emitTag(runs, s.substr(te, ee - te), p);
                    out.push_back(std::move(runs));
                    i = ee;
                    continue;
                }
            }

            if (isEnd && depth > 0) --depth;
            std::vector<Run> runs;
            runs.push_back(mk(indent(depth), p.text));
            emitTag(runs, tag, p);
            out.push_back(std::move(runs));
            if (!isEnd && !isDecl && !selfClose) ++depth;
            i = end;
        } else {  // text node — may be multi-line (e.g. an exception stack trace)
            size_t ts = i;
            while (i < n && s[i] != '<') ++i;
            std::string_view txt = s.substr(ts, i - ts);
            for (size_t ls = 0; ls < txt.size();) {
                size_t le = txt.find('\n', ls);
                std::string_view line = trim(txt.substr(ls, (le == npos ? txt.size() : le) - ls));
                if (!line.empty()) {
                    std::vector<Run> runs;
                    runs.push_back(mk(indent(depth), p.text));
                    runs.push_back(mk(std::string(line), p.text));
                    out.push_back(std::move(runs));
                }
                if (le == npos) break;
                ls = le + 1;
            }
        }
    }
}

// --- JSON -----------------------------------------------------------------
// REST/HTTP logs carry JSON bodies; detect and pretty-print them like the XML
// path above. We first parse the value into a small tree (so an invalid/partial
// `{…}` in plain text leaves the message untouched), then print it indented.

struct JNode {
    enum Type { Obj, Arr, Str, Num, Kw } type = Str;
    std::string raw;  // Str (incl. quotes) / Num / Kw literal
    std::vector<std::pair<std::string, JNode>> members;  // Obj: key literal + value
    std::vector<JNode> elems;                            // Arr
};

// Recursive-descent JSON parser over `s`, advancing `i`. Each parse* returns
// false (leaving the caller to bail) on the first malformed token.
struct JsonParse {
    std::string_view s;
    size_t i, n;

    void ws() { while (i < n && isWs(s[i])) ++i; }

    bool kw(std::string_view w, JNode& out) {
        if (n - i >= w.size() && s.compare(i, w.size(), w) == 0) {
            out.type = JNode::Kw;
            out.raw.assign(w);
            i += w.size();
            return true;
        }
        return false;
    }

    bool parseStr(JNode& out) {  // s[i] == '"'
        size_t start = i++;
        while (i < n) {
            char c = s[i];
            if (c == '\\') {  // skip the escaped char (incl. \" and \\)
                i += (i + 1 < n) ? 2 : 1;
                continue;
            }
            ++i;
            if (c == '"') {
                out.type = JNode::Str;
                out.raw.assign(s.substr(start, i - start));
                return true;
            }
        }
        return false;  // unterminated
    }

    bool parseNum(JNode& out) {
        size_t start = i;
        if (i < n && s[i] == '-') ++i;
        size_t ds = i;
        while (i < n && s[i] >= '0' && s[i] <= '9') ++i;
        if (i == ds) return false;  // need at least one integer digit
        if (i < n && s[i] == '.') {
            ++i;
            size_t fs = i;
            while (i < n && s[i] >= '0' && s[i] <= '9') ++i;
            if (i == fs) return false;
        }
        if (i < n && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < n && (s[i] == '+' || s[i] == '-')) ++i;
            size_t es = i;
            while (i < n && s[i] >= '0' && s[i] <= '9') ++i;
            if (i == es) return false;
        }
        out.type = JNode::Num;
        out.raw.assign(s.substr(start, i - start));
        return true;
    }

    bool parseObj(JNode& out) {
        out.type = JNode::Obj;
        ++i;  // '{'
        ws();
        if (i < n && s[i] == '}') return ++i, true;
        while (true) {
            ws();
            if (i >= n || s[i] != '"') return false;
            JNode key;
            if (!parseStr(key)) return false;
            ws();
            if (i >= n || s[i] != ':') return false;
            ++i;
            JNode val;
            if (!parseValue(val)) return false;
            out.members.emplace_back(std::move(key.raw), std::move(val));
            ws();
            if (i >= n) return false;
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == '}') return ++i, true;
            return false;
        }
    }

    bool parseArr(JNode& out) {
        out.type = JNode::Arr;
        ++i;  // '['
        ws();
        if (i < n && s[i] == ']') return ++i, true;
        while (true) {
            JNode val;
            if (!parseValue(val)) return false;
            out.elems.push_back(std::move(val));
            ws();
            if (i >= n) return false;
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == ']') return ++i, true;
            return false;
        }
    }

    bool parseValue(JNode& out) {
        ws();
        if (i >= n) return false;
        char c = s[i];
        switch (c) {
            case '{': return parseObj(out);
            case '[': return parseArr(out);
            case '"': return parseStr(out);
            case 't': return kw("true", out);
            case 'f': return kw("false", out);
            case 'n': return kw("null", out);
            default: return (c == '-' || (c >= '0' && c <= '9')) ? parseNum(out) : false;
        }
    }
};

// Index where an embedded JSON body begins — the first '{' or '[' that parses as
// a complete object/array — or npos. `root`/`bodyEnd` receive the parsed value
// and the index just past it. Requiring object/array (not a bare number) keeps
// casual braces like "thread {5}" or "[INFO]" from being treated as JSON.
size_t firstJson(std::string_view s, JNode& root, size_t& bodyEnd) {
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '{' && s[i] != '[') continue;
        JsonParse jp{s, i, s.size()};
        JNode node;
        if (jp.parseValue(node) && (node.type == JNode::Obj || node.type == JNode::Arr)) {
            root = std::move(node);
            bodyEnd = jp.i;
            return i;
        }
    }
    return npos;
}

// Pretty-print a parsed JSON value onto indented, color-coded lines.
struct JsonEmit {
    const Pal& p;
    ExportLines& out;
    std::vector<Run> cur;
    int depth = 0;

    void brk() {  // end the current line and start a fresh one at the indent
        out.push_back(std::move(cur));
        cur.clear();
        cur.push_back(mk(indent(depth), p.text));
    }
    void put(std::string t, Color c) { cur.push_back(mk(std::move(t), c)); }

    // A short array of scalars (no nested objects/arrays) is folded onto one
    // line — `[1, 2, 3]` reads better than one element per row. Returns the
    // rendered inline length, or npos if it shouldn't fold.
    static constexpr size_t kFoldWidth = 60;
    static size_t foldedLen(const JNode& v) {
        if (v.type != JNode::Arr || v.elems.empty()) return npos;
        size_t len = 2;  // the brackets
        for (size_t k = 0; k < v.elems.size(); ++k) {
            const JNode& e = v.elems[k];
            if (e.type == JNode::Obj || e.type == JNode::Arr) return npos;
            len += e.raw.size() + (k ? 2 : 0);  // ", " between elements
            if (len > kFoldWidth) return npos;
        }
        return len;
    }

    void value(const JNode& v) {
        switch (v.type) {
            case JNode::Str: put(v.raw, p.attrValue); break;
            case JNode::Num: put(v.raw, p.num); break;
            case JNode::Kw: put(v.raw, p.tag); break;
            case JNode::Obj:
                if (v.members.empty()) { put("{}", p.punct); break; }
                put("{", p.punct);
                ++depth;
                for (size_t k = 0; k < v.members.size(); ++k) {
                    brk();
                    put(v.members[k].first, p.attrName);
                    put(": ", p.punct);
                    value(v.members[k].second);
                    if (k + 1 < v.members.size()) put(",", p.punct);
                }
                --depth;
                brk();
                put("}", p.punct);
                break;
            case JNode::Arr:
                if (v.elems.empty()) { put("[]", p.punct); break; }
                if (foldedLen(v) != npos) {  // short scalar array → one line
                    put("[", p.punct);
                    for (size_t k = 0; k < v.elems.size(); ++k) {
                        if (k) put(", ", p.punct);
                        value(v.elems[k]);
                    }
                    put("]", p.punct);
                    break;
                }
                put("[", p.punct);
                ++depth;
                for (size_t k = 0; k < v.elems.size(); ++k) {
                    brk();
                    value(v.elems[k]);
                    if (k + 1 < v.elems.size()) put(",", p.punct);
                }
                --depth;
                brk();
                put("]", p.punct);
                break;
        }
    }
};

void appendJson(ExportLines& out, const JNode& root, const Pal& p) {
    JsonEmit e{p, out, {}, 0};
    e.value(root);
    out.push_back(std::move(e.cur));
}

}  // namespace

ExportLines BuildDetailLines(std::string_view meta, std::string_view msg, const Theme& th,
                             const StyleTable& styles) {
    Pal p = palette(th);
    ExportLines out;
    if (!meta.empty()) {
        out.push_back({mk(std::string(meta), th.muted)});
        out.push_back({});  // blank separator line
    }

    size_t xmlAt = firstTag(msg);
    JNode jroot;
    size_t jsonEnd = 0;
    size_t jsonAt = firstJson(msg, jroot, jsonEnd);

    if (jsonAt != npos && (xmlAt == npos || jsonAt < xmlAt)) {
        // A JSON body (REST/HTTP payloads). A label may precede it (e.g.
        // "Response: {…}") and text may trail it; render those with their styles.
        std::string_view prefix = trim(msg.substr(0, jsonAt));
        if (!prefix.empty()) {
            emitMarkup(out, prefix, styles, th);
            out.push_back({});  // blank separator before the body
        }
        appendJson(out, jroot, p);
        std::string_view suffix = trim(msg.substr(jsonEnd));
        if (!suffix.empty()) {
            out.push_back({});  // blank separator after the body
            emitMarkup(out, suffix, styles, th);
        }
    } else if (xmlAt == npos) {  // no markup body — render the inline markup with its styles
        emitMarkup(out, msg, styles, th);
    } else {
        // A label may precede the markup (e.g. "Sending command<FunctionID …>", or
        // a named-style tag like "<error>…"); render it with its styles on its own
        // line, then pretty-print the embedded XML body.
        std::string_view prefix = trim(msg.substr(0, xmlAt));
        if (!prefix.empty()) {
            emitMarkup(out, prefix, styles, th);
            out.push_back({});  // blank separator before the markup
        }
        appendXml(out, msg.substr(xmlAt), p);
    }
    return out;
}

}  // namespace lv
