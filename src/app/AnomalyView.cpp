#include "app/AnomalyView.h"

#include <windowsx.h>

#include <algorithm>

#include "app/DrawUtil.h"
#include "model/Severity.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGAnomalyView";

const wchar_t* kChipLabels[7] = {L"rare", L"gap", L"late", L"run", L"error", L"stall", L"slow"};

// Chip colors are fixed (not themed) like the bookmark availability dots —
// the same hue reads correctly on light and dark backgrounds.
COLORREF ChipColor(int kind, const Theme& th) {
    switch (kind) {
        case 0: return CR(th.accent);       // rare — accent blue
        case 1: return RGB(218, 54, 51);    // gap  — red (silence before death)
        case 2: return RGB(210, 153, 34);   // late — amber (new behavior at the end)
        case 3: return RGB(137, 87, 229);   // run  — purple (stuck repeat loop)
        case 4: return RGB(kSevErrorColor.r, kSevErrorColor.g, kSevErrorColor.b);  // error — minimap red
        case 5: return RGB(214, 94, 30);    // stall — orange (one thread hung, others alive)
        case 6: return RGB(0, 150, 136);    // slow  — teal (an operation far slower than usual / never ended)
        default: return CR(th.muted);
    }
}
}  // namespace

AnomalyView::~AnomalyView() {
    if (font_) DeleteObject(font_);
}

void AnomalyView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &AnomalyView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND AnomalyView::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD, 0, 0, 10, 10, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    RebuildFont();
    return hwnd_;
}

void AnomalyView::RebuildFont() {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void AnomalyView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    RebuildFont();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AnomalyView::ApplyTheme() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void AnomalyView::setData(std::vector<Row> rows, size_t analyzed) {
    rows_ = std::move(rows);
    analyzed_ = analyzed;
    scroll_ = std::clamp(scroll_, 0, maxScroll());
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

int AnomalyView::maxScroll() const {
    if (!hwnd_) return 0;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    return std::max(0, (int)rows_.size() - fit);
}

void AnomalyView::ScrollBy(int rows) {
    int s = std::clamp(scroll_ + rows, 0, maxScroll());
    if (s == scroll_) return;
    scroll_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int AnomalyView::rowAt(int y) const {
    if (y < listTop()) return -1;
    int i = scroll_ + (y - listTop()) / rowH();
    return (i >= 0 && i < (int)rows_.size()) ? i : -1;
}

LRESULT CALLBACK AnomalyView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    AnomalyView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<AnomalyView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<AnomalyView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT AnomalyView::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};  // screen coords for wheel
            ScreenToClient(hwnd_, &p);
            hoverRow_ = rowAt(p.y);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int row = rowAt(GET_Y_LPARAM(l));
            if (row >= 0 && onPick) onPick(row);
            return 0;
        }
        case WM_RBUTTONUP: {
            int row = rowAt(GET_Y_LPARAM(l));
            if (row >= 0 && onContextMenu) {
                POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
                ClientToScreen(hwnd_, &p);
                onContextMenu(row, p.x, p.y);
            }
            return 0;
        }
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            if (rowAt(p.y) >= 0) {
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

void AnomalyView::Paint(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);

    if (rows_.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc,
                  analyzed_ ? L"No anomalies detected in the visible lines"
                            : L"No lines to analyze",
                  -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        return;
    }

    int padL = S(10), padR = S(12);

    // Header hint.
    {
        SetTextColor(hdc, CR(theme_.faint));
        RECT hr{padL, S(2), rc.right - padR, S(2) + S(17)};
        DrawTextW(hdc,
                  L"Unusual patterns in the visible lines \x00B7 click one to jump to it",
                  -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    // Uniform chip column: size to the widest chip label so rows line up.
    int chipTextW = 0;
    for (const wchar_t* cl : kChipLabels) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, cl, lstrlenW(cl), &sz);
        chipTextW = std::max(chipTextW, (int)sz.cx);
    }
    int chipW = chipTextW + 2 * S(6);
    int textLeft = padL + chipW + S(8);

    // Value column sized to its widest entry.
    int valW = 0;
    for (const Row& r : rows_) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, r.value.c_str(), (int)r.value.size(), &sz);
        valW = std::max(valW, (int)sz.cx);
    }
    int textRight = rc.right - padR - valW - (valW ? S(10) : 0);

    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    int y = listTop();
    for (int i = scroll_; i < (int)rows_.size() && i < scroll_ + fit; ++i, y += rowH()) {
        const Row& r = rows_[(size_t)i];
        if (i == hoverRow_)
            draw::FillRound(hdc, RECT{S(4), y + S(1), rc.right - S(4), y + rowH() - S(1)}, S(6),
                            CR(theme_.hover));

        // Typed chip.
        COLORREF cc = ChipColor(r.kind, theme_);
        RECT chip{padL, y + S(3), padL + chipW, y + rowH() - S(3)};
        draw::FrameRound(hdc, chip, S(5), cc, 1);
        SetTextColor(hdc, cc);
        RECT ct = chip;
        DrawTextW(hdc, kChipLabels[(unsigned)r.kind < 7 ? r.kind : 0] , -1, &ct,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Main description + dim reason note, clipped to the text column.
        int x = textLeft;
        SetTextColor(hdc, CR(r.muted ? theme_.faint : theme_.chromeText));
        std::wstring label = r.muted ? L"[muted]  " + r.text : r.text;
        SIZE ts{};
        GetTextExtentPoint32W(hdc, label.c_str(), (int)label.size(), &ts);
        RECT tr{x, y, textRight, y + rowH()};
        DrawTextW(hdc, label.c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        x += std::min((int)ts.cx, textRight - x) + S(8);
        if (!r.note.empty() && x < textRight) {
            SetTextColor(hdc, CR(theme_.faint));
            RECT nr{x, y, textRight, y + rowH()};
            DrawTextW(hdc, r.note.c_str(), -1, &nr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }

        // Right column (time-of-day).
        if (!r.value.empty()) {
            SetTextColor(hdc, CR(theme_.muted));
            RECT vr{rc.right - padR - valW, y, rc.right - padR, y + rowH()};
            DrawTextW(hdc, r.value.c_str(), -1, &vr,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    // Overflow: slim proportional thumb (wheel scrolls).
    if ((int)rows_.size() > fit) {
        int trackH = rc.bottom - listTop();
        int thH = std::max(S(20), trackH * fit / (int)rows_.size());
        int thY = listTop() + (trackH - thH) * scroll_ / std::max(1, maxScroll());
        RECT th{rc.right - S(4), thY, rc.right - S(1), thY + thH};
        draw::FillRound(hdc, th, S(1), CR(theme_.borderStrong));
    }
    SelectObject(hdc, of);
}

}  // namespace lv
