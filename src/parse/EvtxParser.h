// Reader for Windows event logs (.evtx), without the Windows event log API: the
// file is read as it is, so a log of any machine opens, and fast.
//
// The file: a 4096-byte header ("ElfFile"), then chunks of 64 KiB ("ElfChnk").
// A chunk holds event records ("**"), each a binary XML document. Its element
// names and templates are stored once per chunk and referred to by offset; a
// record is mostly a template and the values to put into it.
//
// What a record becomes:
//   time      <TimeCreated SystemTime>, shown in local time (as Event Viewer does)
//   thread    the provider, without "Microsoft-Windows-"
//   severity  <Level>: 1 critical and 2 error = ERROR, 3 = WARNING, 5 = DEBUG,
//             else INFORMATION; an audit failure (Security log) = WARNING
//   message   "[event id] " and the event's data, "Name=value, …". The text
//             Event Viewer shows comes from the provider's message DLLs, which
//             are not read: the data is what the event itself holds. A forwarded
//             event that carries its text (<RenderingInfo>) shows that.
//
// Chunks are read in the order of their records (a full log wraps around). The
// whole file is one unit: follow-tail does not apply (wholeFile()).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class EvtxParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Windows event log"; }
    bool wholeFile() const override { return true; }

    static bool looksLikeEvtx(std::string_view head);

    // A FILETIME (100 ns since 1601, UTC) as "yyyy-mm-dd hh:mm:ss.mmm", in
    // local time or in UTC. Empty for a time before 1970.
    static std::string FormatFileTime(uint64_t fileTime, bool local);

private:
    uint32_t lineNo_ = 0;
    bool headerDone_ = false;
};

}  // namespace lv
