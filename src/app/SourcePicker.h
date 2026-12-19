// A small owner-drawn popup checklist used by the SOURCES "＋" action: it lists
// candidate logs (label = family · time-range · size) that overlap the current
// view, lets the user tick the ones to add, and raises onAdd with their paths.
// Theme-cohesive, like the go-to-time popup.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "view/Theme.h"

namespace lv {

class SourcePicker {
public:
    struct Item {
        std::wstring label;
        std::wstring path;
        bool checked = true;
    };

    explicit SourcePicker(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND owner);

    void Show(int screenX, int screenY, std::vector<Item> items);
    void Hide();
    bool visible() const { return container_ && IsWindowVisible(container_); }
    // While a scan is still running: append a candidate (kept sorted by path)
    // and show "scanning done / total" in the title. total == 0 = finished.
    void Add(Item item);
    void SetProgress(int done, int total);
    void ApplyTheme(bool dark);
    void OnDpiChanged(int dpi);  // rebuild scaled fonts after a scale change

    std::function<void(const std::vector<std::wstring>& paths)> onAdd;

private:
    enum Hit { H_NONE, H_ROW, H_ADD, H_CANCEL };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void BuildFonts();
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void Layout();
    void Paint(HDC hdc);
    Hit HitTest(int x, int y, int& rowOut) const;

    const Theme& theme_;
    HWND container_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT btnFont_ = nullptr;
    int dpi_ = 96;

    std::vector<Item> items_;
    int progDone_ = 0, progTotal_ = 0;  // scan counter in the title (total 0 = none)
    int scroll_ = 0;       // first visible row
    int visibleRows_ = 0;  // rows shown at once
    int hoverRow_ = -1;
    Hit hover_ = H_NONE;
    bool tracking_ = false;

    RECT rcList_{}, rcAdd_{}, rcCancel_{};
    int rowH_ = 24, listW_ = 480;
};

}  // namespace lv
