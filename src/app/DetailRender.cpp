#include "app/DetailRender.h"

#include <string>
#include <utility>
#include <vector>

namespace lv {

namespace {

// A theme-aware syntax palette. Element/attribute/value hues mirror the common
// editor convention (and VS Code's light/dark XML tokens) so the structure
// reads at a glance.
struct Pal {
    Color punct, tag, attrName, attrValue, text, comment;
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
    } else {
        p.tag = {0x00, 0x00, 0xcc};
        p.attrName = {0x9a, 0x4d, 0x00};
        p.attrValue = {0x0a, 0x7d, 0x2c};
        p.comment = {0x6a, 0x73, 0x7d};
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

bool looksLikeXml(std::string_view s) {
    size_t i = 0;
    while (i < s.size() && isWs(s[i])) ++i;
    return i < s.size() && s[i] == '<';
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
            if (isEnd && depth > 0) --depth;
            std::vector<Run> runs;
            runs.push_back(mk(indent(depth), p.text));
            emitTag(runs, tag, p);
            out.push_back(std::move(runs));
            if (!isEnd && !isDecl && !selfClose) ++depth;
            i = end;
        } else {  // text node
            size_t ts = i;
            while (i < n && s[i] != '<') ++i;
            std::string_view txt = trim(s.substr(ts, i - ts));
            if (!txt.empty()) {
                std::vector<Run> runs;
                runs.push_back(mk(indent(depth), p.text));
                runs.push_back(mk(std::string(txt), p.text));
                out.push_back(std::move(runs));
            }
        }
    }
}

}  // namespace

ExportLines BuildDetailLines(std::string_view meta, std::string_view msg, const Theme& th) {
    Pal p = palette(th);
    ExportLines out;
    if (!meta.empty()) {
        out.push_back({mk(std::string(meta), th.muted)});
        out.push_back({});  // blank separator line
    }
    if (looksLikeXml(msg)) {
        appendXml(out, msg, p);
    } else {
        std::string t(msg);  // sanitize stray control chars so it stays one paragraph
        for (char& c : t)
            if ((unsigned char)c < 0x20 && c != '\t') c = ' ';
        out.push_back({mk(std::move(t), p.text)});
    }
    return out;
}

}  // namespace lv
