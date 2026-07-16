// "Top messages" tab (results panel): message templates mined by Drain
// (model/Drain.h), ranked by how many lines they cover. Each row shows the
// masked template text over a subtle proportional data bar (log-scaled by
// default — the top template usually dwarfs the rest; a lin/log chip toggles)
// plus its line count and share. Clicking a row asks the host to list that
// template's lines in the Line-matches tab.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "view/Theme.h"

namespace lv {

class TopView {
 public:
    struct Row {
        int32_t cluster = -1;  // Drain cluster id
        std::wstring text;     // template text (markup stripped, "<*>" wildcards)
        uint32_t count = 0;    // lines covered (checked sources only)
        bool muted = false;    // template is muted (its runs fold in the canvas)
    };

    explicit TopView(const Theme& theme) : theme_(theme) {}
    ~TopView();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    void OnDpiChanged(int dpi);
    void ApplyTheme();

    // Replace the list (host pre-sorts by count, descending). `total` = all
    // counted lines, the denominator for the share column.
    void setData(std::vector<Row> rows, uint64_t total);

    std::function<void(int32_t cluster)> onPick;  // row clicked
    std::function<void(int32_t cluster, int screenX, int screenY)> onContextMenu;  // right-click

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void RebuildFont();
    void Paint(HDC hdc, const RECT& rc);
    int rowH() const { return S(22); }
    int listTop() const { return S(24); }  // header row (hint + filter box + lin/log chip)
    int rowAt(int y) const;
    int maxScroll() const;
    void ScrollBy(int rows);
    void LayoutHeader(HDC hdc, const RECT& rc);  // computes scaleBtn_ + filterRect_
    void PositionFilterEdit();
    void OnFilterChanged();
    void ApplyFilter();  // recomputes visIdx_ from rows_ + filter_

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HWND filterEdit_ = nullptr;
    HFONT font_ = nullptr;
    HBRUSH editBg_ = nullptr;
    int dpi_ = 96;

    std::vector<Row> rows_;
    std::vector<int> visIdx_;  // indices into rows_ passing the current filter
    std::wstring filterLower_;
    uint64_t total_ = 0;
    uint32_t maxCount_ = 0;
    bool logScale_ = true;
    int scroll_ = 0;

    RECT scaleBtn_{};
    RECT filterRect_{};
    int hoverRow_ = -1;
    bool tracking_ = false;
};

}  // namespace lv
