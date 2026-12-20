#include "app/ResultsView.h"

#include <commctrl.h>
#include <richedit.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cstring>
#include <string>

#include "app/DrawUtil.h"
#include "parse/Tokenizer.h"

namespace lv {

using draw::CR;
using draw::Widen;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGResults";
constexpr int IDC_FILES = 1;
constexpr int IDC_LINES = 2;
constexpr int IDC_BMARKS = 3;
constexpr int IDC_DETAIL = 4;
constexpr int IDC_NOTES = 5;
constexpr int IDC_EXTRACT = 6;
// Segoe MDL2 dock glyphs (\uXXXX escapes per CLAUDE.md so Edit doesn't strip them).
constexpr wchar_t GL_DOCK_RIGHT = L'';   // DockRight  (shown while bottom-docked)
constexpr wchar_t GL_DOCK_BOTTOM = L'';  // DockBottom (shown while right-docked)
constexpr wchar_t GL_CHEV_UP = L'';     // ChevronUp (expanded -> click collapses)
constexpr wchar_t GL_CHEV_DOWN = L'';   // ChevronDown (collapsed)

// Availability dot colors (independent of theme — green/yellow/red read the same
// in light and dark); Unknown falls back to the theme's faint grey.
COLORREF AvailColor(BmAvail a, const Theme& th) {
    switch (a) {
        case BmAvail::Green:  return RGB(46, 160, 67);
        case BmAvail::Yellow: return RGB(210, 153, 34);
        case BmAvail::Red:    return RGB(218, 54, 51);
        default:              return CR(th.faint);
    }
}

const wchar_t* kActionLabels[] = {L"+ Add", L"Restore", L"Edit",
                                  L"Remove", L"Refresh", L"Prune", L"Clear"};
const wchar_t* kExtractLabels[] = {L"+ Add field", L"Edit", L"Remove",
                                   L"Presets \x25BE", L"Save preset\x2026", L"Clear"};

// Brighten a dark authored color so it stays legible on the dark list background
// — same rule as the canvas (LogView::adaptFg) and the Detail tab.
Color AdaptFg(Color c, const Theme& th) {
    if (!th.dark || !c.set) return c;
    int mx = std::max({(int)c.r, (int)c.g, (int)c.b});
    if (mx >= 150) return c;
    if (mx == 0) return th.chromeText;
    float s = 170.0f / mx;
    auto up = [&](uint8_t v) { return (uint8_t)std::min(255.0f, v * s); };
    return Color{up(c.r), up(c.g), up(c.b)};
}

// Resolve a tokenizer run's colors for the results list, mirroring the canvas:
// ctrl chips are gray, a run with its own background keeps/derives a contrasting
// fg, otherwise dark colors are brightened in dark mode and an unset fg falls
// back to the list's text color.
void ResolveRun(const Run& in, const Theme& th, Color& fg, Color& bg) {
    bg = in.bg;
    if (in.ctrlChip) {
        bg = Color{128, 128, 128};
        fg = Color{255, 255, 255};
    } else if (in.bg.set) {
        if (in.fg.set) {
            fg = in.fg;
        } else {
            int lum = (in.bg.r * 299 + in.bg.g * 587 + in.bg.b * 114) / 1000;
            fg = (lum >= 140) ? Color{0, 0, 0} : Color{255, 255, 255};
        }
    } else {
        fg = in.fg.set ? AdaptFg(in.fg, th) : th.chromeText;
    }
}

// Cap a UTF-8 string to ~maxBytes without splitting a multibyte sequence — a row
// only needs enough text to fill its width, so we never tokenize huge lines.
std::string_view CapUtf8(const std::string& s, size_t maxBytes) {
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;  // back into a lead byte
    return std::string_view(s).substr(0, n);
}

// EM_STREAMIN source: feed the RichEdit our RTF buffer in callback-sized chunks.
struct RtfReader { const char* data; LONG len; LONG pos; };
DWORD CALLBACK RtfStreamIn(DWORD_PTR cookie, LPBYTE buff, LONG cb, LONG* pcb) {
    auto* r = reinterpret_cast<RtfReader*>(cookie);
    LONG take = r->len - r->pos;
    if (take > cb) take = cb;
    if (take > 0) { std::memcpy(buff, r->data + r->pos, (size_t)take); r->pos += take; }
    *pcb = take;
    return 0;
}
}  // namespace

void ResultsView::RegisterClass(HINSTANCE hinst) {
    LoadLibraryW(L"Msftedit.dll");  // registers the RICHEDIT50W (MSFTEDIT_CLASS) window class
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
    actionH_ = S(30);
    tabFont_ = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    auto mkMono = [&](int weight, BOOL italic) {
        return CreateFontW(-S(13), 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           FIXED_PITCH | FF_MODERN, L"Consolas");
    };
    monoFont_ = mkMono(FW_NORMAL, FALSE);
    monoBold_ = mkMono(FW_BOLD, FALSE);
    monoItalic_ = mkMono(FW_NORMAL, TRUE);
    monoBoldItalic_ = mkMono(FW_BOLD, TRUE);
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
    bmLB_ = CreateWindowExW(0, L"LISTBOX", L"", st, 0, 0, 10, 10, container_,
                            (HMENU)(INT_PTR)IDC_BMARKS, hinst, nullptr);
    notesLB_ = CreateWindowExW(0, L"LISTBOX", L"", st, 0, 0, 10, 10, container_,
                               (HMENU)(INT_PTR)IDC_NOTES, hinst, nullptr);
    extractLB_ = CreateWindowExW(0, L"LISTBOX", L"", st, 0, 0, 10, 10, container_,
                                 (HMENU)(INT_PTR)IDC_EXTRACT, hinst, nullptr);
    SetWindowSubclass(notesLB_, &ResultsView::lbSubclassThunk, IDC_NOTES, (DWORD_PTR)this);
    // Find-result lists get copy-to-clipboard (Ctrl+C / right-click menu).
    SetWindowSubclass(filesLB_, &ResultsView::copyLbSubclassThunk, IDC_FILES, (DWORD_PTR)this);
    SetWindowSubclass(linesLB_, &ResultsView::copyLbSubclassThunk, IDC_LINES, (DWORD_PTR)this);
    SendMessageW(filesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(linesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(bmLB_, WM_SETFONT, (WPARAM)tabFont_, TRUE);
    SendMessageW(notesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(extractLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);

    // Log Activity tab: the per-source lines-per-time chart.
    activity_ = std::make_unique<ActivityView>(theme_);
    activity_->Create(hinst, container_);

    // Tags tab: the per-tag count bar chart.
    tagChart_ = std::make_unique<TagChartView>(theme_);
    tagChart_->Create(hinst, container_);

    // Top messages tab: the ranked template list.
    topView_ = std::make_unique<TopView>(theme_);
    topView_->Create(hinst, container_);

    // Anomalies tab: the ranked findings list.
    anomView_ = std::make_unique<AnomalyView>(theme_);
    anomView_->Create(hinst, container_);

    // Operations tab: start/end span types + unit tests.
    opsView_ = std::make_unique<OpsView>(theme_);
    opsView_->Create(hinst, container_);

    // Detail tab: a read-only RichEdit. No ES_AUTOHSCROLL -> it word-wraps long
    // lines to the control width; colors arrive baked into the streamed RTF.
    detailRE_ = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                                WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL,
                                0, 0, 10, 10, container_, (HMENU)(INT_PTR)IDC_DETAIL, hinst, nullptr);
    SendMessageW(detailRE_, EM_SETBKGNDCOLOR, 0, (LPARAM)CR(theme_.chromeBg));
    // Detail tab gets copy-to-clipboard: Ctrl+C / Ctrl+Insert copy the selection,
    // or the whole pretty-printed message when nothing is selected, plus a
    // right-click Copy / Copy all / Select all menu (replaces RichEdit's default).
    SetWindowSubclass(detailRE_, &ResultsView::detailSubclassThunk, IDC_DETAIL, (DWORD_PTR)this);
    Layout();
    return container_;
}

void ResultsView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    headerH_ = S(30);
    actionH_ = S(30);
    if (tabFont_) DeleteObject(tabFont_);
    if (monoFont_) DeleteObject(monoFont_);
    if (monoBold_) DeleteObject(monoBold_);
    if (monoItalic_) DeleteObject(monoItalic_);
    if (monoBoldItalic_) DeleteObject(monoBoldItalic_);
    tabFont_ = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    auto mkMono = [&](int weight, BOOL italic) {
        return CreateFontW(-S(13), 0, 0, 0, weight, italic, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           FIXED_PITCH | FF_MODERN, L"Consolas");
    };
    monoFont_ = mkMono(FW_NORMAL, FALSE);
    monoBold_ = mkMono(FW_BOLD, FALSE);
    monoItalic_ = mkMono(FW_NORMAL, TRUE);
    monoBoldItalic_ = mkMono(FW_BOLD, TRUE);
    // Reapply fonts and refresh the owner-drawn (fixed) item heights — these are
    // set once at WM_MEASUREITEM, so they must be pushed explicitly on a rescale.
    SendMessageW(filesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(linesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(bmLB_, WM_SETFONT, (WPARAM)tabFont_, TRUE);
    SendMessageW(notesLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(extractLB_, WM_SETFONT, (WPARAM)monoFont_, TRUE);
    SendMessageW(filesLB_, LB_SETITEMHEIGHT, 0, S(18));
    SendMessageW(linesLB_, LB_SETITEMHEIGHT, 0, S(18));
    SendMessageW(bmLB_, LB_SETITEMHEIGHT, 0, S(40));
    SendMessageW(notesLB_, LB_SETITEMHEIGHT, 0, S(18));
    SendMessageW(extractLB_, LB_SETITEMHEIGHT, 0, S(18));
    if (activity_) activity_->OnDpiChanged(dpi);
    if (tagChart_) tagChart_->OnDpiChanged(dpi);
    if (topView_) topView_->OnDpiChanged(dpi);
    if (anomView_) anomView_->OnDpiChanged(dpi);
    if (opsView_) opsView_->OnDpiChanged(dpi);
    Layout();
    InvalidateRect(container_, nullptr, TRUE);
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
            int bandH = bandHeight() + actionStripHeight();
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, bandH);
            HGDIOBJ ob = SelectObject(mem, bmp);
            Paint(mem);
            BitBlt(hdc, 0, 0, rc.right, bandH, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(container_, &ps);
            return 0;
        }
        case WM_MEASUREITEM: {
            auto* mi = reinterpret_cast<MEASUREITEMSTRUCT*>(l);
            mi->itemHeight = (mi->CtlID == IDC_BMARKS) ? S(40) : S(18);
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
            } else if (id == IDC_NOTES && (code == LBN_SELCHANGE || code == LBN_DBLCLK)) {
                int sel = (int)SendMessageW(notesLB_, LB_GETCURSEL, 0, 0);
                if (sel != LB_ERR && onJumpNote) onJumpNote(itemData(notesLB_, sel));
            } else if (id == IDC_FILES && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(filesLB_, LB_GETCURSEL, 0, 0);
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (sel != LB_ERR && onOpenFile) onOpenFile(itemData(filesLB_, sel), ctrl);
            } else if (id == IDC_BMARKS && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(bmLB_, LB_GETCURSEL, 0, 0);
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (sel != LB_ERR && onRestoreBookmark) onRestoreBookmark(itemData(bmLB_, sel), ctrl);
            } else if (id == IDC_EXTRACT && code == LBN_DBLCLK) {
                int sel = (int)SendMessageW(extractLB_, LB_GETCURSEL, 0, 0);
                if (sel != LB_ERR && onEditExtract) onEditExtract(itemData(extractLB_, sel));
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            int band = bandHeight();
            if (y < band) {
                OnHeaderClick(x, y);
            } else if (actionStripHeight() > 0 && y < band + actionH_) {
                OnActionClick(x, y);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            if (!trackingHdr_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                trackingHdr_ = true;
            }
            int ht = -1, ha = -1;
            bool hd = false, hc = false;
            int band = bandHeight();
            if (y < band) {
                HDC dc = GetDC(container_);
                RECT tabs[kTabs], db, cb;
                HeaderRects(dc, tabs, db, cb);
                ReleaseDC(container_, dc);
                for (int i = 0; i < kTabs; ++i)
                    if (PtInRect(&tabs[i], POINT{x, y})) ht = i;
                hd = PtInRect(&db, POINT{x, y});
                hc = PtInRect(&cb, POINT{x, y});
            } else if (actionStripHeight() > 0 && y < band + actionH_) {
                HDC dc = GetDC(container_);
                RECT acts[BA_COUNT];
                int n = ActionRects(dc, acts);
                ReleaseDC(container_, dc);
                for (int i = 0; i < n; ++i)
                    if (PtInRect(&acts[i], POINT{x, y})) ha = i;
            }
            if (ht != hoverTab_ || ha != hoverAction_ || hd != hoverDock_ || hc != hoverCollapse_) {
                hoverTab_ = ht;
                hoverAction_ = ha;
                hoverDock_ = hd;
                hoverCollapse_ = hc;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            trackingHdr_ = false;
            if (hoverTab_ != -1 || hoverAction_ != -1 || hoverDock_ || hoverCollapse_) {
                hoverDock_ = false;
                hoverCollapse_ = false;
                hoverTab_ = -1;
                hoverAction_ = -1;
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

// Notes list right-click -> select the row under the pointer and ask the host to
// show the note context menu (edit / remove / go to line).
LRESULT CALLBACK ResultsView::lbSubclassThunk(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id,
                                              DWORD_PTR ref) {
    auto* self = reinterpret_cast<ResultsView*>(ref);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, &ResultsView::lbSubclassThunk, id);
    } else if (msg == WM_RBUTTONUP && self && self->onNoteContextMenu) {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        int count = (int)SendMessageW(h, LB_GETCOUNT, 0, 0);
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(x, y));
        int item = (HIWORD(r) == 0) ? (int)LOWORD(r) : -1;  // HIWORD!=0 => outside any item
        if (item >= 0 && item < count) {
            SendMessageW(h, LB_SETCURSEL, item, 0);
            int data = (int)SendMessageW(h, LB_GETITEMDATA, item, 0);
            POINT p{x, y};
            ClientToScreen(h, &p);
            self->onNoteContextMenu(data, p.x, p.y);
        }
        return 0;
    }
    return DefSubclassProc(h, msg, w, l);
}

// Files / Line-matches lists: Ctrl+C copies every row; right-click selects the
// row under the pointer and opens a Copy line / Copy all menu.
LRESULT CALLBACK ResultsView::copyLbSubclassThunk(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id,
                                                  DWORD_PTR ref) {
    auto* self = reinterpret_cast<ResultsView*>(ref);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, &ResultsView::copyLbSubclassThunk, id);
    } else if (msg == WM_KEYDOWN && w == 'C' && (GetKeyState(VK_CONTROL) & 0x8000) && self) {
        self->CopyList(h, /*selectedOnly=*/false);
        return 0;
    } else if (msg == WM_RBUTTONUP && self) {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        int count = (int)SendMessageW(h, LB_GETCOUNT, 0, 0);
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(x, y));
        int item = (HIWORD(r) == 0) ? (int)LOWORD(r) : -1;  // HIWORD!=0 => outside any item
        if (item >= 0 && item < count) SendMessageW(h, LB_SETCURSEL, item, 0);
        POINT p{x, y};
        ClientToScreen(h, &p);
        self->ShowCopyMenu(h, p.x, p.y);
        return 0;
    }
    return DefSubclassProc(h, msg, w, l);
}

// Detail RichEdit: Ctrl+C / Ctrl+Insert copy (the selection, or everything when
// nothing is selected) and a right-click menu replaces RichEdit's stock one.
LRESULT CALLBACK ResultsView::detailSubclassThunk(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id,
                                                  DWORD_PTR ref) {
    auto* self = reinterpret_cast<ResultsView*>(ref);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, &ResultsView::detailSubclassThunk, id);
    } else if (msg == WM_KEYDOWN && self && (GetKeyState(VK_CONTROL) & 0x8000) &&
               (w == 'C' || w == VK_INSERT)) {
        self->CopyDetail(/*all=*/false);  // selection, falling back to the whole message
        return 0;
    } else if (msg == WM_CONTEXTMENU && self) {
        self->ShowDetailMenu(GET_X_LPARAM(l), GET_Y_LPARAM(l));  // (-1,-1) => keyboard
        return 0;
    }
    return DefSubclassProc(h, msg, w, l);
}

// Copy the Detail message to the clipboard. `all` (or an empty selection) copies
// the whole record; RichEdit's WM_COPY supplies both plain text (carrying the
// pretty-print indentation/line breaks) and RTF (carrying the syntax colors).
void ResultsView::CopyDetail(bool all) const {
    CHARRANGE sel{};
    SendMessageW(detailRE_, EM_EXGETSEL, 0, (LPARAM)&sel);
    bool empty = (sel.cpMin == sel.cpMax);
    if (all || empty) {
        CHARRANGE whole{0, -1};
        SendMessageW(detailRE_, EM_EXSETSEL, 0, (LPARAM)&whole);
        SendMessageW(detailRE_, WM_COPY, 0, 0);
        SendMessageW(detailRE_, EM_EXSETSEL, 0, (LPARAM)&sel);  // restore caret/selection
    } else {
        SendMessageW(detailRE_, WM_COPY, 0, 0);
    }
}

void ResultsView::ShowDetailMenu(int screenX, int screenY) {
    if (SendMessageW(detailRE_, WM_GETTEXTLENGTH, 0, 0) <= 0) return;  // nothing shown
    if (screenX == -1 && screenY == -1) {  // keyboard (Shift+F10 / context key)
        RECT rc;
        GetWindowRect(detailRE_, &rc);
        screenX = rc.left + S(8);
        screenY = rc.top + S(8);
    }
    CHARRANGE sel{};
    SendMessageW(detailRE_, EM_EXGETSEL, 0, (LPARAM)&sel);
    bool hasSel = (sel.cpMin != sel.cpMax);
    enum { CMD_COPY = 1, CMD_ALL = 2, CMD_SELALL = 3 };
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (hasSel ? 0 : MF_GRAYED), CMD_COPY, L"Copy\tCtrl+C");
    AppendMenuW(m, MF_STRING, CMD_ALL, L"Copy all");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, CMD_SELALL, L"Select all\tCtrl+A");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, screenX,
                                  screenY, 0, container_, nullptr);
    DestroyMenu(m);
    if (cmd == CMD_COPY) CopyDetail(/*all=*/false);
    else if (cmd == CMD_ALL) CopyDetail(/*all=*/true);
    else if (cmd == CMD_SELALL) {
        CHARRANGE whole{0, -1};
        SendMessageW(detailRE_, EM_EXSETSEL, 0, (LPARAM)&whole);
        SetFocus(detailRE_);
    }
}

void ResultsView::ShowCopyMenu(HWND lb, int screenX, int screenY) {
    int count = (int)SendMessageW(lb, LB_GETCOUNT, 0, 0);
    if (count <= 0) return;
    bool hasSel = SendMessageW(lb, LB_GETCURSEL, 0, 0) != LB_ERR;
    enum { CMD_LINE = 1, CMD_ALL = 2, CMD_BY_PATH = 3, CMD_BY_HITS = 4 };
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (hasSel ? 0 : MF_GRAYED), CMD_LINE, L"Copy line\tCtrl+C");
    AppendMenuW(m, MF_STRING, CMD_ALL, L"Copy all lines");
    if (lb == filesLB_ && onFileSort) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | (fileSortByHits_ ? 0 : MF_CHECKED), CMD_BY_PATH, L"Sort by path");
        AppendMenuW(m, MF_STRING | (fileSortByHits_ ? MF_CHECKED : 0), CMD_BY_HITS,
                    L"Sort by hit count (most first)");
    }
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, screenX,
                                  screenY, 0, container_, nullptr);
    DestroyMenu(m);
    if (cmd == CMD_LINE) CopyList(lb, /*selectedOnly=*/true);
    else if (cmd == CMD_ALL) CopyList(lb, /*selectedOnly=*/false);
    else if (cmd == CMD_BY_PATH || cmd == CMD_BY_HITS) onFileSort(cmd == CMD_BY_HITS);
}

void ResultsView::CopyList(HWND lb, bool selectedOnly) const {
    std::wstring out;
    auto append = [&](int i) {
        int len = (int)SendMessageW(lb, LB_GETTEXTLEN, i, 0);
        if (len <= 0) return;
        std::wstring t(len, L'\0');
        SendMessageW(lb, LB_GETTEXT, i, (LPARAM)t.data());
        if (!out.empty()) out += L"\r\n";
        out += t;
    };
    if (selectedOnly) {
        int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
        if (sel == LB_ERR) return;
        append(sel);
    } else {
        int count = (int)SendMessageW(lb, LB_GETCOUNT, 0, 0);
        for (int i = 0; i < count; ++i) append(i);
    }
    if (out.empty() || !OpenClipboard(container_)) return;
    EmptyClipboard();
    size_t bytes = (out.size() + 1) * sizeof(wchar_t);
    if (HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* p = GlobalLock(hg)) {
            std::memcpy(p, out.c_str(), bytes);
            GlobalUnlock(hg);
            SetClipboardData(CF_UNICODETEXT, hg);
        } else {
            GlobalFree(hg);
        }
    }
    CloseClipboard();
}

int ResultsView::actionStripHeight() const {
    return ((activeTab_ == 2 || activeTab_ == 5) && !collapsed_) ? actionH_ : 0;
}

void ResultsView::Layout() {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;
    int top = bandHeight();
    int lh = (H > top) ? H - top : 0;
    MoveWindow(filesLB_, 0, top, W, lh, TRUE);
    MoveWindow(linesLB_, 0, top, W, lh, TRUE);
    int bmTop = top + actionH_;
    int bmH = (H > bmTop) ? H - bmTop : 0;
    MoveWindow(bmLB_, 0, bmTop, W, bmH, TRUE);
    MoveWindow(extractLB_, 0, bmTop, W, bmH, TRUE);  // extract also sits under its strip
    MoveWindow(notesLB_, 0, top, W, lh, TRUE);
    MoveWindow(detailRE_, 0, top, W, lh, TRUE);
    if (activity_) MoveWindow(activity_->hwnd(), 0, top, W, lh, TRUE);
    if (tagChart_) MoveWindow(tagChart_->hwnd(), 0, top, W, lh, TRUE);
    if (topView_) MoveWindow(topView_->hwnd(), 0, top, W, lh, TRUE);
    if (anomView_) MoveWindow(anomView_->hwnd(), 0, top, W, lh, TRUE);
    if (opsView_) MoveWindow(opsView_->hwnd(), 0, top, W, lh, TRUE);
    bool showFiles = !collapsed_ && activeTab_ == 0;
    bool showLines = !collapsed_ && activeTab_ == 1;
    bool showBm = !collapsed_ && activeTab_ == 2;
    bool showDetail = !collapsed_ && activeTab_ == 3;
    bool showNotes = !collapsed_ && activeTab_ == 4;
    bool showExtract = !collapsed_ && activeTab_ == 5;
    bool showActivity = !collapsed_ && activeTab_ == 6;
    bool showTags = !collapsed_ && activeTab_ == 7;
    bool showTop = !collapsed_ && activeTab_ == 8;
    bool showAnom = !collapsed_ && activeTab_ == 9;
    bool showOps = !collapsed_ && activeTab_ == 10;
    ShowWindow(filesLB_, showFiles ? SW_SHOW : SW_HIDE);
    ShowWindow(linesLB_, showLines ? SW_SHOW : SW_HIDE);
    ShowWindow(bmLB_, showBm ? SW_SHOW : SW_HIDE);
    ShowWindow(detailRE_, showDetail ? SW_SHOW : SW_HIDE);
    ShowWindow(notesLB_, showNotes ? SW_SHOW : SW_HIDE);
    ShowWindow(extractLB_, showExtract ? SW_SHOW : SW_HIDE);
    if (activity_) ShowWindow(activity_->hwnd(), showActivity ? SW_SHOW : SW_HIDE);
    if (tagChart_) ShowWindow(tagChart_->hwnd(), showTags ? SW_SHOW : SW_HIDE);
    if (topView_) ShowWindow(topView_->hwnd(), showTop ? SW_SHOW : SW_HIDE);
    if (anomView_) ShowWindow(anomView_->hwnd(), showAnom ? SW_SHOW : SW_HIDE);
    if (opsView_) ShowWindow(opsView_->hwnd(), showOps ? SW_SHOW : SW_HIDE);
}

void ResultsView::TabLabels(std::wstring labels[kTabs]) const {
    int fcount = (int)SendMessageW(filesLB_, LB_GETCOUNT, 0, 0);
    int lcount = (int)SendMessageW(linesLB_, LB_GETCOUNT, 0, 0);
    int bcount = (int)SendMessageW(bmLB_, LB_GETCOUNT, 0, 0);
    int ncount = (int)SendMessageW(notesLB_, LB_GETCOUNT, 0, 0);
    int xcount = (int)SendMessageW(extractLB_, LB_GETCOUNT, 0, 0);
    labels[0] = L"Files  " + std::to_wstring(fcount);
    labels[1] = L"Line matches  " + std::to_wstring(lcount);
    labels[2] = L"Bookmarks  " + std::to_wstring(bcount);
    labels[3] = L"Detail";
    labels[4] = L"Notes  " + std::to_wstring(ncount);
    labels[5] = L"Extract  " + std::to_wstring(xcount);
    labels[6] = L"Log Activity";
    labels[7] = L"Tags";
    labels[8] = L"Top messages";
    labels[9] = L"Anomalies";
    labels[10] = L"Operations";
}

// Whether the tab row would overflow the panel width (only possible in the
// right dock, whose width the user can drag quite narrow). The tabs then stack
// vertically so every tab stays reachable instead of being clipped.
bool ResultsView::tabsVertical() const {
    if (!dockRight_ || collapsed_) return false;
    RECT rc;
    GetClientRect(container_, &rc);
    std::wstring labels[kTabs];
    TabLabels(labels);
    HDC dc = GetDC(container_);
    HGDIOBJ of = SelectObject(dc, tabFont_);
    int pad = S(12), gap = S(6), x = S(4);
    for (int i = 0; i < kTabs; ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, labels[i].c_str(), (int)labels[i].size(), &sz);
        x += pad + sz.cx + pad + gap;
    }
    SelectObject(dc, of);
    ReleaseDC(container_, dc);
    return x + 2 * S(28) + S(8) > rc.right;  // + the dock/collapse buttons
}

int ResultsView::bandHeight() const {
    return headerH_ + (tabsVertical() ? kTabs * S(26) : 0);
}

void ResultsView::HeaderRects(HDC hdc, RECT tabs[kTabs], RECT& dock, RECT& collapse) const {
    std::wstring labels[kTabs];
    TabLabels(labels);
    RECT rc;
    GetClientRect(container_, &rc);
    int cb = S(28);
    collapse = RECT{rc.right - cb - S(4), 0, rc.right - S(4), headerH_};
    dock = RECT{collapse.left - cb, 0, collapse.left, headerH_};  // sits just left of the chevron
    if (tabsVertical()) {
        // Stacked rows under the (buttons-only) header line.
        int rh = S(26);
        for (int i = 0; i < kTabs; ++i)
            tabs[i] = RECT{0, headerH_ + i * rh, rc.right, headerH_ + (i + 1) * rh};
        return;
    }
    HGDIOBJ of = SelectObject(hdc, tabFont_);
    int pad = S(12), gap = S(6);
    int x = S(4);
    for (int i = 0; i < kTabs; ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, labels[i].c_str(), (int)labels[i].size(), &sz);
        tabs[i] = RECT{x, 0, x + pad + sz.cx + pad, headerH_};
        x = tabs[i].right + gap;
    }
    SelectObject(hdc, of);
}

int ResultsView::ActionRects(HDC hdc, RECT out[BA_COUNT]) const {
    // Which strip is active: bookmark actions (tab 2) or extract actions (tab 5).
    const wchar_t* const* labels = (activeTab_ == 5) ? kExtractLabels : kActionLabels;
    int count = (activeTab_ == 5) ? (int)EA_COUNT : (int)BA_COUNT;
    HGDIOBJ of = SelectObject(hdc, tabFont_);
    int pad = S(9), gap = S(4);
    int x = S(8);
    int band = bandHeight();
    int y0 = band + S(3), y1 = band + actionH_ - S(3);
    for (int i = 0; i < count; ++i) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, labels[i], lstrlenW(labels[i]), &sz);
        out[i] = RECT{x, y0, x + pad + sz.cx + pad, y1};
        x = out[i].right + gap;
    }
    SelectObject(hdc, of);
    return count;
}

void ResultsView::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right;
    bool vert = tabsVertical();
    int bandH = bandHeight();
    RECT hb{0, 0, W, bandH};
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeSoft));
    FillRect(hdc, &hb, bg);
    DeleteObject(bg);

    HPEN border = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ op = SelectObject(hdc, border);
    MoveToEx(hdc, 0, 0, nullptr);
    LineTo(hdc, W, 0);
    MoveToEx(hdc, 0, bandH - 1, nullptr);
    LineTo(hdc, W, bandH - 1);
    SelectObject(hdc, op);
    DeleteObject(border);

    SetBkMode(hdc, TRANSPARENT);
    RECT tabs[kTabs], db, cb;
    HeaderRects(hdc, tabs, db, cb);

    std::wstring labels[kTabs];
    TabLabels(labels);
    for (int i = 0; i < kTabs; ++i) {
        bool active = (activeTab_ == i) && !collapsed_;
        bool hov = (hoverTab_ == i);
        SelectObject(hdc, tabFont_);
        if (vert) {
            // Stacked row: hover fill, an accent bar at the left edge when
            // active, label left-aligned.
            if (hov && !active) {
                HBRUSH hb2 = CreateSolidBrush(CR(theme_.hover));
                RECT hr = tabs[i];
                FillRect(hdc, &hr, hb2);
                DeleteObject(hb2);
            }
            if (active) {
                RECT bar{tabs[i].left, tabs[i].top + S(3), tabs[i].left + S(3),
                         tabs[i].bottom - S(3)};
                HBRUSH ab = CreateSolidBrush(CR(theme_.accent));
                FillRect(hdc, &bar, ab);
                DeleteObject(ab);
            }
            SetTextColor(hdc, active ? CR(theme_.chromeText) : CR(theme_.muted));
            RECT rr = tabs[i];
            rr.left += S(12);
            DrawTextW(hdc, labels[i].c_str(), -1, &rr,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            continue;
        }
        SetTextColor(hdc, active ? CR(theme_.chromeText) : CR(theme_.muted));
        RECT rr = tabs[i];
        DrawTextW(hdc, labels[i].c_str(), -1, &rr,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (active || hov) {
            RECT u{tabs[i].left + S(8), headerH_ - S(2), tabs[i].right - S(8), headerH_};
            HBRUSH ab = CreateSolidBrush(CR(active ? theme_.accent : theme_.border));
            FillRect(hdc, &u, ab);
            DeleteObject(ab);
        }
    }

    // Header icon buttons (dock toggle + collapse chevron), Segoe MDL2 glyphs.
    HFONT icon = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");
    HGDIOBJ oi = SelectObject(hdc, icon);
    // Dock toggle (bottom <-> right): show the glyph for where it would move to.
    SetTextColor(hdc, CR(hoverDock_ ? theme_.chromeText : theme_.muted));
    wchar_t dg = dockRight_ ? GL_DOCK_BOTTOM : GL_DOCK_RIGHT;
    RECT dr = db;
    DrawTextW(hdc, &dg, 1, &dr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    // Collapse chevron.
    SetTextColor(hdc, CR(hoverCollapse_ ? theme_.chromeText : theme_.muted));
    wchar_t g = collapsed_ ? GL_CHEV_DOWN : GL_CHEV_UP;
    RECT cr = cb;
    DrawTextW(hdc, &g, 1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oi);
    DeleteObject(icon);

    // Bookmarks action strip.
    if (actionStripHeight() > 0) {
        RECT ab{0, bandH, W, bandH + actionH_};
        HBRUSH abg = CreateSolidBrush(CR(theme_.chromeBg));
        FillRect(hdc, &ab, abg);
        DeleteObject(abg);
        RECT acts[BA_COUNT];
        int n = ActionRects(hdc, acts);
        const wchar_t* const* labels = (activeTab_ == 5) ? kExtractLabels : kActionLabels;
        SelectObject(hdc, tabFont_);
        for (int i = 0; i < n; ++i) {
            bool hov = (hoverAction_ == i);
            if (hov) draw::FillRound(hdc, acts[i], S(6), CR(theme_.hover));
            else draw::FrameRound(hdc, acts[i], S(6), CR(theme_.borderStrong), 1);
            SetTextColor(hdc, CR(theme_.chromeText));
            RECT tr = acts[i];
            DrawTextW(hdc, labels[i], -1, &tr,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    }
}

void ResultsView::DrawItem(const DRAWITEMSTRUCT* di) {
    if (di->itemID == (UINT)-1) return;
    HDC hdc = di->hDC;
    RECT rc = di->rcItem;
    bool sel = (di->itemState & ODS_SELECTED) != 0;
    bool isBm = (di->hwndItem == bmLB_);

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

    if (!isBm) {
        // Line-match rows render their original markup with colors/styles, like the
        // canvas. Files/notes rows (and any line row before styles are wired) keep
        // the plain single-color draw.
        if (di->hwndItem == linesLB_ && lineStyles_ &&
            (size_t)di->itemID < lineMsgs_.size()) {
            DrawLineMatch(hdc, rc, (int)di->itemID);
            return;
        }
        SetTextColor(hdc, CR(theme_.chromeText));
        HGDIOBJ of = SelectObject(hdc, monoFont_);
        RECT tr{rc.left + S(8), rc.top, rc.right - S(6), rc.bottom};
        DrawTextW(hdc, text.c_str(), -1, &tr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, of);
        return;
    }

    // Bookmark row: availability dot + "name\tdescription\tmeta" on two lines.
    std::wstring name, desc, metaTxt;
    {
        size_t p1 = text.find(L'\t');
        size_t p2 = (p1 == std::wstring::npos) ? std::wstring::npos : text.find(L'\t', p1 + 1);
        name = (p1 == std::wstring::npos) ? text : text.substr(0, p1);
        if (p1 != std::wstring::npos)
            desc = text.substr(p1 + 1, (p2 == std::wstring::npos ? text.size() : p2) - (p1 + 1));
        if (p2 != std::wstring::npos) metaTxt = text.substr(p2 + 1);
    }

    BmAvail av = ((size_t)di->itemID < bmAvail_.size()) ? bmAvail_[di->itemID] : BmAvail::Unknown;
    int dotR = S(5);
    int dotCx = rc.left + S(12), dotCy = (rc.top + rc.bottom) / 2;
    HBRUSH dotBr = CreateSolidBrush(AvailColor(av, theme_));
    HGDIOBJ odb = SelectObject(hdc, dotBr);
    HPEN np = (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ op = SelectObject(hdc, np);
    Ellipse(hdc, dotCx - dotR, dotCy - dotR, dotCx + dotR, dotCy + dotR);
    SelectObject(hdc, op);
    SelectObject(hdc, odb);
    DeleteObject(dotBr);

    int textLeft = rc.left + S(26);
    HGDIOBJ of = SelectObject(hdc, tabFont_);
    // First line: name (left) + meta (right, dim).
    RECT nameR{textLeft, rc.top + S(5), rc.right - S(10), rc.top + S(5) + S(17)};
    if (!metaTxt.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT mr = nameR;
        DrawTextW(hdc, metaTxt.c_str(), -1, &mr,
                  DT_RIGHT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        SIZE ms{};
        GetTextExtentPoint32W(hdc, metaTxt.c_str(), (int)metaTxt.size(), &ms);
        nameR.right -= ms.cx + S(10);
    }
    SetTextColor(hdc, CR(theme_.chromeText));
    DrawTextW(hdc, name.c_str(), -1, &nameR,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    // Second line: description (dim).
    if (!desc.empty()) {
        SetTextColor(hdc, CR(theme_.muted));
        RECT dr{textLeft, rc.top + S(21), rc.right - S(10), rc.bottom - S(2)};
        DrawTextW(hdc, desc.c_str(), -1, &dr,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(hdc, of);
}

// Draw a line-match row: the dim line# prefix, then the original message
// tokenized into colored/styled runs (clipped to the row, no horizontal scroll).
void ResultsView::DrawLineMatch(HDC hdc, const RECT& rc, int idx) {
    int tl = (int)SendMessageW(linesLB_, LB_GETTEXTLEN, idx, 0);
    std::wstring disp(tl, L'\0');
    SendMessageW(linesLB_, LB_GETTEXT, idx, (LPARAM)disp.data());
    int plen = std::min<int>(linePrefixLen_[idx], tl);

    int x = rc.left + S(8);
    int right = rc.right - S(6);
    SetBkMode(hdc, TRANSPARENT);

    HGDIOBJ of = SelectObject(hdc, monoFont_);
    SetTextColor(hdc, CR(theme_.muted));  // line# prefix, dim
    SIZE ps{};
    GetTextExtentPoint32W(hdc, disp.c_str(), plen, &ps);
    RECT pr{x, rc.top, x + ps.cx, rc.bottom};
    DrawTextW(hdc, disp.c_str(), plen, &pr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    x += ps.cx;

    std::vector<Run> runs;
    Tokenizer(*lineStyles_).tokenize(CapUtf8(lineMsgs_[idx], 600), runs);

    HFONT fonts[4] = {monoFont_, monoBold_, monoItalic_, monoBoldItalic_};
    int saved = SaveDC(hdc);
    IntersectClipRect(hdc, x, rc.top, right, rc.bottom);
    for (const Run& r : runs) {
        if (x >= right) break;
        std::wstring w = Widen(r.text);
        for (wchar_t& c : w)
            if (c < 0x20) c = L' ';  // keep the row on one line
        if (w.empty()) continue;
        Color fg, bg;
        ResolveRun(r, theme_, fg, bg);
        int fi = ((r.flags & FF_Bold) ? 1 : 0) | ((r.flags & FF_Italic) ? 2 : 0);
        SelectObject(hdc, fonts[fi]);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, w.c_str(), (int)w.size(), &sz);
        RECT trr{x, rc.top, x + sz.cx, rc.bottom};
        if (bg.set) {
            HBRUSH b = CreateSolidBrush(CR(bg));
            FillRect(hdc, &trr, b);
            DeleteObject(b);
        }
        SetTextColor(hdc, CR(fg));
        DrawTextW(hdc, w.c_str(), (int)w.size(), &trr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        x += sz.cx;
    }
    RestoreDC(hdc, saved);
    SelectObject(hdc, of);
}

void ResultsView::OnHeaderClick(int x, int y) {
    if (y >= bandHeight()) return;
    HDC dc = GetDC(container_);
    RECT tabs[kTabs], db, cb;
    HeaderRects(dc, tabs, db, cb);
    ReleaseDC(container_, dc);
    if (PtInRect(&db, POINT{x, y})) {
        if (onToggleDock) onToggleDock();  // host flips dock mode + calls setDockRight
        return;
    }
    if (PtInRect(&cb, POINT{x, y})) {
        collapsed_ = !collapsed_;     // own the state so collapsed() is authoritative
        Layout();                     // hide the lists / flip the chevron
        InvalidateRect(container_, nullptr, FALSE);
        if (onToggleCollapse) onToggleCollapse();  // host re-lays out (shrinks our band)
        return;
    }
    for (int i = 0; i < kTabs; ++i)
        if (PtInRect(&tabs[i], POINT{x, y})) {
            setActiveTab(i);
            return;
        }
}

void ResultsView::OnActionClick(int x, int y) {
    HDC dc = GetDC(container_);
    RECT acts[BA_COUNT];
    int n = ActionRects(dc, acts);
    ReleaseDC(container_, dc);
    for (int i = 0; i < n; ++i)
        if (PtInRect(&acts[i], POINT{x, y})) {
            if (activeTab_ == 5) {
                // Preset menu wants a screen anchor under its button.
                if (i == EA_PRESETS && onExtractPresetMenu) {
                    POINT p{acts[i].left, acts[i].bottom + S(2)};
                    ClientToScreen(container_, &p);
                    onExtractPresetMenu(p.x, p.y);
                } else {
                    FireExtractAction(i);
                }
            } else {
                FireAction(i);
            }
            return;
        }
}

void ResultsView::FireAction(int action) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    switch (action) {
        case BA_ADD:     if (onAddBookmark) onAddBookmark(); break;
        case BA_RESTORE: {
            int d = selectedBookmarkData();
            if (d >= 0 && onRestoreBookmark) onRestoreBookmark(d, ctrl);
            break;
        }
        case BA_EDIT: {
            int d = selectedBookmarkData();
            if (d >= 0 && onEditBookmark) onEditBookmark(d);
            break;
        }
        case BA_REMOVE: {
            int d = selectedBookmarkData();
            if (d >= 0 && onRemoveBookmark) onRemoveBookmark(d);
            break;
        }
        case BA_REFRESH: if (onRefreshBookmarks) onRefreshBookmarks(); break;
        case BA_PRUNE:   if (onPruneBookmarks) onPruneBookmarks(); break;
        case BA_CLEAR:   if (onClearBookmarks) onClearBookmarks(); break;
    }
}

int ResultsView::selectedExtractData() const {
    int sel = (int)SendMessageW(extractLB_, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return -1;
    return itemData(extractLB_, sel);
}

void ResultsView::FireExtractAction(int action) {
    switch (action) {
        case EA_ADD:    if (onAddExtract) onAddExtract(); break;
        case EA_EDIT: {
            int d = selectedExtractData();
            if (d >= 0 && onEditExtract) onEditExtract(d);
            break;
        }
        case EA_REMOVE: {
            int d = selectedExtractData();
            if (d >= 0 && onRemoveExtract) onRemoveExtract(d);
            break;
        }
        case EA_SAVE:   if (onSaveExtractPreset) onSaveExtractPreset(); break;
        case EA_CLEAR:  if (onClearExtract) onClearExtract(); break;
    }
}

void ResultsView::SetBounds(int x, int y, int w, int h) { MoveWindow(container_, x, y, w, h, TRUE); }

void ResultsView::ApplyTheme(bool dark) {
    if (listBg_) DeleteObject(listBg_);
    listBg_ = CreateSolidBrush(CR(theme_.chromeBg));
    SetWindowTheme(filesLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(linesLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(bmLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(notesLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SetWindowTheme(extractLB_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SendMessageW(detailRE_, EM_SETBKGNDCOLOR, 0, (LPARAM)CR(theme_.chromeBg));
    if (activity_) activity_->ApplyTheme();
    if (tagChart_) tagChart_->ApplyTheme();
    if (topView_) topView_->ApplyTheme();
    if (anomView_) anomView_->ApplyTheme();
    if (opsView_) opsView_->ApplyTheme();
    InvalidateRect(detailRE_, nullptr, TRUE);
    InvalidateRect(container_, nullptr, TRUE);
    InvalidateRect(filesLB_, nullptr, TRUE);
    InvalidateRect(linesLB_, nullptr, TRUE);
    InvalidateRect(bmLB_, nullptr, TRUE);
    InvalidateRect(notesLB_, nullptr, TRUE);
    InvalidateRect(extractLB_, nullptr, TRUE);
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
    lineMsgs_.clear();
    linePrefixLen_.clear();
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addLine(const std::wstring& text, std::string_view rawMsg, int prefixChars,
                          int data) {
    int idx = (int)SendMessageW(linesLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(linesLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    if ((int)lineMsgs_.size() <= idx) {
        lineMsgs_.resize(idx + 1);
        linePrefixLen_.resize(idx + 1, 0);
    }
    lineMsgs_[idx].assign(rawMsg);
    linePrefixLen_[idx] = prefixChars;
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::clearNotes() {
    SendMessageW(notesLB_, LB_RESETCONTENT, 0, 0);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addNote(const std::wstring& text, int data) {
    int idx = (int)SendMessageW(notesLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(notesLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::clearExtract() {
    SendMessageW(extractLB_, LB_RESETCONTENT, 0, 0);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addExtract(const std::wstring& text, int data) {
    int idx = (int)SendMessageW(extractLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(extractLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::clearBookmarks() {
    SendMessageW(bmLB_, LB_RESETCONTENT, 0, 0);
    bmAvail_.clear();
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::addBookmark(const std::wstring& text, int data, BmAvail avail) {
    int idx = (int)SendMessageW(bmLB_, LB_ADDSTRING, 0, (LPARAM)text.c_str());
    SendMessageW(bmLB_, LB_SETITEMDATA, idx, (LPARAM)data);
    if ((int)bmAvail_.size() <= idx) bmAvail_.resize(idx + 1, BmAvail::Unknown);
    bmAvail_[idx] = avail;
    InvalidateRect(container_, nullptr, FALSE);
}

int ResultsView::selectedBookmarkData() const {
    int sel = (int)SendMessageW(bmLB_, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return -1;
    return itemData(bmLB_, sel);
}

void ResultsView::setActiveTab(int tab) {
    activeTab_ = tab;
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
    if (onTabChanged) onTabChanged(tab);
}

void ResultsView::setDetail(const std::string& rtf) {
    RtfReader rd{rtf.data(), (LONG)rtf.size(), 0};
    EDITSTREAM es{(DWORD_PTR)&rd, 0, &RtfStreamIn};
    SendMessageW(detailRE_, EM_STREAMIN, SF_RTF, (LPARAM)&es);
    SendMessageW(detailRE_, WM_VSCROLL, SB_TOP, 0);  // show the top of the record
}

void ResultsView::expand() {
    if (!collapsed_) return;
    collapsed_ = false;
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::setCollapsed(bool c) {
    if (collapsed_ == c) return;
    collapsed_ = c;
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
}

void ResultsView::setDockRight(bool r) {
    if (dockRight_ == r) return;
    dockRight_ = r;  // only affects which glyph the dock button shows
    InvalidateRect(container_, nullptr, FALSE);
}

}  // namespace lv
