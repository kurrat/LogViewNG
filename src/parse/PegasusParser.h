// Parser for Pegasus text logs. (EVOware / Gemini share a different, older
// format — see parse/EVOwareParser.h.)
//
// Line format:  thread : yyyy.mm.dd-hh:mm:ss[.zzz] : message<STX>crc8<ETX>
// The message may carry inline markup tags and (for some sources) a leading
// profiler float. A running CRC-32 is validated per line; bad lines are
// flagged. <threaddef> sets a friendly thread name; <logstyledef> registers a
// style. See parse/Crc32.h for the checksum details.
#pragma once

#include <string_view>
#include <vector>

#include "parse/Crc32.h"
#include "parse/ILogParser.h"
#include "parse/Tokenizer.h"

namespace lv {

class LogModel;

class PegasusParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Pegasus"; }

    // Heuristic: does this buffer look like a Pegasus text log?
    static bool looksLikePegasus(std::string_view head);

private:
    Crc32 crc_;
    uint32_t runningCrc_ = 0;
    uint32_t lineNo_ = 0;
    int msecOffs_ = -1;
    uint32_t lastThread_ = 0;
    bool haveThread_ = false;
};

}  // namespace lv
