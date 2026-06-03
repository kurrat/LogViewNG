// A small owner-drawn popup for "go to time": a borderless top-level window with
// a time field, quick chips (now / -5m / -1h / start / end), a ± window selector,
// and two actions — Go (scroll the loaded view to that time) and Load (pull a
// window of logs around that time from the configured folders). Theme-cohesive,
// like the toolbar/panel. The host does the actual scrolling/loading via the
// onGo / onLoad callbacks.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "view/Theme.h"

namespace lv {

class GoToBar {
public:
    explicit GoToBar(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND owner);

    // Show under (screenX, screenY) with the time field pre-filled, and the
    // start/end-of-view timestamps the "start"/"end" chips will insert.
    void ShowAt(int screenX, int screenY, const std::wstring& prefill,
                const std::wstring& startStr, const std::wstring& endStr);
    void Hide();
    bool visible() const;
    void ApplyTheme(bool dark);
    void OnDpiChanged(int dpi);  // rebuild scaled fonts after a scale change

    std::function<void(const std::wstring& text)> onGo;                 // scroll within view
    std::function<void(const std::wstring& text, int windowMin)> onLoad;  // load around time

private:
    enum Hit { H_NONE, H_NOW, H_M5, H_H1, H_START, H_END, H_WIN, H_GO, H_LOAD };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void BuildFonts();
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void Layout();
    void Paint(HDC hdc);
    Hit HitTest(int x, int y) const;
    void OnClick(Hit h);
    void SetField(const std::wstring& s);
    std::wstring FieldText() const;
    void DoGo();

    const Theme& theme_;
    HWND container_ = nullptr;
    HWND edit_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT chipFont_ = nullptr;
    HBRUSH editBg_ = nullptr;
    int dpi_ = 96;

    int windowMin_ = 5;       // ± window for Load (cycles 1/5/15/60)
    std::wstring start_, end_;
    Hit hover_ = H_NONE;
    bool tracking_ = false;

    // Hit rects, recomputed in Layout().
    RECT rcEdit_{}, rcChip_[5]{}, rcWin_{}, rcGo_{}, rcLoad_{};
};

}  // namespace lv
