#include "io/Decode.h"

#include <cstdint>
#include <cstring>

#include "io/Zip.h"

namespace lv {

namespace {
void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

bool isEvtx(std::string_view d) {
    return d.size() >= 8 && std::memcmp(d.data(), "ElfFile\0", 8) == 0;
}
}  // namespace

TextEncoding SniffEncoding(std::string_view d) {
    if (d.size() >= 2) {
        if ((uint8_t)d[0] == 0xFF && (uint8_t)d[1] == 0xFE) return TextEncoding::Utf16LE;
        if ((uint8_t)d[0] == 0xFE && (uint8_t)d[1] == 0xFF) return TextEncoding::Utf16BE;
    }
    // No mark: ASCII text in UTF-16 has a zero in every second byte, and UTF-8
    // text has none at all.
    size_t n = d.size() < 4096 ? d.size() : 4096;
    n &= ~(size_t)1;
    if (n < 16) return TextEncoding::Utf8;
    size_t zeroEven = 0, zeroOdd = 0;
    for (size_t i = 0; i < n; i += 2) {
        zeroEven += d[i] == 0;
        zeroOdd += d[i + 1] == 0;
    }
    size_t pairs = n / 2;
    if (zeroOdd * 10 >= pairs * 7 && zeroEven * 50 <= pairs) return TextEncoding::Utf16LE;
    if (zeroEven * 10 >= pairs * 7 && zeroOdd * 50 <= pairs) return TextEncoding::Utf16BE;
    return TextEncoding::Utf8;
}

void Utf16ToUtf8(std::string_view b, bool be, std::string& out) {
    auto unit = [&](size_t i) -> uint32_t {
        uint8_t x = (uint8_t)b[i], y = (uint8_t)b[i + 1];
        return be ? (uint32_t)((x << 8) | y) : (uint32_t)((y << 8) | x);
    };
    size_t i = 0;
    if (b.size() >= 2 && unit(0) == 0xFEFF) i = 2;
    out.reserve(out.size() + b.size() / 2);
    for (; i + 1 < b.size(); i += 2) {
        uint32_t cp = unit(i);
        if (cp >= 0xD800 && cp < 0xDC00 && i + 3 < b.size()) {
            uint32_t lo = unit(i + 2);
            if (lo >= 0xDC00 && lo < 0xE000) {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                i += 2;
            }
        }
        appendUtf8(out, cp);
    }
}

bool DecodeLogBytes(std::string& data, DecodeInfo* info, std::string* err) {
    DecodeInfo local;
    if (IsZip(data)) {
        std::string un;
        if (!UnzipFirstEntry(data, un, err)) return false;
        data = std::move(un);
        local.compressed = true;
    } else if (IsGzip(data)) {
        std::string un;
        if (!Gunzip(data, un, err)) return false;
        data = std::move(un);
        local.compressed = true;
    }
    if (!isEvtx(data)) {
        local.encoding = SniffEncoding(data);
        if (local.encoding != TextEncoding::Utf8) {
            std::string utf8;
            Utf16ToUtf8(data, local.encoding == TextEncoding::Utf16BE, utf8);
            data = std::move(utf8);
        } else if (data.starts_with("\xEF\xBB\xBF")) {
            data.erase(0, 3);
        }
    }
    if (info) *info = local;
    return true;
}

size_t DecodeUtf16Lines(std::string_view raw, bool be, std::string& out) {
    out.clear();
    size_t end = 0;
    for (size_t i = raw.size() & ~(size_t)1; i >= 2; i -= 2) {
        char lo = be ? raw[i - 1] : raw[i - 2], hi = be ? raw[i - 2] : raw[i - 1];
        if (lo == '\n' && hi == 0) {
            end = i;
            break;
        }
    }
    if (end) Utf16ToUtf8(raw.substr(0, end), be, out);
    return end;
}

}  // namespace lv
