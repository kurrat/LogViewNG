// "Tags" tab (results panel): horizontal count bars, one per named style/tag,
// drawn in the tag's own color (same swatch hue as the FILTERS panel) with the
// line count and its share of all counted lines. Clicking a bar asks the host
// to show only that tag; clicking the soloed bar again restores all tags — the
// checkbox state reads back as filled (visible) vs outlined (filtered-out)
// bars. Bar length is log-scaled by default (a dominant DEBUG tag would crush
// the interesting ERROR/WARNING slivers otherwise); a lin/log chip toggles.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "parse/Style.h"
#include "view/Theme.h"

namespace lv {

class TagChartView {
 public:
    struct Bar {
        int styleId = -1;    // model style id; -1 = the "(no tag)" context row (not clickable)
        std::wstring name;   // tag name
        Color color;         // raw swatch color (dark-adapted at draw time)
        uint32_t count = 0;  // lines carrying the tag (checked sources only)
        bool checked = true; // current tag-filter state (mirrors the panel checkbox)
    };

    explicit TagChartView(const Theme& theme) : theme_(theme) {}
    ~TagChartView();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    void OnDpiChanged(int dpi);
    void ApplyTheme();

    // Replace the chart data (bars pre-sorted by the host). `total` = all
    // counted lines, the denominator for the per-bar percentage.
    void setData(std::vector<Bar> bars, uint64_t total);

    std::function<void(int styleId)> onTagClick;  // bar row clicked

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void RebuildFont();
    void Paint(HDC hdc, const RECT& rc);
    int rowH() const { return S(22); }
    int listTop() const { return S(24); }  // header row (hint + lin/log chip)
    int rowAt(int y) const;                // client y -> bars_ index (-1 = none)
    int maxScroll() const;
    void ScrollBy(int rows);

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    int dpi_ = 96;

    std::vector<Bar> bars_;
    uint64_t total_ = 0;
    uint32_t maxCount_ = 0;
    bool logScale_ = true;  // bar-length scale (see header comment)
    int scroll_ = 0;        // first visible bar row

    RECT scaleBtn_{};  // lin/log toggle chip
    int hoverRow_ = -1;
    bool tracking_ = false;
};

}  // namespace lv
