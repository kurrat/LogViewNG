// "Anomalies" tab (results panel): self-baseline findings from
// analysis/Anomaly.h, one row per finding — a typed chip ([rare]/[gap]/[late]/
// [run]/[error]) + a one-line description + a dim reason note + a right-aligned time
// column.
// The host builds the rows (it owns the findings, template texts, and mute
// state); this view only draws and reports clicks by row index. Clicking a row
// asks the host to jump the canvas; right-clicking a template finding opens
// the host's find-similar/mute menu.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "view/Theme.h"

namespace lv {

class AnomalyView {
 public:
    struct Row {
        int kind = 0;          // 0=rare 1=gap 2=late 3=run 4=error 5=stall 6=slow — selects the chip label/color
        int32_t cluster = -1;  // template findings: enables the context menu
        std::wstring text;     // main description (template preview / gap summary)
        std::wstring note;     // dim reason suffix ("seen 1× — most repeat ≥ 52×")
        std::wstring value;    // right column (time-of-day of the anchor line)
        bool muted = false;    // template is muted (reads dimmed, like Top messages)
    };

    explicit AnomalyView(const Theme& theme) : theme_(theme) {}
    ~AnomalyView();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    void OnDpiChanged(int dpi);
    void ApplyTheme();

    // Replace the list (host pre-sorts by score, descending). `analyzed` is the
    // number of lines that were scanned (0 = nothing loaded), so the empty state
    // can distinguish "no lines" from "no findings".
    void setData(std::vector<Row> rows, size_t analyzed);

    std::function<void(int index)> onPick;  // row clicked (index into the set rows)
    std::function<void(int index, int screenX, int screenY)> onContextMenu;

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void RebuildFont();
    void Paint(HDC hdc, const RECT& rc);
    int rowH() const { return S(22); }
    int listTop() const { return S(24); }  // header hint row
    int rowAt(int y) const;
    int maxScroll() const;
    void ScrollBy(int rows);

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    int dpi_ = 96;

    std::vector<Row> rows_;
    size_t analyzed_ = 0;
    int scroll_ = 0;
    int hoverRow_ = -1;
    bool tracking_ = false;
};

}  // namespace lv
