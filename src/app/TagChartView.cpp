#include "app/TagChartView.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGTagChart";
}  // namespace

TagChartView::~TagChartView() {
    if (font_) DeleteObject(font_);
}

void TagChartView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &TagChartView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND TagChartView::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD, 0, 0, 10, 10, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    RebuildFont();
    return hwnd_;
}

void TagChartView::RebuildFont() {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void TagChartView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    RebuildFont();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TagChartView::ApplyTheme() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TagChartView::setData(std::vector<Bar> bars, uint64_t total) {
    bars_ = std::move(bars);
    total_ = total;
    maxCount_ = 0;
    for (const Bar& b : bars_) maxCount_ = std::max(maxCount_, b.count);
    scroll_ = std::clamp(scroll_, 0, maxScroll());
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

int TagChartView::maxScroll() const {
    if (!hwnd_) return 0;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    return std::max(0, (int)bars_.size() - fit);
}

void TagChartView::ScrollBy(int rows) {
    int s = std::clamp(scroll_ + rows, 0, maxScroll());
    if (s == scroll_) return;
    scroll_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int TagChartView::rowAt(int y) const {
    if (y < listTop()) return -1;
    int i = scroll_ + (y - listTop()) / rowH();
    return (i >= 0 && i < (int)bars_.size()) ? i : -1;
}

LRESULT CALLBACK TagChartView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    TagChartView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<TagChartView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TagChartView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT TagChartView::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            // Wheel coords are screen-relative; refresh the hover row.
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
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
            if (row >= 0 && bars_[row].styleId >= 0 && onTagClick)
                onTagClick(bars_[row].styleId);
            return 0;
        }
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            int row = rowAt(p.y);
            if (PtInRect(&scaleBtn_, p) || (row >= 0 && bars_[row].styleId >= 0)) {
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

void TagChartView::Paint(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);
    scaleBtn_ = RECT{0, 0, 0, 0};

    if (bars_.empty() || !total_) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc, L"No lines to chart", -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        return;
    }

    int padL = S(10), padR = S(12);

    // lin/log chip (same affordance as the Log Activity chart).
    {
        const wchar_t* lbl = logScale_ ? L"log" : L"lin";
        SIZE sz{};
        GetTextExtentPoint32W(hdc, lbl, 3, &sz);
        scaleBtn_ = RECT{rc.right - padR - sz.cx - 2 * S(7), S(2), rc.right - padR, S(2) + S(17)};
        draw::FrameRound(hdc, scaleBtn_, S(6),
                         CR(logScale_ ? theme_.accent : theme_.borderStrong), 1);
        SetTextColor(hdc, CR(logScale_ ? theme_.accent : theme_.muted));
        RECT tr = scaleBtn_;
        DrawTextW(hdc, lbl, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Header hint (faint, elided against the chip).
    {
        SetTextColor(hdc, CR(theme_.faint));
        RECT hr{padL, S(2), scaleBtn_.left - S(10), S(2) + S(17)};
        DrawTextW(hdc, L"Lines per tag \x00B7 click a bar to show only that tag, again to restore",
                  -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    // Column layout: [name][bar track][count · %]. The name and value columns
    // size to their widest entry (name capped) so the bars align.
    int nameW = 0, valW = 0;
    std::vector<std::wstring> vals(bars_.size());
    for (size_t i = 0; i < bars_.size(); ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, bars_[i].name.c_str(), (int)bars_[i].name.size(), &sz);
        nameW = std::max(nameW, (int)sz.cx);
        double pct = 100.0 * bars_[i].count / (double)total_;
        wchar_t pb[24];
        if (pct < 0.1 && bars_[i].count)
            swprintf(pb, 24, L"<0.1%%");
        else
            swprintf(pb, 24, L"%.1f%%", pct);
        vals[i] = draw::Grouped(bars_[i].count) + L" \x00B7 " + pb;
        GetTextExtentPoint32W(hdc, vals[i].c_str(), (int)vals[i].size(), &sz);
        valW = std::max(valW, (int)sz.cx);
    }
    nameW = std::min(nameW, S(170));
    int barX = padL + nameW + S(10);
    int barRight = rc.right - padR - valW - S(10);
    if (barRight - barX < S(40)) barRight = barX + S(40);  // degenerate width

    double logDen = std::log10(1.0 + (double)maxCount_);
    auto frac = [&](uint32_t c) {
        if (!c || !maxCount_) return 0.0;
        return logScale_ ? std::log10(1.0 + (double)c) / logDen : (double)c / maxCount_;
    };

    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    int y = listTop();
    for (int i = scroll_; i < (int)bars_.size() && i < scroll_ + fit; ++i, y += rowH()) {
        const Bar& b = bars_[(size_t)i];
        RECT row{0, y, rc.right, y + rowH()};
        if (i == hoverRow_ && b.styleId >= 0)
            draw::FillRound(hdc, RECT{S(4), y + S(1), rc.right - S(4), y + rowH() - S(1)}, S(6),
                            CR(theme_.hover));

        // Tag name: normal when the tag passes the filter, dimmed when hidden.
        SetTextColor(hdc, CR(b.checked ? theme_.chromeText : theme_.faint));
        RECT nr{padL, row.top, padL + nameW, row.bottom};
        DrawTextW(hdc, b.name.c_str(), -1, &nr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

        // Bar: filled = tag visible, outline = filtered out (mirrors checkbox).
        int w = (int)std::lround(frac(b.count) * (barRight - barX));
        if (b.count && w < S(2)) w = S(2);
        RECT br{barX, y + S(5), barX + w, y + rowH() - S(5)};
        Color c = theme_.AdaptFg(b.color);
        COLORREF cr = c.set ? CR(c) : CR(theme_.faint);
        if (w > 0) {
            if (b.checked)
                draw::FillRound(hdc, br, S(2), cr);
            else
                draw::FrameRound(hdc, br, S(2), cr, 1);
        }

        // Count · percent, right-aligned.
        SetTextColor(hdc, CR(theme_.muted));
        RECT vr{rc.right - padR - valW, row.top, rc.right - padR, row.bottom};
        DrawTextW(hdc, vals[(size_t)i].c_str(), -1, &vr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Overflow indicator: a slim proportional thumb at the right edge (wheel
    // scrolls; the full owner-drawn scrollbar isn't worth it for a dozen rows).
    if ((int)bars_.size() > fit) {
        int trackH = rc.bottom - listTop();
        int thH = std::max(S(20), trackH * fit / (int)bars_.size());
        int thY = listTop() + (trackH - thH) * scroll_ / std::max(1, maxScroll());
        RECT th{rc.right - S(4), thY, rc.right - S(1), thY + thH};
        draw::FillRound(hdc, th, S(1), CR(theme_.borderStrong));
    }
    SelectObject(hdc, of);
}

}  // namespace lv
