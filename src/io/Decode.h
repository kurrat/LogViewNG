// What stands between a log file's bytes and its parser: a zip or gzip around
// it, and a text that is not UTF-8.
#pragma once

#include <string>
#include <string_view>

namespace lv {

enum class TextEncoding { Utf8, Utf16LE, Utf16BE };

struct DecodeInfo {
    bool compressed = false;  // the file was a zip or a gzip: it cannot be followed
    TextEncoding encoding = TextEncoding::Utf8;
};

// UTF-16 by its byte order mark, or — without one — by the zero bytes that
// plain text has in every second place. UTF-8 for everything else.
TextEncoding SniffEncoding(std::string_view head);

// Append the UTF-16 text `bytes` to `out` as UTF-8. A byte order mark at the
// start is dropped; a last odd byte is ignored.
void Utf16ToUtf8(std::string_view bytes, bool bigEndian, std::string& out);

// Make `data`, a file as read, the text its parser expects: unzip (the first
// entry) or gunzip it, turn UTF-16 into UTF-8, drop a UTF-8 byte order mark. A
// Windows event log (.evtx) is binary and stays as it is. False (with `err`)
// when the file is a zip or gzip that cannot be read.
bool DecodeLogBytes(std::string& data, DecodeInfo* info = nullptr, std::string* err = nullptr);

// For follow-tail of a UTF-16 log: the bytes of `raw` up to its last line end,
// as UTF-8 in `out`. Returns how many bytes of `raw` that was (0: no whole line yet).
size_t DecodeUtf16Lines(std::string_view raw, bool bigEndian, std::string& out);

}  // namespace lv
