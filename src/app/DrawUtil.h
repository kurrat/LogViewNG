// Small shared GDI drawing helpers for the owner-drawn chrome widgets
// (results view, status bar). Header-only / inline so each translation unit
// gets its own copy without ODR trouble.
#pragma once

#include <windows.h>

#include <string>
#include <string_view>

#include "parse/Style.h"

namespace lv::draw {

inline COLORREF CR(const Color& c) { return RGB(c.r, c.g, c.b); }

inline void FillRound(HDC hdc, const RECT& rc, int d, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HBRUSH br = CreateSolidBrush(color);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, br);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, d, d);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
    DeleteObject(br);
}

inline void FrameRound(HDC hdc, const RECT& rc, int d, COLORREF color, int penW) {
    HPEN pen = CreatePen(PS_SOLID, penW, color);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, d, d);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
}

inline std::wstring Grouped(size_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L",");
    return s;
}

inline std::wstring Widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

// UTF-16 (Win32 paths / UI text) -> UTF-8 for the model + JSON store.
inline std::string ToUtf8(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

}  // namespace lv::draw
