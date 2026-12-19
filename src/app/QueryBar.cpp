#include "app/QueryBar.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>

#include "app/BookmarkDialog.h"
#include "app/DrawUtil.h"

namespace lv {

using draw::CR;
using draw::FillRound;
using draw::FrameRound;
using draw::ToUtf8;
using draw::Widen;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGQueryBar";
constexpr wchar_t kRegKey[] = L"Software\\LogViewNG";
constexpr wchar_t kPresetValue[] = L"QueryPresets";
constexpr int IDC_EDIT_BASE = 3400;

const wchar_t* OpLabel(QueryOp op) {
    switch (op) {
        case QueryOp::Regex: return L"regex";
        case QueryOp::Glob:  return L"glob";
        case QueryOp::Thread: return L"thread";
        case QueryOp::Tag:   return L"tag";
        default:             return L"contains";
    }
}

// Placeholder for a row's text field: field conditions take name lists.
const wchar_t* OpCue(QueryOp op) {
    switch (op) {
        case QueryOp::Thread: return L"thread names, comma-separated (glob ok: GIO*, 8180)";
        case QueryOp::Tag:    return L"tag names, comma-separated (e.g. ERROR, WARNING)";
        default:              return L"text this condition looks for\x2026";
    }
}

QueryOp OpFromInt(int op) {
    switch (op) {
        case 1: return QueryOp::Regex;
        case 2: return QueryOp::Glob;
        case 3: return QueryOp::Thread;
        case 4: return QueryOp::Tag;
        default: return QueryOp::Contains;
    }
}

// ---- preset (de)serialization ------------------------------------------------
// One REG_MULTI_SZ entry per preset: name \x1F all|any { \x1E op;neg;cs;text }.
// \x1E/\x1F are control chars that never appear in typed search text.

std::wstring SerializePreset(const std::wstring& name, const QuerySpec& spec) {
    std::wstring s = name;
    s += L'\x1F';
    s += spec.anyMode ? L"any" : L"all";
    for (const QueryCond& c : spec.conds) {
        s += L'\x1E';
        s += std::to_wstring((int)c.op);
        s += L';';
        s += c.negate ? L'1' : L'0';
        s += L';';
        s += c.caseSensitive ? L'1' : L'0';
        s += L';';
        s += Widen(c.text);
    }
    return s;
}

bool ParsePreset(const std::wstring& entry, std::wstring& name, QuerySpec& spec) {
    size_t bar = entry.find(L'\x1F');
    if (bar == std::wstring::npos) return false;
    name = entry.substr(0, bar);
    spec = QuerySpec{};
    size_t pos = bar + 1;
    size_t rec = entry.find(L'\x1E', pos);
    std::wstring mode = entry.substr(pos, (rec == std::wstring::npos ? entry.size() : rec) - pos);
    spec.anyMode = (mode == L"any");
    while (rec != std::wstring::npos) {
        size_t start = rec + 1;
        rec = entry.find(L'\x1E', start);
        std::wstring f = entry.substr(start, (rec == std::wstring::npos ? entry.size() : rec) - start);
        // op;neg;cs;text
        size_t p1 = f.find(L';');
        size_t p2 = (p1 == std::wstring::npos) ? std::wstring::npos : f.find(L';', p1 + 1);
        size_t p3 = (p2 == std::wstring::npos) ? std::wstring::npos : f.find(L';', p2 + 1);
        if (p3 == std::wstring::npos) continue;
        QueryCond c;
        int op = _wtoi(f.substr(0, p1).c_str());
        c.op = OpFromInt(op);
        c.negate = f[p1 + 1] == L'1';
        c.caseSensitive = f[p2 + 1] == L'1';
        c.text = ToUtf8(f.substr(p3 + 1));
        spec.conds.push_back(std::move(c));
    }
    return !spec.conds.empty();
}

std::vector<std::wstring> ReadPresets() {
    std::vector<std::wstring> out;
    DWORD cb = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, kPresetValue, RRF_RT_REG_MULTI_SZ, nullptr,
                     nullptr, &cb) != ERROR_SUCCESS || cb < sizeof(wchar_t))
        return out;
    std::vector<wchar_t> data(cb / sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, kPresetValue, RRF_RT_REG_MULTI_SZ, nullptr,
                     data.data(), &cb) != ERROR_SUCCESS)
        return out;
    for (const wchar_t* p = data.data(); *p; p += wcslen(p) + 1) out.push_back(p);
    return out;
}

void WritePresets(const std::vector<std::wstring>& v) {
    std::wstring blob;
    for (const std::wstring& s : v) {
        blob += s;
        blob.push_back(L'\0');
    }
    blob.push_back(L'\0');
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, kPresetValue, REG_MULTI_SZ, blob.data(),
                    (DWORD)(blob.size() * sizeof(wchar_t)));
}
}  // namespace

void QueryBar::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &QueryBar::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND QueryBar::Create(HINSTANCE hinst, HWND parent) {
    hinst_ = hinst;
    container_ = CreateWindowExW(0, kClass, L"", WS_CHILD | WS_CLIPCHILDREN,
                                 0, 0, 100, 100, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(container_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildFonts();
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    AddRow();  // start with one empty condition
    return container_;
}

void QueryBar::BuildFonts() {
    auto mk = [&](int px, int weight, const wchar_t* face) {
        return CreateFontW(-S(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, face);
    };
    if (uiFont_) DeleteObject(uiFont_);
    if (uiBold_) DeleteObject(uiBold_);
    if (chipFont_) DeleteObject(chipFont_);
    uiFont_ = mk(13, FW_NORMAL, L"Segoe UI");
    uiBold_ = mk(13, FW_SEMIBOLD, L"Segoe UI");
    chipFont_ = mk(11, FW_BOLD, L"Consolas");
    for (const Row& r : rows_)
        if (r.edit) SendMessageW(r.edit, WM_SETFONT, (WPARAM)uiFont_, TRUE);
}

void QueryBar::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    BuildFonts();
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
}

void QueryBar::ApplyTheme(bool dark) {
    (void)dark;
    if (editBg_) DeleteObject(editBg_);
    editBg_ = CreateSolidBrush(CR(theme_.chromeSoft));
    for (const Row& r : rows_)
        if (r.edit) InvalidateRect(r.edit, nullptr, TRUE);
    InvalidateRect(container_, nullptr, FALSE);
}

int QueryBar::desiredHeight() const {
    return S(30) + (int)rows_.size() * S(32) + S(36) + 1;  // header + rows + footer + border
}

void QueryBar::SetBounds(int x, int y, int w, int h) {
    MoveWindow(container_, x, y, w, h, TRUE);
    Layout();
}

void QueryBar::FocusFirst() {
    if (!rows_.empty() && rows_.front().edit) {
        SetFocus(rows_.front().edit);
        SendMessageW(rows_.front().edit, EM_SETSEL, 0, -1);
    }
}

QuerySpec QueryBar::spec() const {
    QuerySpec q;
    q.anyMode = anyMode_;
    for (const Row& r : rows_) {
        int n = GetWindowTextLengthW(r.edit);
        if (n <= 0) continue;
        std::wstring w((size_t)n, L'\0');
        GetWindowTextW(r.edit, w.data(), n + 1);
        QueryCond c;
        c.op = r.op;
        c.negate = r.negate;
        c.caseSensitive = r.cs;
        c.text = ToUtf8(w);
        q.conds.push_back(std::move(c));
    }
    return q;
}

bool QueryBar::hasConditions() const {
    for (const Row& r : rows_)
        if (GetWindowTextLengthW(r.edit) > 0) return true;
    return false;
}

void QueryBar::seedIfEmpty(const std::string& text, SearchMode mode, bool caseSensitive) {
    if (text.empty() || hasConditions() || rows_.empty()) return;
    Row& r = rows_.front();
    r.op = (mode == SearchMode::Glob) ? QueryOp::Glob : QueryOp::Regex;
    r.cs = caseSensitive;
    SetWindowTextW(r.edit, Widen(text).c_str());
    InvalidateRect(container_, nullptr, FALSE);
}

void QueryBar::AddRow(const QueryCond* init) {
    Row r;
    if (init) {
        r.op = init->op;
        r.negate = init->negate;
        r.cs = init->caseSensitive;
    }
    r.edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10,
                             container_, (HMENU)(INT_PTR)(IDC_EDIT_BASE + (int)rows_.size()),
                             hinst_, nullptr);
    SendMessageW(r.edit, WM_SETFONT, (WPARAM)uiFont_, TRUE);
    SendMessageW(r.edit, EM_SETCUEBANNER, TRUE, (LPARAM)OpCue(r.op));
    SetWindowSubclass(r.edit, &QueryBar::EditSubclass, 1, (DWORD_PTR)this);
    if (init) SetWindowTextW(r.edit, Widen(init->text).c_str());
    rows_.push_back(r);
}

void QueryBar::RemoveRow(int i) {
    if (i < 0 || i >= (int)rows_.size()) return;
    if (rows_.size() == 1) {  // last row: just clear it instead of leaving nothing
        SetWindowTextW(rows_[0].edit, L"");
        rows_[0].op = QueryOp::Contains;
        rows_[0].negate = rows_[0].cs = false;
        SendMessageW(rows_[0].edit, EM_SETCUEBANNER, TRUE, (LPARAM)OpCue(QueryOp::Contains));
        InvalidateRect(container_, nullptr, FALSE);
        return;
    }
    DestroyWindow(rows_[i].edit);
    rows_.erase(rows_.begin() + i);
    RowsChanged();
}

void QueryBar::ClearRows() {
    for (Row& r : rows_) DestroyWindow(r.edit);
    rows_.clear();
}

void QueryBar::LoadSpec(const QuerySpec& spec) {
    ClearRows();
    anyMode_ = spec.anyMode;
    for (const QueryCond& c : spec.conds) AddRow(&c);
    if (rows_.empty()) AddRow();
    RowsChanged();
}

void QueryBar::RowsChanged() {
    Layout();
    InvalidateRect(container_, nullptr, FALSE);
    if (onLayoutChanged) onLayoutChanged();  // height changed -> host re-lays out
}

// All hit rectangles for the current size. Text-button widths are measured so
// labels never clip.
QueryBar::Zones QueryBar::zones() const {
    Zones z;
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right;
    HDC dc = GetDC(container_);
    HGDIOBJ of = SelectObject(dc, uiFont_);
    auto tw = [&](const wchar_t* s) {
        SIZE sz{};
        GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
        return (int)sz.cx;
    };

    // Header row.
    int hy0 = S(3), hy1 = S(27);
    int x = S(10) + tw(L"Advanced search") + S(12);
    const wchar_t* modeLbl = anyMode_ ? L"match ANY condition \x25BE" : L"match ALL conditions \x25BE";
    z.mode = RECT{x, hy0, x + tw(modeLbl) + S(20), hy1};
    int right = W - S(8);
    z.close = RECT{right - S(24), hy0, right, hy1};
    right = z.close.left - S(10);
    int saveW = tw(L"Save preset\x2026") + S(20);
    z.save = RECT{right - saveW, hy0, right, hy1};
    right = z.save.left - S(6);
    int preW = tw(L"Presets \x25BE") + S(20);
    z.presets = RECT{right - preW, hy0, right, hy1};

    // Condition rows.
    int n = (int)rows_.size();
    z.op.resize(n);
    z.non.resize(n);
    z.cs.resize(n);
    z.del.resize(n);
    for (int i = 0; i < n; ++i) {
        int top = S(30) + i * S(32);
        int cy0 = top + S(4), cy1 = top + S(28);
        int cx = S(24);
        z.op[i] = RECT{cx, cy0, cx + S(96), cy1};
        cx = z.op[i].right + S(6);
        z.non[i] = RECT{cx, cy0, cx + S(42), cy1};
        int dx = W - S(10);
        z.del[i] = RECT{dx - S(22), cy0, dx, cy1};
        dx = z.del[i].left - S(8);
        z.cs[i] = RECT{dx - S(30), cy0, dx, cy1};
    }

    // Footer row.
    int fy = S(30) + n * S(32);
    int fy0 = fy + S(4), fy1 = fy + S(30);
    z.add = RECT{S(24), fy0, S(24) + tw(L"\xFF0B Add condition") + S(20), fy1};
    int bx = W - S(10);
    auto btn = [&](const wchar_t* label) {
        int w = tw(label) + S(22);
        RECT r{bx - w, fy0, bx, fy1};
        bx = r.left - S(6);
        return r;
    };
    z.filter = btn(L"Filter view");
    z.findFiles = btn(L"Find in files");
    z.findAll = btn(L"Find all");
    z.find = btn(L"Find next");

    SelectObject(dc, of);
    ReleaseDC(container_, dc);
    return z;
}

void QueryBar::Layout() {
    Zones z = zones();
    for (size_t i = 0; i < rows_.size(); ++i) {
        const RECT& nn = z.non[i];
        const RECT& cs = z.cs[i];
        int left = nn.right + S(8);
        int right = cs.left - S(8);
        if (right < left + S(40)) right = left + S(40);
        MoveWindow(rows_[i].edit, left, nn.top + S(2), right - left, nn.bottom - nn.top - S(4),
                   TRUE);
    }
}

LRESULT CALLBACK QueryBar::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    QueryBar* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<QueryBar*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->container_ = hwnd;
    } else {
        self = reinterpret_cast<QueryBar*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT CALLBACK QueryBar::EditSubclass(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR,
                                        DWORD_PTR ref) {
    auto* self = reinterpret_cast<QueryBar*>(ref);
    switch (msg) {
        case WM_CHAR:
            if (w == VK_RETURN) {  // Enter -> find next with the whole query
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
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT QueryBar::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
        case WM_LBUTTONDOWN:
            OnClick(HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l)));
            return 0;
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, container_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            HitId h = HitTest(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            if (!(h == hover_)) {
                hover_ = h;
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_.what != H::None) {
                hover_ = HitId{};
                InvalidateRect(container_, nullptr, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(container_, &p);
                if (HitTest(p.x, p.y).what != H::None) {
                    SetCursor(LoadCursor(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            return DefWindowProcW(container_, msg, w, l);
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)w;
            SetBkColor(dc, CR(theme_.chromeSoft));
            SetTextColor(dc, CR(theme_.chromeText));
            return (LRESULT)editBg_;
        }
        default:
            return DefWindowProcW(container_, msg, w, l);
    }
}

QueryBar::HitId QueryBar::HitTest(int x, int y) const {
    Zones z = zones();
    POINT p{x, y};
    auto in = [&](const RECT& r) { return PtInRect(&r, p) != 0; };
    if (in(z.mode)) return {H::Mode, -1};
    if (in(z.presets)) return {H::Presets, -1};
    if (in(z.save)) return {H::Save, -1};
    if (in(z.close)) return {H::Close, -1};
    if (in(z.add)) return {H::Add, -1};
    if (in(z.find)) return {H::Find, -1};
    if (in(z.findAll)) return {H::FindAll, -1};
    if (in(z.findFiles)) return {H::FindFiles, -1};
    if (in(z.filter)) return {H::Filter, -1};
    for (int i = 0; i < (int)rows_.size(); ++i) {
        if (in(z.op[i])) return {H::Op, i};
        if (in(z.non[i])) return {H::Not, i};
        if (in(z.cs[i])) return {H::Cs, i};
        if (in(z.del[i])) return {H::Del, i};
    }
    return {};
}

void QueryBar::OnClick(const HitId& h) {
    switch (h.what) {
        case H::Mode:      ShowModeMenu(); break;
        case H::Presets:   ShowPresetsMenu(); break;
        case H::Save:      SavePreset(); break;
        case H::Close:     if (onClose) onClose(); break;
        case H::Add:       AddRow(); RowsChanged(); break;
        case H::Find:      if (onFind) onFind(true); break;
        case H::FindAll:   if (onFindAll) onFindAll(); break;
        case H::FindFiles: if (onFindInFiles) onFindInFiles(); break;
        case H::Filter:    if (onApplyFilter) onApplyFilter(); break;
        case H::Op:        ShowOpMenu(h.row); break;
        case H::Not:
            rows_[h.row].negate = !rows_[h.row].negate;
            InvalidateRect(container_, nullptr, FALSE);
            break;
        case H::Cs:
            rows_[h.row].cs = !rows_[h.row].cs;
            InvalidateRect(container_, nullptr, FALSE);
            break;
        case H::Del:       RemoveRow(h.row); break;
        default: break;
    }
}

void QueryBar::ShowModeMenu() {
    Zones z = zones();
    POINT p{z.mode.left, z.mode.bottom + S(2)};
    ClientToScreen(container_, &p);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (!anyMode_ ? MF_CHECKED : 0), 1,
                L"ALL conditions must match  (AND)");
    AppendMenuW(m, MF_STRING | (anyMode_ ? MF_CHECKED : 0), 2,
                L"ANY condition may match  (OR)");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0,
                                  container_, nullptr);
    DestroyMenu(m);
    if (cmd == 1) anyMode_ = false;
    else if (cmd == 2) anyMode_ = true;
    InvalidateRect(container_, nullptr, FALSE);
}

void QueryBar::ShowOpMenu(int row) {
    if (row < 0 || row >= (int)rows_.size()) return;
    Zones z = zones();
    POINT p{z.op[row].left, z.op[row].bottom + S(2)};
    ClientToScreen(container_, &p);
    HMENU m = CreatePopupMenu();
    QueryOp cur = rows_[row].op;
    AppendMenuW(m, MF_STRING | (cur == QueryOp::Contains ? MF_CHECKED : 0), 1,
                L"contains text");
    AppendMenuW(m, MF_STRING | (cur == QueryOp::Regex ? MF_CHECKED : 0), 2,
                L"matches regular expression");
    AppendMenuW(m, MF_STRING | (cur == QueryOp::Glob ? MF_CHECKED : 0), 3,
                L"matches glob pattern  (* and ?)");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (cur == QueryOp::Thread ? MF_CHECKED : 0), 4,
                L"thread is one of\x2026  (names, comma-separated)");
    AppendMenuW(m, MF_STRING | (cur == QueryOp::Tag ? MF_CHECKED : 0), 5,
                L"has tag\x2026  (names, comma-separated)");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0,
                                  container_, nullptr);
    DestroyMenu(m);
    if (cmd == 1) rows_[row].op = QueryOp::Contains;
    else if (cmd == 2) rows_[row].op = QueryOp::Regex;
    else if (cmd == 3) rows_[row].op = QueryOp::Glob;
    else if (cmd == 4) rows_[row].op = QueryOp::Thread;
    else if (cmd == 5) rows_[row].op = QueryOp::Tag;
    SendMessageW(rows_[row].edit, EM_SETCUEBANNER, TRUE, (LPARAM)OpCue(rows_[row].op));
    InvalidateRect(container_, nullptr, FALSE);
}

void QueryBar::ShowPresetsMenu() {
    std::vector<std::wstring> entries = ReadPresets();
    Zones z = zones();
    POINT p{z.presets.left, z.presets.bottom + S(2)};
    ClientToScreen(container_, &p);

    HMENU m = CreatePopupMenu();
    std::vector<std::pair<std::wstring, QuerySpec>> parsed;
    for (const std::wstring& e : entries) {
        std::wstring name;
        QuerySpec spec;
        if (ParsePreset(e, name, spec)) parsed.emplace_back(name, std::move(spec));
    }
    for (size_t i = 0; i < parsed.size(); ++i)
        AppendMenuW(m, MF_STRING, 100 + (UINT)i, parsed[i].first.c_str());
    if (parsed.empty())
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(no presets yet — use Save preset…)");
    if (!parsed.empty()) {
        HMENU del = CreatePopupMenu();
        for (size_t i = 0; i < parsed.size(); ++i)
            AppendMenuW(del, MF_STRING, 200 + (UINT)i, parsed[i].first.c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)del, L"Delete preset");
    }
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, p.x, p.y, 0,
                                  container_, nullptr);
    DestroyMenu(m);
    if (cmd >= 200 && cmd < 200 + (int)parsed.size()) {
        entries.erase(entries.begin() + (cmd - 200));
        WritePresets(entries);
    } else if (cmd >= 100 && cmd < 100 + (int)parsed.size()) {
        LoadSpec(parsed[cmd - 100].second);
    }
}

void QueryBar::SavePreset() {
    QuerySpec q = spec();
    if (q.conds.empty()) {
        MessageBeep(MB_ICONWARNING);
        return;
    }
    std::wstring name, desc;
    if (!PromptBookmark(hinst_, GetAncestor(container_, GA_ROOT), theme_, L"Save search preset",
                        name, desc))
        return;
    if (name.empty()) return;
    std::vector<std::wstring> entries = ReadPresets();
    std::wstring serialized = SerializePreset(name, q);
    bool replaced = false;
    for (std::wstring& e : entries) {
        std::wstring en;
        QuerySpec tmp;
        if (ParsePreset(e, en, tmp) && _wcsicmp(en.c_str(), name.c_str()) == 0) {
            e = serialized;  // same name -> overwrite
            replaced = true;
            break;
        }
    }
    if (!replaced) entries.push_back(serialized);
    WritePresets(entries);
}

void QueryBar::Paint(HDC hdc) {
    RECT rc;
    GetClientRect(container_, &rc);
    int W = rc.right, Hh = rc.bottom;

    HBRUSH bg = CreateSolidBrush(CR(theme_.panelBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);

    // Bottom hairline separating the band from the content below.
    HPEN border = CreatePen(PS_SOLID, 1, CR(theme_.border));
    HGDIOBJ op = SelectObject(hdc, border);
    MoveToEx(hdc, 0, Hh - 1, nullptr);
    LineTo(hdc, W, Hh - 1);
    SelectObject(hdc, op);
    DeleteObject(border);

    Zones z = zones();
    auto hot = [&](H what, int row = -1) {
        return hover_.what == what && hover_.row == row;
    };

    // A rounded text button / chip. `on` fills it with the accent.
    auto button = [&](const RECT& r, const std::wstring& label, bool on, bool hov,
                      HFONT font, bool accentText = false) {
        if (on) {
            FillRound(hdc, r, S(6), CR(theme_.accent));
        } else if (hov) {
            FillRound(hdc, r, S(6), CR(theme_.hover));
            FrameRound(hdc, r, S(6), CR(theme_.borderStrong), 1);
        } else {
            FrameRound(hdc, r, S(6), CR(theme_.borderStrong), 1);
        }
        HGDIOBJ of = SelectObject(hdc, font);
        SetTextColor(hdc, on ? CR(theme_.onAccent)
                             : accentText ? CR(theme_.accent) : CR(theme_.chromeText));
        RECT t = r;
        DrawTextW(hdc, label.c_str(), -1, &t,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
    };

    // ---- header row ----
    {
        HGDIOBJ of = SelectObject(hdc, uiBold_);
        SetTextColor(hdc, CR(theme_.chromeText));
        RECT t{S(10), S(3), W, S(27)};
        DrawTextW(hdc, L"Advanced search", -1, &t,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);

        const wchar_t* modeLbl =
            anyMode_ ? L"match ANY condition \x25BE" : L"match ALL conditions \x25BE";
        button(z.mode, modeLbl, false, hot(H::Mode), uiFont_, true);

        // A short hint so the combinator is self-explanatory.
        HGDIOBJ of2 = SelectObject(hdc, uiFont_);
        SetTextColor(hdc, CR(theme_.faint));
        RECT hintR{z.mode.right + S(10), S(3), z.presets.left - S(10), S(27)};
        DrawTextW(hdc,
                  anyMode_ ? L"a line is found when at least one condition matches"
                           : L"a line is found only when every condition matches",
                  -1, &hintR, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(hdc, of2);

        button(z.presets, L"Presets \x25BE", false, hot(H::Presets), uiFont_);
        button(z.save, L"Save preset\x2026", false, hot(H::Save), uiFont_);

        // Close ✕.
        HGDIOBJ of3 = SelectObject(hdc, uiFont_);
        SetTextColor(hdc, CR(hot(H::Close) ? theme_.chromeText : theme_.muted));
        RECT cr = z.close;
        DrawTextW(hdc, L"\x2715", -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of3);
    }

    // ---- condition rows ----
    for (int i = 0; i < (int)rows_.size(); ++i) {
        const Row& r = rows_[i];
        // Row label ("if" / "and" / "or") to make the combinator readable in place.
        HGDIOBJ of = SelectObject(hdc, uiFont_);
        SetTextColor(hdc, CR(theme_.faint));
        RECT lb{S(2), z.op[i].top, S(24), z.op[i].bottom};
        DrawTextW(hdc, i == 0 ? L"if" : (anyMode_ ? L"or" : L"and"), -1, &lb,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);

        button(z.op[i], std::wstring(OpLabel(r.op)) + L" \x25BE", false, hot(H::Op, i), uiFont_);
        button(z.non[i], L"NOT", r.negate, hot(H::Not, i), chipFont_);
        button(z.cs[i], L"Aa", r.cs, hot(H::Cs, i), chipFont_);

        HGDIOBJ of2 = SelectObject(hdc, uiFont_);
        SetTextColor(hdc, CR(hot(H::Del, i) ? theme_.chromeText : theme_.muted));
        RECT dr = z.del[i];
        DrawTextW(hdc, L"\x2715", -1, &dr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of2);
    }

    // ---- footer row ----
    button(z.add, L"\xFF0B Add condition", false, hot(H::Add), uiFont_, true);
    button(z.find, L"Find next", false, hot(H::Find), uiFont_);
    button(z.findAll, L"Find all", false, hot(H::FindAll), uiFont_);
    button(z.findFiles, L"Find in files", false, hot(H::FindFiles), uiFont_);
    button(z.filter, L"Filter view", false, hot(H::Filter), uiFont_);
}

}  // namespace lv
