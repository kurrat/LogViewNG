#include "parse/Style.h"

#include <array>
#include <cstdio>

namespace lv {

namespace {
struct NamedColor {
    std::string_view name;
    uint8_t r, g, b;
};

// VCL system-palette colors the legacy viewer recognised in <color=..> /
// <background=..>. Stored as RGB (the VCL TColor 0x00BBGGRR values converted).
constexpr std::array<NamedColor, 22> kColors = {{
    {"AQUA", 0, 255, 255},
    {"BLACK", 0, 0, 0},
    {"BLUE", 0, 0, 255},
    {"CREAM", 255, 251, 240},
    {"DKGRAY", 128, 128, 128},
    {"FUCHSIA", 255, 0, 255},
    {"GRAY", 128, 128, 128},
    {"GREEN", 0, 128, 0},
    {"LIME", 0, 255, 0},
    {"LTGRAY", 192, 192, 192},
    {"MAROON", 128, 0, 0},
    {"MEDGRAY", 160, 160, 164},
    {"MONEYGREEN", 192, 220, 192},
    {"NAVY", 0, 0, 128},
    {"OLIVE", 128, 128, 0},
    {"PURPLE", 128, 0, 128},
    {"RED", 255, 0, 0},
    {"SILVER", 192, 192, 192},
    {"SKYBLUE", 166, 202, 240},
    {"TEAL", 0, 128, 128},
    {"WHITE", 255, 255, 255},
    {"YELLOW", 255, 255, 0},
}};

// Match a color name as a prefix of `s` (the legacy used fixed-length prefix
// compares, e.g. "RED" matches "RED" inside "RED;..."). Longer names are
// listed so e.g. "MONEYGREEN" wins over a shorter accidental match.
}  // namespace

bool ParseColorName(std::string_view s, Color& out) {
    const NamedColor* best = nullptr;
    for (const auto& c : kColors) {
        if (s.size() >= c.name.size() && s.substr(0, c.name.size()) == c.name) {
            if (!best || c.name.size() > best->name.size())
                best = &c;
        }
    }
    if (!best) return false;
    out = Color{best->r, best->g, best->b};
    return true;
}

std::string AsciiName(unsigned code) {
    static constexpr const char* kCtrl[33] = {
        "NUL", "SOH", "STX", "ETX", "EOT", "ENQ", "ACK", "BEL",
        "BS",  "TAB", "LF",  "VT",  "FF",  "CR",  "SO",  "SI",
        "DLE", "DC1", "DC2", "DC3", "DC4", "NAK", "SYN", "ETB",
        "CAN", "EM",  "SUB", "ESC", "FS",  "GS",  "RS",  "US",
        "SP"};
    if (code <= 32) return kCtrl[code];
    if (code == 127) return "DEL";
    if (code < 256) {
        char b[8];
        std::snprintf(b, sizeof(b), "%c", static_cast<int>(code));
        return b;
    }
    char b[16];
    std::snprintf(b, sizeof(b), "%u", code);
    return b;
}

}  // namespace lv
