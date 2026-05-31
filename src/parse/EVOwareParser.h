// Parser for classic Freedom EVOware / Gemini text logs.
//
// File shape:
//   D759C3B5                                <- 8-hex file checksum (1st line)
//   20260407_111457 No user logged in       <- yyyymmdd_hhmmss + message header
//                 Freedom EVOware, Version…  <- 14-col indented continuation
//   A 11:14:58    HLM_LOGIN Result:0         <- <class> <hh:mm:ss> + message
//                 dongle type EVO found      <- continuation of the line above
//
// Each entry line begins with a single message-class letter, a space, an
// hh:mm:ss time, then the message at a fixed column (14). The date lives only
// in the yyyymmdd_hhmmss header, so the parser carries it forward and pairs it
// with each line's time (rolling the day over at midnight) to synthesize a full
// Pegasus-style timestamp for display and for the chronological merge key. The
// class letter becomes the line's "thread" so it is filterable. Indented lines
// without a leading class/time attach to the previous entry as continuation
// text. There is no CRC trailer (unlike Pegasus).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"
#include "parse/Tokenizer.h"

namespace lv {

class LogModel;

class EVOwareParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "EVOware/Gemini"; }

    // Heuristic: a "<class> hh:mm:ss" entry line appears in the head before any
    // Pegasus "thread : timestamp :" line.
    static bool looksLikeEVOware(std::string_view head);

private:
    uint32_t lineNo_ = 0;
    uint32_t lastThread_ = 0;
    bool haveThread_ = false;

    // Carried-forward date from the yyyymmdd_hhmmss header (0 = not yet seen).
    int curY_ = 0, curM_ = 0, curD_ = 0;
    int lastSec_ = -1;  // last time-of-day in seconds, to detect midnight rollover
};

}  // namespace lv
