// Log-format parser interface. Parsers are *resumable*: feed() consumes whole
// lines/records and keeps internal state (e.g. the Pegasus running CRC) so that
// appended data can be parsed incrementally for follow-tail.
#pragma once

#include <cstddef>
#include <string_view>

namespace lv {

class LogModel;

class ILogParser {
public:
    virtual ~ILogParser() = default;

    // Reset all internal state for a fresh file.
    virtual void reset() = 0;

    // Parse complete units from `data` into `model` (appending). When `final`
    // is true, also parse a trailing unit that lacks a terminating newline.
    // Returns the number of bytes consumed (the caller keeps the remainder).
    // Does NOT apply the filter — the caller decides when to refilter.
    virtual size_t feed(std::string_view data, LogModel& model, bool final) = 0;

    // Convenience full parse: reset(), feed(all, final=true), applyFilter().
    virtual void parse(std::string_view data, LogModel& model) = 0;

    virtual const char* name() const = 0;

    // The local date the file was last written, for formats whose lines carry
    // a time but no date (Nimbra). Call after reset(), before the first feed().
    virtual void setFileDate(int /*year*/, int /*month*/, int /*day*/) {}

    // True for such a format: its dates are right only when the first feed()
    // holds the whole file as it is now, with setFileDate called before.
    virtual bool datedByFile() const { return false; }

    // True for a format that is no text growing by lines (a Windows event log):
    // it is read whole, and cannot be followed.
    virtual bool wholeFile() const { return false; }
};

}  // namespace lv
