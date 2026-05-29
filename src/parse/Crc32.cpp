#include "parse/Crc32.h"

namespace lv {

Crc32::Crc32() {
    constexpr uint32_t kPoly = 0xEDB88320u;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int j = 0; j < 8; ++j)
            c = (c & 1) ? (c >> 1) ^ kPoly : (c >> 1);
        table_[i] = c;
    }
}

void Crc32::fold(const unsigned char* data, size_t len, uint32_t& crc) const {
    for (size_t i = 0; i < len; ++i)
        crc = (crc >> 8) ^ table_[(data[i] ^ (crc & 0xFF)) & 0xFF];
}

}  // namespace lv
