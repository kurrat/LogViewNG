// CRC-32 matching the legacy Pegasus CChecksum (poly 0xEDB88320, reflected).
//
// Pegasus logs carry a running checksum: it is seeded at 0 for a file and, for
// each line, XORed with the line length and then folded over the line's bytes,
// carrying forward to the next line. The per-line expected value is encoded in
// the STX..ETX trailer. See PegasusParser.
#pragma once

#include <cstdint>
#include <cstddef>

namespace lv {

class Crc32 {
public:
    Crc32();

    // Fold `len` bytes of `data` into the running value `crc` (in place),
    // matching CChecksum::BufferChecksum(..., bTextMode=false).
    void fold(const unsigned char* data, size_t len, uint32_t& crc) const;

private:
    uint32_t table_[256];
};

}  // namespace lv
