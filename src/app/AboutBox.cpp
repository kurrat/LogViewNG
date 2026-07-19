#include "app/AboutBox.h"

#include <commctrl.h>
#include <richedit.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstring>

#include "app/DrawUtil.h"

namespace lv {
namespace {

constexpr wchar_t kScrimClass[] = L"LogViewNGAboutScrim";
constexpr wchar_t kCardClass[] = L"LogViewNGAboutCard";
constexpr BYTE kScrimAlpha = 110;  // ~43% black over the UI beneath
constexpr wchar_t kWebsite[] = L"www.kurrat.ch/logview";
constexpr wchar_t kWebsiteUrl[] = L"http://www.kurrat.ch/logview/";

// EM_STREAMIN source: feed the RichEdit our RTF buffer in callback-sized chunks
// (same idiom as the Detail tab in ResultsView).
struct RtfReader { const char* data; LONG len; LONG pos; };
DWORD CALLBACK RtfStreamIn(DWORD_PTR cookie, LPBYTE buff, LONG cb, LONG* pcb) {
    auto* r = reinterpret_cast<RtfReader*>(cookie);
    LONG take = r->len - r->pos;
    if (take > cb) take = cb;
    if (take > 0) { std::memcpy(buff, r->data + r->pos, (size_t)take); r->pos += take; }
    *pcb = take;
    return 0;
}

// Product version from the exe's VS_VERSION_INFO resource, so the About card
// can never drift from what Explorer's Properties dialog shows.
std::wstring ExeVersion() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(nullptr, path, MAX_PATH)) return L"";
    DWORD dummy = 0;
    DWORD sz = GetFileVersionInfoSizeW(path, &dummy);
    if (!sz) return L"";
    std::string buf(sz, '\0');
    VS_FIXEDFILEINFO* ffi = nullptr;
    UINT len = 0;
    if (!GetFileVersionInfoW(path, 0, sz, buf.data()) ||
        !VerQueryValueW(buf.data(), L"\\", (void**)&ffi, &len) || !ffi)
        return L"";
    return std::to_wstring(HIWORD(ffi->dwProductVersionMS)) + L"." +
           std::to_wstring(LOWORD(ffi->dwProductVersionMS)) + L"." +
           std::to_wstring(HIWORD(ffi->dwProductVersionLS)) + L"." +
           std::to_wstring(LOWORD(ffi->dwProductVersionLS));
}

std::string RtfColor(const Color& c) {
    return "\\red" + std::to_string(c.r) + "\\green" + std::to_string(c.g) +
           "\\blue" + std::to_string(c.b) + ";";
}

}  // namespace

void AboutBox::RegisterClass(HINSTANCE hinst) {
    LoadLibraryW(L"Msftedit.dll");  // registers RICHEDIT50W (harmless if already loaded)
    WNDCLASSEXW sc = {};
    sc.cbSize = sizeof(sc);
    sc.lpfnWndProc = &AboutBox::ScrimProc;
    sc.hInstance = hinst;
    sc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    sc.lpszClassName = kScrimClass;
    ::RegisterClassExW(&sc);

    WNDCLASSEXW cc = {};
    cc.cbSize = sizeof(cc);
    cc.style = CS_HREDRAW | CS_VREDRAW;
    cc.lpfnWndProc = &AboutBox::CardProcThunk;
    cc.hInstance = hinst;
    cc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cc.lpszClassName = kCardClass;
    ::RegisterClassExW(&cc);
}

void AboutBox::Create(HINSTANCE hinst, HWND parent) {
    parent_ = parent;
    dpi_ = (int)GetDpiForWindow(parent);
    if (dpi_ <= 0) dpi_ = 96;
    version_ = ExeVersion();

    // Both overlay pieces are borderless *owned popups* (the GoToBar/SourcePicker
    // idiom), not children: the app's children don't WS_CLIPSIBLINGS each other,
    // so a child overlay would be painted over by the D2D canvas. Owned popups
    // always sit above the owner (but not above other apps — no TOPMOST). The
    // scrim paints solid black and the constant layered alpha turns it into a
    // real see-through dimmer over the whole client area.
    scrim_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, kScrimClass, L"", WS_POPUP,
                             0, 0, 10, 10, parent, nullptr, hinst, this);
    SetLayeredWindowAttributes(scrim_, 0, kScrimAlpha, LWA_ALPHA);

    card_ = CreateWindowExW(WS_EX_TOOLWINDOW, kCardClass, L"", WS_POPUP | WS_CLIPCHILDREN,
                            0, 0, 10, 10, parent, nullptr, hinst, this);

    // No ES_AUTOHSCROLL -> word-wrap to the control width; colors arrive baked
    // into the streamed RTF (StreamText) so light/dark re-bake cleanly.
    re_ = CreateWindowExW(0, MSFTEDIT_CLASS, L"",
                          WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                          0, 0, 10, 10, card_, nullptr, hinst, nullptr);
    SetWindowSubclass(re_, &AboutBox::ReSubclass, 1, (DWORD_PTR)this);
    BuildFonts();
}

void AboutBox::BuildFonts() {
    if (titleFont_) DeleteObject(titleFont_);
    if (metaFont_) DeleteObject(metaFont_);
    if (glyphFont_) DeleteObject(glyphFont_);
    if (linkFont_) DeleteObject(linkFont_);
    titleFont_ = CreateFontW(-S(20), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    metaFont_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    glyphFont_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe MDL2 Assets");
    linkFont_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, TRUE, FALSE, DEFAULT_CHARSET,
                            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                            DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void AboutBox::Show() {
    if (!scrim_ || !card_) return;
    StreamText();
    Layout();
    ShowWindow(scrim_, SW_SHOWNA);
    ShowWindow(card_, SW_SHOWNA);
    // Card last so it sits on the scrim (both owned popups sit above the owner).
    SetWindowPos(scrim_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(card_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SendMessageW(re_, EM_SETSEL, 0, 0);  // start scrolled to the top, nothing selected
    SetFocus(re_);                       // wheel scrolls immediately; Esc via subclass
}

void AboutBox::Hide() {
    if (!visible()) return;
    ShowWindow(card_, SW_HIDE);
    ShowWindow(scrim_, SW_HIDE);
    SetFocus(parent_);  // main window forwards focus back to the canvas
}

bool AboutBox::visible() const { return scrim_ && IsWindowVisible(scrim_); }

void AboutBox::Layout() {
    if (!scrim_ || !card_) return;
    RECT rc;
    GetClientRect(parent_, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;
    POINT tl = {0, 0};
    ClientToScreen(parent_, &tl);  // popups position in screen coords
    MoveWindow(scrim_, tl.x, tl.y, W, H, TRUE);

    int cw = std::clamp(W - S(80), S(280), S(640));
    int ch = std::clamp(H - S(80), S(200), S(560));
    MoveWindow(card_, tl.x + (W - cw) / 2, tl.y + (H - ch) / 2, cw, ch, TRUE);

    const int pad = S(20);
    MoveWindow(re_, pad, HeaderH(), cw - 2 * pad, ch - HeaderH() - pad, TRUE);
    rcClose_ = {cw - S(42), S(12), cw - S(12), S(42)};
    InvalidateRect(card_, nullptr, TRUE);
}

void AboutBox::ApplyTheme(bool dark) {
    (void)dark;  // colors come from the shared theme_ reference
    if (visible()) StreamText();
    if (card_) InvalidateRect(card_, nullptr, TRUE);
}

void AboutBox::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();
    if (visible()) Layout();
}

LRESULT CALLBACK AboutBox::ScrimProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(h, m, w, l);
    }
    auto* self = reinterpret_cast<AboutBox*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(h, &ps);
            FillRect(hdc, &ps.rcPaint, (HBRUSH)GetStockObject(BLACK_BRUSH));
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:  // click outside the card dismisses
            if (self) self->Hide();
            return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK AboutBox::CardProcThunk(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(h, m, w, l);
    }
    auto* self = reinterpret_cast<AboutBox*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) return DefWindowProcW(h, m, w, l);
    return self->CardProc(m, w, l);
}

LRESULT AboutBox::CardProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(card_, &ps);
            RECT rc;
            GetClientRect(card_, &rc);
            HDC mem = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
            HGDIOBJ ob = SelectObject(mem, bmp);
            PaintCard(mem);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(card_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            bool over = PtInRect(&rcClose_, pt);
            if (over != closeHover_) {
                closeHover_ = over;
                InvalidateRect(card_, &rcClose_, FALSE);
            }
            bool overLink = PtInRect(&rcLink_, pt);
            if (overLink != linkHover_) {
                linkHover_ = overLink;
                InvalidateRect(card_, &rcLink_, FALSE);
            }
            SetCursor(LoadCursorW(nullptr, overLink ? IDC_HAND : IDC_ARROW));
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, card_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (closeHover_) {
                closeHover_ = false;
                InvalidateRect(card_, &rcClose_, FALSE);
            }
            if (linkHover_) {
                linkHover_ = false;
                InvalidateRect(card_, &rcLink_, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (PtInRect(&rcClose_, pt)) Hide();
            else if (PtInRect(&rcLink_, pt))
                ShellExecuteW(nullptr, L"open", kWebsiteUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        case WM_SETCURSOR:
            if (linkHover_) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) { Hide(); return 0; }
            break;
    }
    return DefWindowProcW(card_, msg, wParam, lParam);
}

LRESULT CALLBACK AboutBox::ReSubclass(HWND h, UINT m, WPARAM w, LPARAM l,
                                      UINT_PTR, DWORD_PTR ref) {
    auto* self = reinterpret_cast<AboutBox*>(ref);
    if (m == WM_KEYDOWN && w == VK_ESCAPE) {
        if (self) self->Hide();
        return 0;
    }
    if (m == WM_SETFOCUS) {
        // Read-only license text: keep focus (for wheel/keys) but no caret.
        LRESULT r = DefSubclassProc(h, m, w, l);
        HideCaret(h);
        return r;
    }
    return DefSubclassProc(h, m, w, l);
}

void AboutBox::PaintCard(HDC hdc) {
    RECT rc;
    GetClientRect(card_, &rc);
    HBRUSH bg = CreateSolidBrush(draw::CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    draw::FrameRound(hdc, rc, 0, draw::CR(theme_.borderStrong), 1);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, titleFont_);
    SetTextColor(hdc, draw::CR(theme_.chromeText));
    TextOutW(hdc, S(20), S(14), L"LogViewNG", 9);

    SelectObject(hdc, metaFont_);
    SetTextColor(hdc, draw::CR(theme_.muted));
    std::wstring meta = L"Fast log viewer";
    if (!version_.empty()) meta += L"  ·  Version " + version_;
    meta += L"  ·  © 2026 Roger Kurrat  ·  ";
    TextOutW(hdc, S(21), S(44), meta.c_str(), (int)meta.size());

    // Website link, appended to the meta line in accent (underlined on hover).
    SIZE ms{};
    GetTextExtentPoint32W(hdc, meta.c_str(), (int)meta.size(), &ms);
    SIZE ls{};
    GetTextExtentPoint32W(hdc, kWebsite, (int)wcslen(kWebsite), &ls);
    int lx = S(21) + ms.cx, ly = S(44);
    rcLink_ = {lx, ly, lx + ls.cx, ly + ls.cy};
    if (linkHover_) SelectObject(hdc, linkFont_);
    SetTextColor(hdc, draw::CR(theme_.accent));
    TextOutW(hdc, lx, ly, kWebsite, (int)wcslen(kWebsite));

    // Hairline separating the header from the scrollable text.
    RECT sep = {S(20), HeaderH() - S(8), rc.right - S(20), HeaderH() - S(7)};
    HBRUSH sb = CreateSolidBrush(draw::CR(theme_.border));
    FillRect(hdc, &sep, sb);
    DeleteObject(sb);

    // Close ✕ (Segoe MDL2 "ChromeClose").
    if (closeHover_) draw::FillRound(hdc, rcClose_, S(6), draw::CR(theme_.hover));
    SelectObject(hdc, glyphFont_);
    SetTextColor(hdc, draw::CR(closeHover_ ? theme_.chromeText : theme_.muted));
    RECT g = rcClose_;
    DrawTextW(hdc, L"", 1, &g, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, of);
}

void AboutBox::StreamText() {
    if (!re_) return;
    SendMessageW(re_, EM_SETBKGNDCOLOR, 0, (LPARAM)draw::CR(theme_.chromeBg));

    // cf1 = body text, cf2 = muted.
    std::string rtf =
        "{\\rtf1\\ansi\\ansicpg1252\\deff0{\\fonttbl{\\f0\\fswiss Segoe UI;}}"
        "{\\colortbl;" + RtfColor(theme_.chromeText) + RtfColor(theme_.muted) + "}"
        "\\f0\\fs20\\cf1";
    auto para = [&](const std::string& s) { rtf += "\\pard\\sa140 " + s + "\\par"; };
    auto head = [&](const std::string& s) { rtf += "\\pard\\sb120\\sa80\\b " + s + "\\b0\\par"; };

    para("LogViewNG is a fast, standalone log viewer for Windows. It opens instrument and "
         "application log files (Pegasus, EVOware, FluentControl, Director/FlowPilot and "
         "others), renders their inline markup with colors and styles, and provides "
         "filtering, search, chronological multi-log merge, follow-tail and analysis tools.");
    rtf += "\\pard\\sb120\\sa140\\b\\fs22 END-USER LICENSE AGREEMENT\\b0\\fs20\\par";
    rtf += "\\pard\\sa140\\cf2 Please read this agreement before using the software. By "
           "installing, copying or otherwise using LogViewNG (the \"Software\") you agree to "
           "be bound by the terms below. If you do not agree, do not use the Software.\\cf1\\par";

    head("1. Ownership");
    para("The Software is the property of Roger Kurrat (the \"Author\") and is protected by "
         "copyright law and international treaties. The Software is licensed, not sold. All "
         "right, title and interest in and to the Software, including all copyright and other "
         "intellectual-property rights, remain exclusively with the Author. All rights not "
         "expressly granted in this agreement are reserved.");
    head("2. License grant");
    para("The Author grants you a free-of-charge, non-exclusive, non-transferable license to "
         "install and use the Software, in unmodified binary form, on any number of computers, "
         "for both private and commercial purposes.");
    head("3. Restrictions");
    para("You may not: (a) modify, adapt, translate or create derivative works of the "
         "Software; (b) reverse engineer, decompile, disassemble or otherwise attempt to "
         "derive the source code of the Software, except to the extent such a restriction is "
         "expressly prohibited by applicable law; (c) remove or alter any copyright or other "
         "proprietary notices; (d) sell, rent, lease or sublicense the Software, or charge "
         "any fee for its use or distribution; (e) redistribute the Software other than as a "
         "complete, unmodified copy, free of charge and accompanied by this agreement.");
    head("4. No warranty");
    para("The Software is provided \"AS IS\" and \"as available\", without warranty of any "
         "kind, express or implied, including but not limited to warranties of "
         "merchantability, fitness for a particular purpose, accuracy or non-infringement. "
         "The Author does not warrant that the Software is free of errors or that it will "
         "operate without interruption. The entire risk arising out of the use or performance "
         "of the Software remains with you.");
    head("5. No liability");
    para("The Software may be used as it is, but any fault, malfunction or incorrect output "
         "of the Software is solely the user's responsibility. To the maximum extent "
         "permitted by applicable law, the Author shall not be liable for any damages "
         "whatsoever - including, without limitation, loss or corruption of data, loss of "
         "profits, business interruption, or any direct, indirect, incidental, consequential "
         "or special damages - arising out of the use of, or inability to use, the Software, "
         "even if advised of the possibility of such damages. You are solely responsible for "
         "verifying any results produced with the Software before relying on them.");
    head("6. Termination");
    para("This license terminates automatically if you fail to comply with any of its terms. "
         "Upon termination you must stop using the Software and destroy all copies in your "
         "possession.");
    head("7. Governing law");
    para("This agreement is governed by the laws of Switzerland, excluding its "
         "conflict-of-law provisions.");
    rtf += "}";

    RtfReader reader{rtf.data(), (LONG)rtf.size(), 0};
    EDITSTREAM es = {};
    es.dwCookie = (DWORD_PTR)&reader;
    es.pfnCallback = &RtfStreamIn;
    SendMessageW(re_, EM_STREAMIN, SF_RTF, (LPARAM)&es);
    SendMessageW(re_, EM_SETSEL, 0, 0);
    SendMessageW(re_, WM_VSCROLL, SB_TOP, 0);  // deterministic top after a theme re-bake
}

}  // namespace lv
