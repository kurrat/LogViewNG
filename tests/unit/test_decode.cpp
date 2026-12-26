#include "doctest/doctest.h"

#include <string>

#include "helpers.h"
#include "io/Decode.h"
#include "io/Zip.h"

using namespace lvt;

namespace {
// The UTF-16 units as bytes, in either byte order, with or without the mark.
std::string Utf16(std::u16string_view units, bool bigEndian, bool mark) {
    std::string out;
    auto put = [&](char16_t u) {
        char lo = (char)(u & 0xFF), hi = (char)(u >> 8);
        out += bigEndian ? hi : lo;
        out += bigEndian ? lo : hi;
    };
    if (mark) put(0xFEFF);
    for (char16_t u : units) put(u);
    return out;
}

const char16_t kText[] = u"2026-01-15 16:00:01 INFO Dispensed 250 \u00b5l\r\n"
                         u"2026-01-15 16:00:02 WARN Pressure high \U0001F600\r\n";
const char kUtf8[] = "2026-01-15 16:00:01 INFO Dispensed 250 \xC2\xB5l\r\n"
                     "2026-01-15 16:00:02 WARN Pressure high \xF0\x9F\x98\x80\r\n";

// gzip of "2026-01-15 16:00:01 INFO one\n2026-01-15 16:00:02 WARN two\n"
const unsigned char kGzip[] = {
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x33, 0x32, 0x30, 0x32, 0xd3, 0x35,
    0x30, 0xd4, 0x35, 0x34, 0x55, 0x30, 0x34, 0xb3, 0x32, 0x30, 0xb0, 0x32, 0x30, 0x54, 0xf0, 0xf4,
    0x73, 0xf3, 0x57, 0xc8, 0xcf, 0x4b, 0xe5, 0x32, 0xc2, 0x90, 0x34, 0x52, 0x08, 0x77, 0x0c, 0xf2,
    0x53, 0x28, 0x29, 0xcf, 0xe7, 0x02, 0x00, 0x5d, 0xde, 0xfc, 0xff, 0x3a, 0x00, 0x00, 0x00};
const char kGzipText[] = "2026-01-15 16:00:01 INFO one\n2026-01-15 16:00:02 WARN two\n";
}  // namespace

TEST_CASE("UTF-16 text becomes UTF-8, with or without its mark") {
    for (bool bigEndian : {false, true}) {
        for (bool mark : {true, false}) {
            CAPTURE(bigEndian);
            CAPTURE(mark);
            std::string data = Utf16(kText, bigEndian, mark);
            lv::DecodeInfo info;
            REQUIRE(lv::DecodeLogBytes(data, &info));
            CHECK(info.encoding == (bigEndian ? lv::TextEncoding::Utf16BE : lv::TextEncoding::Utf16LE));
            CHECK_FALSE(info.compressed);
            CHECK(data == kUtf8);
            auto p = Parse(data);
            CHECK(p->format == "Generic");
            REQUIRE(p->size() == 2);
            CHECK(p->style(1) == "WARNING");
        }
    }
}

TEST_CASE("UTF-8 text stays as it is, less its mark") {
    std::string plain = kUtf8;
    lv::DecodeInfo info;
    REQUIRE(lv::DecodeLogBytes(plain, &info));
    CHECK(info.encoding == lv::TextEncoding::Utf8);
    CHECK(plain == kUtf8);

    std::string marked = std::string("\xEF\xBB\xBF") + kUtf8;
    REQUIRE(lv::DecodeLogBytes(marked));
    CHECK(marked == kUtf8);

    // A zero byte here and there is no UTF-16.
    std::string zeros = "100 : 2026.01.15-08:00:00.040 : a";
    zeros += '\0';
    zeros += "b and more text to look at\n";
    const std::string before = zeros;
    REQUIRE(lv::DecodeLogBytes(zeros, &info));
    CHECK(info.encoding == lv::TextEncoding::Utf8);
    CHECK(zeros == before);
}

TEST_CASE("every sample passes the decoding unchanged") {
    for (const char* name : {"pegasus.log", "evoware.log", "fluentcontrol.ulf", "director.log",
                             "bionex-log.txt", "zed.log", "buildmonitor.log", "nimbra.log",
                             "apache-access.log", "apache-error.log", "iis-w3c.log", "generic.log",
                             "syslog.log", "jsonlines.jsonl", "logfmt.log", "nginx-error.log",
                             "logcat.log", "eventlog.evtx"}) {
        const std::string text = Sample(name);
        std::string data = text;
        lv::DecodeInfo info;
        CAPTURE(std::string(name));
        REQUIRE(lv::DecodeLogBytes(data, &info));
        CHECK(data == text);
        CHECK(info.encoding == lv::TextEncoding::Utf8);
    }
}

TEST_CASE("a gzip is unpacked") {
    std::string data((const char*)kGzip, sizeof(kGzip));
    CHECK(lv::IsGzip(data));
    lv::DecodeInfo info;
    REQUIRE(lv::DecodeLogBytes(data, &info));
    CHECK(info.compressed);
    CHECK(data == kGzipText);

    // Two gzips one after the other are one text (a log written in two goes).
    std::string twice((const char*)kGzip, sizeof(kGzip));
    twice += twice;
    REQUIRE(lv::DecodeLogBytes(twice));
    CHECK(twice == std::string(kGzipText) + kGzipText);

    // Not a gzip after all: an error, no crash.
    std::string bad("\x1f\x8b\x08 and then no gzip data at all", 33);
    std::string err;
    CHECK_FALSE(lv::DecodeLogBytes(bad, nullptr, &err));
    CHECK_FALSE(err.empty());
}

TEST_CASE("follow-tail of UTF-16: whole lines only") {
    for (bool bigEndian : {false, true}) {
        CAPTURE(bigEndian);
        const std::string raw = Utf16(u"one\r\ntwo\r\nthr", bigEndian, false);
        std::string out;
        // "one\r\ntwo\r\n" is 10 units; the rest waits for its line end.
        CHECK(lv::DecodeUtf16Lines(raw, bigEndian, out) == 20);
        CHECK(out == "one\r\ntwo\r\n");
        // Half a unit at the end changes nothing.
        CHECK(lv::DecodeUtf16Lines(raw.substr(0, 19), bigEndian, out) == 10);
        CHECK(out == "one\r\n");
        CHECK(lv::DecodeUtf16Lines(Utf16(u"no line end", bigEndian, false), bigEndian, out) == 0);
        CHECK(out.empty());
    }
}
