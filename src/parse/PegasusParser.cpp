#include "parse/PegasusParser.h"

#include <cctype>

#include "model/LogModel.h"

namespace lv {

namespace {

constexpr char STX = '\x02';
constexpr char ETX = '\x03';

// Decode the STX..ETX CRC trailer chars (each char = nibble + 64) into a
// 32-bit value, reading most-significant nibble from the last char (matches
// the legacy backward read loop).
uint32_t decodeCrc(std::string_view crc) {
    uint32_t v = 0;
    for (size_t i = crc.size(); i-- > 0;) {
        int nib = static_cast<unsigned char>(crc[i]) - 64;
        v = (v << 4) | static_cast<uint32_t>(nib & 0xF);
    }
    return v;
}

}  // namespace

bool PegasusParser::looksLikePegasus(std::string_view head) {
    // First non-empty line should contain " : " near the start and a Pegasus
    // timestamp shape (yyyy.mm.dd-hh:mm:ss). Cheap heuristic, refined when the
    // ULF detector lands (Phase 8).
    size_t nl = head.find('\n');
    std::string_view line = head.substr(0, nl == std::string_view::npos ? head.size() : nl);
    size_t sep = line.find(" : ");
    if (sep == std::string_view::npos || sep >= 29) return false;
    // Expect "-" between date and time at a fixed offset after the separator.
    size_t dash = sep + 3 + 10;  // thread : yyyy.mm.dd[-]
    return dash < line.size() && line[dash] == '-';
}

void PegasusParser::reset() {
    runningCrc_ = 0;
    lineNo_ = 0;
    msecOffs_ = -1;
    lastThread_ = 0;
    haveThread_ = false;
}

void PegasusParser::parse(std::string_view data, LogModel& model) {
    reset();
    feed(data, model, /*final=*/true);
    model.applyFilter();
}

size_t PegasusParser::feed(std::string_view data, LogModel& model, bool final) {
    Tokenizer tok(model.styles);
    std::vector<Run> runs;
    std::vector<std::string> stylesUsed;

    size_t pos = 0;
    size_t consumed = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        bool haveNewline = (nl != std::string_view::npos);
        if (!haveNewline && !final) break;  // incomplete trailing line: wait for more
        size_t end = haveNewline ? nl : data.size();
        std::string_view raw = data.substr(pos, end - pos);
        pos = haveNewline ? nl + 1 : data.size();
        consumed = pos;

        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        if (raw.empty()) continue;

        ++lineNo_;

        // ---- split off the CRC trailer -------------------------------
        std::string_view lineText = raw;
        std::string_view crcChars;
        bool hasCrc = false;
        if (size_t s = raw.rfind(STX); s != std::string_view::npos) {
            size_t e = raw.find(ETX, s + 1);
            if (e == std::string_view::npos) e = raw.size();
            lineText = raw.substr(0, s);
            crcChars = raw.substr(s + 1, e - (s + 1));
            hasCrc = true;
        }

        // ---- CRC validation (running across lines) -------------------
        bool crcOk = false;
        if (hasCrc) {
            runningCrc_ ^= static_cast<uint32_t>(lineText.size());
            crc_.fold(reinterpret_cast<const unsigned char*>(lineText.data()),
                      lineText.size(), runningCrc_);
            crcOk = (decodeCrc(crcChars) == runningCrc_);
        }

        // ---- split thread / timestamp / message ----------------------
        std::string_view ts;
        std::string_view message = lineText;
        uint32_t threadId;

        size_t p = lineText.find(" : ");
        if (p != std::string_view::npos && p < 29) {
            std::string_view threadTok = lineText.substr(0, p);
            threadId = model.internThread(threadTok);
            haveThread_ = true;
            lastThread_ = threadId;

            if (msecOffs_ < 0 && p + 22 < lineText.size())
                msecOffs_ = (lineText[p + 22] == ' ') ? 0 : 4;
            int mo = msecOffs_ < 0 ? 4 : msecOffs_;

            size_t tsStart = p + 3;
            size_t tsLen = static_cast<size_t>(19 + mo);
            if (tsStart + tsLen <= lineText.size())
                ts = lineText.substr(tsStart, tsLen);

            size_t msgStart = p + 25 + static_cast<size_t>(mo);
            message = (msgStart <= lineText.size()) ? lineText.substr(msgStart)
                                                    : std::string_view{};
        } else {
            // Continuation / unparseable line: attribute to the previous
            // thread (multi-line messages), else a placeholder.
            threadId = haveThread_ ? lastThread_ : model.internThread("(none)");
        }

        // ---- <threaddef> : friendly thread name ----------------------
        if (size_t td = message.find("<threaddef>"); td != std::string_view::npos) {
            std::string_view after = message.substr(td + 11);
            std::string_view nm = after.substr(0, after.find('<'));
            if (nm.size() > 15) nm = nm.substr(0, 15);
            if (!nm.empty()) model.setThreadName(threadId, nm);
            // Keep the tag in the message so the line still shows text instead
            // of looking blank (Pegasus repeats <threaddef> rows on rotation).
        }

        // ---- <logstyledef> : register a style ------------------------
        if (lineNo_ < 3000 && message.rfind("<logstyledef>", 0) == 0) {
            std::string_view rest = message.substr(13);
            size_t lt = rest.find('<');
            size_t gt = rest.find('>');
            if (lt != std::string_view::npos && gt != std::string_view::npos && gt > lt) {
                std::string_view nm = rest.substr(0, lt);
                std::string_view def = rest.substr(lt + 1, gt - lt - 1);
                if (!nm.empty()) model.styles.define(nm, def);
            }
        }

        // ---- collect the style set carried by this line --------------
        runs.clear();
        stylesUsed.clear();
        tok.tokenize(message, runs, &stylesUsed);

        model.addLine(threadId, lineNo_, ts, message, hasCrc, crcOk, stylesUsed);
    }

    return consumed;
}

}  // namespace lv
