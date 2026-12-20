// "Operations" tab (results panel): operation types from analysis/Operations.h
// (auto-detected start/end spans + unit tests), one row per type with count and
// median / p95 / max duration; a type expands into its instances (problems
// first, then the slowest), each with an ok / fail / open chip and its
// duration. The host builds the rows (it owns the detection result and the
// expand state) and receives clicks by row index: clicking a type toggles it,
// clicking an instance jumps the canvas.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "view/Theme.h"

namespace lv {

class OpsView {
 public:
    enum Chip : int { kChipTest = 0, kChipOp, kChipOk, kChipFail, kChipOpen };
    struct Row {
        int level = 0;          // 0 = type row, 1 = instance row
        int chip = kChipOp;     // Chip
        bool expanded = false;  // type rows: chevron state
        std::wstring text;      // label / instance text
        std::wstring note;      // dim stats / reason
        std::wstring value;     // right column (count or duration)
        bool alert = false;     // value drawn in the error color (failures, very slow)
    };

    explicit OpsView(const Theme& theme) : theme_(theme) {}
    ~OpsView();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    void OnDpiChanged(int dpi);
    void ApplyTheme();

    // Replace the rows. `analyzed` = lines scanned (0 = nothing loaded);
    // `keepScroll` keeps the scroll position (expand/collapse).
    void setData(std::vector<Row> rows, size_t analyzed, bool keepScroll);

    std::function<void(int index)> onPick;
    std::function<void(int index, int screenX, int screenY)> onContextMenu;

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void RebuildFont();
    void Paint(HDC hdc, const RECT& rc);
    int rowH() const { return S(22); }
    int listTop() const { return S(24); }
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
