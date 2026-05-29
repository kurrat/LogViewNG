#include "export/ClipboardExport.h"

#include <cstdio>
#include <unordered_map>

namespace lv {

namespace {

Color fgOrDefault(const Run& r) { return r.fg.set ? r.fg : Color{0, 0, 0}; }

// Decode UTF-8 -> codepoints (lenient; invalid bytes pass through as-is).
std::vector<unsigned> decodeUtf8(const std::string& s) {
    std::vector<unsigned> out;
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        unsigned cp;
        int extra;
        if (c < 0x80) { cp = c; extra = 0; }
        else if ((c >> 5) == 0x6) { cp = c & 0x1F; extra = 1; }
        else if ((c >> 4) == 0xE) { cp = c & 0x0F; extra = 2; }
        else if ((c >> 3) == 0x1E) { cp = c & 0x07; extra = 3; }
        else { out.push_back(c); ++i; continue; }
        if (i + extra >= n) { out.push_back(c); ++i; continue; }
        bool ok = true;
        for (int k = 1; k <= extra; ++k) {
            unsigned char cc = (unsigned char)s[i + k];
            if ((cc >> 6) != 0x2) { ok = false; break; }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok) { out.push_back(c); ++i; continue; }
        out.push_back(cp);
        i += extra + 1;
    }
    return out;
}

void appendHtmlEscaped(std::string& out, const std::string& text) {
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            default: out += c; break;
        }
    }
}

std::string colorHex(const Color& c) {
    char b[8];
    std::snprintf(b, sizeof(b), "#%02X%02X%02X", c.r, c.g, c.b);
    return b;
}

}  // namespace

std::string BuildPlain(const ExportLines& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        for (const Run& r : lines[i]) out += r.text;
        if (i + 1 < lines.size()) out += "\r\n";
    }
    return out;
}

namespace {
// The shared <pre>...</pre> fragment used by both the .html document and the
// CF_HTML clipboard payload.
std::string buildHtmlFragment(const ExportLines& lines) {
    std::string frag =
        "<pre style=\"font-family:Consolas,'Courier New',monospace;"
        "font-size:10pt;white-space:pre;margin:0\">";
    for (size_t i = 0; i < lines.size(); ++i) {
        for (const Run& r : lines[i]) {
            Color fg = fgOrDefault(r);
            std::string style = "color:" + colorHex(fg) + ";";
            if (r.bg.set) style += "background-color:" + colorHex(r.bg) + ";";
            if (r.flags & FF_Bold) style += "font-weight:bold;";
            if (r.flags & FF_Italic) style += "font-style:italic;";
            if (r.flags & (FF_Underline | FF_Strikeout)) {
                style += "text-decoration:";
                if (r.flags & FF_Underline) style += "underline ";
                if (r.flags & FF_Strikeout) style += "line-through";
                style += ";";
            }
            frag += "<span style=\"" + style + "\">";
            appendHtmlEscaped(frag, r.text);
            frag += "</span>";
        }
        if (i + 1 < lines.size()) frag += "\r\n";
    }
    frag += "</pre>";
    return frag;
}
}  // namespace

std::string BuildHtmlDocument(const ExportLines& lines) {
    return "<!doctype html>\r\n<html><head><meta charset=\"utf-8\">"
           "<title>LogView export</title></head><body>\r\n" +
           buildHtmlFragment(lines) + "\r\n</body></html>\r\n";
}

std::string BuildClipboardHtml(const ExportLines& lines) {
    std::string frag = buildHtmlFragment(lines);

    // CF_HTML wrapper. Build with placeholders, then patch the byte offsets.
    const std::string pre =
        "<html><body>\r\n<!--StartFragment-->";
    const std::string post =
        "<!--EndFragment-->\r\n</body></html>";

    std::string header =
        "Version:0.9\r\n"
        "StartHTML:0000000000\r\n"
        "EndHTML:0000000000\r\n"
        "StartFragment:0000000000\r\n"
        "EndFragment:0000000000\r\n";

    size_t startHtml = header.size();
    size_t startFrag = startHtml + pre.size();
    size_t endFrag = startFrag + frag.size();
    size_t endHtml = endFrag + post.size();

    auto patch = [&](const char* key, size_t value) {
        size_t pos = header.find(key);
        pos += std::char_traits<char>::length(key);
        char num[11];
        std::snprintf(num, sizeof(num), "%010zu", value);
        header.replace(pos, 10, num);
    };
    patch("StartHTML:", startHtml);
    patch("EndHTML:", endHtml);
    patch("StartFragment:", startFrag);
    patch("EndFragment:", endFrag);

    return header + pre + frag + post;
}

std::string BuildRtf(const ExportLines& lines) {
    // Build the color table (index 0 is the RTF "auto" slot).
    std::vector<Color> palette;
    std::unordered_map<uint32_t, int> index;
    auto colorIndex = [&](const Color& c) -> int {
        uint32_t key = (uint32_t(c.r) << 16) | (uint32_t(c.g) << 8) | c.b;
        auto it = index.find(key);
        if (it != index.end()) return it->second;
        palette.push_back(c);
        int idx = (int)palette.size();  // 1-based (0 = auto)
        index[key] = idx;
        return idx;
    };
    for (const auto& line : lines)
        for (const Run& r : line) {
            colorIndex(fgOrDefault(r));
            if (r.bg.set) colorIndex(r.bg);
        }

    std::string out = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fmodern Consolas;}}";
    out += "{\\colortbl;";
    for (const Color& c : palette) {
        char b[32];
        std::snprintf(b, sizeof(b), "\\red%d\\green%d\\blue%d;", c.r, c.g, c.b);
        out += b;
    }
    out += "}\n\\f0\\fs20 ";

    for (size_t i = 0; i < lines.size(); ++i) {
        for (const Run& r : lines[i]) {
            out += "{";
            char cf[16];
            std::snprintf(cf, sizeof(cf), "\\cf%d", colorIndex(fgOrDefault(r)));
            out += cf;
            if (r.bg.set) {
                char hl[16];
                std::snprintf(hl, sizeof(hl), "\\highlight%d", colorIndex(r.bg));
                out += hl;
            }
            if (r.flags & FF_Bold) out += "\\b";
            if (r.flags & FF_Italic) out += "\\i";
            if (r.flags & FF_Underline) out += "\\ul";
            if (r.flags & FF_Strikeout) out += "\\strike";
            out += " ";
            for (unsigned cp : decodeUtf8(r.text)) {
                if (cp == '\\' || cp == '{' || cp == '}') {
                    out += '\\';
                    out += (char)cp;
                } else if (cp < 0x80) {
                    out += (char)cp;
                } else {
                    char u[24];
                    // RTF \u takes a signed 16-bit value; emit a '?' fallback.
                    std::snprintf(u, sizeof(u), "\\u%d?", (int)(short)cp);
                    out += u;
                }
            }
            out += "}";
        }
        out += "\\par\n";
    }
    out += "}";
    return out;
}

}  // namespace lv
