#include "app/BookmarkDialog.h"

#include <dwmapi.h>
#include <uxtheme.h>

#include "app/DrawUtil.h"

namespace lv {

namespace {

constexpr wchar_t kClass[] = L"LogViewNGBookmarkDlg";
constexpr int IDC_NAME = 101;
constexpr int IDC_DESC = 102;

struct DlgState {
    std::wstring* name;
    std::wstring* desc;
    const Theme* theme;
    HWND nameEdit = nullptr;
    HWND descEdit = nullptr;
    HWND context = nullptr;   // PromptNote's dim "pinned to" strip: header line
    HWND context2 = nullptr;  // ... and the message line
    HBRUSH bg = nullptr;
    HFONT font = nullptr;  // for owner-drawn (dark) buttons
    bool done = false;
    bool ok = false;
};

LRESULT CALLBACK DlgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* st = reinterpret_cast<DlgState*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    switch (m) {
        case WM_COMMAND: {
            int id = LOWORD(w);
            if (id == IDOK && st) {
                int n = GetWindowTextLengthW(st->nameEdit);
                std::wstring nm(n, L'\0');
                if (n) GetWindowTextW(st->nameEdit, nm.data(), n + 1);
                int d = GetWindowTextLengthW(st->descEdit);
                std::wstring ds(d, L'\0');
                if (d) GetWindowTextW(st->descEdit, ds.data(), d + 1);
                *st->name = nm;
                *st->desc = ds;
                st->ok = true;
                st->done = true;
                return 0;
            }
            if (id == IDCANCEL && st) {
                st->done = true;
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (st) st->done = true;
            return 0;
        case WM_DRAWITEM: {
            // Dark mode: flat owner-drawn OK/Cancel (the themed button border
            // reads bright white otherwise). Light mode uses standard buttons.
            auto* di = reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if (st && st->theme && st->theme->dark &&
                (di->CtlID == IDOK || di->CtlID == IDCANCEL)) {
                HDC dc = di->hDC;
                RECT r = di->rcItem;
                bool pressed = (di->itemState & ODS_SELECTED) != 0;
                bool isDef = (di->CtlID == IDOK);
                const Theme& t = *st->theme;
                int rad = (r.bottom - r.top) / 4;
                FillRect(dc, &r, st->bg);  // blend the rounded corners into the dialog
                if (isDef) {
                    draw::FillRound(dc, r, rad, draw::CR(pressed ? t.accentWeak : t.accent));
                    SetTextColor(dc, draw::CR(pressed ? t.accent : t.onAccent));
                } else {
                    draw::FillRound(dc, r, rad, draw::CR(pressed ? t.hover : t.chromeSoft));
                    draw::FrameRound(dc, r, rad, draw::CR(t.borderStrong), 1);
                    SetTextColor(dc, draw::CR(t.chromeText));
                }
                wchar_t txt[32] = L"";
                GetWindowTextW(di->hwndItem, txt, 32);
                HGDIOBJ of = SelectObject(dc, st->font ? st->font : GetStockObject(DEFAULT_GUI_FONT));
                SetBkMode(dc, TRANSPARENT);
                DrawTextW(dc, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                SelectObject(dc, of);
                return TRUE;
            }
            break;
        }
        case WM_ERASEBKGND:
            // This is a plain WS_POPUP window (not a managed dialog), so we must
            // paint our own client background — otherwise it stays default-light
            // even in dark mode. The controls colour themselves via WM_CTLCOLOR*.
            if (st && st->bg) {
                HDC dc = (HDC)w;
                RECT rc;
                GetClientRect(h, &rc);
                FillRect(dc, &rc, st->bg);
                // In dark mode the edits drop WS_EX_CLIENTEDGE (its unthemed 3D
                // frame draws bright white), so stroke a subtle border ourselves.
                if (st->theme && st->theme->dark) {
                    HPEN pen = CreatePen(PS_SOLID, 1, draw::CR(st->theme->borderStrong));
                    HGDIOBJ op = SelectObject(dc, pen);
                    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    for (HWND e : {st->nameEdit, st->descEdit}) {
                        if (!e) continue;
                        RECT er;
                        GetWindowRect(e, &er);
                        POINT tl{er.left, er.top}, br{er.right, er.bottom};
                        ScreenToClient(h, &tl);
                        ScreenToClient(h, &br);
                        Rectangle(dc, tl.x - 1, tl.y - 1, br.x + 1, br.y + 1);
                    }
                    SelectObject(dc, ob);
                    SelectObject(dc, op);
                    DeleteObject(pen);
                }
                return 1;
            }
            break;
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            if (st && st->theme) {
                HDC dc = (HDC)w;
                bool dim = (st->context && (HWND)l == st->context) || (st->context2 && (HWND)l == st->context2);
                SetTextColor(dc, draw::CR(dim ? st->theme->faint : st->theme->text));
                SetBkColor(dc, draw::CR(st->theme->panelBg));
                return (LRESULT)st->bg;
            }
            break;
        }
    }
    return DefWindowProcW(h, m, w, l);
}

}  // namespace

bool PromptBookmark(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                    std::wstring& name, std::wstring& description) {
    return PromptTwoFields(hinst, owner, theme, title, L"Name", L"Description", nullptr, name,
                           description);
}

namespace {
struct PromptOpts {
    const wchar_t* label1;
    const wchar_t* label2;
    const wchar_t* hint = nullptr;     // shrinks field 2 to one line + wraps this below it
    const std::wstring* context = nullptr;  // dim strip above field 1 (PromptNote)
    int width = 360;                   // dialog width, 96-dpi px
    int descHeight = 110;              // multi-line field 2 height, 96-dpi px
    bool ctrlEnterAccepts = false;
};
bool Prompt(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
            const PromptOpts& o, std::wstring& name, std::wstring& description);
}  // namespace

bool PromptTwoFields(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                     const wchar_t* label1, const wchar_t* label2, const wchar_t* hint,
                     std::wstring& name, std::wstring& description) {
    PromptOpts o{label1, label2, hint};
    return Prompt(hinst, owner, theme, title, o, name, description);
}

bool PromptNote(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                const std::wstring& context, std::wstring& text, std::wstring& details) {
    PromptOpts o{L"Note", L"Details (optional) — Ctrl+Enter saves"};
    o.context = context.empty() ? nullptr : &context;
    o.width = 480;
    o.descHeight = 150;
    o.ctrlEnterAccepts = true;
    return Prompt(hinst, owner, theme, title, o, text, details);
}

namespace {
bool Prompt(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
            const PromptOpts& o, std::wstring& name, std::wstring& description) {
    const wchar_t* label1 = o.label1;
    const wchar_t* label2 = o.label2;
    const wchar_t* hint = o.hint;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DlgProc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);
        registered = true;
    }

    int dpi = (int)GetDpiForWindow(owner ? owner : GetDesktopWindow());
    if (dpi <= 0) dpi = 96;
    auto S = [dpi](int v) { return MulDiv(v, dpi, 96); };

    // Vertical layout (96-dpi px): optional context strip, then label/field 1,
    // label/field 2 (+hint), then the buttons.
    const int ctxH = o.context ? 34 : 0;
    const int descH96 = hint ? 24 : o.descHeight;
    const int y1 = 10 + ctxH;                       // label 1
    const int y2 = y1 + 52;                         // label 2
    const int yDesc = y2 + 18;
    const int yBtn = hint ? yDesc + 120 : yDesc + descH96 + 10;
    const int fw = o.width - 24;                    // field width
    int w = S(o.width), h = S(yBtn + 28 + 12) + GetSystemMetricsForDpi(SM_CYCAPTION, dpi) +
                            2 * GetSystemMetricsForDpi(SM_CYFIXEDFRAME, dpi);
    RECT orc{};
    if (owner) GetWindowRect(owner, &orc);
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &orc, 0);
    int x = orc.left + ((orc.right - orc.left) - w) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - h) / 2;

    DlgState st;
    st.name = &name;
    st.desc = &description;
    st.theme = &theme;
    st.bg = CreateSolidBrush(draw::CR(theme.panelBg));

    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, kClass, title,
                               WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y, w, h, owner, nullptr,
                               hinst, nullptr);
    if (!dlg) {
        DeleteObject(st.bg);
        return false;
    }
    SetWindowLongPtrW(dlg, GWLP_USERDATA, (LONG_PTR)&st);

    // Dark title bar (matches the main window) when the app is in dark mode.
    BOOL darkTitle = theme.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(dlg, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &darkTitle,
                          sizeof(darkTitle));

    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    LOGFONTW lf = {};
    GetObjectW(font, sizeof(lf), &lf);
    lf.lfHeight = -MulDiv(9, dpi, 72);
    HFONT uiFont = CreateFontIndirectW(&lf);

    auto mkStatic = [&](const wchar_t* t, int cy) {
        HWND s = CreateWindowExW(0, L"STATIC", t, WS_CHILD | WS_VISIBLE, S(12), cy, S(fw), S(16),
                                 dlg, nullptr, hinst, nullptr);
        SendMessageW(s, WM_SETFONT, (WPARAM)uiFont, TRUE);
        return s;
    };

    // Light mode keeps the standard sunken client edge; dark mode drops it (the
    // unthemed 3D frame is bright white) and gets a subtle border in WM_ERASEBKGND.
    const DWORD editEx = theme.dark ? 0u : WS_EX_CLIENTEDGE;

    if (o.context) {
        // Two single-line statics (an ellipsizing static ignores line breaks):
        // the text before the first newline, then the rest.
        size_t nl = o.context->find(L'\n');
        std::wstring l1 = o.context->substr(0, nl), l2 = nl == std::wstring::npos ? L"" : o.context->substr(nl + 1);
        while (!l1.empty() && l1.back() == L'\r') l1.pop_back();
        auto mkCtx = [&](const std::wstring& t, int cy) {
            HWND s = CreateWindowExW(0, L"STATIC", t.c_str(),
                                     WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_ENDELLIPSIS, S(12),
                                     cy, S(fw), S(15), dlg, nullptr, hinst, nullptr);
            SendMessageW(s, WM_SETFONT, (WPARAM)uiFont, TRUE);
            return s;
        };
        st.context = mkCtx(l1, S(6));
        if (!l2.empty()) st.context2 = mkCtx(l2, S(21));
    }
    mkStatic(label1, S(y1));
    st.nameEdit = CreateWindowExW(editEx, L"EDIT", name.c_str(),
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, S(12),
                                  S(y1 + 18), S(fw), S(24), dlg, (HMENU)(INT_PTR)IDC_NAME, hinst,
                                  nullptr);
    SendMessageW(st.nameEdit, WM_SETFONT, (WPARAM)uiFont, TRUE);

    mkStatic(label2, S(y2));
    // With a hint the second field shrinks to a single line and the hint text
    // wraps in the freed space (the extraction-rule editor); without one the
    // field keeps its multi-line height (bookmark/note descriptions).
    int descH = S(descH96);
    st.descEdit = CreateWindowExW(
        editEx, L"EDIT", description.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL |
            ES_WANTRETURN,
        S(12), S(yDesc), S(fw), descH, dlg, (HMENU)(INT_PTR)IDC_DESC, hinst, nullptr);
    SendMessageW(st.descEdit, WM_SETFONT, (WPARAM)uiFont, TRUE);
    if (hint) {
        HWND hs = CreateWindowExW(0, L"STATIC", hint, WS_CHILD | WS_VISIBLE, S(12), S(yDesc + 30),
                                  S(fw), S(84), dlg, nullptr, hinst, nullptr);
        SendMessageW(hs, WM_SETFONT, (WPARAM)uiFont, TRUE);
    }

    st.font = uiFont;  // used by the dark owner-drawn buttons
    // Dark mode owner-draws the buttons (flat, theme colors); light keeps standard.
    const DWORD btnOwner = theme.dark ? BS_OWNERDRAW : 0u;

    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON | btnOwner,
                              S(o.width - 184), S(yBtn), S(80), S(28), dlg, (HMENU)(INT_PTR)IDOK, hinst,
                              nullptr);
    SendMessageW(ok, WM_SETFONT, (WPARAM)uiFont, TRUE);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | btnOwner, S(o.width - 96), S(yBtn),
                                  S(80), S(28), dlg, (HMENU)(INT_PTR)IDCANCEL, hinst, nullptr);
    SendMessageW(cancel, WM_SETFONT, (WPARAM)uiFont, TRUE);

    // Dark-mode control theming: gives the edits dark scrollbars and the buttons
    // a dark fill on Win10/11 (light mode keeps the standard Explorer theme).
    const wchar_t* ctlTheme = theme.dark ? L"DarkMode_Explorer" : L"Explorer";
    for (HWND c : {st.nameEdit, st.descEdit, ok, cancel}) SetWindowTheme(c, ctlTheme, nullptr);

    ShowWindow(dlg, SW_SHOW);
    SetFocus(st.nameEdit);
    SendMessageW(st.nameEdit, EM_SETSEL, 0, -1);

    if (owner) EnableWindow(owner, FALSE);
    MSG msg;
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
            st.done = true;
            break;
        }
        // Enter in the single-line name field accepts; the multiline desc keeps
        // it (unless a hint shrank the field to a single line — then Enter
        // accepts from anywhere).
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN &&
            (hint != nullptr || GetFocus() != st.descEdit ||
             (o.ctrlEnterAccepts && (GetKeyState(VK_CONTROL) & 0x8000)))) {
            SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, 0), 0);
            continue;
        }
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (owner) EnableWindow(owner, TRUE);
    DestroyWindow(dlg);
    DeleteObject(uiFont);
    DeleteObject(st.bg);
    if (owner) SetForegroundWindow(owner);
    return st.ok;
}
}  // namespace

}  // namespace lv
