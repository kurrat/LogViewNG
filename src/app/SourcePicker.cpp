#include "app/SourcePicker.h"

#include <windowsx.h>

#include <algorithm>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;
using draw::FillRound;
using draw::FrameRound;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGSourcePicker";

void DrawText1(HDC hdc, HFONT f, const RECT& rc, const wchar_t* s, COLORREF c, UINT fmt) {
    HGDIOBJ of = SelectObject(hdc, f);
    SetTextColor(hdc, c);
    SetBkMode(hdc, TRANSPARENT);
    RECT r = rc;
    DrawTextW(hdc, s, -1, &r, fmt);
    SelectObject(hdc, of);
}
}  // namespace

void SourcePicker::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &SourcePicker::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND SourcePicker::Create(HINSTANCE hinst, HWND owner) {
    container_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"", WS_POPUP, 0, 0, 10,
                                 10, owner, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();
    return container_;
}

void SourcePicker::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();  // also recomputes rowH_/listW_; the next Show re-runs Layout()
}

void SourcePicker::BuildFonts() {
    auto mk = [&](int px, int weight, const wchar_t* face) {
        return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    if (uiFont_) DeleteObject(uiFont_);
    if (titleFont_) DeleteObject(titleFont_);
    if (btnFont_) DeleteObject(btnFont_);
    uiFont_ = mk(13, FW_NORMAL, L"Segoe UI");
    titleFont_ = mk(11, FW_SEMIBOLD, L"Segoe UI");
    btnFont_ = mk(12, FW_SEMIBOLD, L"Segoe UI");
    rowH_ = S(24);
    listW_ = S(480);
}

LRESULT CALLBACK SourcePicker::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    SourcePicker* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<SourcePicker*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<SourcePicker*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT SourcePicker::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            int row = -1;
            Hit h = HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l), row);
            if (h == H_ROW && row >= 0 && row < (int)items_.size()) {
                items_[row].checked = !items_[row].checked;
                InvalidateRect(container_, nullptr, FALSE);
            } else if (h == H_CANCEL) {
                Hide();
            } else if (h == H_ADD) {
                std::vector<std::wstring> picks;
                for (const Item& it : items_)
                    if (it.checked) picks.push_back(it.path);
                Hide();
                if (onAdd && !picks.empty()) onAdd(picks);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            int row = -1;
            Hit h = HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l), row);
            if (h != hover_ || row != hoverRow_) {
                hover_ = h;
                hoverRow_ = row;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            hover_ = H_NONE;
            hoverRow_ = -1;
            InvalidateRect(container_, nullptr, FALSE);
            return 0;
        case WM_MOUSEWHEEL: {
            int n = (int)items_.size();
            if (n > visibleRows_) {
                int d = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA;
                scroll_ = std::clamp(scroll_ - d, 0, n - visibleRows_);
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(container_, &p);
                int row = -1;
                if (HitTest(p.x, p.y, row) != H_NONE) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(container_, msg, w, l);
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) Hide();
            return 0;
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

void SourcePicker::Layout() {
    int n = (int)items_.size();
    visibleRows_ = std::clamp(n, 1, 10);
    int P = S(12);
    int titleH = S(18), btnH = S(26);
    int listH = visibleRows_ * rowH_;
    int W = listW_ + 2 * P;
    int y = P + titleH + S(4);
    rcList_ = {P, y, W - P, y + listH};
    y += listH + S(10);
    int bw = S(90), gap = S(8);
    rcAdd_ = {W - P - bw, y, W - P, y + btnH};
    rcCancel_ = {rcAdd_.left - gap - bw, y, rcAdd_.left - gap, y + btnH};
    y += btnH + P;
    SetWindowPos(container_, nullptr, 0, 0, W, y, SWP_NOMOVE | SWP_NOZORDER);
}

void SourcePicker::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    HBRUSH bg = CreateSolidBrush(CR(theme_.panelBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    FrameRound(hdc, RECT{0, 0, rc.right - 1, rc.bottom - 1}, S(8), CR(theme_.borderStrong), 1);
    SetBkMode(hdc, TRANSPARENT);

    std::wstring title = L"ADD RELATED LOGS";
    if (progTotal_ > 0)
        title += L"   ·   scanning " + std::to_wstring(progDone_) + L" / " + std::to_wstring(progTotal_);
    DrawText1(hdc, titleFont_, RECT{S(12), S(4), rc.right - S(12), S(20)}, title.c_str(),
              CR(theme_.faint), DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    HRGN clip = CreateRectRgn(rcList_.left, rcList_.top, rcList_.right, rcList_.bottom);
    SelectClipRgn(hdc, clip);
    int cb = S(15);
    for (int vis = 0; vis < visibleRows_; ++vis) {
        int i = scroll_ + vis;
        if (i >= (int)items_.size()) break;
        const Item& it = items_[i];
        int top = rcList_.top + vis * rowH_;
        RECT row{rcList_.left, top, rcList_.right, top + rowH_};
        if (i == hoverRow_) {
            RECT hr{row.left + S(2), row.top + S(1), row.right - S(2), row.bottom - S(1)};
            FillRound(hdc, hr, S(5), CR(theme_.hover));
        }
        int cy = (row.top + row.bottom) / 2;
        int cbx = row.left + S(8);
        RECT box{cbx, cy - cb / 2, cbx + cb, cy - cb / 2 + cb};
        if (it.checked) {
            FillRound(hdc, box, S(4), CR(theme_.accent));
            HPEN tick = CreatePen(PS_SOLID, S(2), CR(theme_.onAccent));
            HGDIOBJ op = SelectObject(hdc, tick);
            MoveToEx(hdc, box.left + S(3), cy, nullptr);
            LineTo(hdc, box.left + S(6), cy + S(3));
            LineTo(hdc, box.right - S(3), cy - S(3));
            SelectObject(hdc, op);
            DeleteObject(tick);
        } else {
            FrameRound(hdc, box, S(4), CR(theme_.borderStrong), 1);
        }
        RECT tr{box.right + S(8), row.top, row.right - S(8), row.bottom};
        DrawText1(hdc, uiFont_, tr, it.label.c_str(), CR(theme_.chromeText),
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectClipRgn(hdc, nullptr);
    DeleteObject(clip);

    auto button = [&](const RECT& r, const wchar_t* txt, bool hov, bool primary) {
        FillRound(hdc, r, S(6), primary ? CR(theme_.accent) : CR(theme_.chromeSoft));
        if (!primary) FrameRound(hdc, r, S(6), CR(theme_.borderStrong), 1);
        if (hov) FrameRound(hdc, r, S(6), CR(theme_.accent), S(2));
        DrawText1(hdc, btnFont_, r, txt, primary ? CR(theme_.onAccent) : CR(theme_.chromeText),
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    button(rcCancel_, L"Cancel", hover_ == H_CANCEL, false);
    button(rcAdd_, L"Add selected", hover_ == H_ADD, true);
}

SourcePicker::Hit SourcePicker::HitTest(int x, int y, int& rowOut) const {
    rowOut = -1;
    POINT p{x, y};
    if (PtInRect(&rcAdd_, p)) return H_ADD;
    if (PtInRect(&rcCancel_, p)) return H_CANCEL;
    if (PtInRect(&rcList_, p)) {
        int vis = (y - rcList_.top) / rowH_;
        int i = scroll_ + vis;
        if (i >= 0 && i < (int)items_.size()) {
            rowOut = i;
            return H_ROW;
        }
    }
    return H_NONE;
}

void SourcePicker::Add(Item item) {
    auto pos = std::upper_bound(items_.begin(), items_.end(), item.path,
                                [](const std::wstring& p, const Item& it) { return p < it.path; });
    items_.insert(pos, std::move(item));
    if ((int)items_.size() <= 10) Layout();  // grow until the list reaches its 10-row cap
    InvalidateRect(container_, nullptr, FALSE);
}

void SourcePicker::SetProgress(int done, int total) {
    if (done == progDone_ && total == progTotal_) return;
    progDone_ = done;
    progTotal_ = total;
    InvalidateRect(container_, nullptr, FALSE);
}

void SourcePicker::Show(int screenX, int screenY, std::vector<Item> items) {
    items_ = std::move(items);
    progDone_ = progTotal_ = 0;
    scroll_ = 0;
    hoverRow_ = -1;
    hover_ = H_NONE;
    Layout();
    RECT r;
    GetWindowRect(container_, &r);
    int w = r.right - r.left;
    int x = screenX;  // left-anchored (opened from the left panel)
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    if (x + w > screenW) x = screenW - w;
    if (x < 0) x = 0;
    SetWindowPos(container_, HWND_TOPMOST, x, screenY, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(container_);
    InvalidateRect(container_, nullptr, FALSE);
}

void SourcePicker::Hide() {
    if (IsWindowVisible(container_)) ShowWindow(container_, SW_HIDE);
}

void SourcePicker::ApplyTheme(bool dark) {
    (void)dark;
    InvalidateRect(container_, nullptr, TRUE);
}

}  // namespace lv
