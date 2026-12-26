#include "doctest/doctest.h"

#include <string>

#include "helpers.h"

using namespace lvt;

TEST_CASE("Generic: time, level, thread in brackets, and the lines of a stack") {
    auto p = Parse(Sample("generic.log"));
    REQUIRE(p->format == "Generic");
    REQUIRE(p->size() == 10);
    CHECK(p->ts(0) == "2026-01-15 16:00:01.120");  // "16:00:01,120"
    CHECK(p->model.line(0).tsKey == lv::PackTsKey(2026, 1, 15, 16, 0, 1, 120));
    CHECK(p->thread(0) == "main");
    CHECK(p->thread(2) == "worker-1");
    CHECK(p->msg(0) == "<INFORMATION>com.example.App - Starting demo 1.0");
    CHECK(p->style(1) == "DEBUG");
    CHECK(p->style(4) == "WARNING");
    CHECK(p->style(6) == "ERROR");
    for (size_t i = 7; i <= 8; ++i) {
        CAPTURE(i);
        CHECK(p->thread(i) == "worker-1");
        CHECK(p->ts(i).empty());
        CHECK(p->model.line(i).tsKey == p->model.line(6).tsKey);
    }
}

TEST_CASE("Generic: the layouts of the usual loggers") {
    auto p = Parse("2026-01-15 16:00:01,120 - app.pump - WARNING - Python's layout\n"
                   "2026-01-15T16:00:02.250+01:00  INFO 4120 --- [  scheduler-1] c.e.Jobs : Spring Boot's\n"
                   "2026-01-15 16:00:03, Info                  CBS    Windows servicing\n"
                   "2026-01-15 16:00:04.500 +01:00 [ERR] Serilog's\n"
                   "[2026-01-15 16:00:05] [debug] the time in brackets\n"
                   "2026-01-15 16:00:06 Disk error on drive 2\n"
                   "15.01.2026 16:00:07 FATAL: day first\n"
                   "2026-01-15T16:00:08.123456789Z a container's line\n"
                   "2026-01-15 16:00:09 | TRACE | worker | piped\n"
                   "2026-01-15 16:00:10 -5 degrees\n");
    REQUIRE(p->format == "Generic");
    REQUIRE(p->size() == 10);
    CHECK(p->thread(0) == "app.pump");
    CHECK(p->msg(0) == "<WARNING>Python's layout");
    CHECK(p->thread(1) == "scheduler-1");
    CHECK(p->ts(1) == "2026-01-15 16:00:02.250");
    CHECK(p->msg(1) == "<INFORMATION>c.e.Jobs : Spring Boot's");
    CHECK(p->msg(2) == "<INFORMATION>CBS    Windows servicing");
    CHECK(p->ts(3) == "2026-01-15 16:00:04.500");
    CHECK(p->msg(3) == "<ERROR>Serilog's");
    CHECK(p->ts(4) == "2026-01-15 16:00:05");
    CHECK(p->msg(4) == "<DEBUG>the time in brackets");
    // A level word inside the message is none.
    CHECK(p->thread(5) == "log");
    CHECK(p->msg(5) == "<INFORMATION>Disk error on drive 2");
    CHECK(p->ts(6) == "2026-01-15 16:00:07");
    CHECK(p->msg(6) == "<ERROR>day first");
    CHECK(p->ts(7) == "2026-01-15 16:00:08.123");
    CHECK(p->msg(7) == "<INFORMATION>a container's line");
    CHECK(p->msg(8) == "<TRACE>worker | piped");
    CHECK(p->msg(9) == "<INFORMATION>-5 degrees");
}

TEST_CASE("Syslog: the program is the thread, the wording the severity") {
    auto p = Parse(Sample("syslog.log"));
    REQUIRE(p->format == "Syslog");
    REQUIRE(p->size() == 9);
    CHECK(p->thread(0) == "systemd");
    CHECK(p->msg(0) == "<INFORMATION>[1] Started Demo Pump Service.");
    CHECK(p->thread(2) == "kernel");
    CHECK(p->msg(2) == "<INFORMATION>usb 1-1: new high-speed USB device number 4");
    CHECK(p->style(3) == "WARNING");
    CHECK(p->style(5) == "ERROR");
    // Another host than the file's first goes in front of the program.
    CHECK(p->thread(7) == "other-host/pumpd");
    // Without the file's date there is no year.
    CHECK(p->ts(0) == "01-15 17:00:01");
}

TEST_CASE("Syslog: the year is counted back from the file's day, and on in January") {
    const int written[] = {2026, 1, 2};
    auto p = Parse("Dec 31 23:59:58 demo-host pumpd[940]: one\n"
                   "Jan  1 00:00:03 demo-host pumpd[940]: two\n"
                   "Jan  2 08:00:00 demo-host last message repeated 3 times\n",
                   written);
    REQUIRE(p->format == "Syslog");
    REQUIRE(p->size() == 3);
    CHECK(p->ts(0) == "2025-12-31 23:59:58");
    CHECK(p->ts(1) == "2026-01-01 00:00:03");
    CHECK(p->model.line(0).tsKey < p->model.line(1).tsKey);
    CHECK(p->thread(2) == "syslog");  // a line without a program
    CHECK(p->msg(2) == "<INFORMATION>last message repeated 3 times");
}

TEST_CASE("Syslog: RFC 5424 and rsyslog's time") {
    auto p = Parse("<34>1 2026-01-15T17:00:01.003Z demo-host su 812 ID47 - 'su root' failed for anna\n"
                   "<165>1 2026-01-15T17:00:02.003Z demo-host pumpd - - [origin ip=\"10.0.0.5\"][meta seq=\"7\"] started\n"
                   "<12>1 2026-01-15T17:00:03Z demo-host pumpd 940 - - pressure high\n"
                   "<15>1 2026-01-15T17:00:04Z demo-host pumpd 940 - - polled\n");
    REQUIRE(p->format == "Syslog");
    REQUIRE(p->size() == 4);
    CHECK(p->thread(0) == "su");
    CHECK(p->ts(0) == "2026-01-15 17:00:01.003");
    CHECK(p->style(0) == "ERROR");  // <34>: severity 2
    CHECK(p->msg(0) == "<ERROR>[812] 'su root' failed for anna");
    CHECK(p->msg(1) == "<INFORMATION>started");  // <165>: severity 5; the data in brackets is left out
    CHECK(p->style(2) == "WARNING");
    CHECK(p->style(3) == "DEBUG");

    auto r = Parse("2026-01-15T17:00:01.123456+01:00 demo-host pumpd[940]: valve 2 opened\n");
    REQUIRE(r->format == "Syslog");
    CHECK(r->thread(0) == "pumpd");
    CHECK(r->ts(0) == "2026-01-15 17:00:01.123");
    CHECK(r->msg(0) == "<INFORMATION>[940] valve 2 opened");
}

TEST_CASE("JSON lines: time, level, logger and message by their names") {
    auto p = Parse(Sample("jsonlines.jsonl"));
    REQUIRE(p->format == "JSON lines");
    REQUIRE(p->size() == 8);
    CHECK(p->thread(0) == "app");
    CHECK(p->ts(0) == "2026-01-15 18:00:01.250");
    CHECK(p->msg(0) == "<INFORMATION>Starting demo version=1.0");
    CHECK(p->style(1) == "DEBUG");
    CHECK(p->msg(1) == "<DEBUG>Loaded settings count=12");
    CHECK(p->style(3) == "WARNING");
    CHECK(p->msg(4) == "<INFORMATION>Job finished job=2 user=\"anna b\"");
    // A value of several lines: its first line stays, the others follow.
    CHECK(p->msg(5) == "<ERROR>Job failed job=1 stack=\"IllegalStateException: pump not ready\" "
                       "tags=[\"pump\",\"retry\"]");
    CHECK(p->msg(6) == "  at Pump.start (pump.js:42)");
    CHECK(p->thread(6) == "queue");
    CHECK(p->model.line(6).tsKey == p->model.line(5).tsKey);
    CHECK(p->model.line(6).srcLineNo == p->model.line(5).srcLineNo);
}

TEST_CASE("JSON lines: other names, numbers as time and level, escapes") {
    auto p = Parse("{\"level\":30,\"time\":1768500001250,\"name\":\"api\",\"msg\":\"pino\"}\n"
                   "{\"@t\":\"2026-01-15T18:00:02.5Z\",\"@l\":\"Error\",\"@m\":\"Serilog \\\"x\\\" \\u00b5l \\ud83d\\ude00\",\"SourceContext\":\"Demo.Pump\"}\n"
                   "{\"ts\":1768500003.5,\"severity\":\"WARNING\",\"message\":\"seconds\",\"ctx\":{\"a\":[1,2],\"b\":\"}\"}}\n"
                   "{\"level\":50,\"time\":1768500004000,\"msg\":\"no logger\",\"ok\":false,\"n\":null}\n"
                   "{\"log\":\"a container's line\\n\",\"stream\":\"stderr\",\"time\":\"2026-01-15T18:00:05.123456789Z\"}\n"
                   "not json\n");
    REQUIRE(p->format == "JSON lines");
    REQUIRE(p->size() == 6);
    CHECK(p->thread(0) == "api");
    CHECK(p->style(0) == "INFORMATION");
    CHECK(p->msg(0) == "<INFORMATION>pino");
    // A number is shown in local time: the zone may shift the hour, not the rest.
    REQUIRE(p->ts(0).size() == 23);
    CHECK(p->ts(0).substr(17) == "01.250");
    CHECK(lv::PlausibleTsKey(p->model.line(0).tsKey));
    CHECK(p->thread(1) == "Demo.Pump");
    CHECK(p->ts(1) == "2026-01-15 18:00:02.500");
    CHECK(p->msg(1) == "<ERROR>Serilog \"x\" \xC2\xB5l \xF0\x9F\x98\x80");
    CHECK(p->ts(2).substr(17) == "03.500");
    CHECK(p->msg(2) == "<WARNING>seconds ctx={\"a\":[1,2],\"b\":\"}\"}");
    CHECK(p->thread(3) == "json");
    CHECK(p->msg(3) == "<ERROR>no logger ok=false n=null");
    CHECK(p->thread(4) == "stderr");
    CHECK(p->msg(4) == "<INFORMATION>a container's line");
    CHECK(p->ts(4) == "2026-01-15 18:00:05.123");
    CHECK(p->msg(5) == "not json");
    CHECK(p->style(5).empty());
}

TEST_CASE("logfmt: the same fields, as key=value") {
    auto p = Parse(Sample("logfmt.log"));
    REQUIRE(p->format == "logfmt");
    REQUIRE(p->size() == 6);
    CHECK(p->thread(0) == "app");
    CHECK(p->ts(0) == "2026-01-15 19:00:01");
    CHECK(p->msg(0) == "<INFORMATION>Starting demo version=1.0");
    CHECK(p->style(2) == "WARNING");
    CHECK(p->msg(3) == "<INFORMATION>Job finished job=2 user=\"anna b\"");
    CHECK(p->msg(4) == "<ERROR>Job failed job=1 err=\"pump not ready\"");
    CHECK(p->msg(5) == "<INFORMATION>Stopped");
}

TEST_CASE("nginx error: the worker is the thread") {
    auto p = Parse(Sample("nginx-error.log"));
    REQUIRE(p->format == "nginx error");
    REQUIRE(p->size() == 6);
    CHECK(p->thread(0) == "worker 1234");
    CHECK(p->thread(1) == "worker 1235");
    CHECK(p->ts(0) == "2026-01-15 20:00:01");
    CHECK(p->msg(0) == "<INFORMATION>nginx/1.26.0 started");
    CHECK(p->msg(1) == "<INFORMATION>*1 client 10.0.0.21 closed keepalive connection");
    CHECK(p->style(2) == "WARNING");
    CHECK(p->style(3) == "ERROR");
    CHECK(p->style(4) == "ERROR");
}

TEST_CASE("logcat: the tag is the thread, the letter the severity") {
    auto p = Parse(Sample("logcat.log"));
    REQUIRE(p->format == "Android logcat");
    REQUIRE(p->size() == 9);
    CHECK(p->msg(0) == "--------- beginning of main");
    CHECK(p->thread(0) == "logcat");
    CHECK(p->thread(1) == "DemoApp");
    CHECK(p->ts(1) == "01-15 21:00:01.100");  // no year without the file's date
    CHECK(p->msg(1) == "<INFORMATION>Starting demo 1.0");
    CHECK(p->style(2) == "DEBUG");
    CHECK(p->style(3) == "WARNING");
    CHECK(p->style(4) == "ERROR");
    CHECK(p->thread(6) == "logcat");
    CHECK(p->thread(7) == "ActivityManager");
    CHECK(p->msg(7) == "<INFORMATION>Displayed com.example.demo/.MainActivity: +350ms");
    CHECK(p->style(8) == "TRACE");
}

TEST_CASE("logcat: the year from the file's day or from the line, and the \"time\" output") {
    const int written[] = {2026, 1, 15};
    auto p = Parse(Sample("logcat.log"), written);
    CHECK(p->ts(1) == "2026-01-15 21:00:01.100");
    CHECK(lv::PlausibleTsKey(p->model.line(1).tsKey));

    auto q = Parse("2025-11-30 21:00:01.100  1234  1250 W PumpService: with its year\n"
                   "11-30 21:00:02.100 E/PumpService( 1234): the time output\n");
    REQUIRE(q->format == "Android logcat");
    REQUIRE(q->size() == 2);
    CHECK(q->ts(0) == "2025-11-30 21:00:01.100");
    CHECK(q->style(0) == "WARNING");
    CHECK(q->thread(1) == "PumpService");
    CHECK(q->style(1) == "ERROR");
    CHECK(q->msg(1) == "<ERROR>the time output");
}

TEST_CASE("Windows event log: provider, level, data, in the order of time") {
    const std::string file = Sample("eventlog.evtx");
    auto p = Parse(file);
    REQUIRE(p->format == "Windows event log");
    REQUIRE(p->size() == 5);
    // The file holds its later chunk first, and event 3 before its time.
    CHECK(p->msg(0) == "<INFORMATION>[100] Unit=Pump 1, Count=250");
    CHECK(p->msg(1) == "<ERROR>[101] Unit=Pump 2, Count=0");
    CHECK(p->msg(2) == "<WARNING>[201] Queue length 4 above threshold");  // "(NULL)" left out
    CHECK(p->msg(3) == "<WARNING>[4625] Unit=anna, Count=3");             // an audit failure
    CHECK(p->msg(4) == "<INFORMATION>[102] Dispensed 250 \xC2\xB5l into plate 7, done");
    CHECK(p->thread(0) == "Demo-PumpService");
    CHECK(p->thread(2) == "Demo-Scheduler");  // without "Microsoft-Windows-"
    // Local time: the zone may shift the hour, not the rest.
    REQUIRE(p->ts(1).size() == 23);
    CHECK(p->ts(1).substr(17) == "02.125");
    for (size_t i = 1; i < p->size(); ++i) {
        CAPTURE(i);
        CHECK(p->model.line(i - 1).tsKey < p->model.line(i).tsKey);
    }
}

TEST_CASE("Windows event log: a file cut short is read as far as it goes") {
    const std::string file = Sample("eventlog.evtx");
    REQUIRE(file.size() == 4096 + 2 * 65536);
    // Every cut: no crash, never more events than the file has.
    for (size_t cut = 0; cut < file.size(); cut += 97) {
        auto p = Parse(std::string_view(file).substr(0, cut));
        CAPTURE(cut);
        CHECK(p->size() <= 5);
    }
    // Only the first chunk: its two events.
    CHECK(Parse(std::string_view(file).substr(0, 4096 + 65536))->size() == 2);
    // Bytes changed inside an event: the others still read.
    std::string broken = file;
    for (size_t i = 4096 + 65536 + 600; i < 4096 + 65536 + 700; ++i) broken[i] = (char)0xEE;
    CHECK(Parse(broken)->size() >= 2);
}
