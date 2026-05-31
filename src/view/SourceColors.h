// A small fixed, theme-independent palette mapping a merged-source id to a hue.
// Shared by the filter-panel SOURCES swatch and the canvas gutter bar so a
// source's color is identical in both places. Header-only.
#pragma once

#include <cstdint>

#include "parse/Style.h"

namespace lv {

// ~8 distinguishable hues, cycled. Mid-tone so they read on both the light and
// dark gutter without further adaptation.
inline Color SourceColor(uint32_t id) {
    static const Color kPalette[] = {
        {0x4F, 0x8A, 0xE0},  // blue
        {0xE0, 0x6C, 0x4F},  // red-orange
        {0x4F, 0xB0, 0x6C},  // green
        {0xB0, 0x7F, 0xE0},  // purple
        {0xE0, 0xB0, 0x4F},  // amber
        {0x3F, 0xC0, 0xC0},  // teal
        {0xE0, 0x6C, 0xA8},  // pink
        {0x90, 0xA8, 0x60},  // olive
    };
    constexpr uint32_t n = (uint32_t)(sizeof(kPalette) / sizeof(kPalette[0]));
    return kPalette[id % n];
}

}  // namespace lv
