#include "io/Zip.h"

#include <zlib.h>

#include <cstdint>

namespace lv {

namespace {
uint16_t rd16(std::string_view d, size_t o) {
    return (uint16_t)((uint8_t)d[o] | ((uint8_t)d[o + 1] << 8));
}
uint32_t rd32(std::string_view d, size_t o) {
    return (uint32_t)((uint8_t)d[o] | ((uint8_t)d[o + 1] << 8) | ((uint8_t)d[o + 2] << 16) |
                      ((uint8_t)d[o + 3] << 24));
}
}  // namespace

bool IsZip(std::string_view d) {
    return d.size() >= 4 && d[0] == 'P' && d[1] == 'K' && (uint8_t)d[2] == 3 && (uint8_t)d[3] == 4;
}

bool UnzipFirstEntry(std::string_view data, std::string& out, std::string* err) {
    auto fail = [&](const char* m) {
        if (err) *err = m;
        return false;
    };
    if (!IsZip(data) || data.size() < 30) return fail("not a zip archive");

    uint16_t method = rd16(data, 8);
    uint32_t uncompSize = rd32(data, 22);
    uint16_t fnLen = rd16(data, 26);
    uint16_t extraLen = rd16(data, 28);
    size_t dataStart = 30u + fnLen + extraLen;
    if (dataStart > data.size()) return fail("corrupt zip header");

    std::string_view comp = data.substr(dataStart);
    out.clear();

    if (method == 0) {  // stored
        out.assign(comp);
        return true;
    }
    if (method != 8) return fail("unsupported zip compression method");

    // Raw DEFLATE stream (no zlib header) -> windowBits = -MAX_WBITS.
    z_stream s{};
    if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return fail("inflateInit failed");
    s.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(comp.data()));
    s.avail_in = (uInt)comp.size();
    if (uncompSize > 0) out.reserve(uncompSize);

    char buf[65536];
    int ret;
    do {
        s.next_out = reinterpret_cast<Bytef*>(buf);
        s.avail_out = sizeof(buf);
        ret = inflate(&s, Z_NO_FLUSH);
        if (ret == Z_NEED_DICT || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR ||
            ret == Z_STREAM_ERROR) {
            inflateEnd(&s);
            return fail("inflate failed (corrupt data)");
        }
        out.append(buf, sizeof(buf) - s.avail_out);
    } while (ret != Z_STREAM_END && s.avail_in > 0);
    inflateEnd(&s);
    return ret == Z_STREAM_END || !out.empty();
}

bool IsGzip(std::string_view d) {
    return d.size() >= 3 && (uint8_t)d[0] == 0x1F && (uint8_t)d[1] == 0x8B && (uint8_t)d[2] == 8;
}

bool Gunzip(std::string_view data, std::string& out, std::string* err) {
    auto fail = [&](const char* m) {
        if (err) *err = m;
        return false;
    };
    out.clear();
    z_stream s{};
    if (inflateInit2(&s, 15 + 16) != Z_OK) return fail("inflateInit failed");  // 16: gzip
    s.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    s.avail_in = (uInt)data.size();

    char buf[65536];
    int ret = Z_OK;
    while (true) {
        s.next_out = reinterpret_cast<Bytef*>(buf);
        s.avail_out = sizeof(buf);
        ret = inflate(&s, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR) break;
        out.append(buf, sizeof(buf) - s.avail_out);
        if (ret == Z_STREAM_END) {
            // Another member may follow (files written in several goes).
            if (s.avail_in < 3 || s.next_in[0] != 0x1F || s.next_in[1] != 0x8B) break;
            if (inflateReset(&s) != Z_OK) break;
        } else if (s.avail_in == 0 && s.avail_out != 0) {
            break;  // the file ends inside its data: keep what was read
        }
    }
    inflateEnd(&s);
    if (ret != Z_STREAM_END && out.empty()) return fail("gunzip failed (corrupt data)");
    return true;
}

}  // namespace lv
