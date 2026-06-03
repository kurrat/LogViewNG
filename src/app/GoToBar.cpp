#include "app/GoToBar.h"

#include <commctrl.h>
#include <windowsx.h>

#include <cstdio>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;
using draw::FillRound;
using draw::FrameRound;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGGoTo";
constexpr int IDC_EDIT = 2401;

const wchar_t* const kChipLabels[5] = {L"now", L"-5m", L"-1h", L"start", L"end"};

std::wstring FormatSys(const SYSTEMTIME& st) {
    wchar_t b[40];
    swprintf(b, 40, L"%04d-%02d-%02d %02d:%02d:%02d.%03d", st.wYear, st.wMonth, st.wDay, st.wHour,
             st.wMinute, st.wSecond, st.wMilliseconds);
    return b;
}

std::wstring NowMinus(int minutes) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    if (minutes) {
        FILETIME ft;
        SystemTimeToFileTime(&st, &ft);
        ULARGE_INTEGER u{};
        u.LowPart = ft.dwLowDateTime;
        u.HighPart = ft.dwHighDateTime;
        u.QuadPart -= (ULONGLONG)minutes * 60ull * 10000000ull;  // 100-ns units
        ft.dwLowDateTime = u.LowPart;
        ft.dwHighDateTime = u.HighPart;
        FileTimeToSystemTime(&ft, &st);
    }
    return FormatSys(st);
}

void DrawText1(HDC hdc, HFONT f, const RECT& rc, const wchar_t* s, COLORREF c, UINT fmt) {
    HGDIOBJ of = SelectObject(hdc, f);
    SetTextColor(hdc, c);
    SetBkMode(hdc, TRANSPARENT);
    RECT r = rc;
    DrawTextW(hdc, s, -1, &r, fmt);
    SelectObject(hdc, of);
}
}  // namespace

void GoToBar::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &GoToBar::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND GoToBar::Create(HINSTANCE hinst, HWND owner) {
    container_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"", WS_POPUP, 0, 0, 10,
                                 10, owner, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10,
                            container_, (HMENU)(INT_PTR)IDC_EDIT, hinst, nullptr);
    SendMessageW(edit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
    SetWindowSubclass(edit_, &GoToBar::EditSubclass, 1, (DWORD_PTR)this);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    return container_;
}

void GoToBar::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();  // the next ShowAt re-runs Layout() with the new dpi_
    if (edit_) SendMessageW(edit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
}

void GoToBar::BuildFonts() {
    auto mk = [&](int px, int weight, const wchar_t* face) {
        return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    if (uiFont_) DeleteObject(uiFont_);
    if (titleFont_) DeleteObject(titleFont_);
    if (chipFont_) DeleteObject(chipFont_);
    uiFont_ = mk(14, FW_NORMAL, L"Consolas");
    titleFont_ = mk(11, FW_SEMIBOLD, L"Segoe UI");
    chipFont_ = mk(12, FW_SEMIBOLD, L"Segoe UI");
}

LRESULT CALLBACK GoToBar::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    GoToBar* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<GoToBar*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<GoToBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT GoToBar::WndProc(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(container_, &ps);
            RECT rc;
            GetClientRect(container_, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            Paint(mem);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(container_, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            Hit h = HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            if (h != H_NONE) OnClick(h);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            Hit h = HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            if (h != hover_) {
                hover_ = h;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_ != H_NONE) {
                hover_ = H_NONE;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(container_, &p);
                if (HitTest(p.x, p.y) != H_NONE) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(container_, msg, w, l);
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(theme_.chromeSoft));
            SetTextColor(dc, CR(theme_.chromeText));
            return (LRESULT)editBg_;
        }
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) Hide();  // click elsewhere -> dismiss
            return 0;
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

LRESULT CALLBACK GoToBar::EditSubclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR,
                                       DWORD_PTR ref) {
    auto* self = reinterpret_cast<GoToBar*>(ref);
    switch (msg) {
        case WM_CHAR:
            if (w == VK_RETURN) {  // Enter -> Go
                self->DoGo();
                return 0;
            }
            if (w == VK_ESCAPE) {
                self->Hide();
                return 0;
            }
            break;
        case WM_GETDLGCODE:
            return DefSubclassProc(hwnd, msg, w, l) | DLGC_WANTALLKEYS;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

void GoToBar::Layout() {
    int W = S(360), P = S(12);
    int editH = S(26), rowH = S(24), btnH = S(26);
    int y = P;
    rcEdit_ = {P, y, W - P, y + editH};
    y += editH + S(8);

    // Chips row: now/-5m/-1h/start/end left-aligned; ± window chip right-aligned.
    HDC dc = GetDC(container_);
    HGDIOBJ of = SelectObject(dc, chipFont_);
    int x = P;
    for (int i = 0; i < 5; ++i) {
        SIZE s{};
        GetTextExtentPoint32W(dc, kChipLabels[i], (int)wcslen(kChipLabels[i]), &s);
        int cw = s.cx + S(16);
        rcChip_[i] = {x, y, x + cw, y + rowH};
        x += cw + S(6);
    }
    {
        wchar_t wb[16];
        swprintf(wb, 16, L"± %dm", windowMin_);
        SIZE s{};
        GetTextExtentPoint32W(dc, wb, (int)wcslen(wb), &s);
        int cw = s.cx + S(18);
        rcWin_ = {W - P - cw, y, W - P, y + rowH};
    }
    SelectObject(dc, of);
    ReleaseDC(container_, dc);
    y += rowH + S(10);

    // Buttons row: Go and Load, right-aligned.
    int bw = S(96), gap = S(8);
    rcLoad_ = {W - P - bw, y, W - P, y + btnH};
    rcGo_ = {rcLoad_.left - gap - bw, y, rcLoad_.left - gap, y + btnH};
    y += btnH + P;

    int H = y;
    SetWindowPos(container_, nullptr, 0, 0, W, H, SWP_NOMOVE | SWP_NOZORDER);
    MoveWindow(edit_, rcEdit_.left + S(6), rcEdit_.top + S(3), rcEdit_.right - rcEdit_.left - S(12),
               editH - S(6), TRUE);
}

void GoToBar::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    HBRUSH bg = CreateSolidBrush(CR(theme_.panelBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    FrameRound(hdc, RECT{0, 0, rc.right - 1, rc.bottom - 1}, S(8), CR(theme_.borderStrong), 1);
    SetBkMode(hdc, TRANSPARENT);

    DrawText1(hdc, titleFont_, RECT{S(12), S(2), rc.right - S(12), S(12)}, L"GO TO TIME",
              CR(theme_.faint), DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    // Edit field frame.
    FillRound(hdc, rcEdit_, S(6), CR(theme_.chromeSoft));
    bool ef = (GetFocus() == edit_);
    FrameRound(hdc, rcEdit_, S(6), ef ? CR(theme_.accent) : CR(theme_.borderStrong), ef ? S(2) : 1);

    auto chip = [&](const RECT& r, const wchar_t* txt, bool hov, bool sel) {
        if (sel) {
            FillRound(hdc, r, S(5), CR(theme_.accent));
        } else if (hov) {
            FillRound(hdc, r, S(5), CR(theme_.hover));
            FrameRound(hdc, r, S(5), CR(theme_.borderStrong), 1);
        } else {
            FrameRound(hdc, r, S(5), CR(theme_.borderStrong), 1);
        }
        DrawText1(hdc, chipFont_, r, txt, sel ? CR(theme_.onAccent) : CR(theme_.chromeText),
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    for (int i = 0; i < 5; ++i)
        chip(rcChip_[i], kChipLabels[i], hover_ == (Hit)(H_NOW + i), false);
    wchar_t wb[16];
    swprintf(wb, 16, L"± %dm", windowMin_);
    chip(rcWin_, wb, hover_ == H_WIN, false);

    auto button = [&](const RECT& r, const wchar_t* txt, bool hov, bool primary) {
        COLORREF fill = primary ? CR(theme_.accent) : CR(theme_.chromeSoft);
        COLORREF fg = primary ? CR(theme_.onAccent) : CR(theme_.chromeText);
        FillRound(hdc, r, S(6), fill);
        if (!primary) FrameRound(hdc, r, S(6), CR(theme_.borderStrong), 1);
        if (hov) FrameRound(hdc, r, S(6), CR(theme_.accent), S(2));
        DrawText1(hdc, chipFont_, r, txt, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    button(rcGo_, L"Go (scroll)", hover_ == H_GO, true);
    button(rcLoad_, L"Load ±window", hover_ == H_LOAD, false);
}

GoToBar::Hit GoToBar::HitTest(int x, int y) const {
    POINT p{x, y};
    for (int i = 0; i < 5; ++i)
        if (PtInRect(&rcChip_[i], p)) return (Hit)(H_NOW + i);
    if (PtInRect(&rcWin_, p)) return H_WIN;
    if (PtInRect(&rcGo_, p)) return H_GO;
    if (PtInRect(&rcLoad_, p)) return H_LOAD;
    return H_NONE;
}

void GoToBar::OnClick(Hit h) {
    switch (h) {
        case H_NOW: SetField(NowMinus(0)); break;
        case H_M5: SetField(NowMinus(5)); break;
        case H_H1: SetField(NowMinus(60)); break;
        case H_START: if (!start_.empty()) SetField(start_); break;
        case H_END: if (!end_.empty()) SetField(end_); break;
        case H_WIN:
            windowMin_ = (windowMin_ == 1) ? 5 : (windowMin_ == 5) ? 15 : (windowMin_ == 15) ? 60 : 1;
            Layout();
            InvalidateRect(container_, nullptr, FALSE);
            break;
        case H_GO: DoGo(); break;
        case H_LOAD: {
            std::wstring t = FieldText();
            Hide();
            if (onLoad && !t.empty()) onLoad(t, windowMin_);
            break;
        }
        default: break;
    }
}

void GoToBar::DoGo() {
    std::wstring t = FieldText();
    Hide();
    if (onGo && !t.empty()) onGo(t);
}

void GoToBar::SetField(const std::wstring& s) {
    SetWindowTextW(edit_, s.c_str());
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    SetFocus(edit_);
}

std::wstring GoToBar::FieldText() const {
    int n = GetWindowTextLengthW(edit_);
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    GetWindowTextW(edit_, w.data(), n + 1);
    return w;
}

void GoToBar::ShowAt(int screenX, int screenY, const std::wstring& prefill,
                     const std::wstring& startStr, const std::wstring& endStr) {
    start_ = startStr;
    end_ = endStr;
    Layout();
    RECT r;
    GetWindowRect(container_, &r);
    int w = r.right - r.left;
    // Anchor the popup's right edge under the click, kept on screen.
    int x = screenX - w;
    if (x < 0) x = 0;
    SetWindowPos(container_, HWND_TOPMOST, x, screenY, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetWindowTextW(edit_, prefill.c_str());
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    SetForegroundWindow(container_);
    SetFocus(edit_);
    InvalidateRect(container_, nullptr, FALSE);
}

void GoToBar::Hide() {
    if (IsWindowVisible(container_)) ShowWindow(container_, SW_HIDE);
}

bool GoToBar::visible() const { return container_ && IsWindowVisible(container_); }

void GoToBar::ApplyTheme(bool dark) {
    (void)dark;
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    InvalidateRect(container_, nullptr, TRUE);
    InvalidateRect(edit_, nullptr, TRUE);
}

}  // namespace lv
