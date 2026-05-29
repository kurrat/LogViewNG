#include "app/FilterPanel.h"

#include <windowsx.h>

#include <algorithm>
#include <string>
#include <vector>

#include "model/LogModel.h"
#include "parse/Tokenizer.h"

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
    return container_;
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
                const RECT& body = (h.section == 0) ? g.thBody : g.tgBody;
                int contentH = (h.section == 0) ? g.thContentH : g.tgContentH;
                int scroll = (h.section == 0) ? scrollTh_ : scrollTg_;
                RECT thumb;
                if (thumbFor(body, contentH, scroll, thumb)) {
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
                const RECT& body = (dragSection_ == 0) ? g.thBody : g.tgBody;
                int contentH = (dragSection_ == 0) ? g.thContentH : g.tgContentH;
                int bh = body.bottom - body.top;
                int thumbH = std::max(S(24), (contentH > 0) ? bh * bh / contentH : bh);
                int track = bh - thumbH, range = contentH - bh;
                int top = y - dragOffset_ - body.top;
                top = std::clamp(top, 0, std::max(0, track));
                int s = (track > 0) ? top * range / track : 0;
                if (dragSection_ == 0) scrollTh_ = s; else scrollTg_ = s;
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
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_.type != Hit::None) {
                hover_ = Hit{};
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(container_, &p);
            Geom g = geom();
            int d = GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * rowH_ * 3;
            if (!tagsCollapsed_ && PtInRect(&g.tgBody, p))
                scrollTg_ -= d;
            else
                scrollTh_ -= d;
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
                if (h.type == Hit::Header || h.type == Hit::Row || h.type == Hit::Action) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(container_, msg, w, l);
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

FilterPanel::Geom FilterPanel::geom() const {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, H = rc.bottom;
    Geom g;
    g.thContentH = threadsCollapsed_ ? 0 : (int)model_.threads().size() * rowH_;
    g.tgContentH = tagsCollapsed_ ? 0 : (int)model_.styleList().size() * rowH_;

    if (threadsCollapsed_) {
        // Threads is just a header at the top; Tags fills the remaining height.
        g.thHeader = {0, 0, W, headerH_};
        g.thBody = {0, headerH_, W, headerH_};
        g.divider = {0, headerH_, W, headerH_ + dividerH_};
        int tgTop = g.divider.bottom;
        g.tgHeader = {0, tgTop, W, tgTop + headerH_};
        g.tgBody = {0, tgTop + headerH_, W, H};
    } else {
        // Threads scroll at the top; Tags are pinned to the bottom. The space
        // between the two headers is shared: Tags take what they need up to half,
        // Threads take the rest (so Tags sit against the bottom edge).
        int region = H - headerH_ - dividerH_ - headerH_;
        if (region < 0) region = 0;
        int tgBodyH = tagsCollapsed_ ? 0 : std::min(g.tgContentH, region / 2);
        int thBodyH = region - tgBodyH;
        g.thHeader = {0, 0, W, headerH_};
        g.thBody = {0, headerH_, W, headerH_ + thBodyH};
        g.divider = {0, g.thBody.bottom, W, g.thBody.bottom + dividerH_};
        int tgTop = g.divider.bottom;
        g.tgHeader = {0, tgTop, W, tgTop + headerH_};
        g.tgBody = {0, tgTop + headerH_, W, tgTop + headerH_ + tgBodyH};
    }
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
    auto cl = [&](int& s, const RECT& body, int contentH) {
        int h = body.bottom - body.top;
        s = std::clamp(s, 0, std::max(0, contentH - h));
    };
    cl(scrollTh_, g.thBody, g.thContentH);
    cl(scrollTg_, g.tgBody, g.tgContentH);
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
    PaintHeader(hdc, 0, g.thHeader);
    if (!threadsCollapsed_) PaintBody(hdc, 0, g.thBody, g.thContentH, scrollTh_);

    {  // divider hairline
        HPEN p = CreatePen(PS_SOLID, 1, CR(theme_.border));
        HGDIOBJ o = SelectObject(hdc, p);
        int yy = (g.divider.top + g.divider.bottom) / 2;
        MoveToEx(hdc, S(10), yy, nullptr);
        LineTo(hdc, W - S(10), yy);
        SelectObject(hdc, o);
        DeleteObject(p);
    }

    PaintHeader(hdc, 1, g.tgHeader);
    if (!tagsCollapsed_) PaintBody(hdc, 1, g.tgBody, g.tgContentH, scrollTg_);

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
    int n = section == 0 ? (int)model_.threads().size() : (int)model_.styleList().size();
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

void FilterPanel::PaintHeader(HDC hdc, int section, const RECT& rc) {
    const wchar_t* title = section == 0 ? L"THREADS" : L"TAGS";
    bool collapsed = section == 0 ? threadsCollapsed_ : tagsCollapsed_;
    int count = section == 0 ? (int)model_.threads().size() : (int)model_.styleList().size();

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
    SelectObject(hdc, of);
}

void FilterPanel::PaintRow(HDC hdc, int section, int index, const RECT& rc) {
    bool isTag = (section == 1);

    bool checked, hov;
    std::wstring name;
    size_t count;
    if (isTag) {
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
    hov = hover_.type == Hit::Row && hover_.section == section && hover_.index == index;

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
    if (isTag) {
        Color sc = AdaptFg(swatch_[index], theme_);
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
    DrawTextW(hdc, name.c_str(), -1, &nr,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);
}

FilterPanel::Hit FilterPanel::HitTest(int x, int y) const {
    Hit h;
    Geom g = geom();
    POINT p{x, y};

    RECT thumb;
    if (!threadsCollapsed_ && thumbFor(g.thBody, g.thContentH, scrollTh_, thumb) &&
        PtInRect(&thumb, p)) {
        h.type = Hit::ScrollThumb;
        h.section = 0;
        return h;
    }
    if (!tagsCollapsed_ && thumbFor(g.tgBody, g.tgContentH, scrollTg_, thumb) &&
        PtInRect(&thumb, p)) {
        h.type = Hit::ScrollThumb;
        h.section = 1;
        return h;
    }

    HDC dc = GetDC(container_);
    auto testHeader = [&](int section, const RECT& hdr) -> bool {
        if (!PtInRect(&hdr, p)) return false;
        RECT acts[3];
        ActionRects(dc, section, hdr, acts);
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
    bool done = testHeader(0, g.thHeader) || testHeader(1, g.tgHeader);
    ReleaseDC(container_, dc);
    if (done) return h;

    auto rowAt = [&](int section, const RECT& body, int scroll, int n) {
        if (x < body.left || x >= body.right || y < body.top || y >= body.bottom) return;
        int i = (y - body.top + scroll) / rowH_;
        if (i >= 0 && i < n) {
            h.type = Hit::Row;
            h.section = section;
            h.index = i;
        }
    };
    if (!threadsCollapsed_) rowAt(0, g.thBody, scrollTh_, (int)model_.threads().size());
    if (h.type == Hit::None && !tagsCollapsed_)
        rowAt(1, g.tgBody, scrollTg_, (int)model_.styleList().size());
    return h;
}

void FilterPanel::OnClick(const Hit& h) {
    switch (h.type) {
        case Hit::Header:
            if (h.section == 0)
                threadsCollapsed_ = !threadsCollapsed_;
            else
                tagsCollapsed_ = !tagsCollapsed_;
            ClampScrolls();
            InvalidateRect(container_, nullptr, FALSE);
            break;
        case Hit::Action:
            ToggleSectionAll(h.section, h.index);
            break;
        case Hit::Row:
            if (h.section == 0)
                model_.setThreadVisible((uint32_t)h.index, !model_.threads()[h.index].visible);
            else
                model_.setStyleVisible((uint16_t)h.index, !model_.styleList()[h.index].visible);
            Refilter();
            break;
        default:
            break;
    }
}

void FilterPanel::ToggleSectionAll(int section, int mode) {
    if (section == 0) {
        int n = (int)model_.threads().size();
        for (int i = 0; i < n; ++i) {
            bool cur = model_.threads()[i].visible;
            bool v = (mode == 0) ? true : (mode == 1) ? false : !cur;
            model_.setThreadVisible((uint32_t)i, v);
        }
    } else {
        int n = (int)model_.styleList().size();
        for (int i = 0; i < n; ++i) {
            bool cur = model_.styleList()[i].visible;
            bool v = (mode == 0) ? true : (mode == 1) ? false : !cur;
            model_.setStyleVisible((uint16_t)i, v);
        }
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

void FilterPanel::Rebuild() {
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
    scrollTh_ = scrollTg_ = 0;
    InvalidateRect(container_, nullptr, FALSE);
}

void FilterPanel::ApplyTheme(bool dark) {
    (void)dark;  // colors come from the shared Theme; just repaint
    InvalidateRect(container_, nullptr, FALSE);
}

}  // namespace lv
