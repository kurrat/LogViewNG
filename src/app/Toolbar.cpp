#include "app/Toolbar.h"

#include <commctrl.h>
#include <windowsx.h>

#include <string>

#include "view/DarkMode.h"

namespace lv {

namespace {
constexpr wchar_t kClass[] = L"LogViewNGToolbar";
constexpr int IDC_EDIT = 2301;

// Segoe MDL2 Assets glyphs (present on Win10+; Segoe Fluent Icons on Win11
// shares these codepoints).
constexpr wchar_t GL_SEARCH = L'';
constexpr wchar_t GL_LIST = L'';    // find all (list matches)
constexpr wchar_t GL_FOLDER = L'';  // find in files
constexpr wchar_t GL_PLAY = L'';    // follow tail
constexpr wchar_t GL_MOON = L'';    // -> switch to dark
constexpr wchar_t GL_SUN = L'';     // -> switch to light
constexpr wchar_t GL_MORE = L'';    // overflow

constexpr wchar_t GL_CLOCK = L'';  // go to time (Clock)
constexpr wchar_t GL_CONDENSE = L'';  // condense repeated (CollapseContent)
constexpr wchar_t GL_FILTER = L'';   // filter view by the search term (Filter)
constexpr wchar_t GL_BUILDER = L'';  // advanced query builder (MultiSelect)

COLORREF CR(const Color& c) { return RGB(c.r, c.g, c.b); }

void FillRound(HDC hdc, const RECT& rc, int d, COLORREF color) {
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

void FrameRound(HDC hdc, const RECT& rc, int d, COLORREF color, int penW) {
    HPEN pen = CreatePen(PS_SOLID, penW, color);
    HGDIOBJ op = SelectObject(hdc, pen);
    HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, d, d);
    SelectObject(hdc, op);
    SelectObject(hdc, ob);
    DeleteObject(pen);
}

void DrawGlyph(HDC hdc, HFONT f, const RECT& rc, wchar_t g, COLORREF color) {
    HGDIOBJ of = SelectObject(hdc, f);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    RECT r = rc;
    DrawTextW(hdc, &g, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

std::wstring Grouped(size_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L",");
    return s;
}
}  // namespace

void Toolbar::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &Toolbar::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;  // we paint everything
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND Toolbar::Create(HINSTANCE hinst, HWND parent) {
    container_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                 0, 0, 100, 44, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();

    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                            0, 0, 10, 10, container_, (HMENU)(INT_PTR)IDC_EDIT, hinst, nullptr);
    SendMessageW(edit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE,
                 (LPARAM)L"Search  (Enter, F3 for next)");
    SetWindowSubclass(edit_, &Toolbar::EditSubclass, 1, (DWORD_PTR)this);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    Layout();
    CreateTips();
    return container_;
}

void Toolbar::CreateTips() {
    HINSTANCE hinst = (HINSTANCE)GetWindowLongPtrW(container_, GWLP_HINSTANCE);
    tip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                           CW_USEDEFAULT, CW_USEDEFAULT, container_, nullptr, hinst, nullptr);
    if (!tip_) return;
    SendMessageW(tip_, TTM_SETMAXTIPWIDTH, 0, 320);
    auto add = [&](UINT id, const wchar_t* text) {
        TTTOOLINFOW ti = {};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS;  // tooltip relays the container's mouse events itself
        ti.hwnd = container_;
        ti.uId = id;
        ti.lpszText = const_cast<LPWSTR>(text);
        SendMessageW(tip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    };
    add(1, L"Regular expression  (.*)");
    add(2, L"Match case  (Aa)");
    add(3, L"List all matches in this file  (Ctrl+Enter)");
    add(4, L"Find in files (this log's folder) — click while searching to stop");
    add(5, L"Follow tail — live updates  (Ctrl+T)");
    add(6, L"Toggle light / dark theme");
    add(7, L"More — open, save as…, settings");
    add(8, L"Go to time  (Ctrl+G)");
    add(9, L"Search favourites — pick a saved term, or add/remove the current one");
    add(10, L"Condense repeated lines — fold runs of similar messages");
    add(11, L"Zoom the log text  (Ctrl+mouse wheel)");
    add(12, L"Filter — show only lines matching the search (click again to show all)");
    add(13, L"Advanced search — build a query with several conditions");
    UpdateTipRects();
}

void Toolbar::UpdateTipRects() {
    if (!tip_) return;
    auto setr = [&](UINT id, const RECT& r) {
        TTTOOLINFOW ti = {};
        ti.cbSize = sizeof(ti);
        ti.hwnd = container_;
        ti.uId = id;
        ti.rect = r;
        SendMessageW(tip_, TTM_NEWTOOLRECTW, 0, (LPARAM)&ti);
    };
    setr(1, rcRegex_);
    setr(2, rcCase_);
    setr(3, rcFindAll_);
    setr(4, rcFindFiles_);
    setr(5, rcFollow_);
    setr(6, rcTheme_);
    setr(7, rcOverflow_);
    setr(8, rcGoTime_);
    setr(9, rcFav_);
    setr(10, rcCondense_);
    setr(11, rcZoom_);
    setr(12, rcFilter_);
    setr(13, rcBuilder_);
}

void Toolbar::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();  // recreates the scaled fonts (deletes the old ones)
    if (edit_) SendMessageW(edit_, WM_SETFONT, (WPARAM)uiFont_, TRUE);
    Layout();        // re-place chips/buttons + sync the tooltip hit-rects
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::BuildFonts() {
    auto S = [&](int v) { return MulDiv(v, dpi_, 96); };
    auto mk = [&](int px, int weight, const wchar_t* face) {
        return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    if (uiFont_) DeleteObject(uiFont_);
    if (uiBold_) DeleteObject(uiBold_);
    if (iconFont_) DeleteObject(iconFont_);
    if (chipFont_) DeleteObject(chipFont_);
    uiFont_ = mk(14, FW_NORMAL, L"Segoe UI");
    uiBold_ = mk(14, FW_SEMIBOLD, L"Segoe UI");
    iconFont_ = mk(16, FW_NORMAL, L"Segoe MDL2 Assets");
    chipFont_ = mk(11, FW_BOLD, L"Consolas");
}

LRESULT CALLBACK Toolbar::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    Toolbar* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<Toolbar*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<Toolbar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT Toolbar::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            Hit h = HitTest(x, y);
            if (h != H_NONE) {
                OnClick(h, x, y);
            } else if (searchEnabled_ && PtInRect(&rcSearch_, POINT{x, y})) {
                SetFocus(edit_);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            Hit h = HitTest(x, y);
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
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC: {  // a read-only EDIT reports via WM_CTLCOLORSTATIC
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(searchEnabled_ ? theme_.chromeSoft : theme_.chromeBg));
            SetTextColor(dc, CR(searchEnabled_ ? theme_.chromeText : theme_.faint));
            return (LRESULT)editBg_;
        }
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

LRESULT CALLBACK Toolbar::EditSubclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l,
                                       UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<Toolbar*>(ref);
    switch (msg) {
        case WM_CHAR:
            if (!self->searchEnabled_) return 0;  // advanced search owns it; box is inert
            if (w == VK_RETURN) {  // Enter -> find next
                if (self->onFind) self->onFind(true);
                return 0;
            }
            if (w == 0x0A) {  // Ctrl+Enter -> find all
                if (self->onFindAll) self->onFindAll();
                return 0;
            }
            break;
        case WM_GETDLGCODE:
            return DefSubclassProc(hwnd, msg, w, l) | DLGC_WANTALLKEYS;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(GetParent(hwnd), nullptr, FALSE);  // redraw focus ring
            break;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

RECT Toolbar::btnRect(int slot) const {
    RECT rc;
    GetClientRect(container_, &rc);
    int H = rc.bottom, W = rc.right;
    int btn = MulDiv(30, dpi_, 96);
    int gap = MulDiv(2, dpi_, 96);
    int top = (H - btn) / 2;
    int right = W - MulDiv(10, dpi_, 96) - slot * (btn + gap);
    return RECT{right - btn, top, right, top + btn};
}

void Toolbar::Layout() {
    auto S = [&](int v) { return MulDiv(v, dpi_, 96); };
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;

    rcOverflow_ = btnRect(0);
    rcTheme_ = btnRect(1);
    rcCondense_ = btnRect(2);
    rcFollow_ = btnRect(3);
    rcGoTime_ = btnRect(4);
    rcFindFiles_ = btnRect(5);
    rcFilter_ = btnRect(6);
    rcFindAll_ = btnRect(7);
    rcBuilder_ = btnRect(8);

    int searchW = S(440);
    if (searchW > W * 42 / 100) searchW = W * 42 / 100;
    int searchH = S(28);
    int searchRight = rcBuilder_.left - S(8);
    int searchLeft = searchRight - searchW;
    int minLeft = S(220);  // keep room for logo + file name
    if (searchLeft < minLeft) searchLeft = minLeft;
    int top = (H - searchH) / 2;
    rcSearch_ = RECT{searchLeft, top, searchRight, top + searchH};

    // Zoom pill sits just left of the search field (a distinct rounded pill).
    int zoomW = S(58);
    int zoomRight = rcSearch_.left - S(8);
    rcZoom_ = RECT{zoomRight - zoomW, top, zoomRight, top + searchH};

    // Chips inside the field, right-aligned.
    int chipH = searchH - S(8);
    int chipTop = top + S(4);
    int chipW = S(26);
    rcCase_ = RECT{searchRight - S(6) - chipW, chipTop, searchRight - S(6), chipTop + chipH};
    rcRegex_ = RECT{rcCase_.left - S(5) - chipW, chipTop, rcCase_.left - S(5), chipTop + chipH};

    // Magnifier + a small dropdown chevron on the left form the "search
    // favourites" trigger; the edit starts to their right.
    int magRight = searchLeft + S(8) + S(16);
    rcFav_ = RECT{searchLeft, top, magRight + S(12), top + searchH};
    int editLeft = rcFav_.right + S(6);
    int editRight = rcRegex_.left - S(6);
    if (editRight < editLeft + S(20)) editRight = editLeft + S(20);
    MoveWindow(edit_, editLeft, top + S(5), editRight - editLeft, searchH - S(10), TRUE);
    UpdateTipRects();
}

void Toolbar::Paint(HDC hdc) {
    auto S = [&](int v) { return MulDiv(v, dpi_, 96); };
    RECT rc;
    GetClientRect(container_, &rc);

    // Background + bottom hairline.
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    HPEN border = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ op = SelectObject(hdc, border);
    MoveToEx(hdc, 0, rc.bottom - 1, nullptr);
    LineTo(hdc, rc.right, rc.bottom - 1);
    SelectObject(hdc, op);
    DeleteObject(border);

    SetBkMode(hdc, TRANSPARENT);

    // ---- Logo: accent rounded square with three light bars ----
    int logo = S(20);
    int ly = (rc.bottom - logo) / 2;
    RECT rl{S(10), ly, S(10) + logo, ly + logo};
    FillRound(hdc, rl, S(6), CR(theme_.accent));
    {
        HPEN bars = CreatePen(PS_SOLID, S(2), CR(theme_.onAccent));
        HGDIOBJ ob = SelectObject(hdc, bars);
        int bx = rl.left + S(5), bw = logo - S(10);
        for (int i = 0; i < 3; ++i) {
            int by = rl.top + S(6) + i * S(4);
            MoveToEx(hdc, bx, by, nullptr);
            LineTo(hdc, bx + bw - (i == 2 ? S(3) : 0), by);
        }
        SelectObject(hdc, ob);
        DeleteObject(bars);
    }

    // ---- File name + line count ----
    int fx = rl.right + S(8);
    int favail = rcZoom_.left - S(10) - fx;
    if (favail > S(40)) {
        std::wstring name = file_.empty() ? L"LogViewNG" : file_;
        RECT ft{fx, 0, fx + favail, rc.bottom};
        HGDIOBJ of = SelectObject(hdc, uiBold_);
        SetTextColor(hdc, CR(theme_.chromeText));
        SIZE sz{};
        GetTextExtentPoint32W(hdc, name.c_str(), (int)name.size(), &sz);
        if (sz.cx <= favail) {
            DrawTextW(hdc, name.c_str(), -1, &ft,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            if (!file_.empty() && lineCount_) {
                std::wstring suf = L"  —  " + Grouped(lineCount_) + L" lines";
                RECT st{fx + sz.cx, 0, fx + favail, rc.bottom};
                SelectObject(hdc, uiFont_);
                SetTextColor(hdc, CR(theme_.faint));
                DrawTextW(hdc, suf.c_str(), -1, &st,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            }
        } else {
            DrawTextW(hdc, name.c_str(), -1, &ft,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_PATH_ELLIPSIS);
        }
        SelectObject(hdc, of);
    }

    // ---- Search field ----
    // While advanced search is active the simple box is inert: greyed fill, no
    // focus ring, faint glyphs, and the favourites dropdown does not respond.
    bool searchEn = searchEnabled_;
    FillRound(hdc, rcSearch_, S(8), CR(searchEn ? theme_.chromeSoft : theme_.chromeBg));
    bool focused = searchEn && (GetFocus() == edit_);
    FrameRound(hdc, rcSearch_, S(8),
               focused ? CR(theme_.accent) : CR(searchEn ? theme_.borderStrong : theme_.border),
               focused ? S(2) : 1);
    bool favHot = searchEn && (hover_ == H_FAV);
    COLORREF favFg = CR(searchEn ? (favHot ? theme_.chromeText : theme_.muted) : theme_.faint);
    if (favHot) FillRound(hdc, RECT{rcFav_.left + S(2), rcFav_.top + S(3), rcFav_.right,
                                    rcFav_.bottom - S(3)}, S(5), CR(theme_.hover));
    RECT mg{rcSearch_.left + S(8), rcSearch_.top, rcSearch_.left + S(8) + S(16), rcSearch_.bottom};
    DrawGlyph(hdc, iconFont_, mg, GL_SEARCH, favFg);
    // Small downward triangle = the favourites dropdown indicator.
    {
        int cx = mg.right + S(4), cy = (rcSearch_.top + rcSearch_.bottom) / 2;
        POINT tri[3] = {{cx, cy - S(1)}, {cx + S(7), cy - S(1)}, {cx + S(3), cy + S(3)}};
        HBRUSH br = CreateSolidBrush(favFg);
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op = SelectObject(hdc, GetStockObject(NULL_PEN));
        Polygon(hdc, tri, 3);
        SelectObject(hdc, ob);
        SelectObject(hdc, op);
        DeleteObject(br);
    }

    // ---- Zoom pill ("100% ▾") ----
    {
        bool hot = (hover_ == H_ZOOM);
        FillRound(hdc, rcZoom_, S(8), CR(hot ? theme_.hover : theme_.chromeSoft));
        FrameRound(hdc, rcZoom_, S(8), CR(theme_.borderStrong), 1);
        std::wstring zt = std::to_wstring(zoomPct_) + L"%";
        RECT t = rcZoom_;
        t.right -= S(12);  // leave room for the chevron
        HGDIOBJ of = SelectObject(hdc, uiFont_);
        SetTextColor(hdc, CR(theme_.chromeText));
        DrawTextW(hdc, zt.c_str(), -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        int cx = rcZoom_.right - S(13), cy = (rcZoom_.top + rcZoom_.bottom) / 2;
        POINT tri[3] = {{cx, cy - S(1)}, {cx + S(7), cy - S(1)}, {cx + S(3), cy + S(3)}};
        HBRUSH br = CreateSolidBrush(CR(theme_.muted));
        HGDIOBJ ob = SelectObject(hdc, br);
        HGDIOBJ op2 = SelectObject(hdc, GetStockObject(NULL_PEN));
        Polygon(hdc, tri, 3);
        SelectObject(hdc, ob);
        SelectObject(hdc, op2);
        DeleteObject(br);
    }

    // ---- Chips ----
    auto chip = [&](const RECT& r, const wchar_t* txt, bool on, bool hov) {
        if (!searchEn) {  // inert while advanced search owns the field
            FrameRound(hdc, r, S(5), CR(theme_.border), 1);
            HGDIOBJ of = SelectObject(hdc, chipFont_);
            SetTextColor(hdc, CR(theme_.faint));
            RECT t = r;
            DrawTextW(hdc, txt, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(hdc, of);
            return;
        }
        if (on) {
            FillRound(hdc, r, S(5), CR(theme_.accent));
        } else if (hov) {
            FillRound(hdc, r, S(5), CR(theme_.hover));
            FrameRound(hdc, r, S(5), CR(theme_.borderStrong), 1);
        } else {
            FrameRound(hdc, r, S(5), CR(theme_.borderStrong), 1);
        }
        HGDIOBJ of = SelectObject(hdc, chipFont_);
        SetTextColor(hdc, on ? CR(theme_.onAccent) : CR(theme_.muted));
        RECT t = r;
        DrawTextW(hdc, txt, -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
    };
    chip(rcRegex_, L".*", regexOn_, hover_ == H_REGEX);
    chip(rcCase_, L"Aa", caseOn_, hover_ == H_CASE);

    // ---- Icon buttons ----
    auto icon = [&](const RECT& r, wchar_t g, bool hov, bool active) {
        COLORREF fg = CR(theme_.muted);
        if (active) {
            FillRound(hdc, r, S(7), CR(theme_.accentWeak));
            fg = CR(theme_.accent);
        } else if (hov) {
            FillRound(hdc, r, S(7), CR(theme_.hover));
            fg = CR(theme_.chromeText);
        }
        DrawGlyph(hdc, iconFont_, r, g, fg);
    };
    // Find-all and find-in-files both run on a worker thread and share the same
    // three-state look: scanning (accent), aborting (amber — the same hint as a
    // paused follow, "stopping, not done yet"), and idle.
    {
        COLORREF fg = CR(theme_.muted);
        if (findAllAborting_) {
            FillRound(hdc, rcFindAll_, S(7), CR(theme_.followPauseWeak));
            fg = CR(theme_.followPause);
        } else if (findAllActive_) {
            FillRound(hdc, rcFindAll_, S(7), CR(theme_.accentWeak));
            fg = CR(theme_.accent);
        } else if (hover_ == H_FINDALL) {
            FillRound(hdc, rcFindAll_, S(7), CR(theme_.hover));
            fg = CR(theme_.chromeText);
        }
        DrawGlyph(hdc, iconFont_, rcFindAll_, GL_LIST, fg);
    }
    {
        COLORREF fg = CR(theme_.muted);
        if (findFilesAborting_) {
            FillRound(hdc, rcFindFiles_, S(7), CR(theme_.followPauseWeak));
            fg = CR(theme_.followPause);
        } else if (findFilesActive_) {
            FillRound(hdc, rcFindFiles_, S(7), CR(theme_.accentWeak));
            fg = CR(theme_.accent);
        } else if (hover_ == H_FINDFILES) {
            FillRound(hdc, rcFindFiles_, S(7), CR(theme_.hover));
            fg = CR(theme_.chromeText);
        }
        DrawGlyph(hdc, iconFont_, rcFindFiles_, GL_FOLDER, fg);
    }
    icon(rcGoTime_, GL_CLOCK, hover_ == H_GOTIME, false);
    icon(rcFilter_, GL_FILTER, hover_ == H_FILTER, filterOn_);
    icon(rcBuilder_, GL_BUILDER, hover_ == H_BUILDER, builderOn_);
    // Follow has three states: off, live (accent), and paused — still armed for
    // tailing but the user scrolled away from the tail, so a distinct amber fill
    // tells the user "follow is on, just not auto-scrolling right now".
    {
        COLORREF fg = CR(theme_.muted);
        if (followOn_) {
            FillRound(hdc, rcFollow_, S(7), CR(theme_.accentWeak));
            fg = CR(theme_.accent);
        } else if (followPaused_) {
            FillRound(hdc, rcFollow_, S(7), CR(theme_.followPauseWeak));
            fg = CR(theme_.followPause);
        } else if (hover_ == H_FOLLOW) {
            FillRound(hdc, rcFollow_, S(7), CR(theme_.hover));
            fg = CR(theme_.chromeText);
        }
        DrawGlyph(hdc, iconFont_, rcFollow_, GL_PLAY, fg);
    }
    icon(rcCondense_, GL_CONDENSE, hover_ == H_CONDENSE, condenseOn_);
    icon(rcTheme_, dark_ ? GL_SUN : GL_MOON, hover_ == H_THEME, false);
    icon(rcOverflow_, GL_MORE, hover_ == H_OVERFLOW, false);
}

Toolbar::Hit Toolbar::HitTest(int x, int y) const {
    POINT p{x, y};
    if (searchEnabled_) {  // simple-search zones are frozen while advanced search owns them
        if (PtInRect(&rcFav_, p)) return H_FAV;
        if (PtInRect(&rcRegex_, p)) return H_REGEX;
        if (PtInRect(&rcCase_, p)) return H_CASE;
    }
    if (PtInRect(&rcZoom_, p)) return H_ZOOM;
    if (PtInRect(&rcBuilder_, p)) return H_BUILDER;
    if (PtInRect(&rcFindAll_, p)) return H_FINDALL;
    if (PtInRect(&rcFilter_, p)) return H_FILTER;
    if (PtInRect(&rcFindFiles_, p)) return H_FINDFILES;
    if (PtInRect(&rcGoTime_, p)) return H_GOTIME;
    if (PtInRect(&rcFollow_, p)) return H_FOLLOW;
    if (PtInRect(&rcCondense_, p)) return H_CONDENSE;
    if (PtInRect(&rcTheme_, p)) return H_THEME;
    if (PtInRect(&rcOverflow_, p)) return H_OVERFLOW;
    return H_NONE;
}

void Toolbar::OnClick(Hit h, int x, int y) {
    switch (h) {
        case H_FAV: {
            POINT p{rcFav_.left, rcSearch_.bottom + 2};
            ClientToScreen(container_, &p);
            if (onSearchMenu) onSearchMenu(p.x, p.y);
            break;
        }
        case H_ZOOM: {
            POINT p{rcZoom_.left, rcZoom_.bottom + 2};
            ClientToScreen(container_, &p);
            if (onZoomMenu) onZoomMenu(p.x, p.y);
            break;
        }
        case H_REGEX: regexOn_ = !regexOn_; InvalidateRect(container_, nullptr, FALSE); break;
        case H_CASE: caseOn_ = !caseOn_; InvalidateRect(container_, nullptr, FALSE); break;
        case H_BUILDER: if (onToggleBuilder) onToggleBuilder(); break;
        case H_FINDALL: if (onFindAll) onFindAll(); break;
        case H_FILTER: if (onToggleFilter) onToggleFilter(); break;
        case H_FINDFILES: if (onFindInFiles) onFindInFiles(); break;
        case H_GOTIME: {
            POINT p{rcGoTime_.right, rcGoTime_.bottom + 2};
            ClientToScreen(container_, &p);
            if (onGoTime) onGoTime(p.x, p.y);
            break;
        }
        case H_FOLLOW: if (onToggleFollow) onToggleFollow(); break;
        case H_CONDENSE: if (onToggleCondense) onToggleCondense(); break;
        case H_THEME: if (onToggleTheme) onToggleTheme(); break;
        case H_OVERFLOW: {
            POINT p{rcOverflow_.right, rcOverflow_.bottom + 2};
            ClientToScreen(container_, &p);
            if (onOverflow) onOverflow(p.x, p.y);
            break;
        }
        default: break;
    }
    (void)x;
    (void)y;
}

void Toolbar::SetBounds(int x, int y, int w, int h) {
    MoveWindow(container_, x, y, w, h, TRUE);
}

void Toolbar::ApplyTheme(bool dark) {
    dark_ = dark;
    darkmode::ThemeTooltip(tip_, dark);
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(searchEnabled_ ? theme_.chromeSoft : theme_.chromeBg));
    InvalidateRect(container_, nullptr, FALSE);
    InvalidateRect(edit_, nullptr, TRUE);
}

void Toolbar::setSearchEnabled(bool on) {
    if (searchEnabled_ == on) return;
    searchEnabled_ = on;
    if (!on) {
        SetWindowTextW(edit_, L"");  // advanced search takes over; the box is cleared
        SendMessageW(edit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Using advanced search…");
    } else {
        SendMessageW(edit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search  (Enter, F3 for next)");
    }
    SendMessageW(edit_, EM_SETREADONLY, on ? FALSE : TRUE, 0);
    // Keep the edit's own background brush in step with the greyed field fill.
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(on ? theme_.chromeSoft : theme_.chromeBg));
    InvalidateRect(container_, nullptr, FALSE);
    InvalidateRect(edit_, nullptr, TRUE);
}

void Toolbar::Focus() {
    SetFocus(edit_);
    SendMessageW(edit_, EM_SETSEL, 0, -1);
}

void Toolbar::openGoTime() { OnClick(H_GOTIME, 0, 0); }

void Toolbar::setFile(const std::wstring& leafName, size_t lineCount) {
    file_ = leafName;
    lineCount_ = lineCount;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFollow(bool on) {
    followOn_ = on;
    if (on) followPaused_ = false;  // live overrides the paused hint
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFollowPaused(bool on) {
    followPaused_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setCondense(bool on) {
    condenseOn_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFindAllActive(bool on) {
    findAllActive_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFindAllAborting(bool on) {
    findAllAborting_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFindFilesActive(bool on) {
    findFilesActive_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFindFilesAborting(bool on) {
    findFilesAborting_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setFilterActive(bool on) {
    filterOn_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setBuilderActive(bool on) {
    builderOn_ = on;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setDark(bool dark) {
    dark_ = dark;
    InvalidateRect(container_, nullptr, FALSE);
}

void Toolbar::setZoom(int percent) {
    zoomPct_ = percent;
    InvalidateRect(container_, nullptr, FALSE);
}

std::string Toolbar::text() const {
    int n = GetWindowTextLengthW(edit_);
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    GetWindowTextW(edit_, w.data(), n + 1);
    int bytes = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
    std::string s(bytes, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), n, s.data(), bytes, nullptr, nullptr);
    return s;
}

void Toolbar::setSearch(const std::string& text, SearchMode mode, bool caseSensitive) {
    int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), (int)text.size(), w.data(), n);
    SetWindowTextW(edit_, w.c_str());
    regexOn_ = (mode == SearchMode::Regex);
    caseOn_ = caseSensitive;
    InvalidateRect(container_, nullptr, FALSE);  // repaint the .*/Aa chips
}

SearchMode Toolbar::mode() const {
    return regexOn_ ? SearchMode::Regex : SearchMode::Glob;
}

bool Toolbar::caseSensitive() const { return caseOn_; }

bool Toolbar::editHasFocus() const { return GetFocus() == edit_; }

}  // namespace lv
