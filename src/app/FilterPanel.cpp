#include "app/FilterPanel.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"
#include "view/SourceColors.h"

namespace lv {

namespace {
constexpr wchar_t kClass[] = L"LogViewNGPanel";
constexpr wchar_t GL_CHEV_DOWN = L'';   // ChevronDown
constexpr wchar_t GL_CHEV_RIGHT = L'';  // ChevronRight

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

// Draw a label in `rc` with MIDDLE elision instead of end-clipping, so a
// distinguishing suffix survives. FluentControl channel names are deep paths
// ("Tecan/Fluent Control/.../DRIVE:G") that share a long prefix and differ only
// at the tail — DT_END_ELLIPSIS made them indistinguishable. We keep a short
// context head (snapped to an early separator) plus the longest tail that fits,
// and snap the tail's start to a separator so segments stay whole. Pixel-
// measured, because the chrome font is proportional.
void DrawMiddleElided(HDC hdc, std::wstring_view s, RECT& rc, UINT flags) {
    auto isSep = [](wchar_t c) {
        return c == L' ' || c == L'/' || c == L'\\' || c == L'.' || c == L':';
    };
    int w = rc.right - rc.left;
    auto fits = [&](const std::wstring& t) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, t.c_str(), (int)t.size(), &sz);
        return sz.cx <= w;
    };
    std::wstring full(s);
    if (w <= 0 || fits(full)) {
        DrawTextW(hdc, full.c_str(), -1, &rc, flags);
        return;
    }
    size_t head = 0, cap = std::min<size_t>(s.size(), 6);
    for (size_t i = 0; i < cap; ++i)
        if (isSep(s[i])) { head = i; break; }
    if (head == 0) head = cap ? cap - 1 : 0;
    std::wstring prefix = std::wstring(s.substr(0, head)) + L'\x2026';
    // Grow the tail toward the start while the whole still fits.
    std::wstring best = prefix;
    size_t tailStart = s.size();
    for (size_t ts = s.size(); ts > head; --ts) {
        std::wstring cand = prefix + std::wstring(s.substr(ts));
        if (!fits(cand)) break;
        best = std::move(cand);
        tailStart = ts;
    }
    for (size_t i = tailStart; i + 1 < s.size(); ++i)  // snap to a clean edge
        if (isSep(s[i])) { best = prefix + std::wstring(s.substr(i)); break; }
    DrawTextW(hdc, best.c_str(), -1, &rc, flags);
}

void DrawGlyph(HDC hdc, HFONT f, const RECT& rc, wchar_t g, COLORREF color) {
    HGDIOBJ of = SelectObject(hdc, f);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    RECT r = rc;
    DrawTextW(hdc, &g, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

std::wstring Widen(std::string_view s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::wstring Grouped(size_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, L",");
    return s;
}

// Case-insensitive natural-order compare: digit runs compare by numeric value
// so "thread2" sorts before "thread10" rather than lexicographically.
bool NatLess(std::string_view a, std::string_view b) {
    auto lower = [](char c) { return (char)std::tolower((unsigned char)c); };
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (std::isdigit((unsigned char)a[i]) && std::isdigit((unsigned char)b[j])) {
            size_t si = i, sj = j;
            while (i < a.size() && std::isdigit((unsigned char)a[i])) ++i;
            while (j < b.size() && std::isdigit((unsigned char)b[j])) ++j;
            std::string_view na = a.substr(si, i - si), nb = b.substr(sj, j - sj);
            na.remove_prefix(std::min(na.find_first_not_of('0'), na.size()));
            nb.remove_prefix(std::min(nb.find_first_not_of('0'), nb.size()));
            if (na.size() != nb.size()) return na.size() < nb.size();
            if (int c = na.compare(nb)) return c < 0;
        } else {
            char ca = lower(a[i]), cb = lower(b[j]);
            if (ca != cb) return ca < cb;
            ++i;
            ++j;
        }
    }
    return (a.size() - i) < (b.size() - j);
}

// Brighten dark log colors on a dark background (mirrors LogView::adaptFg).
Color AdaptFg(const Color& c, const Theme& t) {
    if (!t.dark || !c.set) return c;
    int mx = std::max({c.r, c.g, c.b});
    if (mx >= 150) return c;
    if (mx == 0) return t.text;
    float sc = 170.0f / mx;
    auto up = [&](uint8_t v) { return (uint8_t)std::min(255.0f, v * sc); };
    return Color{up(c.r), up(c.g), up(c.b)};
}
}  // namespace

void FilterPanel::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &FilterPanel::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND FilterPanel::Create(HINSTANCE hinst, HWND parent) {
    container_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
                                 0, 0, 100, 100, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();

    // A tracking tooltip we pop manually over a row whose name is middle-elided,
    // so an unsure user can hover to read the full (long) channel name.
    tip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                           CW_USEDEFAULT, CW_USEDEFAULT, container_, nullptr, hinst, nullptr);
    if (tip_) {
        SendMessageW(tip_, TTM_SETMAXTIPWIDTH, 0, 600);
        TTTOOLINFOW ti = {};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
        ti.hwnd = container_;
        ti.uId = 1;
        ti.lpszText = const_cast<LPWSTR>(L"");
        SendMessageW(tip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    }
    return container_;
}

// Resolve a row's full name and the pixel width its name has to render in
// (mirrors PaintRow's layout math), so the caller can tell whether it's elided.
bool FilterPanel::RowNameInfo(const Hit& h, std::wstring& fullName, int& availW) const {
    if (h.type != Hit::Row) return false;
    int section = h.section;
    int index = modelIndex(section, h.index);
    size_t count;
    if (section == SEC_SOURCES) {
        const auto& s = model_.sources()[index];
        fullName = Widen(s.name);
        count = s.count;
    } else if (section == SEC_TAGS) {
        const auto& s = model_.styleList()[index];
        fullName = Widen(s.name);
        count = s.count;
    } else {
        const auto& t = model_.threads()[index];
        fullName = Widen(t.name);
        count = t.count;
    }
    Geom g = geom();
    const RECT& body = g.body[section];
    int nameX = body.left + S(10) + cbSize_ + S(8);
    if (section == SEC_SOURCES || section == SEC_TAGS) nameX += swSize_ + S(8);

    HDC dc = GetDC(container_);
    HGDIOBJ of = SelectObject(dc, smallFont_);
    std::wstring cs = Grouped(count);
    SIZE csz{};
    GetTextExtentPoint32W(dc, cs.c_str(), (int)cs.size(), &csz);
    SelectObject(dc, of);
    ReleaseDC(container_, dc);

    int countRight = body.right - S(12);
    int nameRight = (countRight - csz.cx) - S(8);
    availW = nameRight - nameX;
    return true;
}

void FilterPanel::UpdateRowTip(int x, int y) {
    if (!tip_) return;
    std::wstring full;
    int availW = 0;
    bool show = false;
    if (RowNameInfo(hover_, full, availW) && availW > 0 && !full.empty()) {
        HDC dc = GetDC(container_);
        HGDIOBJ of = SelectObject(dc, nameFont_);
        SIZE sz{};
        GetTextExtentPoint32W(dc, full.c_str(), (int)full.size(), &sz);
        SelectObject(dc, of);
        ReleaseDC(container_, dc);
        show = sz.cx > availW;  // only when the name actually overflows its cell
    }
    if (!show) {
        if (tipUp_) {
            TTTOOLINFOW ti = {};
            ti.cbSize = sizeof(ti);
            ti.hwnd = container_;
            ti.uId = 1;
            SendMessageW(tip_, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
            tipUp_ = false;
            tipHit_ = Hit{};
        }
        return;
    }
    TTTOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.hwnd = container_;
    ti.uId = 1;
    bool rowChanged = tipHit_.type != hover_.type || tipHit_.section != hover_.section ||
                      tipHit_.index != hover_.index;
    if (rowChanged || !tipUp_) {
        ti.lpszText = full.data();
        SendMessageW(tip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
        tipHit_ = hover_;
    }
    POINT pt{x + S(16), y + S(20)};  // a touch below-right of the cursor
    ClientToScreen(container_, &pt);
    SendMessageW(tip_, TTM_TRACKPOSITION, 0, MAKELPARAM(pt.x, pt.y));
    if (!tipUp_) {
        SendMessageW(tip_, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti);
        tipUp_ = true;
    }
}

void FilterPanel::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();   // also recomputes rowH_/headerH_/dividerH_/cbSize_/swSize_
    ClampScrolls();
    InvalidateRect(container_, nullptr, FALSE);
}

void FilterPanel::BuildFonts() {
    auto mk = [&](int px, int weight, const wchar_t* face) {
        return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    if (nameFont_) DeleteObject(nameFont_);
    if (smallFont_) DeleteObject(smallFont_);
    if (titleFont_) DeleteObject(titleFont_);
    if (iconFont_) DeleteObject(iconFont_);
    nameFont_ = mk(14, FW_NORMAL, L"Segoe UI");
    smallFont_ = mk(12, FW_NORMAL, L"Segoe UI");
    titleFont_ = mk(11, FW_SEMIBOLD, L"Segoe UI");
    iconFont_ = mk(12, FW_NORMAL, L"Segoe MDL2 Assets");

    rowH_ = S(22);
    headerH_ = S(28);
    dividerH_ = S(14);
    cbSize_ = S(15);
    swSize_ = S(9);
    topH_ = S(26);
}

void FilterPanel::setPanelCollapsed(bool c) {
    if (panelCollapsed_ == c) return;
    panelCollapsed_ = c;
    hover_ = Hit{};
    ClampScrolls();
    InvalidateRect(container_, nullptr, FALSE);
}

LRESULT CALLBACK FilterPanel::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    FilterPanel* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<FilterPanel*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<FilterPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT FilterPanel::WndProc(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
        case WM_SIZE:
            ClampScrolls();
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
            if (h.type == Hit::ScrollThumb) {
                Geom g = geom();
                RECT thumb;
                if (thumbFor(g.body[h.section], g.contentH[h.section], scroll_[h.section],
                             thumb)) {
                    dragSection_ = h.section;
                    dragOffset_ = y - thumb.top;
                    SetCapture(container_);
                }
                return 0;
            }
            OnClick(h);
            return 0;
        }
        case WM_LBUTTONUP:
            if (dragSection_ >= 0) {
                dragSection_ = -1;
                ReleaseCapture();
            }
            return 0;
        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            if (dragSection_ >= 0) {
                Geom g = geom();
                const RECT& body = g.body[dragSection_];
                int contentH = g.contentH[dragSection_];
                int bh = body.bottom - body.top;
                int thumbH = std::max(S(24), (contentH > 0) ? bh * bh / contentH : bh);
                int track = bh - thumbH, range = contentH - bh;
                int top = y - dragOffset_ - body.top;
                top = std::clamp(top, 0, std::max(0, track));
                scroll_[dragSection_] = (track > 0) ? top * range / track : 0;
                ClampScrolls();
                InvalidateRect(container_, nullptr, FALSE);
                return 0;
            }
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            Hit h = HitTest(x, y);
            if (h.type != hover_.type || h.section != hover_.section || h.index != hover_.index) {
                hover_ = h;
                InvalidateRect(container_, nullptr, FALSE);
            }
            UpdateRowTip(x, y);  // every move, so the tip follows the cursor
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_.type != Hit::None) {
                hover_ = Hit{};
                InvalidateRect(container_, nullptr, FALSE);
            }
            UpdateRowTip(-1, -1);  // hover_ now empty -> hides the tip
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(container_, &p);
            Geom g = geom();
            int d = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * rowH_ * 3;
            int target = SEC_THREADS;  // default if not over a specific body
            for (int s = 0; s < SEC_COUNT; ++s)
                if (g.shown[s] && !collapsed_[s] && PtInRect(&g.body[s], p)) { target = s; break; }
            scroll_[target] -= d;
            ClampScrolls();
            InvalidateRect(container_, nullptr, FALSE);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(container_, &p);
                Hit h = HitTest(p.x, p.y);
                if (h.type == Hit::Header || h.type == Hit::Row || h.type == Hit::Action ||
                    h.type == Hit::Collapse) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(container_, msg, w, l);
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

int FilterPanel::SectionCount(int section) const {
    switch (section) {
        case SEC_SOURCES: return (int)model_.sources().size();
        case SEC_THREADS: return (int)model_.threads().size();
        default:          return (int)model_.styleList().size();
    }
}

FilterPanel::Geom FilterPanel::geom() const {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;
    Geom g;
    if (panelCollapsed_) {  // rail mode: nothing but the expand strip
        g.topStrip = rc;
        g.collapseBtn = rc;
        for (int s = 0; s < SEC_COUNT; ++s) g.shown[s] = false;
        return g;
    }
    g.shown[SEC_SOURCES] = !model_.sources().empty();  // shown once any log is loaded (so
                                                       // "+ Add" is reachable); hidden only when
                                                       // nothing is open
    g.shown[SEC_THREADS] = true;
    g.shown[SEC_TAGS] = true;
    for (int s = 0; s < SEC_COUNT; ++s)
        g.contentH[s] = collapsed_[s] ? 0 : SectionCount(s) * rowH_;

    g.topStrip = {0, 0, W, topH_};
    g.collapseBtn = {W - topH_, 0, W, topH_};
    int y = topH_;
    // SOURCES: compact at the top, auto-height up to a cap, then its own scroll.
    if (g.shown[SEC_SOURCES]) {
        g.header[SEC_SOURCES] = {0, y, W, y + headerH_};
        y += headerH_;
        int cap = 8 * rowH_;
        int srcBodyH = collapsed_[SEC_SOURCES] ? 0 : std::min(g.contentH[SEC_SOURCES], cap);
        g.body[SEC_SOURCES] = {0, y, W, y + srcBodyH};
        y += srcBodyH;
        g.dividerTh = {0, y, W, y + dividerH_};
        y += dividerH_;
    }

    // THREADS scroll in the middle; TAGS pinned to the bottom. The space between
    // the THREADS header and the bottom edge is shared: TAGS take what they need
    // up to half, THREADS take the rest (so TAGS sit against the bottom edge).
    g.header[SEC_THREADS] = {0, y, W, y + headerH_};
    int regionTop = y + headerH_;
    int avail = H - regionTop - dividerH_ - headerH_;
    if (avail < 0) avail = 0;
    int tgBodyH;
    if (collapsed_[SEC_TAGS]) tgBodyH = 0;
    else if (collapsed_[SEC_THREADS]) tgBodyH = avail;  // collapsed threads -> tags fill region
    else tgBodyH = std::min(g.contentH[SEC_TAGS], avail / 2);
    int thBodyH = collapsed_[SEC_THREADS] ? 0 : (avail - tgBodyH);

    g.body[SEC_THREADS] = {0, regionTop, W, regionTop + thBodyH};
    g.dividerTg = {0, g.body[SEC_THREADS].bottom, W, g.body[SEC_THREADS].bottom + dividerH_};
    int tgTop = g.dividerTg.bottom;
    g.header[SEC_TAGS] = {0, tgTop, W, tgTop + headerH_};
    g.body[SEC_TAGS] = {0, tgTop + headerH_, W, tgTop + headerH_ + tgBodyH};
    return g;
}

bool FilterPanel::thumbFor(const RECT& body, int contentH, int scroll, RECT& out) const {
    int H = body.bottom - body.top;
    if (contentH <= H || H <= 0) return false;
    int thumbH = std::max(S(24), H * H / contentH);
    int track = H - thumbH, range = contentH - H;
    int ty = body.top + ((range > 0) ? scroll * track / range : 0);
    out = RECT{body.right - S(8) - S(3), ty, body.right - S(3), ty + thumbH};
    return true;
}

void FilterPanel::ClampScrolls() {
    Geom g = geom();
    for (int s = 0; s < SEC_COUNT; ++s) {
        int h = g.body[s].bottom - g.body[s].top;
        scroll_[s] = std::clamp(scroll_[s], 0, std::max(0, g.contentH[s] - h));
    }
}

void FilterPanel::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;

    HBRUSH bg = CreateSolidBrush(CR(theme_.panelBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);

    Geom g = geom();

    if (panelCollapsed_) {
        // Rail: an expand chevron at the top + the label stacked vertically so the
        // strip explains itself. The whole rail is one click target.
        bool hov = hover_.type == Hit::Collapse;
        RECT ch{0, S(4), W, S(4) + S(20)};
        DrawGlyph(hdc, iconFont_, ch, L'' /*ChevronRight*/,
                  CR(hov ? theme_.chromeText : theme_.muted));
        HGDIOBJ of = SelectObject(hdc, titleFont_);
        SetTextColor(hdc, CR(theme_.faint));
        const wchar_t* label = L"FILTERS";
        int ly = S(34);
        for (const wchar_t* p = label; *p; ++p, ly += S(14)) {
            RECT lr{0, ly, W, ly + S(14)};
            DrawTextW(hdc, p, 1, &lr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        SelectObject(hdc, of);
        HPEN bp2 = CreatePen(PS_SOLID, 1, CR(theme_.border));
        HGDIOBJ o2 = SelectObject(hdc, bp2);
        MoveToEx(hdc, W - 1, 0, nullptr);
        LineTo(hdc, W - 1, H);
        SelectObject(hdc, o2);
        DeleteObject(bp2);
        return;
    }

    // Top strip: FILTERS title + the panel-collapse chevron.
    {
        HGDIOBJ of = SelectObject(hdc, titleFont_);
        SetTextColor(hdc, CR(theme_.faint));
        RECT tr{S(10), g.topStrip.top, g.topStrip.right - topH_, g.topStrip.bottom};
        DrawTextW(hdc, L"FILTERS", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        bool hov = hover_.type == Hit::Collapse;
        DrawGlyph(hdc, iconFont_, g.collapseBtn, L'' /*ChevronLeft*/,
                  CR(hov ? theme_.chromeText : theme_.muted));
    }

    for (int s = 0; s < SEC_COUNT; ++s) {
        if (!g.shown[s]) continue;
        PaintHeader(hdc, s, g.header[s]);
        if (!collapsed_[s]) PaintBody(hdc, s, g.body[s], g.contentH[s], scroll_[s]);
    }

    auto hairline = [&](const RECT& d) {
        if (d.bottom <= d.top) return;
        HPEN p = CreatePen(PS_SOLID, 1, CR(theme_.border));
        HGDIOBJ o = SelectObject(hdc, p);
        int yy = (d.top + d.bottom) / 2;
        MoveToEx(hdc, S(10), yy, nullptr);
        LineTo(hdc, W - S(10), yy);
        SelectObject(hdc, o);
        DeleteObject(p);
    };
    if (g.shown[SEC_SOURCES]) hairline(g.dividerTh);
    hairline(g.dividerTg);

    // Right separator.
    HPEN bp = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ o = SelectObject(hdc, bp);
    MoveToEx(hdc, W - 1, 0, nullptr);
    LineTo(hdc, W - 1, H);
    SelectObject(hdc, o);
    DeleteObject(bp);
}

void FilterPanel::PaintBody(HDC hdc, int section, const RECT& body, int contentH, int scroll) {
    if (body.bottom <= body.top) return;
    HRGN clip = CreateRectRgn(body.left, body.top, body.right, body.bottom);
    SelectClipRgn(hdc, clip);
    int n = SectionCount(section);
    int first = std::max(0, scroll / rowH_);
    for (int i = first; i < n; ++i) {
        int top = body.top - scroll + i * rowH_;
        if (top >= body.bottom) break;
        if (top + rowH_ <= body.top) continue;
        RECT r{0, top, body.right, top + rowH_};
        PaintRow(hdc, section, i, r);
    }
    SelectClipRgn(hdc, nullptr);
    DeleteObject(clip);

    RECT thumb;
    if (thumbFor(body, contentH, scroll, thumb)) {
        bool hot = (dragSection_ == section) ||
                   (hover_.type == Hit::ScrollThumb && hover_.section == section);
        FillRound(hdc, thumb, S(4), CR(hot ? theme_.muted : theme_.borderStrong));
    }
}

int FilterPanel::ActionRects(HDC hdc, int section, const RECT& header, RECT out[3]) const {
    static const wchar_t* kLabels[3] = {L"All", L"None", L"Invert"};
    HGDIOBJ of = SelectObject(hdc, smallFont_);
    int right = header.right - S(10);
    for (int i = 2; i >= 0; --i) {
        SIZE s{};
        GetTextExtentPoint32W(hdc, kLabels[i], (int)wcslen(kLabels[i]), &s);
        out[i] = RECT{right - s.cx, header.top, right, header.bottom};
        right = out[i].left - S(8);
    }
    SelectObject(hdc, of);
    (void)section;
    return 3;
}

bool FilterPanel::AddActionRect(HDC hdc, int section, const RECT& header, const RECT acts[3],
                                RECT& out) const {
    if (section != SEC_SOURCES) return false;
    HGDIOBJ of = SelectObject(hdc, smallFont_);
    SIZE s{};
    GetTextExtentPoint32W(hdc, L"+ Add", 5, &s);
    SelectObject(hdc, of);
    int right = acts[0].left - S(10);
    out = RECT{right - s.cx, header.top, right, header.bottom};
    return true;
}

void FilterPanel::PaintHeader(HDC hdc, int section, const RECT& rc) {
    static const wchar_t* kTitles[SEC_COUNT] = {L"SOURCES", L"THREADS", L"TAGS"};
    const wchar_t* title = kTitles[section];
    bool collapsed = collapsed_[section];
    int count = SectionCount(section);

    RECT chev{rc.left + S(8), rc.top, rc.left + S(8) + S(14), rc.bottom};
    DrawGlyph(hdc, iconFont_, chev, collapsed ? GL_CHEV_RIGHT : GL_CHEV_DOWN, CR(theme_.faint));

    HGDIOBJ of = SelectObject(hdc, titleFont_);
    SetTextColor(hdc, CR(theme_.faint));
    int tx = chev.right + S(4);
    SIZE ts{};
    GetTextExtentPoint32W(hdc, title, (int)wcslen(title), &ts);
    RECT tr{tx, rc.top, rc.right, rc.bottom};
    DrawTextW(hdc, title, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, smallFont_);
    std::wstring cnt = std::to_wstring(count);
    RECT cr{tx + ts.cx + S(6), rc.top, rc.right, rc.bottom};
    DrawTextW(hdc, cnt.c_str(), -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    RECT acts[3];
    ActionRects(hdc, section, rc, acts);
    static const wchar_t* kLabels[3] = {L"All", L"None", L"Invert"};
    for (int i = 0; i < 3; ++i) {
        bool hov = hover_.type == Hit::Action && hover_.section == section && hover_.index == i;
        SetTextColor(hdc, CR(theme_.accent));
        RECT a = acts[i];
        DrawTextW(hdc, kLabels[i], -1, &a, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (hov) {
            HPEN p = CreatePen(PS_SOLID, 1, CR(theme_.accent));
            HGDIOBJ o = SelectObject(hdc, p);
            int uy = a.bottom - S(6);
            MoveToEx(hdc, a.left, uy, nullptr);
            LineTo(hdc, a.right, uy);
            SelectObject(hdc, o);
            DeleteObject(p);
        }
    }
    // SOURCES gets an extra "+ Add" action (discover & merge related logs).
    RECT addR;
    if (AddActionRect(hdc, section, rc, acts, addR)) {
        bool hov = hover_.type == Hit::Action && hover_.section == section && hover_.index == 3;
        SetTextColor(hdc, CR(theme_.accent));
        DrawTextW(hdc, L"+ Add", -1, &addR, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (hov) {
            HPEN p = CreatePen(PS_SOLID, 1, CR(theme_.accent));
            HGDIOBJ o = SelectObject(hdc, p);
            int uy = addR.bottom - S(6);
            MoveToEx(hdc, addR.left, uy, nullptr);
            LineTo(hdc, addR.right, uy);
            SelectObject(hdc, o);
            DeleteObject(p);
        }
    }
    SelectObject(hdc, of);
}

void FilterPanel::PaintRow(HDC hdc, int section, int displayPos, const RECT& rc) {
    int index = modelIndex(section, displayPos);

    bool checked, hov;
    std::wstring name;
    size_t count;
    if (section == SEC_SOURCES) {
        const auto& s = model_.sources()[index];
        checked = s.visible;
        name = Widen(s.name);
        count = s.count;
    } else if (section == SEC_TAGS) {
        const auto& s = model_.styleList()[index];
        checked = s.visible;
        name = Widen(s.name);
        count = s.count;
    } else {
        const auto& t = model_.threads()[index];
        checked = t.visible;
        name = Widen(t.name);
        count = t.count;
    }
    hov = hover_.type == Hit::Row && hover_.section == section && hover_.index == displayPos;

    if (hov) {
        RECT hr{rc.left + S(4), rc.top + S(1), rc.right - S(4), rc.bottom - S(1)};
        FillRound(hdc, hr, S(6), CR(theme_.hover));
    }

    int cy = (rc.top + rc.bottom) / 2;
    int cbx = rc.left + S(10);
    RECT cb{cbx, cy - cbSize_ / 2, cbx + cbSize_, cy - cbSize_ / 2 + cbSize_};
    if (checked) {
        FillRound(hdc, cb, S(4), CR(theme_.accent));
        HPEN tick = CreatePen(PS_SOLID, S(2), CR(theme_.onAccent));
        HGDIOBJ op = SelectObject(hdc, tick);
        MoveToEx(hdc, cb.left + S(3), cy, nullptr);
        LineTo(hdc, cb.left + S(6), cy + S(3));
        LineTo(hdc, cb.right - S(3), cy - S(3));
        SelectObject(hdc, op);
        DeleteObject(tick);
    } else {
        FrameRound(hdc, cb, S(4), CR(theme_.borderStrong), 1);
    }

    int nameX = cb.right + S(8);
    if (section == SEC_SOURCES || section == SEC_TAGS) {
        Color sc = (section == SEC_SOURCES) ? SourceColor((uint32_t)index)
                                            : AdaptFg(swatch_[index], theme_);
        RECT sw{nameX, cy - swSize_ / 2, nameX + swSize_, cy - swSize_ / 2 + swSize_};
        FillRound(hdc, sw, S(2), sc.set ? CR(sc) : CR(theme_.faint));
        nameX = sw.right + S(8);
    }

    HGDIOBJ of = SelectObject(hdc, smallFont_);
    SetTextColor(hdc, CR(theme_.faint));
    std::wstring cs = Grouped(count);
    SIZE csz{};
    GetTextExtentPoint32W(hdc, cs.c_str(), (int)cs.size(), &csz);
    int countRight = rc.right - S(12);
    RECT cntR{countRight - csz.cx, rc.top, countRight, rc.bottom};
    DrawTextW(hdc, cs.c_str(), -1, &cntR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(hdc, nameFont_);
    SetTextColor(hdc, CR(theme_.chromeText));
    RECT nr{nameX, rc.top, cntR.left - S(8), rc.bottom};
    DrawMiddleElided(hdc, name, nr,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

FilterPanel::Hit FilterPanel::HitTest(int x, int y) const {
    Hit h;
    Geom g = geom();
    POINT p{x, y};

    if (panelCollapsed_) {  // the whole rail is the expand target
        h.type = Hit::Collapse;
        return h;
    }
    if (PtInRect(&g.collapseBtn, p)) {
        h.type = Hit::Collapse;
        return h;
    }

    for (int s = 0; s < SEC_COUNT; ++s) {
        if (!g.shown[s] || collapsed_[s]) continue;
        RECT thumb;
        if (thumbFor(g.body[s], g.contentH[s], scroll_[s], thumb) && PtInRect(&thumb, p)) {
            h.type = Hit::ScrollThumb;
            h.section = s;
            return h;
        }
    }

    HDC dc = GetDC(container_);
    auto testHeader = [&](int section) -> bool {
        const RECT& hdr = g.header[section];
        if (!g.shown[section] || !PtInRect(&hdr, p)) return false;
        RECT acts[3];
        ActionRects(dc, section, hdr, acts);
        RECT addR;
        if (AddActionRect(dc, section, hdr, acts, addR) && PtInRect(&addR, p)) {
            h.type = Hit::Action;
            h.section = section;
            h.index = 3;  // "+ Add"
            return true;
        }
        for (int i = 0; i < 3; ++i)
            if (PtInRect(&acts[i], p)) {
                h.type = Hit::Action;
                h.section = section;
                h.index = i;
                return true;
            }
        h.type = Hit::Header;
        h.section = section;
        return true;
    };
    bool done = false;
    for (int s = 0; s < SEC_COUNT && !done; ++s) done = testHeader(s);
    ReleaseDC(container_, dc);
    if (done) return h;

    for (int s = 0; s < SEC_COUNT && h.type == Hit::None; ++s) {
        if (!g.shown[s] || collapsed_[s]) continue;
        const RECT& body = g.body[s];
        if (x < body.left || x >= body.right || y < body.top || y >= body.bottom) continue;
        int i = (y - body.top + scroll_[s]) / rowH_;
        if (i >= 0 && i < SectionCount(s)) {
            h.type = Hit::Row;
            h.section = s;
            h.index = i;
        }
    }
    return h;
}

void FilterPanel::OnClick(const Hit& h) {
    switch (h.type) {
        case Hit::Collapse:
            if (onToggleCollapse) onToggleCollapse();
            break;
        case Hit::Header:
            collapsed_[h.section] = !collapsed_[h.section];
            ClampScrolls();
            InvalidateRect(container_, nullptr, FALSE);
            break;
        case Hit::Action:
            if (h.section == SEC_SOURCES && h.index == 3) {
                if (onAddSources) onAddSources();
            } else {
                ToggleSectionAll(h.section, h.index);
            }
            break;
        case Hit::Row: {
            int mi = modelIndex(h.section, h.index);
            if (h.section == SEC_SOURCES)
                model_.setSourceVisible((uint32_t)mi, !model_.sources()[mi].visible);
            else if (h.section == SEC_THREADS)
                model_.setThreadVisible((uint32_t)mi, !model_.threads()[mi].visible);
            else
                model_.setStyleVisible((uint16_t)mi, !model_.styleList()[mi].visible);
            Refilter();
            break;
        }
        default:
            break;
    }
}

void FilterPanel::ToggleSectionAll(int section, int mode) {
    int n = SectionCount(section);
    for (int i = 0; i < n; ++i) {
        bool cur = (section == SEC_SOURCES)   ? model_.sources()[i].visible
                   : (section == SEC_THREADS) ? model_.threads()[i].visible
                                              : model_.styleList()[i].visible;
        bool v = (mode == 0) ? true : (mode == 1) ? false : !cur;
        if (section == SEC_SOURCES)
            model_.setSourceVisible((uint32_t)i, v);
        else if (section == SEC_THREADS)
            model_.setThreadVisible((uint32_t)i, v);
        else
            model_.setStyleVisible((uint16_t)i, v);
    }
    Refilter();
}

void FilterPanel::Refilter() {
    model_.applyFilter();
    if (onChanged) onChanged();
    InvalidateRect(container_, nullptr, FALSE);
}

void FilterPanel::SetBounds(int x, int y, int w, int h) {
    MoveWindow(container_, x, y, w, h, TRUE);
}

void FilterPanel::RebuildLists() {
    // Resolve each tag's swatch color by probing the tokenizer with "<NAME>x"
    // and reading the resulting run's background (highlight tags) or foreground.
    swatch_.clear();
    Tokenizer tok(model_.styles);
    for (const auto& s : model_.styleList()) {
        std::vector<Run> runs;
        tok.tokenize("<" + s.name + ">x", runs);
        Color c;
        for (const Run& r : runs) {
            if (r.bg.set) { c = r.bg; break; }
            if (r.fg.set) { c = r.fg; break; }
        }
        swatch_.push_back(c);
    }

    // Sorted display order (model index per display row) so both lists read
    // alphabetically/naturally, making an item easy to find. Visibility flags
    // and swatches stay keyed by model index; only the row order changes.
    auto order = [](size_t n, auto nameOf) {
        std::vector<int> o(n);
        for (size_t i = 0; i < n; ++i) o[i] = (int)i;
        std::sort(o.begin(), o.end(),
                  [&](int a, int b) { return NatLess(nameOf(a), nameOf(b)); });
        return o;
    };
    order_[SEC_SOURCES] = order(model_.sources().size(),
                                [&](int i) -> std::string_view { return model_.sources()[i].name; });
    order_[SEC_THREADS] = order(model_.threads().size(),
                                [&](int i) -> std::string_view { return model_.threads()[i].name; });
    order_[SEC_TAGS] = order(model_.styleList().size(),
                             [&](int i) -> std::string_view { return model_.styleList()[i].name; });
}

void FilterPanel::Rebuild() {
    RebuildLists();
    for (int s = 0; s < SEC_COUNT; ++s) scroll_[s] = 0;
    InvalidateRect(container_, nullptr, FALSE);
}

void FilterPanel::Refresh() {
    // Called as follow-tail appends lines. Re-sort/extend the lists only when a
    // new source/thread/tag actually appeared (cheap, and keeps scroll/order
    // stable otherwise); always repaint so the per-row counts stay live.
    if (order_[SEC_SOURCES].size() != model_.sources().size() ||
        order_[SEC_THREADS].size() != model_.threads().size() ||
        swatch_.size() != model_.styleList().size()) {
        RebuildLists();
        ClampScrolls();
    }
    InvalidateRect(container_, nullptr, FALSE);
}

int FilterPanel::modelIndex(int section, int displayPos) const {
    const auto& o = order_[section];
    if (displayPos >= 0 && displayPos < (int)o.size()) return o[displayPos];
    return displayPos;  // not yet built: identity
}

void FilterPanel::ApplyTheme(bool dark) {
    (void)dark;  // colors come from the shared Theme; just repaint
    InvalidateRect(container_, nullptr, FALSE);
}

}  // namespace lv
