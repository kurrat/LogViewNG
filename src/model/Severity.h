// Shared line-severity classification: used by the canvas minimap and the
// Log Activity chart's x-axis severity strip so both mark the same lines in
// the same colors. Classification is by *style name*; which style of a line
// counts (the primary/first one) is the caller's decision — see
// LogView::EnsureSeverity for the rationale.
#pragma once

#include <cstdint>
#include <string_view>

#include "parse/Style.h"

namespace lv {

// 0 = none, 1 = warning, 2 = error/exception.
inline uint8_t StyleSeverity(std::string_view nm) {
    if (nm == "ERROR" || nm == "EXCEPTION") return 2;
    if (nm.size() >= 3 && nm.compare(nm.size() - 3, 3, "NOK") == 0) return 2;  // NOK/RNOK/…
    if (nm == "WARNING") return 1;
    return 0;
}

// Severity marker colors (theme-independent, readable on light and dark).
constexpr Color kSevErrorColor{0xDC, 0x32, 0x2F};  // error / exception
constexpr Color kSevWarnColor{0xE0, 0x9B, 0x16};   // warning

}  // namespace lv
