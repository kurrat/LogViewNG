#include "app/CommandPalette.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cwctype>

#include "app/DrawUtil.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGCommandPalette";
constexpr int IDC_EDIT = 2501;

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = (wchar_t)std::towlower(c);
    return s;
}

std::vector<std::wstring> Words(const std::wstring& s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (c == L' ' || c == L'\t') {
            if (!cur.empty()) out.push_back(std::move(cur)), cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}
}  // namespace

CommandPalette::~CommandPalette() {
    if (font_) DeleteObject(font_);
    if (editFont_) DeleteObject(editFont_);
    if (editBg_) DeleteObject(editBg_);
}

void CommandPalette::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &CommandPalette::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND CommandPalette::Create(HINSTANCE hinst, HWND owner) {
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, L"", WS_POPUP, 0, 0, 10, 10,
                            owner, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10,
                            hwnd_, (HMENU)(INT_PTR)IDC_EDIT, hinst, nullptr);
    SendMessageW(edit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
    SendMessageW(edit_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Type a command…");
    SetWindowSubclass(edit_, &CommandPalette::EditSubclass, 1, (DWORD_PTR)this);
    ApplyTheme();
    return hwnd_;
}

void CommandPalette::BuildFonts() {
    auto mk = [&](int px) {
        return CreateFontW(-S(px), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    };
    if (font_) DeleteObject(font_);
    if (editFont_) DeleteObject(editFont_);
    font_ = mk(13);
    editFont_ = mk(15);
}

void CommandPalette::OnDpiChanged(int dpi) {
    dpi_ = dpi > 0 ? dpi : 96;
    BuildFonts();
    if (edit_) SendMessageW(edit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
}

void CommandPalette::ApplyTheme() {
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    if (hwnd_) InvalidateRect(hwnd_, nullptr, TRUE);
}

void CommandPalette::Show(const RECT& ownerRect, std::vector<Item> items) {
    items_ = std::move(items);
    int W = S(520);
    int H = listTop() + maxRows() * rowH() + S(10);
    int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - W) / 2;
    int y = ownerRect.top + S(70);
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, W, H, SWP_NOACTIVATE);
    MoveWindow(edit_, S(14), S(12) + S(5), W - S(28), S(20), TRUE);
    SetWindowTextW(edit_, L"");
    sel_ = 0;
    scroll_ = 0;
    hover_ = -1;
    Refilter();
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(edit_);
}

void CommandPalette::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) ShowWindow(hwnd_, SW_HIDE);
}

bool CommandPalette::visible() const { return hwnd_ && IsWindowVisible(hwnd_); }

void CommandPalette::Refilter() {
    wchar_t buf[256] = L"";
    GetWindowTextW(edit_, buf, 256);
    std::vector<std::wstring> q = Words(Lower(buf));
    std::vector<std::pair<int, int>> scored;  // (rank, index): 0 = every word starts a label word
    for (size_t i = 0; i < items_.size(); ++i) {
        std::wstring lab = Lower(items_[i].label);
        bool all = true, prefixAll = true;
        for (const std::wstring& w : q) {
            size_t p = lab.find(w);
            if (p == std::wstring::npos) { all = false; break; }
            bool wordStart = false;
            for (; p != std::wstring::npos; p = lab.find(w, p + 1))
                if (p == 0 || !std::iswalnum(lab[p - 1])) { wordStart = true; break; }
            prefixAll &= wordStart;
        }
        if (all) scored.emplace_back(prefixAll ? 0 : 1, (int)i);
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const auto& a, const auto& b) { return a.first < b.first; });
    filtered_.clear();
    for (auto& s : scored) filtered_.push_back(s.second);
    sel_ = filtered_.empty() ? -1 : 0;
    scroll_ = 0;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CommandPalette::Move(int delta) {
    if (filtered_.empty()) return;
    sel_ = std::clamp(sel_ + delta, 0, (int)filtered_.size() - 1);
    if (sel_ < scroll_) scroll_ = sel_;
    if (sel_ >= scroll_ + maxRows()) scroll_ = sel_ - maxRows() + 1;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void CommandPalette::Run(int fi) {
    if (fi < 0 || fi >= (int)filtered_.size()) return;
    int id = items_[(size_t)filtered_[(size_t)fi]].id;
    Hide();
    if (onRun) onRun(id);
}

int CommandPalette::rowAt(int y) const {
    if (y < listTop()) return -1;
    int i = scroll_ + (y - listTop()) / rowH();
    return (i >= 0 && i < (int)filtered_.size() && i < scroll_ + maxRows()) ? i : -1;
}

LRESULT CALLBACK CommandPalette::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    CommandPalette* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<CommandPalette*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<CommandPalette*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT CommandPalette::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            Paint(mem);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_COMMAND:
            if (LOWORD(w) == IDC_EDIT && HIWORD(w) == EN_CHANGE) Refilter();
            return 0;
        case WM_MOUSEMOVE: {
            int r = rowAt(GET_Y_LPARAM(l));
            if (r != hover_) { hover_ = r; InvalidateRect(hwnd_, nullptr, FALSE); }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            int r = rowAt(GET_Y_LPARAM(l));
            if (r >= 0) Run(r);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            int d = -GET_WHEEL_DELTA_WPARAM(w) / WHEEL_DELTA * 3;
            int mx = std::max(0, (int)filtered_.size() - maxRows());
            scroll_ = std::clamp(scroll_ + d, 0, mx);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(theme_.chromeSoft));
            SetTextColor(dc, CR(theme_.chromeText));
            return (LRESULT)editBg_;
        }
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE) Hide();
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, w, l);
}

LRESULT CALLBACK CommandPalette::EditSubclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR,
                                              DWORD_PTR ref) {
    auto* self = reinterpret_cast<CommandPalette*>(ref);
    switch (msg) {
        case WM_KEYDOWN:
            if (w == VK_DOWN) { self->Move(1); return 0; }
            if (w == VK_UP) { self->Move(-1); return 0; }
            if (w == VK_NEXT) { self->Move(self->maxRows()); return 0; }
            if (w == VK_PRIOR) { self->Move(-self->maxRows()); return 0; }
            break;
        case WM_CHAR:
            if (w == VK_RETURN) { self->Run(self->sel_); return 0; }
            if (w == VK_ESCAPE) { self->Hide(); return 0; }
            break;
        case WM_GETDLGCODE:
            return DefSubclassProc(hwnd, msg, w, l) | DLGC_WANTALLKEYS;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

void CommandPalette::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    draw::FrameRound(hdc, RECT{0, 0, rc.right, rc.bottom}, S(2), CR(theme_.borderStrong), 1);
    // Field frame.
    RECT fr{S(8), S(12), rc.right - S(8), S(12) + S(28)};
    draw::FillRound(hdc, fr, S(6), CR(theme_.chromeSoft));
    draw::FrameRound(hdc, fr, S(6), CR(theme_.accent), 1);

    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);
    if (filtered_.empty()) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r{S(16), listTop(), rc.right - S(16), listTop() + rowH()};
        DrawTextW(hdc, L"No matching command", -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    int y = listTop();
    for (int i = scroll_; i < (int)filtered_.size() && i < scroll_ + maxRows(); ++i, y += rowH()) {
        const Item& it = items_[(size_t)filtered_[(size_t)i]];
        RECT row{S(6), y, rc.right - S(6), y + rowH()};
        if (i == sel_) draw::FillRound(hdc, row, S(6), CR(theme_.accentWeak));
        else if (i == hover_) draw::FillRound(hdc, row, S(6), CR(theme_.hover));
        RECT hr{S(16), y, rc.right - S(16), y + rowH()};
        int hintW = 0;
        if (!it.hint.empty()) {
            SIZE sz{};
            GetTextExtentPoint32W(hdc, it.hint.c_str(), (int)it.hint.size(), &sz);
            hintW = sz.cx + S(12);
            SetTextColor(hdc, CR(theme_.muted));
            DrawTextW(hdc, it.hint.c_str(), -1, &hr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        RECT lr{S(16), y, rc.right - S(16) - hintW, y + rowH()};
        SetTextColor(hdc, CR(theme_.chromeText));
        DrawTextW(hdc, it.label.c_str(), -1, &lr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(hdc, of);
}

}  // namespace lv
