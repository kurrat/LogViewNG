#include "app/ResultsView.h"

#include <commctrl.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <string>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGResults";
constexpr int IDC_FILES = 1;
constexpr int IDC_LINES = 2;
constexpr wchar_t GL_CHEV_UP = L'';     // ChevronUp (expanded -> click collapses)
constexpr wchar_t GL_CHEV_DOWN = L'';   // ChevronDown (collapsed)
}  // namespace

void ResultsView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &ResultsView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND ResultsView::Create(HINSTANCE hinst, HWND parent) {
    container_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                 0, 0, 100, 160, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    headerH_ = S(30);
    tabFont_ = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    monoFont_ = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            FIXED_PITCH | FF_MODERN, L"Consolas");
    listBg_ = CreateSolidBrush(CR(theme_.chromeBg));

    // LBS_HASSTRINGS is essential with LBS_OWNERDRAWFIXED: without it the listbox
    // treats LB_ADDSTRING's argument as item data (so LB_GETTEXT/LB_SETITEMDATA
    // collide and rows draw blank). With it, text and item-data are stored apart.
    DWORD st = WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT |
               LBS_OWNERDRAWFIXED | LBS_HASSTRINGS;
    filesLB_ = CreateWindowExW(0, L"LISTBOX", L"", st, 0, 0, 10, 10, container_,
                               (HMENU)(INT_PTR)IDC_FILES, hinst, nullptr);
    linesLB_ = CreateWindowExW(0, L"LISTBOX", L"", st | WS_VISIBLE, 0, 0, 10, 10, container_,
                               (HMENU)(INT_PTR)IDC_LINES, hinst, nullptr);
    SendMessageW(filesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(linesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    Layout();
    return container_;
}

LRESULT CALLBACK ResultsView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    ResultsView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<ResultsView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<ResultsView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT ResultsView::WndProc(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_SIZE:
            Layout();
            InvalidateRect(container_, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(container_, &ps);
            RECT rc;
            GetClientRect(container_, &rc);
            // Only the header band needs our painting; lists cover the rest.
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, headerH_);
            HGDIOBJ ob = SelectObject(mem, bmp);
            Paint(mem);
            BitBlt(hdc, 0, 0, rc.right, headerH_, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(container_, &ps);
            return 0;
        }
        case WM_MEASUREITEM: {
            auto* mi = reinterpret_cast<MEASUREITEMSTRUCT*>(l);
            mi->itemHeight = S(18);
            return TRUE;
        }
        case WM_DRAWITEM:
            DrawItem(reinterpret_cast<const DRAWITEMSTRUCT*>(l));
            return TRUE;
        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(theme_.chromeBg));
            return (LRESULT)listBg_;
        }
        case WM_COMMAND: {
            int id = LOWORD(w), code = HIWORD(w);
            if (id == IDC_LINES && (code == LBN_SELCHANGE || code == LBN_DBLCLK)) {
                int sel = (int)SendMessageW(linesLB_, LB_GETCURSEL, 0, 0);
                if (sel != LB_ERR && onJumpLine) onJumpLine(itemData(linesLB_, sel));
            } else if (id == IDC_FILES && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(filesLB_, LB_GETCURSEL, 0, 0);
                if (sel != LB_ERR && onOpenFile) onOpenFile(itemData(filesLB_, sel));
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
            OnHeaderClick(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            return 0;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            if (!trackingHdr_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                trackingHdr_ = true;
            }
            int ht = -1;
            if (y < headerH_) {
                HDC dc = GetDC(container_);
                RECT t0, t1, cb;
                HeaderRects(dc, t0, t1, cb);
                ReleaseDC(container_, dc);
                if (PtInRect(&t0, POINT{x, y})) ht = 0;
                else if (PtInRect(&t1, POINT{x, y})) ht = 1;
            }
            if (ht != hoverTab_) {
                hoverTab_ = ht;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingHdr_ = false;
            if (hoverTab_ != -1) {
                hoverTab_ = -1;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

int ResultsView::itemData(HWND lb, int sel) const {
    return (int)SendMessageW(lb, LB_GETITEMDATA, sel, 0);
}

void ResultsView::Layout() {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;
    int top = headerH_;
    int lh = (H > top) ? H - top : 0;
    MoveWindow(filesLB_, 0, top, W, lh, TRUE);
    MoveWindow(linesLB_, 0, top, W, lh, TRUE);
    bool showFiles = !collapsed_ && activeTab_ == 0;
    bool showLines = !collapsed_ && activeTab_ == 1;
    ShowWindow(filesLB_, showFiles ? SW_SHOW : SW_HIDE);
    ShowWindow(linesLB_, showLines ? SW_SHOW : SW_HIDE);
}

void ResultsView::HeaderRects(HDC hdc, RECT& tab0, RECT& tab1, RECT& collapse) const {
    int fcount = (int)SendMessageW(filesLB_, LB_GETCOUNT, 0, 0);
    int lcount = (int)SendMessageW(linesLB_, LB_GETCOUNT, 0, 0);
    std::wstring l0 = L"Files  " + std::to_wstring(fcount);
    std::wstring l1 = L"Line matches  " + std::to_wstring(lcount);
    HGDIOBJ of = SelectObject(hdc, tabFont_);
    SIZE s0{}, s1{};
    GetTextExtentPoint32W(hdc, l0.c_str(), (int)l0.size(), &s0);
    GetTextExtentPoint32W(hdc, l1.c_str(), (int)l1.size(), &s1);
    SelectObject(hdc, of);
    int pad = S(12), gap = S(6);
    int x = S(4);
    tab0 = RECT{x, 0, x + pad + s0.cx + pad, headerH_};
    x = tab0.right + gap;
    tab1 = RECT{x, 0, x + pad + s1.cx + pad, headerH_};
    RECT rc;
    GetClientRect(container_, &rc);
    int cb = S(28);
    collapse = RECT{rc.right - cb - S(4), 0, rc.right - S(4), headerH_};
}

void ResultsView::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right;
    RECT hb{0, 0, W, headerH_};
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeSoft));
    FillRect(hdc, &hb, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ op = SelectObject(hdc, border);
    MoveToEx(hdc, 0, 0, nullptr);
    LineTo(hdc, W, 0);
    MoveToEx(hdc, 0, headerH_ - 1, nullptr);
    LineTo(hdc, W, headerH_ - 1);
    SelectObject(hdc, op);
    DeleteObject(border);

    SetBkMode(hdc, TRANSPARENT);
    RECT t0, t1, cb;
    HeaderRects(hdc, t0, t1, cb);

    auto tab = [&](const RECT& r, const std::wstring& label, int idx) {
        bool active = (activeTab_ == idx) && !collapsed_;
        bool hov = (hoverTab_ == idx);
        SelectObject(hdc, tabFont_);
        SetTextColor(hdc, active ? CR(theme_.chromeText) : CR(theme_.muted));
        RECT rr = r;
        DrawTextW(hdc, label.c_str(), -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (active) {
            RECT u{r.left + S(8), headerH_ - S(2), r.right - S(8), headerH_};
            HBRUSH ab = CreateSolidBrush(CR(theme_.accent));
            FillRect(hdc, &u, ab);
            DeleteObject(ab);
        } else if (hov) {
            RECT u{r.left + S(8), headerH_ - S(2), r.right - S(8), headerH_};
            HBRUSH ab = CreateSolidBrush(CR(theme_.border));
            FillRect(hdc, &u, ab);
            DeleteObject(ab);
        }
    };
    int fcount = (int)SendMessageW(filesLB_, LB_GETCOUNT, 0, 0);
    int lcount = (int)SendMessageW(linesLB_, LB_GETCOUNT, 0, 0);
    tab(t0, L"Files  " + std::to_wstring(fcount), 0);
    tab(t1, L"Line matches  " + std::to_wstring(lcount), 1);

    // Collapse chevron.
    HFONT icon = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");
    HGDIOBJ oi = SelectObject(hdc, icon);
    SetTextColor(hdc, CR(theme_.muted));
    wchar_t g = collapsed_ ? GL_CHEV_DOWN : GL_CHEV_UP;
    RECT cr = cb;
    DrawTextW(hdc, &g, 1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oi);
    DeleteObject(icon);
}

void ResultsView::DrawItem(const DRAWITEMSTRUCT* di) {
    if (di->itemID == (UINT)-1) return;
    HDC hdc = di->hDC;
    RECT rc = di->rcItem;
    bool sel = (di->itemState & ODS_SELECTED) != 0;

    HBRUSH bg = CreateSolidBrush(CR(sel ? theme_.accentWeak : theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    if (sel) {  // accent bar at the left edge
        RECT b{rc.left, rc.top, rc.left + S(2), rc.bottom};
        HBRUSH ab = CreateSolidBrush(CR(theme_.accent));
        FillRect(hdc, &b, ab);
        DeleteObject(ab);
    }

    int len = (int)SendMessageW(di->hwndItem, LB_GETTEXTLEN, di->itemID, 0);
    std::wstring text(len, L'\0');
    SendMessageW(di->hwndItem, LB_GETTEXT, di->itemID, (LPARAM)text.data());

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, CR(theme_.chromeText));
    HGDIOBJ of = SelectObject(hdc, monoFont_);
    RECT tr{rc.left + S(8), rc.top, rc.right - S(6), rc.bottom};
    DrawTextW(hdc, text.c_str(), -1, &tr,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(hdc, of);
}

void ResultsView::OnHeaderClick(int x, int y) {
    if (y >= headerH_) return;
    HDC dc = GetDC(container_);
    RECT t0, t1, cb;
    HeaderRects(dc, t0, t1, cb);
    ReleaseDC(container_, dc);
    if (PtInRect(&cb, POINT{x, y})) {
        if (onToggleCollapse) onToggleCollapse();
        return;
    }
    if (PtInRect(&t0, POINT{x, y})) setActiveTab(0);
    else if (PtInRect(&t1, POINT{x, y})) setActiveTab(1);
}

void ResultsView::SetBounds(int x, int y, int w, int h) { MoveWindow(container_, x, y, w, h, TRUE); }

void ResultsView::ApplyTheme(bool dark) {
    if (listBg_) DeleteObject(listBg_);
    listBg_ = CreateSolidBrush(CR(theme_.chromeBg));
    SetWindowTheme(filesLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(linesLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    InvalidateRect(container_, nullptr, TRUE);
    InvalidateRect(filesLB_, nullptr, TRUE);
    InvalidateRect(linesLB_, nullptr, TRUE);
}

void ResultsView::clearFiles() {
    SendMessageW(filesLB_, LB_RESETCONTENT, 0, 0);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addFile(const std::wstring& text, int data) {
    int idx = (int)SendMessageW(filesLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(filesLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    InvalidateRect(container_, nullptr, FALSE);  // refresh header count
}

void ResultsView::clearLines() {
    SendMessageW(linesLB_, LB_RESETCONTENT, 0, 0);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addLine(const std::wstring& text, int data) {
    int idx = (int)SendMessageW(linesLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(linesLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::setActiveTab(int tab) {
    activeTab_ = tab;
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
}

}  // namespace lv
