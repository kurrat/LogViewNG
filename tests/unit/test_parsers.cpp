#include "doctest/doctest.h"

#include <string>

#include "helpers.h"

using namespace lvt;

namespace {
const char* const kSamples[] = {"pegasus.log",  "evoware.log", "fluentcontrol.ulf",
                                "director.log", "bionex-log.txt", "zed.log",
                                "buildmonitor.log", "nimbra.log"};

bool SameLines(const Parsed& a, const Parsed& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const lv::LogLine& x = a.model.line(i);
        const lv::LogLine& y = b.model.line(i);
        if (a.thread(i) != b.thread(i) || a.ts(i) != b.ts(i) || a.msg(i) != b.msg(i) ||
            a.style(i) != b.style(i) || x.tsKey != y.tsKey || x.srcLineNo != y.srcLineNo ||
            x.hasCrc != y.hasCrc || x.crcOk != y.crcOk)
            return false;
    }
    return true;
}
}  // namespace

// Follow-tail hands a parser whatever has been written so far, so a line may
// arrive in two pieces. Wherever the cut falls, the result must be the same.
TEST_CASE("a log fed in two parts parses as the whole, wherever it is cut") {
    for (const char* name : kSamples) {
        const std::string text = Sample(name);
        REQUIRE_MESSAGE(!text.empty(), name);
        auto whole = Parse(text);
        size_t bad = 0, firstBad = 0;
        for (size_t cut = 0; cut <= text.size(); ++cut) {
            if (!SameLines(*whole, *ParseSplit(text, cut)) && bad++ == 0) firstBad = cut;
        }
        CAPTURE(std::string(name));
        CAPTURE(firstBad);
        CHECK(bad == 0);
    }
}

TEST_CASE("Windows line endings give the same lines") {
    for (const char* name : kSamples) {
        const std::string text = Sample(name);
        CAPTURE(std::string(name));
        CHECK(SameLines(*Parse(WithLineEndings(text, false)), *Parse(WithLineEndings(text, true))));
    }
}

TEST_CASE("a last line without a line ending is read") {
    for (const char* name : kSamples) {
        std::string text = Sample(name);
        auto whole = Parse(text);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
        CAPTURE(std::string(name));
        CHECK(Parse(text)->size() == whole->size());
    }
}

TEST_CASE("Pegasus: thread, time, message and checksum") {
    auto p = Parse(Sample("pegasus.log"));
    REQUIRE(p->size() == 51);
    // "<threaddef>" names the threads 100 and 200.
    CHECK(p->thread(2) == "Main");
    CHECK(p->thread(5) == "Pump");
    CHECK(p->ts(2) == "2026.01.15-08:00:00.120");
    CHECK(p->msg(2) == "Runtime engine <mark>Demo 1.0<clear> started");
    CHECK(p->style(3) == "NOK");
    for (size_t i = 0; i < p->size(); ++i) {
        CAPTURE(i);
        CHECK(p->model.line(i).hasCrc);
        CHECK(p->model.line(i).crcOk);
    }
}

TEST_CASE("Pegasus: a changed line fails its checksum") {
    std::string text = Sample("pegasus.log");
    size_t at = text.find("Runtime engine");
    REQUIRE(at != std::string::npos);
    text[at] = 'r';
    auto p = Parse(text);
    REQUIRE(p->size() == 51);
    CHECK(p->model.line(2).hasCrc);
    CHECK_FALSE(p->model.line(2).crcOk);
}

TEST_CASE("Director: the level becomes the style, one thread") {
    auto p = Parse("2026-01-15 10:00:01.125 [INFORMATION] Workflow step 1 finished in 7 ms\n"
                   "2026-01-15 10:00:04.125 [WARNING] Queue length 4 above threshold\n"
                   "2026-01-15 10:00:05.125 [ERROR] Step failed\n");
    REQUIRE(p->format == "Director/FlowPilot");
    REQUIRE(p->size() == 3);
    CHECK(p->ts(0) == "2026-01-15 10:00:01.125");
    CHECK(p->style(0) == "INFORMATION");
    CHECK(p->style(1) == "WARNING");
    CHECK(p->style(2) == "ERROR");
    CHECK(p->thread(0) == p->thread(2));
    CHECK(p->msg(1).find("Queue length 4 above threshold") != std::string::npos);
}

TEST_CASE("Zed: the module is the thread") {
    auto p = Parse("2026-01-15T11:00:01+01:00 INFO  [editor] Opened buffer 1\n"
                   "2026-01-15T11:00:05+01:00 WARN  [project::lsp] Language server is slow\n"
                   "2026-01-15T11:00:08+01:00 ERROR [project::lsp] Language server exited\n");
    REQUIRE(p->format == "Zed");
    REQUIRE(p->size() == 3);
    CHECK(p->thread(0) == "editor");
    CHECK(p->thread(1) == "project::lsp");
    CHECK(p->ts(0) == "2026-01-15 11:00:01");
    CHECK(p->style(1) == "WARNING");
    CHECK(p->style(2) == "ERROR");
    CHECK(p->model.line(0).tsKey == lv::PackTsKey(2026, 1, 15, 11, 0, 1, 0));
}

TEST_CASE("BuildMonitor: level, component and continuation lines") {
    auto p = Parse("2026-01-15 13:00:01.750 INFO runner api: job 1 accepted\n"
                   "2026-01-15 13:00:04.750 WARN commit watch: poll failed, trying again\n"
                   "2026-01-15 13:00:09.750 ERROR runner api: job 8 failed (exit code 3)\n"
                   "{\"detail\": \"a body without a time\"}\n");
    REQUIRE(p->format == "BuildMonitor");
    REQUIRE(p->size() == 4);
    CHECK(p->thread(0) == "runner api");
    CHECK(p->thread(1) == "commit watch");
    CHECK(p->style(0) == "INFORMATION");
    CHECK(p->style(1) == "WARNING");
    CHECK(p->style(2) == "ERROR");
    CHECK(p->ts(0) == "2026-01-15 13:00:01.750");
    // The untimed line belongs to the entry before it.
    CHECK(p->thread(3) == "runner api");
    CHECK(p->ts(3).empty());
    CHECK(p->style(3).empty());
    CHECK(p->model.line(3).tsKey == p->model.line(2).tsKey);
}

TEST_CASE("BuildMonitor: old logs without a level are judged by their wording") {
    auto p = Parse("2026/01/15 13:00:01 runner api: pass 141 ok, 0 failed\n"
                   "2026/01/15 13:00:02 runner api: pass 142 failed\n"
                   "2026/01/15 13:00:03 repo trigger poll failed: 503\n"
                   "2026/01/15 13:00:04 commit watch: started\n");
    REQUIRE(p->format == "BuildMonitor");
    REQUIRE(p->size() == 4);
    CHECK(p->style(0) == "INFORMATION");  // "0 failed" is a count
    CHECK(p->style(1) == "ERROR");
    CHECK(p->style(2) == "WARNING");      // a failed poll is tried again
    CHECK(p->thread(2) == "repo trigger");
    CHECK(p->ts(0) == "2026-01-15 13:00:01");  // shown like the new stamps
}

TEST_CASE("EVOware: the date comes from the header and rolls at midnight") {
    auto p = Parse("D759C3B5\n"
                   "20260115_235950 No user logged in\n"
                   "A 23:59:52    Firmware command 1 sent\n"
                   "F 23:59:58    Firmware command 2 sent\n"
                   "A 00:00:03    Firmware command 3 sent\n"
                   "              continued here\n");
    REQUIRE(p->format == "EVOware/Gemini");
    REQUIRE(p->size() == 6);
    CHECK(p->ts(2) == "2026.01.15-23:59:52");
    CHECK(p->thread(2) == "A");
    CHECK(p->thread(3) == "F");
    CHECK(p->msg(2) == "Firmware command 1 sent");
    CHECK(p->ts(4) == "2026.01.16-00:00:03");
    CHECK(p->model.line(3).tsKey < p->model.line(4).tsKey);
    // An indented line belongs to the entry before it.
    CHECK(p->thread(5) == "A");
    CHECK(p->msg(5) == "continued here");
}

TEST_CASE("Nimbra: threads, severity and the dropped prefix") {
    auto p = Parse(Sample("nimbra.log"));
    REQUIRE(p->format == "Nimbra");
    REQUIRE(p->size() == 13);
    CHECK(p->thread(0) == "nimbra");
    CHECK(p->msg(0).find("nimbra 0.1.80 started (Windows 11)") != std::string::npos);
    CHECK(p->msg(1) == "<INFORMATION>opened 30 stored threads");
    CHECK(p->style(4) == "WARNING");  // "took over 5 s; trying a second connection"
    // GPUI's line: its level, and its crate as the thread.
    CHECK(p->thread(6) == "gpui_windows");
    CHECK(p->style(6) == "WARNING");
    CHECK(p->msg(6) == "<WARNING>the window could not be drawn this frame");
    CHECK(p->style(7) == "ERROR");    // "checking for new mail failed"
    // A panic and the lines that belong to it.
    for (size_t i = 9; i <= 11; ++i) {
        CAPTURE(i);
        CHECK(p->thread(i) == "stderr");
        CHECK(p->style(i) == "ERROR");
    }
    // The app speaks again: no longer part of the panic.
    CHECK(p->thread(12) == "nimbra");
    CHECK(p->style(12) == "INFORMATION");
}

TEST_CASE("Nimbra: without the file's date the lines show their time") {
    auto p = Parse(Sample("nimbra.log"));
    CHECK(p->ts(0) == "23:58:40");
    CHECK_FALSE(lv::PlausibleTsKey(p->model.line(0).tsKey));
}

TEST_CASE("Nimbra: lines are dated back from the file's day, a day per midnight") {
    const int written[] = {2026, 3, 1};  // the day the last line was written
    auto p = Parse(Sample("nimbra.log"), written);
    REQUIRE(p->size() == 13);
    // The sample passes one midnight: it starts on the day before, in February.
    CHECK(p->ts(0) == "2026-02-28 23:58:40");
    CHECK(p->ts(4) == "2026-02-28 23:59:10");
    CHECK(p->ts(5) == "2026-03-01 00:00:05");
    CHECK(p->ts(12) == "2026-03-01 08:15:00");
    for (size_t i = 1; i < p->size(); ++i) {
        CAPTURE(i);
        CHECK(p->model.line(i - 1).tsKey <= p->model.line(i).tsKey);
    }
}

TEST_CASE("Nimbra: lines that follow later keep counting the days") {
    const int written[] = {2026, 3, 1};
    lv::LogModel model;
    auto parser = lv::MakeParser("23:59:00 nimbra: one\n");
    parser->reset();
    parser->setFileDate(written[0], written[1], written[2]);
    parser->feed("23:59:00 nimbra: one\n", model, false);
    parser->feed("00:00:30 nimbra: two\n", model, false);  // appended after midnight
    REQUIRE(model.lineCount() == 2);
    CHECK(model.ts(model.line(0)) == "2026-03-01 23:59:00");
    CHECK(model.ts(model.line(1)) == "2026-03-02 00:00:30");
}

TEST_CASE("Nimbra: wording that is a warning, an error or neither") {
    auto p = Parse("10:00:00 nimbra: Inbox did not load: no answer\n"
                   "10:00:01 nimbra: an account could not be checked (an error)\n"
                   "10:00:02 nimbra: a message was sent in a form that could not be read, so it was passed over\n"
                   "10:00:03 nimbra: the mail server took too long to answer; trying again in 5 s\n"
                   "10:00:04 nimbra: cannot check notification permission\n"
                   "10:00:05 nimbra: indexed Inbox (100 of 240 messages) in 130 ms\n"
                   "10:00:06 nimbra: crashed (SIGSEGV: bad memory access)\n"
                   "10:00:07 nimbra: older mail all kept (120 threads, 0 passed over)\n"
                   "10:00:08 nimbra: older mail all kept (120 threads, 10 passed over)\n"
                   "10:00:09 nimbra: sending again: 0 failed\n"
                   "10:00:10 nimbra: sending again: 10 failed\n");
    REQUIRE(p->size() == 11);
    CHECK(p->style(0) == "ERROR");
    CHECK(p->style(1) == "ERROR");
    CHECK(p->style(2) == "WARNING");  // skipped, no more
    CHECK(p->style(3) == "WARNING");
    CHECK(p->style(4) == "WARNING");
    CHECK(p->style(5) == "INFORMATION");
    CHECK(p->style(6) == "ERROR");
    // A count of none is neither; one that only ends in a zero is.
    CHECK(p->style(7) == "INFORMATION");
    CHECK(p->style(8) == "WARNING");
    CHECK(p->style(9) == "INFORMATION");
    CHECK(p->style(10) == "ERROR");
}

TEST_CASE("Nimbra: each start of the app has the tag START") {
    auto p = Parse(Sample("nimbra.log"));
    size_t starts = 0;
    for (size_t i = 0; i < p->size(); ++i)
        if (p->msg(i).find("<START>") != std::string::npos) ++starts;
    CHECK(starts == 2);
    CHECK(p->msg(0).starts_with("<INFORMATION><START>nimbra 0.1.80 started"));
    CHECK(p->style(0) == "INFORMATION");  // its severity stays the first tag
    REQUIRE(p->model.styles.find("START"));
}
