#include "app/TopView.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGTopView";
constexpr int IDC_FILTER_EDIT = 8801;

bool ContainsCI(const std::wstring& hay, const std::wstring& needleLower) {
    if (needleLower.empty()) return true;
    std::wstring hayLower(hay.size(), L'\0');
    std::transform(hay.begin(), hay.end(), hayLower.begin(), ::towlower);
    return hayLower.find(needleLower) != std::wstring::npos;
}
}  // namespace

TopView::~TopView() {
    if (font_) DeleteObject(font_);
    if (editBg_) DeleteObject(editBg_);
}

void TopView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &TopView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND TopView::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD, 0, 0, 10, 10, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    RebuildFont();
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    filterEdit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd_,
                                  (HMENU)(INT_PTR)IDC_FILTER_EDIT, hinst, nullptr);
    SendMessageW(filterEdit_, WM_SETFONT, (WPARAM)font_, TRUE);
    SendMessageW(filterEdit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Filter templates\x2026");
    SetWindowSubclass(filterEdit_, &TopView::EditSubclass, 1, (DWORD_PTR)this);
    return hwnd_;
}

void TopView::RebuildFont() {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    if (filterEdit_) SendMessageW(filterEdit_, WM_SETFONT, (WPARAM)font_, TRUE);
}

void TopView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    RebuildFont();
    PositionFilterEdit();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TopView::ApplyTheme() {
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    if (filterEdit_) InvalidateRect(filterEdit_, nullptr, TRUE);
}

void TopView::setData(std::vector<Row> rows, uint64_t total) {
    rows_ = std::move(rows);
    total_ = total;
    maxCount_ = 0;
    for (const Row& r : rows_) maxCount_ = std::max(maxCount_, r.count);
    if (filterEdit_) ShowWindow(filterEdit_, rows_.empty() ? SW_HIDE : SW_SHOW);
    ApplyFilter();
}

void TopView::ApplyFilter() {
    visIdx_.clear();
    visIdx_.reserve(rows_.size());
    for (int i = 0; i < (int)rows_.size(); ++i)
        if (ContainsCI(rows_[(size_t)i].text, filterLower_)) visIdx_.push_back(i);
    scroll_ = std::clamp(scroll_, 0, maxScroll());
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TopView::OnFilterChanged() {
    int n = GetWindowTextLengthW(filterEdit_);
    std::wstring w(n, L'\0');
    if (n > 0) GetWindowTextW(filterEdit_, w.data(), n + 1);
    std::transform(w.begin(), w.end(), w.begin(), ::towlower);
    if (w == filterLower_) return;
    filterLower_ = std::move(w);
    scroll_ = 0;
    ApplyFilter();
}

int TopView::maxScroll() const {
    if (!hwnd_) return 0;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    return std::max(0, (int)visIdx_.size() - fit);
}

void TopView::ScrollBy(int rows) {
    int s = std::clamp(scroll_ + rows, 0, maxScroll());
    if (s == scroll_) return;
    scroll_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int TopView::rowAt(int y) const {
    if (y < listTop()) return -1;
    int i = scroll_ + (y - listTop()) / rowH();
    return (i >= 0 && i < (int)visIdx_.size()) ? i : -1;
}

void TopView::LayoutHeader(HDC hdc, const RECT& rc) {
    int padR = S(12);
    const wchar_t* lbl = logScale_ ? L"log" : L"lin";
    SIZE sz{};
    GetTextExtentPoint32W(hdc, lbl, 3, &sz);
    scaleBtn_ = RECT{rc.right - padR - sz.cx - 2 * S(7), S(2), rc.right - padR, S(2) + S(17)};

    int fw = S(170);
    filterRect_ = RECT{scaleBtn_.left - S(8) - fw, S(1), scaleBtn_.left - S(8), S(1) + S(19)};
}

void TopView::PositionFilterEdit() {
    if (!hwnd_ || !filterEdit_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    HDC hdc = GetDC(hwnd_);
    HGDIOBJ of = SelectObject(hdc, font_);
    LayoutHeader(hdc, rc);
    SelectObject(hdc, of);
    ReleaseDC(hwnd_, hdc);
    MoveWindow(filterEdit_, filterRect_.left + S(6), filterRect_.top + S(1),
              filterRect_.right - filterRect_.left - S(10), filterRect_.bottom - filterRect_.top - S(2),
              TRUE);
}

LRESULT CALLBACK TopView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    TopView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<TopView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TopView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT CALLBACK TopView::EditSubclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR,
                                       DWORD_PTR ref) {
    auto* self = reinterpret_cast<TopView*>(ref);
    if (msg == WM_CHAR && w == VK_ESCAPE) {
        SetWindowTextW(hwnd, L"");
        self->OnFilterChanged();
        return 0;
    }
    if (msg == WM_GETDLGCODE) return DefSubclassProc(hwnd, msg, w, l) | DLGC_WANTALLKEYS;
    return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT TopView::WndProc(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            PositionFilterEdit();
            return 0;
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(theme_.chromeSoft));
            SetTextColor(dc, CR(theme_.chromeText));
            return (LRESULT)editBg_;
        }
        case WM_COMMAND:
            if ((HWND)l == filterEdit_ && HIWORD(w) == EN_CHANGE) {
                OnFilterChanged();
                return 0;
            }
            break;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd_, &ps);
            RECT rc;
            GetClientRect(hwnd_, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            Paint(mem, rc);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            int row = rowAt(GET_Y_LPARAM(l));
            if (row != hoverRow_) {
                hoverRow_ = row;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hoverRow_ != -1) {
                hoverRow_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            ScrollBy(-GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * 3);
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};  // screen coords for wheel
            ScreenToClient(hwnd_, &p);
            hoverRow_ = rowAt(p.y);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (PtInRect(&scaleBtn_, p)) {
                logScale_ = !logScale_;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            int row = rowAt(p.y);
            if (row >= 0 && onPick) onPick(rows_[(size_t)visIdx_[(size_t)row]].cluster);
            return 0;
        }
        case WM_RBUTTONUP: {
            int row = rowAt(GET_Y_LPARAM(l));
            if (row >= 0 && onContextMenu) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                ClientToScreen(hwnd_, &p);
                onContextMenu(rows_[(size_t)visIdx_[(size_t)row]].cluster, p.x, p.y);
            }
            return 0;
        }
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            if (PtInRect(&scaleBtn_, p) || rowAt(p.y) >= 0) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, w, l);
}

void TopView::Paint(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);
    scaleBtn_ = RECT{0, 0, 0, 0};

    if (rows_.empty() || !total_) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc, L"No lines to analyze", -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        return;
    }

    int padL = S(10), padR = S(12);

    LayoutHeader(hdc, rc);

    // lin/log chip (same affordance as the other analytics tabs).
    {
        const wchar_t* lbl = logScale_ ? L"log" : L"lin";
        draw::FrameRound(hdc, scaleBtn_, S(6),
                         CR(logScale_ ? theme_.accent : theme_.borderStrong), 1);
        SetTextColor(hdc, CR(logScale_ ? theme_.accent : theme_.muted));
        RECT tr = scaleBtn_;
        DrawTextW(hdc, lbl, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Filter box frame (the EDIT child sits inside it; see PositionFilterEdit).
    {
        bool ef = (GetFocus() == filterEdit_);
        draw::FillRound(hdc, filterRect_, S(5), CR(theme_.chromeSoft));
        draw::FrameRound(hdc, filterRect_, S(5), ef ? CR(theme_.accent) : CR(theme_.borderStrong),
                         ef ? S(2) : 1);
    }

    // Header hint.
    {
        SetTextColor(hdc, CR(theme_.faint));
        RECT hr{padL, S(2), filterRect_.left - S(10), S(2) + S(17)};
        DrawTextW(hdc, L"Most frequent message templates", -1, &hr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    if (visIdx_.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r{0, listTop(), rc.right, rc.bottom};
        DrawTextW(hdc, L"No templates match the filter", -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        return;
    }

    // Value column ("12,345 · 34.2%") sized to its widest entry.
    int valW = 0;
    std::vector<std::wstring> vals(visIdx_.size());
    for (size_t vi = 0; vi < visIdx_.size(); ++vi) {
        const Row& r = rows_[(size_t)visIdx_[vi]];
        double pct = 100.0 * r.count / (double)total_;
        wchar_t pb[24];
        if (pct < 0.1 && r.count)
            swprintf(pb, 24, L"<0.1%%");
        else
            swprintf(pb, 24, L"%.1f%%", pct);
        vals[vi] = draw::Grouped(r.count) + L" \x00B7 " + pb;
        SIZE sz{};
        GetTextExtentPoint32W(hdc, vals[vi].c_str(), (int)vals[vi].size(), &sz);
        valW = std::max(valW, (int)sz.cx);
    }
    int textRight = rc.right - padR - valW - S(10);

    double logDen = std::log10(1.0 + (double)maxCount_);
    auto frac = [&](uint32_t c) {
        if (!c || !maxCount_) return 0.0;
        return logScale_ ? std::log10(1.0 + (double)c) / logDen : (double)c / maxCount_;
    };

    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    int y = listTop();
    for (int i = scroll_; i < (int)visIdx_.size() && i < scroll_ + fit; ++i, y += rowH()) {
        const Row& r = rows_[(size_t)visIdx_[(size_t)i]];
        if (i == hoverRow_)
            draw::FillRound(hdc, RECT{S(4), y + S(1), rc.right - S(4), y + rowH() - S(1)}, S(6),
                            CR(theme_.hover));

        // Proportional data bar behind the template text (accent tint, so the
        // text stays the star; log-scaled by default — see header comment).
        int w = (int)std::lround(frac(r.count) * (textRight - padL));
        if (r.count && w < S(2)) w = S(2);
        if (w > 0)
            draw::FillRound(hdc, RECT{padL, y + S(3), padL + w, y + rowH() - S(3)}, S(3),
                            CR(theme_.accentWeak));

        // Muted templates (folded in the canvas) read dimmed here.
        SetTextColor(hdc, CR(r.muted ? theme_.faint : theme_.chromeText));
        RECT tr{padL + S(4), y, textRight, y + rowH()};
        std::wstring label = r.muted ? L"[muted]  " + r.text : r.text;
        DrawTextW(hdc, label.c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        SetTextColor(hdc, CR(theme_.muted));
        RECT vr{rc.right - padR - valW, y, rc.right - padR, y + rowH()};
        DrawTextW(hdc, vals[(size_t)i].c_str(), -1, &vr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Overflow: slim proportional thumb (wheel scrolls).
    if ((int)visIdx_.size() > fit) {
        int trackH = rc.bottom - listTop();
        int thH = std::max(S(20), trackH * fit / (int)visIdx_.size());
        int thY = listTop() + (trackH - thH) * scroll_ / std::max(1, maxScroll());
        RECT th{rc.right - S(4), thY, rc.right - S(1), thY + thH};
        draw::FillRound(hdc, th, S(1), CR(theme_.borderStrong));
    }
    SelectObject(hdc, of);
}

}  // namespace lv
