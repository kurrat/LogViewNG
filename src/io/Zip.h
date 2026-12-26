// Minimal ZIP reader for FluentControl .zlf logs (a ZIP wrapping one .ulf).
// Uses zlib's raw inflate; supports the first entry being stored or deflated.
#pragma once

#include <string>
#include <string_view>

namespace lv {

// True if the buffer starts with the local-file-header ZIP signature.
bool IsZip(std::string_view data);

// Decompress the first entry of a ZIP archive into `out`. Returns false (and
// sets `err` if provided) on failure.
bool UnzipFirstEntry(std::string_view data, std::string& out, std::string* err = nullptr);

// True if the buffer starts as a gzip file does (rotated logs: "access.log.2.gz").
bool IsGzip(std::string_view data);

// Decompress a gzip file into `out`, all of its members one after another.
bool Gunzip(std::string_view data, std::string& out, std::string* err = nullptr);

}  // namespace lv
