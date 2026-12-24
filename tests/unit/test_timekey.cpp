#include "doctest/doctest.h"

#include "io/LogFiles.h"
#include "model/TimeKey.h"

using namespace lv;

TEST_CASE("a packed timestamp unpacks to the same fields") {
    TsParts p = UnpackTsKey(PackTsKey(2026, 5, 28, 20, 40, 10, 132));
    CHECK(p.Y == 2026);
    CHECK(p.M == 5);
    CHECK(p.D == 28);
    CHECK(p.h == 20);
    CHECK(p.m == 40);
    CHECK(p.s == 10);
    CHECK(p.ms == 132);
}

TEST_CASE("every format's timestamp gives the same key") {
    const uint64_t want = PackTsKey(2026, 5, 28, 20, 40, 10, 132);
    CHECK(ParseTsKey("2026.05.28-20:40:10.132") == want);  // Pegasus
    CHECK(ParseTsKey("2026-05-28 20:40:10.132") == want);  // Fluent, Director
    CHECK(ParseTsKey("2026-05-28T20:40:10.132") == want);
    CHECK(ParseTsKey("2026-05-28 20:40:10") == PackTsKey(2026, 5, 28, 20, 40, 10, 0));
}

TEST_CASE("a day-first date is read as dd.mm.yyyy") {
    CHECK(ParseTsKey("05.09.2018-18:07:07") == PackTsKey(2018, 9, 5, 18, 7, 7, 0));
}

TEST_CASE("text without digits has no key") {
    CHECK(ParseTsKey("") == 0);
    CHECK(ParseTsKey("no time here") == 0);
}

TEST_CASE("keys sort as time does") {
    CHECK(ParseTsKey("2026-01-31 23:59:59.999") < ParseTsKey("2026-02-01 00:00:00.000"));
    CHECK(ParseTsKey("2025-12-31 23:59:59.999") < ParseTsKey("2026-01-01 00:00:00.000"));
    CHECK(ParseTsKey("2026-05-28 20:40:10.132") < ParseTsKey("2026-05-28 20:40:10.133"));
}

TEST_CASE("only a dated key is plausible") {
    CHECK(PlausibleTsKey(ParseTsKey("2026-05-28 20:40:10.132")));
    CHECK_FALSE(PlausibleTsKey(ParseTsKey("20:40:10")));         // a time alone
    CHECK_FALSE(PlausibleTsKey(ParseTsKey("123456789")));        // an id
    CHECK_FALSE(PlausibleTsKey(ParseTsKey("2026-13-01 00:00:00")));
    CHECK_FALSE(PlausibleTsKey(0));
}

TEST_CASE("a span is counted by the calendar") {
    auto k = [](const char* s) { return ParseTsKey(s); };
    CHECK(TsSpanMs(k("2026-05-28 20:40:10.000"), k("2026-05-28 20:40:11.500")) == 1500);
    CHECK(TsSpanMs(k("2026-01-31 23:59:59.000"), k("2026-02-01 00:00:01.000")) == 2000);
    CHECK(TsSpanMs(k("2025-12-31 23:59:59.000"), k("2026-01-01 00:00:00.000")) == 1000);
    CHECK(TsSpanMs(k("2024-02-28 12:00:00"), k("2024-03-01 12:00:00")) == 2 * 86400000LL);  // leap
    CHECK(TsSpanMs(k("2026-02-28 12:00:00"), k("2026-03-01 12:00:00")) == 86400000LL);
    CHECK(TsSpanMs(k("2026-05-28 20:40:11"), k("2026-05-28 20:40:10")) == -1000);
}

TEST_CASE("a typed time borrows the date being looked at") {
    const uint64_t ref = PackTsKey(2026, 5, 28, 8, 0, 0, 0);
    CHECK(ParseUserTime(L"20:40:10", ref) == PackTsKey(2026, 5, 28, 20, 40, 10, 0));
    CHECK(ParseUserTime(L"20:40", ref) == PackTsKey(2026, 5, 28, 20, 40, 0, 0));
    CHECK(ParseUserTime(L"2026-06-01 07:15:00", ref) == PackTsKey(2026, 6, 1, 7, 15, 0, 0));
    CHECK(ParseUserTime(L"", ref) == 0);
}

TEST_CASE("a log file's family is its name without date and number") {
    CHECK(FamilyKey(L"Pegasus_2026.05.28-20.40.10#001.log") == L"pegasus");
    CHECK(FamilyKey(L"Audit_2026.05.28.log") == L"audit");
    CHECK(FamilyKey(L"DataStore_2026.05.28.log") == L"datastore");
    CHECK(FamilyKey(L"Net2CAN_A.log") == L"net2can_a");  // the 2 is part of the name
    CHECK(FamilyKey(L"nimbra.log") == L"nimbra");
    CHECK(FamilyKey(L"C:\\logs\\Pegasus_2026.05.28.log") == L"pegasus");
}

TEST_CASE("log extensions") {
    CHECK(IsLogExtension(L".log"));
    CHECK(IsLogExtension(L".LOG"));
    CHECK(IsLogExtension(L".ulf"));
    CHECK(IsLogExtension(L".txt"));
    CHECK_FALSE(IsLogExtension(L".exe"));
    CHECK_FALSE(IsLogExtension(L""));
}
