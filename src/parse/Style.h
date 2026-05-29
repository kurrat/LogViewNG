// Shared styling primitives used by the tokenizer, the view and the exporters.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace lv {

// An optional RGB color. When `set` is false the consumer substitutes the
// active theme's default foreground/background (legacy "/color" / "/background"
// reset semantics).
struct Color {
    bool set = false;
    uint8_t r = 0, g = 0, b = 0;

    constexpr Color() = default;
    constexpr Color(uint8_t r_, uint8_t g_, uint8_t b_) : set(true), r(r_), g(g_), b(b_) {}

    friend constexpr bool operator==(const Color& a, const Color& b) {
        return a.set == b.set && a.r == b.r && a.g == b.g && a.b == b.b;
    }
};

// Font style bits (mirror the legacy fsBold/fsItalic/fsUnderline/fsStrikeOut).
enum FontFlag : uint8_t {
    FF_Bold = 1,
    FF_Italic = 2,
    FF_Underline = 4,
    FF_Strikeout = 8,
};

// The mutable rendering state that inline tags manipulate.
struct StyleState {
    Color fg;        // unset => theme default text color
    Color bg;        // unset => theme default background
    uint8_t flags = 0;
};

// One contiguous span of text sharing a single style. The view turns each run
// into a DirectWrite range; exporters turn it into an HTML <span>/RTF group.
struct Run {
    std::string text;   // decoded UTF-8 text
    Color fg;
    Color bg;
    uint8_t flags = 0;
    bool ctrlChip = false;  // <chr=nn>: draw as a gray name chip (e.g. " STX ")
};

// Resolve a legacy VCL color name (case-insensitive, already uppercased by the
// caller) to RGB. Returns false for unknown names. Values match the VCL
// system palette the old viewer used.
bool ParseColorName(std::string_view upperName, Color& out);

// Mnemonic for a control/ASCII code (NUL, SOH, ... US, DEL); otherwise the
// character itself. Used by <chr=nn> chips and <#nn>.
std::string AsciiName(unsigned code);

}  // namespace lv
