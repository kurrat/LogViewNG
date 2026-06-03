// Owner-drawn status strip along the bottom of the window. Shows a live-follow
// dot + primary message on the left and a secondary info string (format ·
// counts) on the right, with a thin accent bar when a background scan is busy.
#pragma once

#include <windows.h>

#include <string>

#include "view/Theme.h"

namespace lv {

class StatusBar {
public:
    explicit StatusBar(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }
    void SetBounds(int x, int y, int w, int h);

    void setText(const std::wstring& s);   // left primary message
    void setInfo(const std::wstring& s);   // right-aligned (format · counts)
    void setFollowing(bool on);            // green dot
    void setBusy(bool on);                 // accent bar (find-in-files running)
    void ApplyTheme(bool dark) { InvalidateRect(hwnd_, nullptr, FALSE); }
    void OnDpiChanged(int dpi);            // rebuild the scaled font after a scale change

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    void Paint(HDC hdc);
    int S(int v) const { return MulDiv(v, dpi_, 96); }

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    int dpi_ = 96;

    std::wstring text_ = L"Ready";
    std::wstring info_;
    bool following_ = false;
    bool busy_ = false;
};

}  // namespace lv
