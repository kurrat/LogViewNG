// Parser for the Nimbra mail app's debug log (nimbra.log, nimbra.old.log).
//
// Nimbra copies what it prints to stderr into the file, each line after the time
// it was printed (src/logging.rs):
//   14:28:31 nimbra 0.1.78 started (Windows 11)
//   14:34:52 nimbra: indexed Inbox (100 of 2417 messages) in 130 ms
//   09:12:03 nimbra [WARN gpui_windows::window] device lost
//   18:13:43 thread 'main' (16012) panicked at src\message_window.rs:102:22:
//
// The "nimbra: " prefix is dropped and such lines get the thread "nimbra"; a
// bracketed "[LEVEL target]" line (GPUI's log) takes its level and its crate as
// the thread; anything else printed (a panic, its note) is thread "stderr".
// Where the app wrote no level the severity is read from the wording.
//
// The log has no dates. With the file's date (setFileDate, the day of the last
// write) the parser counts the midnights in the file - a time earlier than the
// line before - and dates the lines back from the last one. A pause of more than
// a day cannot be seen, so dates before such a pause are too late; without the
// file's date the lines show their time only.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

class NimbraParser : public ILogParser {
public:
    void reset() override;
    size_t feed(std::string_view data, LogModel& model, bool final) override;
    void parse(std::string_view data, LogModel& model) override;
    const char* name() const override { return "Nimbra"; }
    void setFileDate(int year, int month, int day) override;
    bool datedByFile() const override { return true; }

    // Heuristic: every one of the head's first non-empty lines starts with
    // "HH:MM:SS" and at least one goes on with "nimbra".
    static bool looksLikeNimbra(std::string_view head);

private:
    void ensureStyles(LogModel& model);

    uint32_t lineNo_ = 0;
    uint32_t lastThreadId_ = 0;
    bool haveThread_ = false;
    bool defined_ = false;
    bool inPanic_ = false;   // lines after "panicked at", until the app speaks again
    int64_t fileDay_ = -1;   // day number of the file's last write; -1 unknown
    int64_t curDay_ = -1;    // day number of the line being read; -1 no dates
    int lastSec_ = -1;       // seconds since midnight of the last timed line
};

}  // namespace lv
