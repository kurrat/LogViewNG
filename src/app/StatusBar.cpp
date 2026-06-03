#include "app/StatusBar.h"

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGStatus";
}

void StatusBar::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &StatusBar::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND StatusBar::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 100, 24, parent,
                            nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    return hwnd_;
}

void StatusBar::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    InvalidateRect(hwnd_, nullptr, FALSE);
}

LRESULT CALLBACK StatusBar::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    StatusBar* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<StatusBar*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<StatusBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT StatusBar::WndProc(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd_, &ps);
            RECT rc;
            GetClientRect(hwnd_, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            Paint(mem);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd_, msg, w, l);
    }
}

void StatusBar::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right, H = rc.bottom;

    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeSoft));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);

    // Top hairline.
    HPEN bp = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ op = SelectObject(hdc, bp);
    MoveToEx(hdc, 0, 0, nullptr);
    LineTo(hdc, W, 0);
    SelectObject(hdc, op);
    DeleteObject(bp);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);

    int x = S(12);
    int cy = H / 2;
    if (following_) {  // green live dot
        int r = S(4);
        HBRUSH d = CreateSolidBrush(RGB(22, 163, 74));
        HPEN dp = CreatePen(PS_SOLID, 1, RGB(22, 163, 74));
        HGDIOBJ ob = SelectObject(hdc, d);
        HGDIOBJ opp = SelectObject(hdc, dp);
        Ellipse(hdc, x, cy - r, x + 2 * r, cy + r);
        SelectObject(hdc, ob);
        SelectObject(hdc, opp);
        DeleteObject(d);
        DeleteObject(dp);
        x += 2 * r + S(8);
    }

    SetTextColor(hdc, CR(theme_.muted));
    RECT lr{x, 0, W - S(12), H};
    DrawTextW(hdc, text_.c_str(), -1, &lr,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

    if (!info_.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT rr{W / 2, 0, W - S(12), H};
        DrawTextW(hdc, info_.c_str(), -1, &rr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(hdc, of);

    if (busy_) {  // thin accent bar along the bottom edge
        RECT b{0, H - S(2), W, H};
        HBRUSH ab = CreateSolidBrush(CR(theme_.accent));
        FillRect(hdc, &b, ab);
        DeleteObject(ab);
    }
}

void StatusBar::SetBounds(int x, int y, int w, int h) { MoveWindow(hwnd_, x, y, w, h, TRUE); }

void StatusBar::setText(const std::wstring& s) {
    text_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void StatusBar::setInfo(const std::wstring& s) {
    info_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void StatusBar::setFollowing(bool on) {
    following_ = on;
    InvalidateRect(hwnd_, nullptr, FALSE);
}
void StatusBar::setBusy(bool on) {
    busy_ = on;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

}  // namespace lv
