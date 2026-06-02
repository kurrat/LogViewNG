#include "parse/FluentUlfParser.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

namespace lv {

namespace {
constexpr size_t npos = std::string_view::npos;

// Value of attribute `name` in a start tag (raw, still XML-escaped). Empty if
// absent.
std::string_view attr(std::string_view tag, std::string_view name) {
    std::string needle(name);
    needle += "=\"";
    size_t p = tag.find(needle);
    if (p == npos) return {};
    p += needle.size();
    size_t e = tag.find('"', p);
    if (e == npos) return {};
    return tag.substr(p, e - p);
}

void appendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

std::string decodeEntities(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            size_t semi = s.find(';', i + 1);
            if (semi != npos && semi - i <= 10) {
                std::string_view e = s.substr(i + 1, semi - i - 1);
                if (e == "lt") out += '<';
                else if (e == "gt") out += '>';
                else if (e == "amp") out += '&';
                else if (e == "quot") out += '"';
                else if (e == "apos") out += '\'';
                else if (!e.empty() && e[0] == '#') {
                    std::string num(e.substr(1));
                    int code = (!num.empty() && (num[0] == 'x' || num[0] == 'X'))
                                   ? (int)std::strtol(num.c_str() + 1, nullptr, 16)
                                   : std::atoi(num.c_str());
                    if (code > 0) appendUtf8(out, (unsigned)code);
                } else {
                    out.append(s.substr(i, semi - i + 1));  // unknown entity: keep
                }
                i = semi + 1;
                continue;
            }
        }
        out += s[i++];
    }
    return out;
}

std::string_view trimWs(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') ++a;
    while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
    return s.substr(a, b - a);
}

// Drop every <name …>…</name> (and self-closing <name/>) element from `s`.
// Used to strip the per-record <ThreadId> metadata that rides on nearly every
// FluentControl record and would otherwise be pure noise on every line.
std::string removeElement(std::string_view s, std::string_view name) {
    std::string out;
    out.reserve(s.size());
    std::string open = "<";
    open += name;  // "<ThreadId"
    std::string close = "</";
    close += name;
    close += ">";  // "</ThreadId>"
    size_t i = 0;
    while (i < s.size()) {
        size_t p = s.find(open, i);
        if (p == npos) { out.append(s.substr(i)); break; }
        char after = (p + open.size() < s.size()) ? s[p + open.size()] : '\0';
        if (after != ' ' && after != '\t' && after != '>' && after != '/') {
            out.append(s.substr(i, p + open.size() - i));  // e.g. <ThreadIdExtra>
            i = p + open.size();
            continue;
        }
        out.append(s.substr(i, p - i));
        size_t gt = s.find('>', p);
        if (gt == npos) break;
        if (s[gt - 1] == '/') { i = gt + 1; continue; }  // self-closing
        size_t ce = s.find(close, gt + 1);
        i = (ce == npos) ? s.size() : ce + close.size();
    }
    return out;
}

// Unwrap every <![CDATA[ … ]]> section, keeping its literal content.
std::string stripCdata(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        size_t cs = s.find("<![CDATA[", i);
        if (cs == npos) { out.append(s.substr(i)); break; }
        out.append(s.substr(i, cs - i));
        size_t ce = s.find("]]>", cs + 9);
        if (ce == npos) { out.append(s.substr(cs + 9)); break; }
        out.append(s.substr(cs + 9, ce - (cs + 9)));
        i = ce + 3;
    }
    return out;
}

// Turn a <Log> record's inner XML into the text appended after the Message
// attribute: drop the <ThreadId> metadata, unwrap CDATA (so stack traces read
// as text), and decode entities. Newlines are preserved — the canvas flattens
// them to spaces (one row per record) while the Detail viewer re-parses this
// string and pretty-prints the markup. Empty when nothing useful remains.
std::string cleanInnerXml(std::string_view inner) {
    std::string_view t = trimWs(inner);
    if (t.empty()) return {};
    std::string s = decodeEntities(stripCdata(removeElement(t, "ThreadId")));
    return std::string(trimWs(s));
}

// The text of the first <Message type="string">…</Message> child element,
// decoded. Empty if absent. This is the human-readable command/response payload
// that the Message="…" attribute only labels ("Sending command"); surfacing it
// puts the relevant info on the canvas without opening the Detail viewer.
std::string extractStringMessage(std::string_view inner) {
    size_t pos = 0;
    while ((pos = inner.find("<Message", pos)) != npos) {
        size_t gt = inner.find('>', pos);
        if (gt == npos) break;
        // Require a tag boundary after "<Message" so the sibling <MessageType>
        // element doesn't match; skip self-closing tags (they have no content).
        char after = (pos + 8 < inner.size()) ? inner[pos + 8] : '\0';
        bool boundary = (after == ' ' || after == '\t' || after == '>');
        bool selfClose = (gt > pos && inner[gt - 1] == '/');
        std::string_view tag = inner.substr(pos, gt - pos + 1);
        if (boundary && !selfClose && attr(tag, "type") == "string") {
            size_t ce = inner.find("</Message>", gt + 1);
            std::string_view content =
                inner.substr(gt + 1, (ce == npos ? inner.size() : ce) - (gt + 1));
            std::string v = decodeEntities(trimWs(content));
            for (char& c : v)
                if (c == '\n' || c == '\r' || c == '\t') c = ' ';
            return v;
        }
        pos = gt + 1;
    }
    return {};
}

std::string stripChannel(std::string_view ch) {
    if (ch.rfind("Tecan/", 0) == 0) return std::string(ch.substr(6));
    return std::string(ch);
}

// Map FluentControl Type/Severity to a named style tag so each line is colored
// and filterable in the Tags panel. Severity dominates; then Type.
const char* stylePrefix(std::string_view type, std::string_view sev) {
    if (sev == "Error") return "<error>";
    if (sev == "Warning") return "<warning>";
    if (sev == "Debug") return "<debug>";
    if (type == "Note") return "<note>";
    if (type == "WebInfo") return "<web>";
    return "";
}
}  // namespace

bool FluentUlfParser::looksLikeUlf(std::string_view head) {
    std::string_view h = head.substr(0, std::min<size_t>(head.size(), 4096));
    if (h.find("<xmllog") != npos) return true;
    return h.find("<Log ") != npos && h.find("TimeStamp=") != npos;
}

void FluentUlfParser::reset() { recNo_ = 0; }

void FluentUlfParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t FluentUlfParser::feed(std::string_view data, LogModel& model, bool final) {
    Tokenizer tok(model.styles);
    std::vector<Run> runs;
    std::vector<std::string> styles;

    size_t pos = 0;
    size_t consumed = 0;
    while ((pos = data.find("<Log", pos)) != npos) {
        char after = (pos + 4 < data.size()) ? data[pos + 4] : '\0';
        if (after != ' ' && after != '>' && after != '\t' && after != '\r' && after != '\n') {
            pos += 4;
            continue;
        }

        // Scan to the end of the start tag, honoring quoted attribute values.
        size_t i = pos + 4;
        bool inq = false, self = false;
        size_t tagEnd = npos;
        for (; i < data.size(); ++i) {
            char c = data[i];
            if (c == '"') inq = !inq;
            else if (c == '>' && !inq) { tagEnd = i; self = (data[i - 1] == '/'); break; }
        }
        if (tagEnd == npos) break;  // start tag not complete yet

        std::string_view startTag = data.substr(pos, tagEnd - pos + 1);
        size_t recEnd = tagEnd + 1;
        std::string_view inner;
        if (!self) {
            size_t e = data.find("</Log>", tagEnd + 1);
            if (e == npos && !final) break;  // multi-line record not complete yet
            inner = data.substr(tagEnd + 1, (e == npos ? data.size() : e) - (tagEnd + 1));
            recEnd = (e == npos) ? data.size() : e + 6;
        }
        pos = recEnd;
        consumed = recEnd;

        std::string_view ts = attr(startTag, "TimeStamp");
        std::string_view ch = attr(startTag, "Channel");
        std::string_view ty = attr(startTag, "Type");
        std::string_view sv = attr(startTag, "Severity");
        std::string_view msgRaw = attr(startTag, "Message");

        ++recNo_;
        std::string msg = stylePrefix(ty, sv);
        std::string label = decodeEntities(msgRaw);
        msg += label;
        // FluentControl records often carry child XML (the actual command, its
        // payload, an <Exception> stack trace, …) that the Message attribute
        // only labels ("Sending command"). Pull the readable <Message
        // type="string"> payload up next to the label so the relevant info shows
        // on the canvas, then append the whole inner XML (it also pretty-prints
        // when the line is opened in the Detail viewer).
        std::string summary = extractStringMessage(inner);
        if (!summary.empty()) {
            if (!label.empty()) msg += ": ";
            msg += summary;
        }
        std::string detail = cleanInnerXml(inner);
        if (!detail.empty()) {
            msg += "  ";
            msg += detail;
        }

        uint32_t tid = model.internThread(ch.empty() ? std::string_view("?") : ch);
        if (model.threadName(tid) == ch)  // set the friendly display name once
            model.setThreadName(tid, stripChannel(ch));

        runs.clear();
        styles.clear();
        tok.tokenize(msg, runs, &styles);
        model.addLine(tid, recNo_, ts, msg, /*hasCrc=*/false, /*crcOk=*/false, styles);
    }

    return consumed;
}

}  // namespace lv
