#include "view/LogView.h"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "export/ClipboardExport.h"
#include "model/LogModel.h"
#include "parse/Tokenizer.h"

// (d2d1/dwrite are linked via CMake; no #pragma comment for GCC.)

namespace lv {

namespace {

std::wstring Widen(std::string_view utf8) {
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), (int)utf8.size(), w.data(), n);
    // Keep every record on a single row: embedded C0 control chars (notably the
    // CR/LF that FluentControl ULF decodes from &#13;&#10;) would otherwise make
    // DirectWrite break the line in two. Replace them 1:1 with spaces so the
    // message stays one (horizontally scrollable) line and column/selection math
    // is unaffected.
    for (wchar_t& c : w)
        if (c < 0x20) c = L' ';
    return w;
}

D2D1_COLOR_F ToD2D(const Color& c) {
    return D2D1::ColorF(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f);
}

int digitsOf(uint32_t v) {
    int d = 1;
    while (v >= 10) { v /= 10; ++d; }
    return d;
}

}  // namespace

LogView::LogView(LogModel& model, Tokenizer& tok, const Theme& theme)
    : model_(model), tok_(tok), theme_(theme) {}

LogView::~LogView() {
    DiscardDeviceResources();
    for (auto*& f : fmt_) { if (f) { f->Release(); f = nullptr; } }
    if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
    if (d2dFactory_) { d2dFactory_->Release(); d2dFactory_ = nullptr; }
}

void LogView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &LogView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_IBEAM);
    wc.lpszClassName = kClassName;
    ::RegisterClassExW(&wc);
}

HWND LogView::Create(HINSTANCE hinst, HWND parent) {
    CreateDeviceIndependentResources();
    hwnd_ = CreateWindowExW(
        0, kClassName, L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL,
        0, 0, 100, 100, parent, nullptr, hinst, this);
    DragAcceptFiles(hwnd_, TRUE);
    return hwnd_;
}

LRESULT CALLBACK LogView::WndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    LogView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<LogView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<LogView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT LogView::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT:        OnPaint(); return 0;
        case WM_ERASEBKGND:   return 1;
        case WM_SIZE:         OnSize(LOWORD(lParam), HIWORD(lParam)); return 0;
        case WM_VSCROLL:      OnVScroll(wParam); return 0;
        case WM_HSCROLL:      OnHScroll(wParam); return 0;
        case WM_MOUSEWHEEL:   OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam)); return 0;
        case WM_LBUTTONDOWN:  SetFocus(hwnd_); OnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)); return 0;
        case WM_MOUSEMOVE:    OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)); return 0;
        case WM_LBUTTONUP:    OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)); return 0;
        case WM_KEYDOWN:      OnKeyDown(wParam); return 0;
        case WM_DROPFILES: {
            HDROP hdrop = (HDROP)wParam;
            wchar_t path[MAX_PATH];
            if (DragQueryFileW(hdrop, 0, path, MAX_PATH) && onFilesDropped)
                onFilesDropped(path);
            DragFinish(hdrop);
            return 0;
        }
        default:              return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

void LogView::CreateDeviceIndependentResources() {
    if (!d2dFactory_)
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory_);
    if (!dwrite_)
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(&dwrite_));
    if (fmt_[0]) return;

    const float kSize = 15.0f;
    for (int i = 0; i < 4; ++i) {
        bool bold = (i & 1) != 0;
        bool italic = (i & 2) != 0;
        dwrite_->CreateTextFormat(
            L"Consolas", nullptr,
            bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
            italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL, kSize, L"", &fmt_[i]);
        fmt_[i]->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        fmt_[i]->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    // Measure monospace cell metrics from a known string.
    IDWriteTextLayout* tl = nullptr;
    const wchar_t* probe = L"0000000000";
    if (SUCCEEDED(dwrite_->CreateTextLayout(probe, 10, fmt_[0], 1e4f, 1e4f, &tl))) {
        DWRITE_TEXT_METRICS m{};
        tl->GetMetrics(&m);
        cellW_ = m.width / 10.0f;
        lineH_ = std::ceil(m.height) + 2.0f;
        tl->Release();
    }
}

void LogView::CreateDeviceResources() {
    if (rt_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    D2D1_SIZE_U size = D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top);
    if (size.width == 0) size.width = 1;
    if (size.height == 0) size.height = 1;

    d2dFactory_->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(hwnd_, size),
        &rt_);
    if (rt_)
        rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &scratchBrush_);
}

void LogView::DiscardDeviceResources() {
    if (scratchBrush_) { scratchBrush_->Release(); scratchBrush_ = nullptr; }
    if (rt_) { rt_->Release(); rt_ = nullptr; }
}

ID2D1SolidColorBrush* LogView::Brush(const Color& c) {
    scratchBrush_->SetColor(ToD2D(c));
    return scratchBrush_;
}

int LogView::visibleRows() const {
    return std::max(1, (int)std::floor(clientH_ / lineH_));
}

Color LogView::adaptFg(const Color& c) const {
    if (!theme_.dark || !c.set) return c;
    int mx = std::max({c.r, c.g, c.b});
    if (mx >= 150) return c;            // already bright enough
    if (mx == 0) return theme_.text;    // pure black -> default light text
    float scale = 170.0f / mx;          // brighten while preserving hue
    auto up = [&](uint8_t v) { return (uint8_t)std::min(255.0f, v * scale); };
    return Color{up(c.r), up(c.g), up(c.b)};
}

void LogView::OnModelChanged() {
    // Column widths from the data.
    uint32_t maxLineNo = 1;
    if (model_.lineCount()) maxLineNo = model_.line(model_.lineCount() - 1).srcLineNo;
    size_t maxThread = 6;
    for (const auto& t : model_.threads())
        maxThread = std::max(maxThread, t.name.size());
    maxThread = std::min<size_t>(maxThread, 20);

    const float pad = cellW_;
    xLineNo_ = 0;
    wLineNo_ = digitsOf(maxLineNo) * cellW_ + 2 * pad;
    xThread_ = xLineNo_ + wLineNo_;
    wThread_ = maxThread * cellW_ + 2 * pad;
    xTime_ = xThread_ + wThread_;
    wTime_ = 23 * cellW_ + 2 * pad;  // yyyy.mm.dd-hh:mm:ss.zzz
    xMsg_ = xTime_ + wTime_ + pad;

    topRow_ = 0;
    hScrollCols_ = 0;
    currentMatch_ = -1;
    anchorRow_ = caretRow_ = -1;
    UpdateScrollBars();
    Invalidate();
}

bool LogView::isAtBottom() const {
    int total = (int)model_.visible().size();
    int maxTop = std::max(0, total - visibleRows());
    return topRow_ >= maxTop;
}

void LogView::OnLinesAppended(bool scrollToBottom) {
    int total = (int)model_.visible().size();
    int maxTop = std::max(0, total - visibleRows());
    if (scrollToBottom) topRow_ = maxTop;
    UpdateScrollBars();
    Invalidate();
}

void LogView::GoToVisibleRow(int row) {
    int total = (int)model_.visible().size();
    if (row < 0 || row >= total) return;
    currentMatch_ = row;
    int rows = visibleRows();
    if (row < topRow_ || row >= topRow_ + rows) {
        topRow_ = std::clamp(row - rows / 3, 0, std::max(0, total - rows));
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
    }
    Invalidate();
}

void LogView::UpdateScrollBars() {
    int rows = visibleRows();
    int total = (int)model_.visible().size();

    SCROLLINFO si{};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = std::max(0, total - 1);
    si.nPage = (UINT)rows;
    topRow_ = std::clamp(topRow_, 0, std::max(0, total - rows));
    si.nPos = topRow_;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);

    int cols = (int)model_.maxLineLength();
    int pageCols = std::max(1, (int)std::floor((clientW_ - xMsg_) / cellW_));
    SCROLLINFO sh{};
    sh.cbSize = sizeof(sh);
    sh.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    sh.nMin = 0;
    sh.nMax = std::max(0, cols - 1);
    sh.nPage = (UINT)pageCols;
    hScrollCols_ = std::clamp(hScrollCols_, 0, std::max(0, cols - pageCols));
    sh.nPos = hScrollCols_;
    SetScrollInfo(hwnd_, SB_HORZ, &sh, TRUE);
}

void LogView::OnSize(int w, int h) {
    clientW_ = w;
    clientH_ = h;
    if (rt_) rt_->Resize(D2D1::SizeU(std::max(1, w), std::max(1, h)));
    UpdateScrollBars();
    Invalidate();
}

void LogView::OnVScroll(WPARAM wParam) {
    int rows = visibleRows();
    int total = (int)model_.visible().size();
    int maxTop = std::max(0, total - rows);
    int pos = topRow_;
    switch (LOWORD(wParam)) {
        case SB_LINEUP:   pos -= 1; break;
        case SB_LINEDOWN: pos += 1; break;
        case SB_PAGEUP:   pos -= rows; break;
        case SB_PAGEDOWN: pos += rows; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = HIWORD(wParam); break;
        case SB_TOP:      pos = 0; break;
        case SB_BOTTOM:   pos = maxTop; break;
        default: break;
    }
    pos = std::clamp(pos, 0, maxTop);
    if (pos != topRow_) {
        topRow_ = pos;
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
        Invalidate();
    }
}

void LogView::OnHScroll(WPARAM wParam) {
    int cols = (int)model_.maxLineLength();
    int pageCols = std::max(1, (int)std::floor((clientW_ - xMsg_) / cellW_));
    int maxCol = std::max(0, cols - pageCols);
    int pos = hScrollCols_;
    switch (LOWORD(wParam)) {
        case SB_LINELEFT:  pos -= 1; break;
        case SB_LINERIGHT: pos += 1; break;
        case SB_PAGELEFT:  pos -= pageCols; break;
        case SB_PAGERIGHT: pos += pageCols; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = HIWORD(wParam); break;
        default: break;
    }
    pos = std::clamp(pos, 0, maxCol);
    if (pos != hScrollCols_) {
        hScrollCols_ = pos;
        SetScrollPos(hwnd_, SB_HORZ, hScrollCols_, TRUE);
        Invalidate();
    }
}

void LogView::OnMouseWheel(int delta) {
    int rows = visibleRows();
    int total = (int)model_.visible().size();
    int maxTop = std::max(0, total - rows);
    int step = 3 * (delta / WHEEL_DELTA);
    int pos = std::clamp(topRow_ - step, 0, maxTop);
    if (pos != topRow_) {
        topRow_ = pos;
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
        Invalidate();
    }
}

void LogView::DrawColumnText(IDWriteTextFormat* fmt, const Color& color,
                             float x, float y, float w, std::wstring_view s, bool rightAlign) {
    if (s.empty()) return;
    float tx = x + cellW_;  // left padding
    if (rightAlign) tx = x + w - cellW_ - s.size() * cellW_;
    rt_->DrawText(s.data(), (UINT32)s.size(), fmt,
                  D2D1::RectF(tx, y, x + w, y + lineH_), Brush(color),
                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void LogView::OnPaint() {
    PAINTSTRUCT ps;
    BeginPaint(hwnd_, &ps);
    CreateDeviceResources();
    if (!rt_) { EndPaint(hwnd_, &ps); return; }

    rt_->BeginDraw();
    rt_->Clear(ToD2D(theme_.bg));

    // Gutter strip behind the fixed columns.
    rt_->FillRectangle(D2D1::RectF(0, 0, xMsg_ - cellW_ * 0.5f, (float)clientH_),
                       Brush(theme_.gutterBg));
    rt_->DrawLine(D2D1::Point2F(xMsg_ - cellW_ * 0.5f, 0),
                  D2D1::Point2F(xMsg_ - cellW_ * 0.5f, (float)clientH_),
                  Brush(theme_.gridLine), 1.0f);

    const auto& vis = model_.visible();
    int rows = visibleRows();
    std::vector<Run> runs;

    for (int r = 0; r <= rows && topRow_ + r < (int)vis.size(); ++r) {
        const LogLine& l = model_.line(vis[topRow_ + r]);
        float y = r * lineH_;
        int absRow = topRow_ + r;
        float xBand = xMsg_ - cellW_ * 0.5f;

        // Subtle zebra striping on alternate rows (message band only).
        if (absRow & 1)
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)clientW_, y + lineH_),
                               Brush(theme_.rowAlt));

        // Current search-match row: a gentle accent tint + a left accent bar
        // (replaces the old full-row outline; matches the mockup "current line").
        if (absRow == currentMatch_) {
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)clientW_, y + lineH_),
                               Brush(theme_.accentWeak));
            rt_->FillRectangle(D2D1::RectF(0, y, std::max(2.0f, cellW_ * 0.35f), y + lineH_),
                               Brush(theme_.accent));
        }

        // CRC-failed row tint (spans whole width).
        if (l.hasCrc && !l.crcOk)
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)clientW_, y + lineH_),
                               Brush(theme_.crcBadBg));

        // Fixed columns.
        wchar_t no[16];
        swprintf(no, 16, L"%u", l.srcLineNo);
        DrawColumnText(fmt_[0], theme_.lineNo, xLineNo_, y, wLineNo_, no, true);
        DrawColumnText(fmt_[0], theme_.meta, xThread_, y, wThread_, Widen(model_.threadName(l.threadId)), false);
        DrawColumnText(fmt_[0], theme_.meta, xTime_, y, wTime_, Widen(model_.ts(l)), false);

        // Message area: tokenized, colored runs, horizontally scrolled + clipped.
        rt_->PushAxisAlignedClip(D2D1::RectF(xMsg_, y, (float)clientW_, y + lineH_),
                                 D2D1_ANTIALIAS_MODE_ALIASED);
        runs.clear();
        tok_.tokenize(model_.msg(l), runs);
        float x = xMsg_ - hScrollCols_ * cellW_;
        int plainCells = 0;
        for (const Run& run : runs) {
            std::wstring w = Widen(run.text);
            plainCells += (int)w.size();
            float rw = w.size() * cellW_;
            Color bg = run.ctrlChip ? Color{128, 128, 128} : run.bg;
            if (bg.set)
                rt_->FillRectangle(D2D1::RectF(x, y, x + rw, y + lineH_), Brush(bg));
            // Foreground contrast. adaptFg brightens dark colors for the dark
            // canvas, but only makes sense when the run sits *on the canvas*.
            // When a style sets its own background (e.g. WARNING = black on
            // yellow), keep the authored fg so the pair stays readable in both
            // themes; if it set a background but no fg, pick black/white from the
            // background's luminance.
            Color fg;
            if (run.ctrlChip) {
                fg = Color{255, 255, 255};
            } else if (run.bg.set) {
                if (run.fg.set) {
                    fg = run.fg;
                } else {
                    int lum = (run.bg.r * 299 + run.bg.g * 587 + run.bg.b * 114) / 1000;
                    fg = (lum >= 140) ? Color{0, 0, 0} : Color{255, 255, 255};
                }
            } else {
                fg = run.fg.set ? adaptFg(run.fg) : theme_.text;
            }
            int fi = ((run.flags & FF_Bold) ? 1 : 0) | ((run.flags & FF_Italic) ? 2 : 0);
            rt_->DrawText(w.data(), (UINT32)w.size(), fmt_[fi],
                          D2D1::RectF(x, y, (float)clientW_, y + lineH_), Brush(fg),
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
            // underline / strikeout
            if (run.flags & (FF_Underline | FF_Strikeout)) {
                float ly = (run.flags & FF_Strikeout) ? y + lineH_ * 0.55f : y + lineH_ * 0.85f;
                rt_->DrawLine(D2D1::Point2F(x, ly), D2D1::Point2F(x + rw, ly), Brush(fg), 1.0f);
            }
            x += rw;
        }
        rt_->PopAxisAlignedClip();

        // Selection overlay (translucent) over the selected message columns.
        if (hasSelection()) {
            int r0, c0, r1, c1;
            normalizedSelection(r0, c0, r1, c1);
            int vr = topRow_ + r;
            if (vr >= r0 && vr <= r1) {
                int from = (vr == r0) ? c0 : 0;
                int to = (vr == r1) ? c1 : plainCells;
                float sx0 = std::max(xMsg_, xMsg_ + (from - hScrollCols_) * cellW_);
                float sx1 = std::min((float)clientW_, xMsg_ + (to - hScrollCols_) * cellW_);
                if (sx1 > sx0) {
                    const Color& s = theme_.selectionBg;
                    scratchBrush_->SetColor(
                        D2D1::ColorF(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, 0.40f));
                    rt_->FillRectangle(D2D1::RectF(sx0, y, sx1, y + lineH_), scratchBrush_);
                }
            }
        }

    }

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
        DiscardDeviceResources();
    EndPaint(hwnd_, &ps);
}

// ---- selection + copy ------------------------------------------------------

void LogView::rowRuns(int visRow, std::vector<Run>& runs) const {
    runs.clear();
    const auto& vis = model_.visible();
    if (visRow < 0 || visRow >= (int)vis.size()) return;
    tok_.tokenize(model_.msg(model_.line(vis[visRow])), runs);
}

int LogView::rowPlainLen(int visRow) const {
    std::vector<Run> runs;
    rowRuns(visRow, runs);
    int n = 0;
    for (const Run& r : runs) n += (int)Widen(r.text).size();
    return n;
}

void LogView::hitTest(int x, int y, int& row, int& col) const {
    int total = (int)model_.visible().size();
    if (total == 0) { row = 0; col = 0; return; }
    // Clamp y into the client area so a drag that leaves the window selects to
    // the last *visible* row, not the last row of the whole file.
    int cy = std::clamp(y, 0, std::max(0, clientH_ - 1));
    row = std::clamp(topRow_ + (int)std::floor(cy / lineH_), 0, total - 1);
    int c = 0;
    if (x >= xMsg_)
        c = (int)std::floor((x - xMsg_) / cellW_ + 0.5f) + hScrollCols_;
    col = std::clamp(c, 0, rowPlainLen(row));
}

bool LogView::hasSelection() const {
    return anchorRow_ >= 0 && (anchorRow_ != caretRow_ || anchorCol_ != caretCol_);
}

void LogView::normalizedSelection(int& r0, int& c0, int& r1, int& c1) const {
    if (anchorRow_ < caretRow_ || (anchorRow_ == caretRow_ && anchorCol_ <= caretCol_)) {
        r0 = anchorRow_; c0 = anchorCol_; r1 = caretRow_; c1 = caretCol_;
    } else {
        r0 = caretRow_; c0 = caretCol_; r1 = anchorRow_; c1 = anchorCol_;
    }
}

void LogView::OnLButtonDown(int x, int y) {
    SetCapture(hwnd_);
    selecting_ = true;
    hitTest(x, y, anchorRow_, anchorCol_);
    caretRow_ = anchorRow_;
    caretCol_ = anchorCol_;
    Invalidate();
}

void LogView::OnMouseMove(int x, int y) {
    if (!selecting_) return;
    // Auto-scroll when dragging past the top/bottom edge so the selection can
    // extend beyond the current viewport.
    int total = (int)model_.visible().size();
    int maxTop = std::max(0, total - visibleRows());
    if (y < 0 && topRow_ > 0) {
        topRow_ = std::max(0, topRow_ - 1);
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
    } else if (y > clientH_ && topRow_ < maxTop) {
        topRow_ = std::min(maxTop, topRow_ + 1);
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
    }
    hitTest(x, y, caretRow_, caretCol_);
    Invalidate();
}

void LogView::OnLButtonUp(int x, int y) {
    if (!selecting_) return;
    selecting_ = false;
    ReleaseCapture();
    hitTest(x, y, caretRow_, caretCol_);
    Invalidate();
}

void LogView::SelectAll() {
    int total = (int)model_.visible().size();
    if (total == 0) return;
    anchorRow_ = 0; anchorCol_ = 0;
    caretRow_ = total - 1; caretCol_ = rowPlainLen(total - 1);
    Invalidate();
}

void LogView::OnKeyDown(WPARAM key) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl && key == 'C') { CopySelection(); return; }
    if (ctrl && key == 'A') { SelectAll(); return; }

    // Keyboard scrolling.
    int total = (int)model_.visible().size();
    int rows = visibleRows();
    int maxTop = std::max(0, total - rows);
    int pos = topRow_;
    switch (key) {
        case VK_HOME:  pos = 0; break;
        case VK_END:   pos = maxTop; break;
        case VK_PRIOR: pos -= rows; break;   // PageUp
        case VK_NEXT:  pos += rows; break;   // PageDown
        case VK_UP:    pos -= 1; break;
        case VK_DOWN:  pos += 1; break;
        default: return;
    }
    pos = std::clamp(pos, 0, maxTop);
    if (pos != topRow_) {
        topRow_ = pos;
        SetScrollPos(hwnd_, SB_VERT, topRow_, TRUE);
        Invalidate();
    }
}

void LogView::buildExportRange(int r0, int c0, int r1, int c1, ExportLines& lines) const {
    std::vector<Run> runs;
    for (int r = r0; r <= r1; ++r) {
        rowRuns(r, runs);
        int total = 0;
        for (const Run& run : runs) total += (int)Widen(run.text).size();
        int from = (r == r0) ? c0 : 0;
        int to = (r == r1) ? c1 : total;

        std::vector<Run> sliced;
        if (copyMeta_) {
            const LogLine& ml = model_.line(model_.visible()[r]);
            std::string th(model_.threadName(ml.threadId));
            std::string ts(model_.ts(ml));
            char buf[96];
            std::snprintf(buf, sizeof(buf), "%6u  %-14.14s  %-23s  ",
                          ml.srcLineNo, th.c_str(), ts.c_str());
            Run pre;
            pre.text = buf;  // default (black) fg, no styling
            sliced.push_back(std::move(pre));
        }
        int pos = 0;
        for (const Run& run : runs) {
            std::wstring w = Widen(run.text);
            int rlen = (int)w.size();
            int s = std::max(from - pos, 0);
            int e = std::min(to - pos, rlen);
            if (e > s) {
                std::wstring sub = w.substr(s, e - s);
                int bytes = WideCharToMultiByte(CP_UTF8, 0, sub.data(), (int)sub.size(),
                                                nullptr, 0, nullptr, nullptr);
                std::string u8(bytes, '\0');
                WideCharToMultiByte(CP_UTF8, 0, sub.data(), (int)sub.size(), u8.data(),
                                    bytes, nullptr, nullptr);
                Run nr = run;
                nr.text = std::move(u8);
                sliced.push_back(std::move(nr));
            }
            pos += rlen;
            if (pos >= to) break;
        }
        lines.push_back(std::move(sliced));
    }
}

bool LogView::BuildExport(ExportLines& out, bool wholeIfNoSelection) const {
    if (hasSelection()) {
        int r0, c0, r1, c1;
        normalizedSelection(r0, c0, r1, c1);
        buildExportRange(r0, c0, r1, c1, out);
    } else if (wholeIfNoSelection) {
        int n = (int)model_.visible().size();
        if (n == 0) return false;
        buildExportRange(0, 0, n - 1, rowPlainLen(n - 1), out);
    }
    return !out.empty();
}

void LogView::CopySelection() {
    if (!hasSelection()) return;
    ExportLines lines;
    BuildExport(lines, /*wholeIfNoSelection=*/false);

    std::string plain = BuildPlain(lines);
    std::string html = BuildClipboardHtml(lines);
    std::string rtf = BuildRtf(lines);

    if (!OpenClipboard(hwnd_)) return;
    EmptyClipboard();

    auto put = [](UINT fmt, const void* data, size_t bytes) {
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!h) return;
        void* p = GlobalLock(h);
        memcpy(p, data, bytes);
        GlobalUnlock(h);
        SetClipboardData(fmt, h);
    };

    std::wstring wplain = Widen(plain);
    put(CF_UNICODETEXT, wplain.c_str(), (wplain.size() + 1) * sizeof(wchar_t));
    put(RegisterClipboardFormatW(L"HTML Format"), html.c_str(), html.size() + 1);
    put(RegisterClipboardFormatW(L"Rich Text Format"), rtf.c_str(), rtf.size() + 1);

    CloseClipboard();
}

}  // namespace lv
