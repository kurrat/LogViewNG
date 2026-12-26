#include "doctest/doctest.h"

#include <string>

#include "helpers.h"

using namespace lvt;

static std::string FormatOf(std::string_view text) { return lv::MakeParser(text)->name(); }

TEST_CASE("each sample is detected as its format") {
    CHECK(FormatOf(Sample("pegasus.log")) == "Pegasus");
    CHECK(FormatOf(Sample("evoware.log")) == "EVOware/Gemini");
    CHECK(FormatOf(Sample("fluentcontrol.ulf")) == "FluentControl ULF");
    CHECK(FormatOf(Sample("director.log")) == "Director/FlowPilot");
    CHECK(FormatOf(Sample("bionex-log.txt")) == "BioNex");
    CHECK(FormatOf(Sample("zed.log")) == "Zed");
    CHECK(FormatOf(Sample("buildmonitor.log")) == "BuildMonitor");
    CHECK(FormatOf(Sample("nimbra.log")) == "Nimbra");
    CHECK(FormatOf(Sample("apache-access.log")) == "Apache access");
    CHECK(FormatOf(Sample("apache-error.log")) == "Apache error");
    CHECK(FormatOf(Sample("iis-w3c.log")) == "IIS/W3C");
}

TEST_CASE("detection does not depend on the line ending") {
    for (const char* name : {"pegasus.log", "evoware.log", "fluentcontrol.ulf", "director.log",
                             "bionex-log.txt", "zed.log", "buildmonitor.log", "nimbra.log",
                             "apache-access.log", "apache-error.log", "iis-w3c.log"}) {
        const std::string text = Sample(name);
        CAPTURE(std::string(name));
        CHECK(FormatOf(WithLineEndings(text, true)) == FormatOf(WithLineEndings(text, false)));
    }
}

TEST_CASE("unknown text is read as Pegasus") {
    CHECK(FormatOf("") == "Pegasus");
    CHECK(FormatOf("just some words\nand more\n") == "Pegasus");
}

TEST_CASE("formats that look alike are told apart") {
    // The same date and time, four ways.
    CHECK(FormatOf("2026-01-15 10:00:01.125 [INFORMATION] step\n") == "Director/FlowPilot");
    CHECK(FormatOf("2026-01-15 10:00:01.125 INFO runner api: step\n") == "BuildMonitor");
    CHECK(FormatOf("2026-01-15 10:00:01 runner api: step\n") == "BuildMonitor");
    CHECK(FormatOf("2026-01-15T10:00:01+01:00 INFO  [editor] step\n") == "Zed");
}

TEST_CASE("a time before each line is Nimbra only with its name") {
    CHECK(FormatOf("14:28:31 nimbra 0.1.78 started (Windows 11)\n") == "Nimbra");
    CHECK(FormatOf("14:28:31 nimbra: opened 30 stored threads\n") == "Nimbra");
    CHECK(FormatOf("14:28:31 something else: opened\n14:28:32 and more\n") != "Nimbra");
    // One line without a time and it is not Nimbra's log.
    CHECK(FormatOf("a header\n14:28:31 nimbra: opened 30 stored threads\n") != "Nimbra");
}

TEST_CASE("an EVOware line is not taken for another format") {
    CHECK(FormatOf("A 23:59:52    Firmware command 1 sent\n") == "EVOware/Gemini");
    // A Pegasus line whose message starts like one.
    CHECK(FormatOf("100 : 2026.01.15-08:00:00.040 : A 23:59:52 text\n") == "Pegasus");
}

TEST_CASE("web server logs are told from text that only looks like them") {
    CHECK(FormatOf("10.0.0.21 - - [15/Jan/2026:14:00:01 +0100] \"GET / HTTP/1.1\" 200 5\n") ==
          "Apache access");
    // A bracketed word after a name, but no time in it and no request after it.
    CHECK(FormatOf("server - - [starting up] \"now\"\n") == "Pegasus");
    CHECK(FormatOf("10.0.0.21 - - [15/Jan/2026:14:00:01 +0100] started\n") == "Pegasus");
    CHECK(FormatOf("[Thu Jan 15 14:00:01 2026] [error] no module\n") == "Apache error");
    CHECK(FormatOf("[Thu Jan 15 14:00:01 2026] only a time\n") == "Pegasus");
    // A piece from the middle of an error log may begin inside a stack.
    CHECK(FormatOf("#1 {main}\n[Thu Jan 15 14:00:01.000001 2026] [core:notice] [pid 1] up\n") ==
          "Apache error");
    CHECK(FormatOf("#Fields: date time c-ip\n2026-01-15 15:00:01 10.0.0.21\n") == "IIS/W3C");
    CHECK(FormatOf("# a comment\n2026-01-15 15:00:01 runner api: step\n") != "IIS/W3C");
}
