#include "app/OpsView.h"

#include <windowsx.h>

#include <algorithm>

#include "app/DrawUtil.h"
#include "model/Severity.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGOpsView";

const wchar_t* kChipLabels[5] = {L"test", L"op", L"ok", L"fail", L"open"};

// Chip colors are fixed (not themed) like the bookmark availability dots —
// the same hue reads correctly on light and dark backgrounds.
COLORREF ChipColor(int kind, const Theme& th) {
    switch (kind) {
        case 0: return RGB(137, 87, 229);   // test — purple
        case 1: return CR(th.accent);       // op   — accent blue
        case 2: return RGB(46, 160, 67);    // ok   — green
        case 3: return RGB(kSevErrorColor.r, kSevErrorColor.g, kSevErrorColor.b);  // fail — minimap red
        case 4: return RGB(210, 153, 34);   // open — amber (never ended)
        default: return CR(th.muted);
    }
}
}  // namespace

OpsView::~OpsView() {
    if (font_) DeleteObject(font_);
}

void OpsView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &OpsView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND OpsView::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD, 0, 0, 10, 10, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    RebuildFont();
    return hwnd_;
}

void OpsView::RebuildFont() {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void OpsView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    RebuildFont();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void OpsView::ApplyTheme() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void OpsView::setData(std::vector<Row> rows, size_t analyzed, bool keepScroll) {
    rows_ = std::move(rows);
    analyzed_ = analyzed;
    if (!keepScroll) scroll_ = 0;
    scroll_ = std::clamp(scroll_, 0, maxScroll());
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

int OpsView::maxScroll() const {
    if (!hwnd_) return 0;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int fit = std::max(1, (int)(rc.bottom - listTop()) / rowH());
    return std::max(0, (int)rows_.size() - fit);
}

void OpsView::ScrollBy(int rows) {
    int s = std::clamp(scroll_ + rows, 0, maxScroll());
    if (s == scroll_) return;
    scroll_ = s;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int OpsView::rowAt(int y) const {
    if (y < listTop()) return -1;
    int i = scroll_ + (y - listTop()) / rowH();
    return (i >= 0 && i < (int)rows_.size()) ? i : -1;
}

LRESULT CALLBACK OpsView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    OpsView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<OpsView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<OpsView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT OpsView::WndProc(UINT msg, WPARAM w, LPARAM l) {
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

void OpsView::Paint(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);

    if (rows_.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc,
                  analyzed_ ? L"No operations found in the visible lines (nothing that starts and ends, no unit tests)"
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
                  L"Things that start and end \x00B7 click a type to expand it (problems, then slowest first), an instance to jump to it",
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
    int textLeft = padL + S(8) + chipW + S(8);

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

        // Chevron (type rows) / indent (instance rows), then the typed chip.
        int indent = r.level ? S(18) : 0;
        if (!r.level) {
            SetTextColor(hdc, CR(theme_.muted));
            RECT cr{padL - S(8), y, padL + S(6), y + rowH()};
            DrawTextW(hdc, r.expanded ? L"\x25BE" : L"\x25B8", -1, &cr,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        int chipL = padL + S(8) + indent;
        COLORREF cc = ChipColor(r.chip, theme_);
        RECT chip{chipL, y + S(3), chipL + chipW, y + rowH() - S(3)};
        draw::FrameRound(hdc, chip, S(5), cc, 1);
        SetTextColor(hdc, cc);
        RECT ct = chip;
        DrawTextW(hdc, kChipLabels[(unsigned)r.chip < 5 ? r.chip : 1], -1, &ct,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Main description + dim reason note, clipped to the text column.
        int x = textLeft + indent;
        SetTextColor(hdc, CR(theme_.chromeText));
        const std::wstring& label = r.text;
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

        // Right column (count / duration).
        if (!r.value.empty()) {
            SetTextColor(hdc, r.alert ? ChipColor(kChipFail, theme_) : CR(theme_.muted));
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
