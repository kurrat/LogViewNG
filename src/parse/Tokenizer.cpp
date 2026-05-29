#include "parse/Tokenizer.h"

#include <algorithm>
#include <cctype>

namespace lv {

namespace {

std::string upper(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return r;
}

bool starts_with(std::string_view s, std::string_view p) {
    return s.size() >= p.size() && s.substr(0, p.size()) == p;
}

int parseInt(std::string_view s) {
    int v = 0;
    bool any = false;
    for (char c : s) {
        if (c < '0' || c > '9') break;
        v = v * 10 + (c - '0');
        any = true;
    }
    return any ? v : -1;
}

}  // namespace

StyleTable::StyleTable() {
    // Mirrors the legacy CreateLogStyles() defaults.
    auto d = [&](const char* n, const char* def) { defs_.emplace(n, def); };
    d("ERROR", "background=red;color=white;style=bold");
    d("WARNING", "background=yellow;color=black;style=bold");
    d("EXCEPTION", "color=black;background=red;style=bold");
    d("EXCEPTIONLINE", "color=black;background=red;/style");
    d("NOTE", "color=gray;style=italic");
    d("NOTEB", "color=gray;style=italic;style=bold");
    d("CLEAR", "/color;/background;/style");
    d("MARK", "style=bold");
    d("DEBUG", "color=maroon;style=italic;/background");
    d("DEBUGB", "color=maroon;style=italic,bold;/background");
    d("WEB", "color=navy;Style=italic;Background=white");
    d("OK", "color=green;style=bold");
    d("NOK", "color=red;style=bold");
    d("RSP", "color=gray");
    d("RSPOK", "color=green");
    d("RSPNOK", "color=red");
    d("PIPE", "color=gray;style=italic");
    d("PIPEOK", "color=green;style=bold");
    d("PIPENOK", "color=red;style=bold");
    d("PIPEANS", "color=gray;style=bold");
    d("HIDDEN", "color=skyblue");
    d("EVENT", "color=navy");
    d("STATUS", "color=olive");
    d("STATUSOK", "color=green;style=italic");
    d("STATUSNOK", "color=red;style=italic");
    d("RUNNING", "background=green;color=white;style=bold");
    d("INITIALIZING", "background=aqua;color=black;style=bold");
    d("IDLE", "background=white;color=black;style=bold");
    d("DEVICESTATUS", "background=blue;color=white;style=bold");
    d("DEVICEINFO", "background=silver;color=black;/style");
    d("DEVICEMARK", "background=silver;color=red;style=bold");
    d("LOGSTYLEDEF", "background=skyblue;color=black;/style");
    d("TRACE", "color=teal");
    d("MESSAGE", "color=yellow;background=black");
    d("SQL", "color=green");
    d("SYNC", "color=teal");
    d("GEMINI", "color=black");
    d("GEMINILINE", "color=black;style=bold");
    d("GEMINIFWCMD", "color=black;style=italic");
    d("GEMINIOK", "color=green;style=bold");
    d("GEMININOK", "color=red;style=bold");
    d("GEMINIERROR", "color=black;background=red;style=bold");
}

const std::string* StyleTable::find(std::string_view name) const {
    auto it = defs_.find(upper(name));
    return it == defs_.end() ? nullptr : &it->second;
}

void StyleTable::define(std::string_view name, std::string_view def) {
    defs_[upper(name)] = std::string(def);
}

void Tokenizer::tokenize(std::string_view msg,
                         std::vector<Run>& out,
                         std::vector<std::string>* stylesUsed) const {
    StyleState st;
    std::string pending;  // accumulates plain text under the current style

    auto flush = [&]() {
        if (pending.empty()) return;
        out.push_back(Run{std::move(pending), st.fg, st.bg, st.flags, false});
        pending.clear();
    };

    // Apply a ';'-separated attribute list (from a named style's definition or
    // an inline tag like "color=red"). Emits chips for chr=, otherwise mutates
    // the current style state.
    auto applyAttrs = [&](std::string_view attrs) {
        size_t i = 0;
        while (i < attrs.size()) {
            size_t semi = attrs.find(';', i);
            std::string_view a = attrs.substr(i, semi == std::string_view::npos ? std::string_view::npos : semi - i);
            i = (semi == std::string_view::npos) ? attrs.size() : semi + 1;

            std::string A = upper(a);
            if (starts_with(A, "CHR=")) {
                flush();
                int code = parseInt(A.substr(4));
                Run chip{" " + AsciiName(code < 0 ? 0 : code) + " ", st.fg, st.bg, st.flags, true};
                out.push_back(std::move(chip));
            } else if (starts_with(A, "STYLE=")) {
                st.flags = 0;
                if (A.find("BOLD") != std::string::npos) st.flags |= FF_Bold;
                if (A.find("ITALIC") != std::string::npos) st.flags |= FF_Italic;
                if (A.find("UNDERLINE") != std::string::npos) st.flags |= FF_Underline;
                if (A.find("STRIKEOUT") != std::string::npos) st.flags |= FF_Strikeout;
            } else if (A == "/STYLE") {
                st.flags = 0;
            } else if (starts_with(A, "COLOR=")) {
                Color c;
                if (ParseColorName(std::string_view(A).substr(6), c)) st.fg = c;
            } else if (A == "/COLOR") {
                st.fg = Color{};
            } else if (starts_with(A, "BACKGROUND=")) {
                Color c;
                if (ParseColorName(std::string_view(A).substr(11), c)) st.bg = c;
            } else if (A == "/BACKGROUND") {
                st.bg = Color{};
            }
            // FONT= / /FONT are recognised but ignored for now (single fixed
            // monospace font in the new view).
        }
    };

    size_t pos = 0;
    while (pos < msg.size()) {
        size_t lt = msg.find('<', pos);
        if (lt == std::string_view::npos) {
            pending.append(msg.substr(pos));
            break;
        }
        pending.append(msg.substr(pos, lt - pos));

        size_t gt = msg.find('>', lt + 1);
        if (gt == std::string_view::npos) {
            // Unterminated '<' — treat the rest as literal text.
            pending.append(msg.substr(lt));
            break;
        }

        std::string_view inner = msg.substr(lt + 1, gt - lt - 1);
        pos = gt + 1;

        if (inner.empty()) {
            pending.append("<>");
            continue;
        }

        if (inner[0] == '#') {
            // <#nn> — emit the raw character with that code.
            int code = parseInt(inner.substr(1));
            if (code >= 0) {
                flush();
                std::string ch(1, static_cast<char>(code));
                out.push_back(Run{std::move(ch), st.fg, st.bg, st.flags, false});
            } else {
                pending.append("<").append(inner).append(">");
            }
            continue;
        }

        bool hasEq = inner.find('=') != std::string_view::npos;
        bool isReset = inner[0] == '/';

        if (!hasEq && !isReset) {
            // Named style: expand its definition and apply.
            if (const std::string* def = styles_.find(inner)) {
                if (stylesUsed) stylesUsed->push_back(upper(inner));
                flush();
                applyAttrs(*def);
            } else {
                // Unknown tag: render literally (legacy behavior).
                pending.append("<").append(inner).append(">");
            }
            continue;
        }

        // Inline attribute tag(s): <color=red>, <style=bold>, </color>, ...
        flush();
        applyAttrs(inner);
    }

    flush();
}

}  // namespace lv
