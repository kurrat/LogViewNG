#include "view/LogView.h"

#include <commctrl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <utility>
#include <vector>

#include "export/ClipboardExport.h"
#include "model/LogModel.h"
#include "model/Severity.h"
#include "model/Signature.h"
#include "model/TimeKey.h"
#include "parse/Tokenizer.h"
#include "search/Search.h"
#include "view/DarkMode.h"
#include "view/SourceColors.h"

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

// Elide a label (here: a thread name) in the MIDDLE rather than at the end so a
// distinguishing suffix survives. FluentControl channel names are deep paths
// ("Fluent Control/.../DRIVE:G") that share a long prefix and differ only
// at the tail — clipping the end made them indistinguishable. We keep a short
// context head (snapped to the first separator near the start) plus as much of
// the tail as fits, joined by "…". Char-count based: the canvas is monospaced,
// so one char == one cell.
std::wstring ElideMiddle(std::wstring_view s, size_t maxChars) {
    auto isSep = [](wchar_t c) {
        return c == L' ' || c == L'/' || c == L'\\' || c == L'.' || c == L':';
    };
    if (maxChars <= 1 || s.size() <= maxChars) return std::wstring(s);
    const size_t budget = maxChars - 1;  // reserve one cell for the ellipsis
    size_t headCap = std::max<size_t>(1, budget / 3);
    size_t head = headCap;
    for (size_t i = 0; i < s.size() && i <= headCap; ++i)
        if (isSep(s[i])) { head = i; break; }
    size_t tail = budget - head;
    size_t tailStart = s.size() - tail;
    for (size_t i = tailStart; i + 1 < s.size(); ++i)
        if (isSep(s[i])) { tailStart = i; break; }
    std::wstring out(s.substr(0, head));
    out += L'\x2026';
    out += s.substr(tailStart);
    return out;
}

int digitsOf(uint32_t v) {
    int d = 1;
    while (v >= 10) { v /= 10; ++d; }
    return d;
}

constexpr float kSbW = 13.0f;       // scrollbar thickness (px ~ DIP at 96 dpi)
constexpr float kMinThumb = 28.0f;  // minimum thumb length
constexpr float kMmW = 7.0f;        // severity minimap width (px ~ DIP at 96 dpi)

// Severity ruler colors — shared with the activity chart's x-axis strip
// (theme-independent so they read in light and dark, like the bookmark
// availability dots).
constexpr Color kSevError = kSevErrorColor;
constexpr Color kSevWarn = kSevWarnColor;

// Multiply a color's channels by f (clamped) — for the two-tone track shades.
Color Shade(const Color& c, float f) {
    auto u = [&](uint8_t v) { return (uint8_t)std::clamp(v * f, 0.0f, 255.0f); };
    return Color{u(c.r), u(c.g), u(c.b)};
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
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;  // CS_DBLCLKS -> WM_LBUTTONDBLCLK
    wc.lpfnWndProc = &LogView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_IBEAM);
    wc.lpszClassName = kClassName;
    ::RegisterClassExW(&wc);
}

HWND LogView::Create(HINSTANCE hinst, HWND parent) {
    CreateDeviceIndependentResources();
    // No native WS_*SCROLL: the canvas owner-draws its own scrollbars (accent
    // thumb + two-tone track) so the scroll position reads at a glance.
    hwnd_ = CreateWindowExW(
        0, kClassName, L"", WS_CHILD | WS_VISIBLE,
        0, 0, 100, 100, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    BuildTextFormats();  // fonts depend on dpi_, so build them now the window exists
    DragAcceptFiles(hwnd_, TRUE);
    CreateTip();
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
        case WM_MOUSEWHEEL:   OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wParam)); return 0;
        case WM_SETCURSOR:
            // Arrow over the owner-drawn scrollbars; ↔ over a draggable
            // extraction-column edge; the class I-beam elsewhere.
            if (LOWORD(lParam) == HTCLIENT) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(hwnd_, &p);
                if (ExtractBoundaryAt(p.x, p.y) >= 0) {
                    SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                    return TRUE;
                }
                if ((vbarOn_ && PtInRect(&vTrack_, p)) || (hbarOn_ && PtInRect(&hTrack_, p))) {
                    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                    return TRUE;
                }
            }
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
        case WM_LBUTTONDOWN:
            SetFocus(hwnd_);
            if (!OnScrollbarDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)))
                OnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSEMOVE:    OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)); return 0;
        case WM_MOUSELEAVE:   tipTracking_ = false; HideTip(); return 0;
        case WM_LBUTTONUP:    OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)); return 0;
        case WM_LBUTTONDBLCLK: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (!OnScrollbarDown(x, y)) {
                SetFocus(hwnd_);
                int row = 0, col = 0;
                hitTest(x, y, row, col);
                // A double-click on a folded summary row just expands it (handled
                // by OnLButtonDown) — don't also open the Detail tab.
                bool wasFolded =
                    foldActive() && row >= 0 && row < (int)disp_.size() && disp_[row].folded;
                OnLButtonDown(x, y);  // place the caret/anchor (or expand the run)
                if (!wasFolded && onShowDetail && !model_.visible().empty())
                    onShowDetail(displayToVisible(row));
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            // Don't pop a line menu over the scrollbars.
            if (onLineContextMenu && !model_.visible().empty() &&
                !(vbarOn_ && PtInRect(&vTrack_, POINT{x, y})) &&
                !(hbarOn_ && PtInRect(&hTrack_, POINT{x, y}))) {
                SetFocus(hwnd_);
                int row = 0, col = 0;
                hitTest(x, y, row, col);
                POINT p{x, y};
                ClientToScreen(hwnd_, &p);
                onLineContextMenu(displayToVisible(row), p.x, p.y);
            }
            return 0;
        }
        case WM_KEYDOWN:      OnKeyDown(wParam); return 0;
        case WM_DROPFILES: {
            HDROP hdrop = (HDROP)wParam;
            UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
            std::vector<std::wstring> paths;
            wchar_t path[MAX_PATH];
            for (UINT i = 0; i < count; ++i)
                if (DragQueryFileW(hdrop, i, path, MAX_PATH)) paths.push_back(path);
            DragFinish(hdrop);
            if (!paths.empty() && onFilesDropped) onFilesDropped(paths);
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
    // The fonts are DPI-scaled, so they are built in BuildTextFormats() once the
    // window exists and dpi_ is known (see Create()).
}

void LogView::BuildTextFormats() {
    if (!dwrite_) return;
    for (auto*& f : fmt_) { if (f) { f->Release(); f = nullptr; } }

    // The render target draws in physical pixels (DPI pinned to 96 in
    // CreateDeviceResources), so the font itself carries the scale. The user
    // zoom factor folds in here too — every metric below is measured from the
    // resulting font, so the whole canvas scales with it.
    const float kSize = sc(15.0f * zoom_);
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

    // Measure monospace cell metrics from a known string (now in physical px).
    IDWriteTextLayout* tl = nullptr;
    const wchar_t* probe = L"0000000000";
    if (fmt_[0] && SUCCEEDED(dwrite_->CreateTextLayout(probe, 10, fmt_[0], 1e4f, 1e4f, &tl))) {
        DWRITE_TEXT_METRICS m{};
        tl->GetMetrics(&m);
        cellW_ = m.width / 10.0f;
        lineH_ = std::ceil(m.height) + 2.0f;
        tl->Release();
    }
}

void LogView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    if (dpi == dpi_) return;
    dpi_ = dpi;
    BuildTextFormats();   // resize the font + remeasure cellW_/lineH_
    RecomputeColumns();   // gutter columns key off cellW_
    UpdateScrollBars();
    Invalidate();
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
    if (rt_) {
        // Pin to 96 dpi: the canvas works entirely in physical pixels (client
        // sizes, mouse coords, owner-drawn scrollbar geometry all are), so 1 DIP
        // must equal 1 px. DPI scaling lives in the font size instead.
        rt_->SetDpi(96.0f, 96.0f);
        rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0), &scratchBrush_);
    }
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
    int h = (contentH_ > 0 ? contentH_ : clientH_) - (int)hdrH_;
    return std::max(1, (int)std::floor(h / lineH_));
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

// (Re)size the fixed gutter columns from the model. Cheap; safe to call on every
// append because it touches only layout metrics, not scroll/selection state.
void LogView::RecomputeColumns() {
    // Use the model's tracked maximum line number, not the last appended line: in
    // a merged view sources interleave and each restarts its own numbering, so the
    // final line can be low-numbered while another source reaches 5-6 digits —
    // sizing off the last line would clip those over the source bar.
    uint32_t maxLineNo = model_.maxSrcLineNo();
    // Compact mode trims the thread column to a few cells (just enough for the
    // numeric Pegasus thread ids) and elides longer text thread names.
    size_t floorThread = compact_ ? 3 : 6;
    size_t capThread = compact_ ? 5 : 20;
    size_t maxThread = floorThread;
    for (const auto& t : model_.threads())
        maxThread = std::max(maxThread, t.name.size());
    maxThread = std::clamp<size_t>(maxThread, floorThread, capThread);
    threadCells_ = (int)maxThread;

    const float pad = cellW_;
    // When merged, reserve a strip at the far left for the per-source color bar
    // so it never sits under the (right-aligned) line numbers.
    gutterBarW_ = model_.merged() ? 3.0f : 0.0f;
    // Gap between the source color bar and the (right-aligned) line numbers. The
    // number box adds another ~1 cell of left padding, so the visible gap to the
    // first digit is this plus that.
    xLineNo_ = gutterBarW_;
    wLineNo_ = digitsOf(maxLineNo) * cellW_ + 2 * pad;
    xThread_ = xLineNo_ + wLineNo_;
    wThread_ = maxThread * cellW_ + 2 * pad;
    xTime_ = xThread_ + wThread_;
    // Full timestamp is yyyy.mm.dd-hh:mm:ss.zzz (23); compact shows hh:mm:ss.zzz.
    wTime_ = (compact_ ? 12 : 23) * cellW_ + 2 * pad;
    xDelta_ = xTime_ + wTime_;
    wDelta_ = deltaMode_ ? 9 * cellW_ + 2 * pad : 0.0f;  // "+12.3 min"
    xMsg_ = xDelta_ + wDelta_ + pad;
}

void LogView::SetDeltaMode(int mode) {
    mode = std::clamp(mode, 0, 2);
    if (deltaMode_ == mode) return;
    deltaMode_ = mode;
    deltaGen_ = ~0ull;  // recompute
    RecomputeColumns();
    UpdateScrollBars();
    Invalidate();
}

// Per visible row: ms since the previous visible line (mode 1) or since the
// previous visible line of the same thread (mode 2). O(n), recomputed only when
// the visible set changed (generation / size) or the mode did.
void LogView::EnsureDeltas() {
    const auto& vis = model_.visible();
    if (deltaGen_ == model_.generation() && deltaN_ == vis.size() && deltaFor_ == deltaMode_) return;
    deltaGen_ = model_.generation();
    deltaN_ = vis.size();
    deltaFor_ = deltaMode_;
    deltaMs_.assign(vis.size(), -1);
    if (!deltaMode_) return;
    std::unordered_map<uint32_t, int64_t> lastByThread;
    int64_t last = -1;
    for (size_t i = 0; i < vis.size(); ++i) {
        const LogLine& l = model_.line(vis[i]);
        if (!PlausibleTsKey(l.tsKey)) continue;
        int64_t ms = TsKeyToMs(l.tsKey);
        if (deltaMode_ == 1) {
            if (last >= 0 && ms >= last) deltaMs_[i] = ms - last;
            last = ms;
        } else {
            auto it = lastByThread.find(l.threadId);
            if (it != lastByThread.end() && ms >= it->second) deltaMs_[i] = ms - it->second;
            lastByThread[l.threadId] = ms;
        }
    }
}

// ---- Condense repeated: display-row layer (feature #9) ---------------------

uint64_t LogView::sigHashOf(uint32_t lineIdx) {
    if (lineIdx >= sigHash_.size()) sigHash_.resize(model_.lineCount(), kNoSig);
    uint64_t& h = sigHash_[lineIdx];
    if (h == kNoSig) {
        h = MsgSignatureHash(model_.msg(model_.line(lineIdx)));
        if (h == kNoSig) h = 0;  // keep the sentinel free
    }
    return h;
}

uint64_t LogView::runKeyOf(uint32_t lineIdx) const {
    const LogLine& l = model_.line(lineIdx);
    return ((uint64_t)l.srcFileId << 32) | l.srcLineNo;
}

// Find the smallest period p (1..kMaxPeriod) whose block of p signatures repeats
// consecutively at visible row i, and how many times. Treats visible() as a string
// of signature symbols and looks for a tandem repeat. period 1 covers Tier A
// (a run of identical lines); period >1 is a repeated multi-line block (Tier B).
// Returns period=1, reps=1 when nothing worth folding starts here.
void LogView::detectRepeat(size_t i, size_t n, uint32_t& period, uint32_t& reps) {
    const auto& vis = model_.visible();
    auto blockEqual = [&](size_t a, size_t b, uint32_t p) {
        for (uint32_t m = 0; m < p; ++m)
            if (sigHashOf(vis[a + m]) != sigHashOf(vis[b + m])) return false;
        return true;
    };
    uint32_t maxP = (uint32_t)std::min<size_t>(kMaxPeriod, (n - i) / 2);
    for (uint32_t p = 1; p <= maxP; ++p) {
        uint32_t r = 1;
        while (i + (size_t)(r + 1) * p <= n && blockEqual(i, i + (size_t)r * p, p)) ++r;
        // A repeat must occur at least twice and cover at least kMinRun lines. The
        // smallest period wins (so AAAA folds as p=1 ×4, not p=2 ×2).
        if (r >= 2 && p * r >= kMinRun) {
            period = p;
            reps = r;
            return;
        }
    }
    period = 1;
    reps = 1;
}

// Group model.visible() into single rows + folded runs/blocks. A fold collapses
// period*reps lines into one summary row, unless the user/search expanded it (then
// each line gets its own row and the head carries runHeadLen for the collapse caret).
void LogView::RebuildDisplay() {
    disp_.clear();
    if (!foldActive()) return;
    const auto& vis = model_.visible();
    size_t n = vis.size();
    if (sigHash_.size() < model_.lineCount()) sigHash_.resize(model_.lineCount(), kNoSig);

    auto isMuted = [&](size_t r) { return muteActive_ && lineMuted && lineMuted(vis[r]); };
    size_t i = 0;
    while (i < n) {
        // Muted templates fold first: a maximal adjacent run of ≥2 muted lines
        // collapses into one summary regardless of template equality or the
        // condense toggle (period 0 marks it for the "muted" label). A single
        // stray muted line just shows normally.
        if (isMuted(i)) {
            size_t j = i + 1;
            while (j < n && isMuted(j)) ++j;
            uint32_t len = (uint32_t)(j - i);
            if (len >= 2) {
                if (expandedRuns_.count(runKeyOf(vis[i]))) {
                    disp_.push_back({(uint32_t)i, 1, false, len, 1});  // head + caret
                    for (uint32_t k = 1; k < len; ++k)
                        disp_.push_back({(uint32_t)i + k, 1, false, 0, 1});
                } else {
                    disp_.push_back({(uint32_t)i, len, true, 0, 0});   // muted summary
                }
                i = j;
                continue;
            }
            disp_.push_back({(uint32_t)i, 1, false, 0, 1});
            ++i;
            continue;
        }
        uint32_t period = 1, reps = 1;
        if (condense_) detectRepeat(i, n, period, reps);
        uint32_t foldLen = period * reps;
        if (reps >= 2 && foldLen >= kMinRun) {
            bool expanded = expandedRuns_.count(runKeyOf(vis[i])) != 0;
            if (expanded) {
                disp_.push_back({(uint32_t)i, 1, false, foldLen, period});  // head + caret
                for (uint32_t k = 1; k < foldLen; ++k)
                    disp_.push_back({(uint32_t)i + k, 1, false, 0, 1});
            } else {
                disp_.push_back({(uint32_t)i, foldLen, true, 0, period});   // folded summary
            }
            i += foldLen;
        } else {
            disp_.push_back({(uint32_t)i, 1, false, 0, 1});
            ++i;
        }
    }
}

int LogView::displayCount() const {
    return foldActive() ? (int)disp_.size() : (int)model_.visible().size();
}

void LogView::displayRowInfo(int dr, uint32_t& visStart, uint32_t& visCount,
                             bool& folded, uint32_t& runHeadLen, uint32_t& period) const {
    if (!foldActive() || dr < 0 || dr >= (int)disp_.size()) {
        visStart = (uint32_t)std::max(0, dr);
        visCount = 1;
        folded = false;
        runHeadLen = 0;
        period = 1;
        return;
    }
    const DisplayRow& d = disp_[dr];
    visStart = d.visStart;
    visCount = d.visCount;
    folded = d.folded;
    runHeadLen = d.runHeadLen;
    period = d.period;
}

int LogView::displayToVisible(int dr) const {
    if (!foldActive()) return dr;
    if (dr < 0 || dr >= (int)disp_.size()) return 0;
    return (int)disp_[dr].visStart;
}

int LogView::visibleToDisplay(int visRow) const {
    if (!foldActive()) return visRow;
    if (disp_.empty()) return 0;
    // disp_ is sorted by visStart and tiles [0, visible().size()); find the last
    // entry whose visStart <= visRow.
    int lo = 0, hi = (int)disp_.size() - 1, ans = 0;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if ((int)disp_[mid].visStart <= visRow) { ans = mid; lo = mid + 1; }
        else hi = mid - 1;
    }
    return ans;
}

void LogView::SetZoom(float factor) {
    factor = std::clamp(factor, kZoomMin, kZoomMax);
    if (std::abs(factor - zoom_) < 0.001f) return;
    bool wasBottom = isAtBottom();  // keep a tailing/at-end view pinned to the end
    zoom_ = factor;
    BuildTextFormats();   // resize the font + remeasure cellW_/lineH_
    RecomputeColumns();   // gutter columns key off cellW_
    UpdateScrollBars();   // clamps topRow_ to the new rows-per-screen
    if (wasBottom) {
        topRow_ = std::max(0, displayCount() - visibleRows());
        UpdateScrollBars();
    }
    Invalidate();
    if (onZoomChanged) onZoomChanged((int)std::lround(zoom_ * 100.0f));
}

void LogView::ZoomBy(int steps) {
    if (steps == 0) return;
    float z = zoom_ + steps * 0.05f;
    z = std::round(z * 20.0f) / 20.0f;  // snap to a clean 5% grid
    SetZoom(z);
}

void LogView::SetCondense(bool on) {
    if (condense_ == on) return;
    int visTop = displayToVisible(topRow_);  // remember in visible space (old state)
    condense_ = on;
    anchorRow_ = caretRow_ = -1;  // selection space changes
    currentMatch_ = -1;
    RebuildDisplay();
    topRow_ = visibleToDisplay(visTop);  // restore the same top line in the new space
    UpdateScrollBars();
    Invalidate();
}

// The muted-template set changed: refold. Mirrors SetCondense — the display
// space changes, so remember/restore the top line in visible space.
void LogView::MutesChanged(bool anyMuted) {
    int visTop = displayToVisible(topRow_);
    muteActive_ = anyMuted;
    anchorRow_ = caretRow_ = -1;  // selection space changes
    currentMatch_ = -1;
    RebuildDisplay();
    topRow_ = visibleToDisplay(visTop);
    UpdateScrollBars();
    Invalidate();
}

void LogView::SetCompactColumns(bool on) {
    if (compact_ == on) return;
    compact_ = on;
    RecomputeColumns();   // thread + time widths change; xMsg_ shifts
    UpdateScrollBars();   // message area width changed -> h-scroll range
    Invalidate();
}

int LogView::topRow() const { return displayToVisible(topRow_); }

void LogView::OnVisibleChanged() {
    anchorRow_ = caretRow_ = -1;
    RebuildDisplay();
    UpdateScrollBars();
    Invalidate();
}

bool LogView::GetSelection(int& aRow, int& aCol, int& bRow, int& bCol) const {
    if (anchorRow_ < 0 || caretRow_ < 0) return false;
    aRow = displayToVisible(anchorRow_); aCol = anchorCol_;
    bRow = displayToVisible(caretRow_);  bCol = caretCol_;
    return true;
}

void LogView::SetSelection(int aRow, int aCol, int bRow, int bCol) {
    anchorRow_ = visibleToDisplay(aRow); anchorCol_ = aCol;
    caretRow_ = visibleToDisplay(bRow);  caretCol_ = bCol;
    Invalidate();
}

void LogView::OnModelChanged() {
    RecomputeColumns();
    topRow_ = 0;
    hScrollCols_ = 0;
    currentMatch_ = -1;
    anchorRow_ = caretRow_ = -1;
    sigHash_.clear();        // line indices are reused after a reload
    sev_.clear();            // ditto: reclassify severities for the minimap
    expandedRuns_.clear();
    RebuildDisplay();
    UpdateScrollBars();
    Invalidate();
}

bool LogView::isAtBottom() const {
    int total = displayCount();
    int maxTop = std::max(0, total - visibleRows());
    return topRow_ >= maxTop;
}

// A user scroll action just moved the view: tell the host whether it left the
// bottom (drop follow-tail) or landed back on it (resume follow-tail).
void LogView::NotifyUserScroll() {
    if (isAtBottom()) {
        if (onUserScrolledToBottom) onUserScrolledToBottom();
    } else {
        if (onUserScrolledAway) onUserScrolledAway();
    }
}

void LogView::OnLinesAppended(bool scrollToBottom) {
    RecomputeColumns();  // tailing a growing log / adding a source can widen columns
    RebuildDisplay();    // fold the freshly appended tail (no-op when condense off)
    int total = displayCount();
    int maxTop = std::max(0, total - visibleRows());
    if (scrollToBottom) topRow_ = maxTop;
    UpdateScrollBars();
    Invalidate();
}

void LogView::GoToVisibleRow(int row) {
    int total = (int)model_.visible().size();
    if (row < 0 || row >= total) return;
    // If the target line sits inside a collapsed run, expand that run so the real
    // line shows and can be highlighted in place.
    if (foldActive()) {
        int dr = visibleToDisplay(row);
        if (dr >= 0 && dr < (int)disp_.size() && disp_[dr].folded) {
            expandedRuns_.insert(runKeyOf(model_.visible()[disp_[dr].visStart]));
            RebuildDisplay();
        }
    }
    int drow = visibleToDisplay(row);
    currentMatch_ = drow;
    int rows = visibleRows();
    int dtotal = displayCount();
    if (drow < topRow_ || drow >= topRow_ + rows) {
        topRow_ = std::clamp(drow - rows / 3, 0, std::max(0, dtotal - rows));
        UpdateScrollBars();
    }
    Invalidate();
}

void LogView::ScrollToTopRow(int row) {
    if (displayCount() == 0) return;
    int drow = visibleToDisplay(row);
    // Deliberate jump (e.g. bookmark restore): put the requested line *exactly* at
    // the top. Unlike normal scrolling we clamp to total-1 (not total-rows) so a
    // line in the last screenful still reaches the top (blank rows below) instead
    // of landing a page-worth short — the bookmark must restore the exact line.
    topRow_ = std::clamp(drow, 0, std::max(0, displayCount() - 1));
    UpdateScrollBars();
    Invalidate();
}

// Recompute which scrollbars are needed, the content area, the clamped scroll
// positions, and the track/thumb rectangles. No native scrollbars are involved.
void LogView::UpdateScrollBars() {
    int total = displayCount();
    int cols = (int)model_.maxLineLength();

    // Extraction panel metrics first: they shrink both the rows viewport (the
    // header band) and the message viewport (the panel width).
    hdrH_ = extCols_.empty() ? 0.0f : lineH_ + 2.0f;
    extW_ = 0;
    for (const ExtractCol& c : extCols_) extW_ += c.widthChars * cellW_ + cellW_;
    // Keep at least a slice of message visible however wide the columns get.
    float maxExt = std::max(0.0f, clientW_ - xMsg_ - 12 * cellW_);
    if (extW_ > maxExt) extW_ = maxExt;

    auto rowsFit = [&](int h) { return std::max(1, (int)std::floor((h - hdrH_) / lineH_)); };
    auto colsFit = [&](int w) {
        return std::max(1, (int)std::floor((w - extW_ - xMsg_) / cellW_));
    };

    // Bar geometry is in physical px, so scale the 96-dpi constants by the DPI.
    const int sbW = (int)std::lround(sc(kSbW));
    const int mmW = (int)std::lround(sc(kMmW));
    const float minThumb = sc(kMinThumb);

    // Resolve the bars (each one steals space from the other's fit test). The
    // severity minimap rides alongside the vertical bar, so it reserves width too.
    auto rightW = [&](bool v) { return v ? sbW + mmW : 0; };
    vbarOn_ = total > rowsFit(clientH_);
    hbarOn_ = cols > colsFit(clientW_ - rightW(vbarOn_));
    vbarOn_ = total > rowsFit(clientH_ - (hbarOn_ ? sbW : 0));
    mmOn_ = vbarOn_;

    contentW_ = std::max(1, clientW_ - rightW(vbarOn_));
    contentH_ = std::max(1, clientH_ - (hbarOn_ ? sbW : 0));

    int rows = std::max(1, (int)std::floor((contentH_ - hdrH_) / lineH_));
    int maxTop = std::max(0, total - rows);
    topRow_ = std::clamp(topRow_, 0, maxTop);
    int pageCols = std::max(1, (int)std::floor((contentW_ - extW_ - xMsg_) / cellW_));
    int maxCol = std::max(0, cols - pageCols);
    hScrollCols_ = std::clamp(hScrollCols_, 0, maxCol);

    if (vbarOn_) {
        float trackH = (float)contentH_;
        float th = std::min(trackH, std::max(minThumb, trackH * rows / std::max(1, total)));
        float tt = (maxTop > 0) ? (trackH - th) * topRow_ / maxTop : 0.0f;
        vTrack_ = RECT{clientW_ - sbW, 0, clientW_, contentH_};
        vThumb_ = RECT{vTrack_.left + 2, (int)tt, vTrack_.right - 1, (int)(tt + th)};
    } else {
        vTrack_ = vThumb_ = RECT{0, 0, 0, 0};
    }
    mmTrack_ = mmOn_ ? RECT{clientW_ - sbW - mmW, 0, clientW_ - sbW, contentH_}
                     : RECT{0, 0, 0, 0};
    if (hbarOn_) {
        float trackW = (float)contentW_;
        float th = std::min(trackW, std::max(minThumb, trackW * pageCols / std::max(1, cols)));
        float tt = (maxCol > 0) ? (trackW - th) * hScrollCols_ / maxCol : 0.0f;
        hTrack_ = RECT{0, clientH_ - sbW, contentW_, clientH_};
        hThumb_ = RECT{(int)tt, hTrack_.top + 2, (int)(tt + th), hTrack_.bottom - 1};
    } else {
        hTrack_ = hThumb_ = RECT{0, 0, 0, 0};
    }
}

void LogView::OnSize(int w, int h) {
    clientW_ = w;
    clientH_ = h;
    if (rt_) rt_->Resize(D2D1::SizeU(std::max(1, w), std::max(1, h)));
    UpdateScrollBars();
    Invalidate();
}

bool LogView::OnScrollbarDown(int x, int y) {
    POINT p{x, y};
    // Extraction-column edge: start a width drag.
    int b = ExtractBoundaryAt(x, y);
    if (b >= 0) {
        sbDrag_ = 4;
        extDragCol_ = b;
        extDragX_ = x;
        extDragW_ = extCols_[(size_t)b].widthChars;
        SetCapture(hwnd_);
        return true;
    }
    if (mmOn_ && PtInRect(&mmTrack_, p)) {  // severity ruler: jump + scrub
        sbDrag_ = 3;
        SetCapture(hwnd_);
        MinimapJumpTo(y);
        return true;
    }
    if (vbarOn_ && PtInRect(&vTrack_, p)) {
        if (PtInRect(&vThumb_, p)) {
            sbDrag_ = 1;
            sbDragOff_ = y - vThumb_.top;
            SetCapture(hwnd_);
        } else {  // page toward the click
            int rows = visibleRows(), total = displayCount();
            int maxTop = std::max(0, total - rows);
            topRow_ = std::clamp(y < vThumb_.top ? topRow_ - rows : topRow_ + rows, 0, maxTop);
            UpdateScrollBars();
            Invalidate();
            NotifyUserScroll();
        }
        return true;
    }
    if (hbarOn_ && PtInRect(&hTrack_, p)) {
        if (PtInRect(&hThumb_, p)) {
            sbDrag_ = 2;
            sbDragOff_ = x - hThumb_.left;
            SetCapture(hwnd_);
        } else {
            int cols = (int)model_.maxLineLength();
            int pageCols = std::max(1, (int)std::floor((contentW_ - extW_ - xMsg_) / cellW_));
            int maxCol = std::max(0, cols - pageCols);
            hScrollCols_ =
                std::clamp(x < hThumb_.left ? hScrollCols_ - pageCols : hScrollCols_ + pageCols,
                           0, maxCol);
            UpdateScrollBars();
            Invalidate();
        }
        return true;
    }
    return false;
}

bool LogView::OnScrollbarDrag(int x, int y) {
    if (sbDrag_ == 4) {  // extraction-column width drag (left edge: left = wider)
        if (extDragCol_ >= 0 && extDragCol_ < (int)extCols_.size() && cellW_ > 0) {
            int w = extDragW_ + (int)std::lround((extDragX_ - x) / cellW_);
            w = std::clamp(w, 4, 120);
            if (w != extCols_[(size_t)extDragCol_].widthChars) {
                extCols_[(size_t)extDragCol_].widthChars = w;
                UpdateScrollBars();
                Invalidate();
            }
        }
        return true;
    }
    if (sbDrag_ == 3) { MinimapJumpTo(y); return true; }
    if (sbDrag_ == 1) {
        int total = displayCount(), rows = visibleRows();
        int maxTop = std::max(0, total - rows);
        int thumbH = vThumb_.bottom - vThumb_.top;
        int span = contentH_ - thumbH;
        int nt = std::clamp(y - sbDragOff_, 0, std::max(0, span));
        topRow_ = (span > 0) ? (int)std::lround((double)nt * maxTop / span) : 0;
        topRow_ = std::clamp(topRow_, 0, maxTop);
        UpdateScrollBars();
        Invalidate();
        NotifyUserScroll();
        return true;
    }
    if (sbDrag_ == 2) {
        int cols = (int)model_.maxLineLength();
        int pageCols = std::max(1, (int)std::floor((contentW_ - extW_ - xMsg_) / cellW_));
        int maxCol = std::max(0, cols - pageCols);
        int thumbW = hThumb_.right - hThumb_.left;
        int span = contentW_ - thumbW;
        int nl = std::clamp(x - sbDragOff_, 0, std::max(0, span));
        hScrollCols_ = (span > 0) ? (int)std::lround((double)nl * maxCol / span) : 0;
        hScrollCols_ = std::clamp(hScrollCols_, 0, maxCol);
        UpdateScrollBars();
        Invalidate();
        return true;
    }
    return false;
}

void LogView::OnMouseWheel(int delta) {
    // Ctrl+wheel zooms instead of scrolling (fine adjustment over the toolbar pill).
    if (GetKeyState(VK_CONTROL) & 0x8000) {
        ZoomBy(delta > 0 ? 1 : -1);
        return;
    }
    int rows = visibleRows();
    int total = displayCount();
    int maxTop = std::max(0, total - rows);
    int step = 3 * (delta / WHEEL_DELTA);
    int pos = std::clamp(topRow_ - step, 0, maxTop);
    if (pos != topRow_) {
        topRow_ = pos;
        UpdateScrollBars();
        Invalidate();
        NotifyUserScroll();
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

// Timestamp column, left-aligned like DrawColumnText but with the milliseconds
// set apart: the hh:mm:ss head in the normal meta color, the '.' separator very
// faint (so it reads as a divider, not a digit), and the zzz fraction dimmer
// than the head — the eye groups it as "ss | zzz" at a glance. Falls back to a
// plain meta draw when the timestamp carries no fractional part (e.g. EVOware).
void LogView::DrawTimeColumn(float x, float y, float w, std::string_view ts) {
    if (ts.empty()) return;
    // Milliseconds are the '.' + digits that follow the seconds (the last ':') —
    // anchored past the colon so the dots in a yyyy.mm.dd date prefix are ignored.
    size_t colon = ts.rfind(':');
    size_t dot = (colon != std::string_view::npos) ? ts.find('.', colon)
                                                    : std::string_view::npos;
    std::wstring wide = Widen(ts);  // ASCII timestamp → 1:1 byte/char indices
    float tx = x + cellW_;          // left padding (matches DrawColumnText)
    auto seg = [&](size_t from, size_t len, const Color& c) {
        if (!len) return;
        rt_->DrawText(wide.data() + from, (UINT32)len, fmt_[0],
                      D2D1::RectF(tx + (float)from * cellW_, y, x + w, y + lineH_),
                      Brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    if (dot == std::string_view::npos) {
        seg(0, wide.size(), theme_.meta);
        return;
    }
    seg(0, dot, theme_.meta);                                // hh:mm:ss head
    seg(dot, 1, theme_.metaMillisSep);                       // '.' separator
    seg(dot + 1, wide.size() - dot - 1, theme_.metaMillis);  // zzz fraction
}

void LogView::OnPaint() {
    PAINTSTRUCT ps;
    BeginPaint(hwnd_, &ps);
    CreateDeviceResources();
    if (!rt_) { EndPaint(hwnd_, &ps); return; }

    rt_->BeginDraw();
    rt_->Clear(ToD2D(theme_.bg));

    // Gutter strip behind the fixed columns.
    rt_->FillRectangle(D2D1::RectF(0, 0, xMsg_ - cellW_ * 0.5f, (float)contentH_),
                       Brush(theme_.gutterBg));
    rt_->DrawLine(D2D1::Point2F(xMsg_ - cellW_ * 0.5f, 0),
                  D2D1::Point2F(xMsg_ - cellW_ * 0.5f, (float)contentH_),
                  Brush(theme_.gridLine), 1.0f);

    if (deltaMode_) EnsureDeltas();
    const auto& vis = model_.visible();
    int rows = visibleRows();
    int total = displayCount();
    std::vector<Run> runs;
    std::string plainMsg;                          // displayed (tag-stripped) text, for hit marks
    std::vector<std::pair<int, int>> matchRanges;  // [startCol,endCol) hits in plainMsg

    for (int r = 0; r <= rows && topRow_ + r < total; ++r) {
        int dr = topRow_ + r;
        uint32_t vStart, vCount; bool folded; uint32_t runHeadLen, period;
        displayRowInfo(dr, vStart, vCount, folded, runHeadLen, period);
        const LogLine& l = model_.line(vis[vStart]);
        float y = hdrH_ + r * lineH_;
        int absRow = dr;
        float xBand = xMsg_ - cellW_ * 0.5f;
        float msgRight = contentW_ - extW_;  // message viewport ends at the panel

        // Subtle zebra striping on alternate rows (message band only).
        if (absRow & 1)
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)contentW_, y + lineH_),
                               Brush(theme_.rowAlt));

        // Multi-source merge: a thin per-source color bar at the far-left edge of
        // the gutter (the line-number column is offset past it in OnModelChanged
        // so digits never render on top of the bar).
        if (gutterBarW_ > 0)
            rt_->FillRectangle(D2D1::RectF(0, y, gutterBarW_, y + lineH_),
                               Brush(SourceColor(l.srcFileId)));

        // Condensed run: one summary row standing in for vCount folded lines.
        // Show the masked template, the count, and the run's time span, then skip
        // the per-line drawing below.
        if (folded) {
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)contentW_, y + lineH_),
                               Brush(theme_.accentWeak));
            wchar_t no[16];
            swprintf(no, 16, L"%u", l.srcLineNo);
            DrawColumnText(fmt_[0], theme_.lineNo, xLineNo_, y, wLineNo_, no, true);

            const LogLine& last = model_.line(vis[vStart + vCount - 1]);
            std::wstring sig = Widen(MsgSignatureText(model_.msg(l)));
            std::wstring span = L"   (" + Widen(model_.ts(l)) + L" \x2013 " +
                                Widen(model_.ts(last)) + L")";
            wchar_t cnt[48];
            std::wstring summary;
            if (period == 0) {
                // Muted-template fold ("mute this pattern"): the run may mix
                // several muted templates, so lead with the muted marker.
                swprintf(cnt, 48, L"[muted] \x00D7%u   ", vCount);
                summary = L"\x25B8 " + std::wstring(cnt) + sig + L" \x2026" + span;
            } else if (period > 1) {
                // Repeated multi-line block: "[P lines] ×R  <first line> …"
                swprintf(cnt, 48, L"[%u lines] \x00D7%u   ", period, vCount / period);
                summary = L"\x25B8 " + std::wstring(cnt) + sig + L" \x2026" + span;
            } else {
                // Single-line run: "<template>  ×N"
                swprintf(cnt, 48, L"  \x00D7%u", vCount);  // " ×N"
                summary = L"\x25B8 " + sig + cnt + span;
            }
            rt_->PushAxisAlignedClip(D2D1::RectF(xMsg_, y, (float)contentW_, y + lineH_),
                                     D2D1_ANTIALIAS_MODE_ALIASED);
            float fx = xMsg_ - hScrollCols_ * cellW_;
            rt_->DrawText(summary.data(), (UINT32)summary.size(), fmt_[2],  // italic
                          D2D1::RectF(fx, y, (float)contentW_, y + lineH_), Brush(theme_.meta),
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
            rt_->PopAxisAlignedClip();
            continue;
        }

        // Current search-match row: a gentle accent tint + a left accent bar
        // (replaces the old full-row outline; matches the mockup "current line").
        // The bar starts past gutterBarW_ so it never paints over the per-source
        // color bar (otherwise the current row's source color reads as the accent).
        if (absRow == currentMatch_) {
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)contentW_, y + lineH_),
                               Brush(theme_.accentWeak));
            rt_->FillRectangle(
                D2D1::RectF(gutterBarW_, y, gutterBarW_ + std::max(2.0f, cellW_ * 0.35f), y + lineH_),
                Brush(theme_.accent));
        }

        // CRC-failed row tint (spans whole width).
        if (l.hasCrc && !l.crcOk)
            rt_->FillRectangle(D2D1::RectF(xBand, y, (float)contentW_, y + lineH_),
                               Brush(theme_.crcBadBg));

        // Annotated line: a solid amber dot in the line-number gutter's left
        // padding (where right-aligned numbers never reach). Drawn after the
        // source/match bars so it stays legible, and deliberately *just* a dot
        // (no row tint) so it never competes with the per-source color bar.
        // Keyed by line identity, so it survives reload/tail.
        if (annotated_ &&
            annotated_->count(((uint64_t)l.srcFileId << 32) | l.srcLineNo)) {
            float cx = gutterBarW_ + std::max(4.0f, cellW_ * 0.6f);
            float r = std::max(2.5f, cellW_ * 0.35f);
            rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, y + lineH_ * 0.5f), r, r),
                             Brush(theme_.noteMarker));
        }

        // Fixed columns.
        wchar_t no[16];
        swprintf(no, 16, L"%u", l.srcLineNo);
        DrawColumnText(fmt_[0], theme_.lineNo, xLineNo_, y, wLineNo_, no, true);
        DrawColumnText(fmt_[0], theme_.meta, xThread_, y, wThread_,
                       ElideMiddle(Widen(model_.threadName(l.threadId)), threadCells_), false);
        std::string_view tsv = model_.ts(l);
        if (compact_) {
            // Drop the date, keep hh:mm:ss[.zzz]: start two chars before the
            // first ':' (the hour). Handles both yyyy.mm.dd-hh:mm:ss and
            // YYYY-MM-DD HH:MM:SS.mmm timestamp shapes.
            size_t c = tsv.find(':');
            if (c != std::string_view::npos && c >= 2) tsv.remove_prefix(c - 2);
        }
        DrawTimeColumn(xTime_, y, wTime_, tsv);
        if (deltaMode_ && vStart < deltaMs_.size() && deltaMs_[vStart] >= 0) {
            const int64_t d = deltaMs_[vStart];
            wchar_t buf[24];
            if (d < 1000) swprintf(buf, 24, L"+%lld ms", (long long)d);
            else if (d < 60000) swprintf(buf, 24, L"+%.1f s", d / 1000.0);
            else if (d < 3600000) swprintf(buf, 24, L"+%.1f min", d / 60000.0);
            else swprintf(buf, 24, L"+%.1f h", d / 3600000.0);
            // Same-thread deltas are naturally longer (periodic pollers), so
            // their alert tints start later: 1 s / 10 s overall, 10 s / 60 s per thread.
            const int64_t warnAt = deltaMode_ == 2 ? 10000 : 1000;
            const int64_t errAt = deltaMode_ == 2 ? 60000 : 10000;
            const Color c = d >= errAt ? kSevErrorColor : d >= warnAt ? kSevWarnColor
                            : d == 0 ? theme_.metaMillisSep : theme_.metaMillis;
            DrawColumnText(fmt_[0], c, xDelta_, y, wDelta_, buf, true);
        }

        // First row of an expanded run: a ▾ caret in the pad gap before the
        // message so the run can be collapsed again (click zone handled in
        // OnLButtonDown).
        if (runHeadLen > 0) {
            const wchar_t caret = L'\x25BE';
            rt_->DrawText(&caret, 1, fmt_[0],
                          D2D1::RectF(xMsg_ - cellW_ * 1.4f, y, xMsg_, y + lineH_),
                          Brush(theme_.accent), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        // Message area: tokenized, colored runs, horizontally scrolled + clipped.
        rt_->PushAxisAlignedClip(D2D1::RectF(xMsg_, y, msgRight, y + lineH_),
                                 D2D1_ANTIALIAS_MODE_ALIASED);
        runs.clear();
        tok_.tokenize(model_.msg(l), runs);
        float x = xMsg_ - hScrollCols_ * cellW_;
        int plainCells = 0;
        plainMsg.clear();
        for (const Run& run : runs) {
            std::wstring w = Widen(run.text);
            plainCells += (int)w.size();
            if (search_) plainMsg += run.text;  // accumulate the displayed text for hit marks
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
                          D2D1::RectF(x, y, (float)contentW_, y + lineH_), Brush(fg),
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
            int vr = dr;
            if (vr >= r0 && vr <= r1) {
                int from = (vr == r0) ? c0 : 0;
                int to = (vr == r1) ? c1 : plainCells;
                float sx0 = std::max(xMsg_, xMsg_ + (from - hScrollCols_) * cellW_);
                float sx1 = std::min(msgRight, xMsg_ + (to - hScrollCols_) * cellW_);
                if (sx1 > sx0) {
                    const Color& s = theme_.selectionBg;
                    scratchBrush_->SetColor(
                        D2D1::ColorF(s.r / 255.0f, s.g / 255.0f, s.b / 255.0f, 0.40f));
                    rt_->FillRectangle(D2D1::RectF(sx0, y, sx1, y + lineH_), scratchBrush_);
                }
            }
        }

        // Search hits: outline the matched text in each visible row so jumping to
        // a result lands you on a clearly boxed hit. A translucent accent fill
        // (text stays readable, like the selection) plus a solid accent border —
        // what the eye locks onto.
        if (search_ && !plainMsg.empty()) {
            matchRanges.clear();
            search_->matchRangesUtf16(plainMsg, matchRanges);
            const Color& a = theme_.accent;
            for (auto [c0, c1] : matchRanges) {
                float mx0 = std::max(xMsg_, xMsg_ + (c0 - hScrollCols_) * cellW_);
                float mx1 = std::min(msgRight, xMsg_ + (c1 - hScrollCols_) * cellW_);
                if (mx1 <= mx0) continue;  // scrolled out of the message viewport
                scratchBrush_->SetColor(
                    D2D1::ColorF(a.r / 255.0f, a.g / 255.0f, a.b / 255.0f, 0.22f));
                rt_->FillRectangle(D2D1::RectF(mx0, y, mx1, y + lineH_), scratchBrush_);
                scratchBrush_->SetColor(
                    D2D1::ColorF(a.r / 255.0f, a.g / 255.0f, a.b / 255.0f, 0.95f));
                rt_->DrawRectangle(
                    D2D1::RectF(mx0 + 0.5f, y + 0.5f, mx1 - 0.5f, y + lineH_ - 0.5f),
                    scratchBrush_, 1.3f);
            }
        }

    }

    DrawExtractPanel();
    DrawMinimap();
    DrawScrollbars();

    HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
        DiscardDeviceResources();
    EndPaint(hwnd_, &ps);
}

// Owner-drawn scrollbars: a two-tone track (darker before the thumb = scrolled
// past, lighter after = remaining) plus an accent-colored rounded thumb, so the
// position is readable at a glance. Drawn last so they sit over the content.
void LogView::DrawScrollbars() {
    if (!rt_) return;
    auto rf = [](const RECT& r) {
        return D2D1::RectF((float)r.left, (float)r.top, (float)r.right, (float)r.bottom);
    };
    Color before = Shade(theme_.gutterBg, theme_.dark ? 0.55f : 0.80f);  // consumed (darker)
    Color after = Shade(theme_.gutterBg, theme_.dark ? 1.30f : 1.06f);   // remaining (lighter)

    if (vbarOn_) {
        rt_->FillRectangle(D2D1::RectF(vTrack_.left, vTrack_.top, vTrack_.right, vThumb_.top),
                           Brush(before));
        rt_->FillRectangle(D2D1::RectF(vTrack_.left, vThumb_.bottom, vTrack_.right, vTrack_.bottom),
                           Brush(after));
        Color thumb = (sbHover_ == 1 || sbDrag_ == 1) ? Shade(theme_.accent, 1.15f) : theme_.accent;
        float rad = (vThumb_.right - vThumb_.left) * 0.5f;
        rt_->FillRoundedRectangle(D2D1::RoundedRect(rf(vThumb_), rad, rad), Brush(thumb));
    }
    if (hbarOn_) {
        rt_->FillRectangle(D2D1::RectF(hTrack_.left, hTrack_.top, hThumb_.left, hTrack_.bottom),
                           Brush(before));
        rt_->FillRectangle(D2D1::RectF(hThumb_.right, hTrack_.top, hTrack_.right, hTrack_.bottom),
                           Brush(after));
        Color thumb = (sbHover_ == 2 || sbDrag_ == 2) ? Shade(theme_.accent, 1.15f) : theme_.accent;
        float rad = (hThumb_.bottom - hThumb_.top) * 0.5f;
        rt_->FillRoundedRectangle(D2D1::RoundedRect(rf(hThumb_), rad, rad), Brush(thumb));
    }
}

// ---- Data-extraction columns -------------------------------------------------

void LogView::SetExtractColumns(std::vector<ExtractCol> cols) {
    extCols_ = std::move(cols);
    UpdateScrollBars();  // recomputes extW_/hdrH_ and re-clamps scroll positions
    Invalidate();
}

float LogView::extColX(size_t i) const {
    float x = contentW_ - extW_;
    for (size_t k = 0; k < i && k < extCols_.size(); ++k)
        x += extCols_[k].widthChars * cellW_ + cellW_;
    return x;
}

// Column left edge within grab distance of x (anywhere down the panel), or -1.
int LogView::ExtractBoundaryAt(int x, int y) const {
    if (extCols_.empty() || y < 0 || y >= contentH_ || x >= contentW_) return -1;
    const float grab = std::max(4.0f, cellW_ * 0.5f);
    for (size_t i = 0; i < extCols_.size(); ++i) {
        float bx = extColX(i);
        if (std::abs(x - bx) <= grab) return (int)i;
    }
    return -1;
}

// The right-pinned extraction panel: an opaque column block (so it covers any
// message text that ran under it), one value per visible row, plus the header
// band with the field labels across the top.
void LogView::DrawExtractPanel() {
    if (!rt_ || extCols_.empty() || extW_ <= 0) return;
    float x0 = contentW_ - extW_;

    // Panel background + left separator (opaque: hides overhanging message text).
    rt_->FillRectangle(D2D1::RectF(x0, 0, (float)contentW_, (float)contentH_),
                       Brush(theme_.gutterBg));
    rt_->DrawLine(D2D1::Point2F(x0, 0), D2D1::Point2F(x0, (float)contentH_),
                  Brush(theme_.gridLine), 1.0f);

    const auto& vis = model_.visible();
    int rows = visibleRows();
    int total = displayCount();

    // Per-row values (clipped per column, zebra kept in sync with the rows).
    for (int r = 0; r <= rows && topRow_ + r < total; ++r) {
        int dr = topRow_ + r;
        uint32_t vStart, vCount;
        bool folded;
        uint32_t runHeadLen, period;
        displayRowInfo(dr, vStart, vCount, folded, runHeadLen, period);
        float y = hdrH_ + r * lineH_;
        if (dr & 1)
            rt_->FillRectangle(D2D1::RectF(x0 + 1.0f, y, (float)contentW_, y + lineH_),
                               Brush(theme_.rowAlt));
        if (dr == currentMatch_)
            rt_->FillRectangle(D2D1::RectF(x0 + 1.0f, y, (float)contentW_, y + lineH_),
                               Brush(theme_.accentWeak));
        if (!extractValue) continue;
        uint32_t lineIdx = vis[vStart];
        for (size_t c = 0; c < extCols_.size(); ++c) {
            float cx = extColX(c);
            float cw = extCols_[c].widthChars * cellW_ + cellW_;
            std::wstring v = extractValue(lineIdx, c);
            if (v.empty()) continue;
            rt_->PushAxisAlignedClip(
                D2D1::RectF(cx, y, std::min(cx + cw, (float)contentW_), y + lineH_),
                D2D1_ANTIALIAS_MODE_ALIASED);
            rt_->DrawText(v.data(), (UINT32)v.size(), fmt_[0],
                          D2D1::RectF(cx + cellW_ * 0.5f, y, cx + cw, y + lineH_),
                          Brush(theme_.text), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            rt_->PopAxisAlignedClip();
        }
    }

    // Column separators over the rows.
    for (size_t c = 1; c < extCols_.size(); ++c) {
        float cx = extColX(c);
        rt_->DrawLine(D2D1::Point2F(cx, 0), D2D1::Point2F(cx, (float)contentH_),
                      Brush(theme_.gridLine), 1.0f);
    }

    // Header band across the whole content width, labels over their columns.
    rt_->FillRectangle(D2D1::RectF(0, 0, (float)contentW_, hdrH_), Brush(theme_.gutterBg));
    rt_->DrawLine(D2D1::Point2F(0, hdrH_ - 0.5f), D2D1::Point2F((float)contentW_, hdrH_ - 0.5f),
                  Brush(theme_.gridLine), 1.0f);
    for (size_t c = 0; c < extCols_.size(); ++c) {
        float cx = extColX(c);
        float cw = extCols_[c].widthChars * cellW_ + cellW_;
        rt_->DrawLine(D2D1::Point2F(cx, 0), D2D1::Point2F(cx, hdrH_), Brush(theme_.gridLine),
                      1.0f);
        const std::wstring& lb = extCols_[c].label;
        rt_->PushAxisAlignedClip(
            D2D1::RectF(cx, 0, std::min(cx + cw, (float)contentW_), hdrH_),
            D2D1_ANTIALIAS_MODE_ALIASED);
        rt_->DrawText(lb.data(), (UINT32)lb.size(), fmt_[1],  // bold
                      D2D1::RectF(cx + cellW_ * 0.5f, 0, cx + cw, hdrH_), Brush(theme_.meta),
                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
        rt_->PopAxisAlignedClip();
    }
}

void LogView::EnsureSeverity() {
    size_t n = model_.lineCount();
    if (sev_.size() > n) sev_.clear();  // model shrank (reload) — recompute
    size_t from = sev_.size();
    if (from == n) return;

    // Classify by the line's *primary* (first) named style — the formats' actual
    // severity signal, and only the leading one. Pegasus reuses <nok>/<warning>
    // as *inline* markers inside ordinary lines (e.g. "<debug>… real: 811<nok>nok
    // <clear>"), so scanning the whole style set lit up ~240 debug lines; the
    // first style is what gives the line its character. FluentControl prepends
    // <error>/<warning> from Severity (and an inner <Exception> reads as the
    // EXCEPTION style); Director maps its LEVEL likewise. (Text scanning was worse
    // still — it flagged paths like "class\exception\exception.pts".)
    const auto& styles = model_.styleList();
    sev_.resize(n);
    for (size_t i = from; i < n; ++i) {
        auto [ids, cnt] = model_.lineStyles(model_.line(i));
        sev_[i] = cnt ? StyleSeverity(styles[ids[0]].name) : 0;
    }
}

// A full-height severity ruler just left of the vertical scrollbar: every line in
// the visible set maps to a pixel row (error/exception wins over warning over
// none), so problem spots show at a glance and can be clicked to jump there. A
// faint box marks the current viewport.
void LogView::DrawMinimap() {
    if (!rt_ || !mmOn_) return;
    int H = mmTrack_.bottom - mmTrack_.top;
    float x0 = (float)mmTrack_.left, x1 = (float)mmTrack_.right;
    rt_->FillRectangle(D2D1::RectF(x0, 0, x1, (float)contentH_), Brush(theme_.gutterBg));
    rt_->DrawLine(D2D1::Point2F(x0, 0), D2D1::Point2F(x0, (float)contentH_),
                  Brush(theme_.gridLine), 1.0f);

    const auto& vis = model_.visible();
    int nVis = (int)vis.size();
    if (nVis <= 0 || H <= 0) return;
    EnsureSeverity();

    // Collapse lines into one severity per pixel row (max severity wins).
    std::vector<uint8_t> rowSev((size_t)H, 0);
    for (int i = 0; i < nVis; ++i) {
        uint8_t s = sev_[vis[i]];
        if (!s) continue;
        int y = (int)((int64_t)i * H / nVis);
        if (y < 0) y = 0; else if (y >= H) y = H - 1;
        if (s > rowSev[(size_t)y]) rowSev[(size_t)y] = s;
    }
    // Draw runs of equal color (errors over warnings) as 1+ px bands.
    for (int y = 0; y < H;) {
        uint8_t s = rowSev[(size_t)y];
        if (!s) { ++y; continue; }
        int y2 = y + 1;
        while (y2 < H && rowSev[(size_t)y2] == s) ++y2;
        rt_->FillRectangle(D2D1::RectF(x0 + 1.0f, (float)(mmTrack_.top + y), x1,
                                       (float)(mmTrack_.top + y2)),
                           Brush(s == 2 ? kSevError : kSevWarn));
        y = y2;
    }

    // Viewport box: where the on-screen rows sit within the whole document.
    int total = displayCount();
    if (total > 0 && scratchBrush_) {
        int rows = visibleRows();
        float vy0 = mmTrack_.top + (float)topRow_ * H / total;
        float vy1 = mmTrack_.top + (float)std::min(total, topRow_ + rows) * H / total;
        const Color& a = theme_.accent;
        scratchBrush_->SetColor(D2D1::ColorF(a.r / 255.0f, a.g / 255.0f, a.b / 255.0f, 0.18f));
        rt_->FillRectangle(D2D1::RectF(x0 + 1.0f, vy0, x1, vy1), scratchBrush_);
    }
}

void LogView::MinimapJumpTo(int y) {
    int nVis = (int)model_.visible().size();
    if (nVis <= 0 || contentH_ <= 0) return;
    double frac = std::clamp((double)y / contentH_, 0.0, 1.0);
    int vis = std::clamp((int)(frac * nVis), 0, nVis - 1);
    int drow = visibleToDisplay(vis);
    int rows = visibleRows();
    int maxTop = std::max(0, displayCount() - rows);
    topRow_ = std::clamp(drow - rows / 2, 0, maxTop);
    UpdateScrollBars();
    Invalidate();
    NotifyUserScroll();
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
    int total = displayCount();
    if (total == 0) { row = 0; col = 0; return; }
    // Clamp y into the client area so a drag that leaves the window selects to
    // the last *visible* row, not the last row of the whole file. `row` is a
    // display-row index. Rows start under the extraction header band (hdrH_).
    int cy = std::clamp(y - (int)hdrH_, 0, std::max(0, contentH_ - (int)hdrH_ - 1));
    row = std::clamp(topRow_ + (int)std::floor(cy / lineH_), 0, total - 1);
    int c = 0;
    if (x >= xMsg_)
        c = (int)std::floor((x - xMsg_) / cellW_ + 0.5f) + hScrollCols_;
    col = std::clamp(c, 0, rowPlainLen(displayToVisible(row)));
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
    int row = 0, col = 0;
    hitTest(x, y, row, col);

    // Condense: a click on a folded summary row expands it; a click in the caret
    // zone of an expanded run head collapses it again. Neither starts a selection.
    if (foldActive() && row >= 0 && row < (int)disp_.size()) {
        const DisplayRow& d = disp_[row];
        if (d.folded) {
            expandedRuns_.insert(runKeyOf(model_.visible()[d.visStart]));
            RebuildDisplay();
            UpdateScrollBars();
            Invalidate();
            return;
        }
        if (d.runHeadLen > 0 && x < xMsg_) {  // the ▾ caret pad gap
            expandedRuns_.erase(runKeyOf(model_.visible()[d.visStart]));
            RebuildDisplay();
            UpdateScrollBars();
            Invalidate();
            return;
        }
    }

    SetCapture(hwnd_);
    selecting_ = true;
    anchorRow_ = caretRow_ = row;
    anchorCol_ = caretCol_ = col;
    Invalidate();
}

void LogView::OnMouseMove(int x, int y) {
    if (OnScrollbarDrag(x, y)) return;  // dragging a scrollbar thumb
    if (!selecting_) {
        // Highlight the thumb under the pointer.
        POINT p{x, y};
        int h = (vbarOn_ && PtInRect(&vThumb_, p)) ? 1
                : (hbarOn_ && PtInRect(&hThumb_, p)) ? 2 : 0;
        if (h != sbHover_) { sbHover_ = h; Invalidate(); }
        UpdateHoverTip(x, y);
        return;
    }
    // Auto-scroll when dragging past the top/bottom edge so the selection can
    // extend beyond the current viewport.
    int total = displayCount();
    int maxTop = std::max(0, total - visibleRows());
    if (y < 0 && topRow_ > 0) {
        topRow_ = std::max(0, topRow_ - 1);
        UpdateScrollBars();
    } else if (y > contentH_ && topRow_ < maxTop) {
        topRow_ = std::min(maxTop, topRow_ + 1);
        UpdateScrollBars();
    }
    hitTest(x, y, caretRow_, caretCol_);
    Invalidate();
}

void LogView::OnLButtonUp(int x, int y) {
    if (sbDrag_) {  // finished dragging a scrollbar thumb / column edge
        if (sbDrag_ == 4 && extDragCol_ >= 0 && extDragCol_ < (int)extCols_.size() &&
            onExtractColResized)
            onExtractColResized((size_t)extDragCol_, extCols_[(size_t)extDragCol_].widthChars);
        sbDrag_ = 0;
        extDragCol_ = -1;
        ReleaseCapture();
        return;
    }
    if (!selecting_) return;
    selecting_ = false;
    ReleaseCapture();
    hitTest(x, y, caretRow_, caretCol_);
    Invalidate();
    if (onSelectionSpan && anchorRow_ >= 0 && caretRow_ >= 0 && anchorRow_ != caretRow_) {
        int a = displayToVisible(std::min(anchorRow_, caretRow_));
        int b = displayToVisible(std::max(anchorRow_, caretRow_));
        if (a >= 0 && b > a) onSelectionSpan(a, b);
    }
}

void LogView::OnThemeChanged() {
    darkmode::ThemeTooltip(tip_, theme_.dark);
    Invalidate();
}

// A tracking tooltip we position ourselves, so it can show different note text
// per row as the pointer moves. Multi-line text needs a non-negative max width.
void LogView::CreateTip() {
    tip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                           WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, hwnd_, nullptr,
                           (HINSTANCE)GetWindowLongPtrW(hwnd_, GWLP_HINSTANCE), nullptr);
    if (!tip_) return;
    darkmode::ThemeTooltip(tip_, theme_.dark);
    TTTOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    ti.hwnd = hwnd_;
    ti.uId = 1;
    ti.lpszText = const_cast<wchar_t*>(L"");
    SendMessageW(tip_, TTM_ADDTOOLW, 0, (LPARAM)&ti);
    SendMessageW(tip_, TTM_SETMAXTIPWIDTH, 0, 480);  // enables wrapping + explicit '\n'
}

void LogView::HideTip() {
    if (!tip_ || hoverNoteRow_ < 0) return;
    TTTOOLINFOW ti = {};
    ti.cbSize = sizeof(ti);
    ti.hwnd = hwnd_;
    ti.uId = 1;
    SendMessageW(tip_, TTM_TRACKACTIVATE, FALSE, (LPARAM)&ti);
    hoverNoteRow_ = -1;
}

void LogView::UpdateHoverTip(int x, int y) {
    if (!tip_ || !annotated_ || !noteTextForRow) { HideTip(); return; }

    // Only over the content area (not the scrollbar gutters) and over a real row.
    // `row` is a display-row index; convert to a visible row for the annotation
    // lookup and the host callback.
    int total = displayCount();
    int row = (x >= 0 && x < contentW_ && y >= (int)hdrH_ && y < contentH_)
                  ? topRow_ + (int)std::floor((y - hdrH_) / lineH_)
                  : -1;
    if (row < 0 || row >= total) { HideTip(); return; }
    int visRow = displayToVisible(row);

    const LogLine& l = model_.line(model_.visible()[visRow]);
    bool noted = annotated_->count(((uint64_t)l.srcFileId << 32) | l.srcLineNo) != 0;
    if (!noted) { HideTip(); return; }

    // Make sure we get a WM_MOUSELEAVE to hide the tip when the pointer exits.
    if (!tipTracking_) {
        TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd_, 0};
        TrackMouseEvent(&tme);
        tipTracking_ = true;
    }

    if (visRow != hoverNoteRow_) {
        std::wstring text = noteTextForRow(visRow);
        if (text.empty()) { HideTip(); return; }
        TTTOOLINFOW ti = {};
        ti.cbSize = sizeof(ti);
        ti.hwnd = hwnd_;
        ti.uId = 1;
        ti.lpszText = text.data();
        SendMessageW(tip_, TTM_UPDATETIPTEXTW, 0, (LPARAM)&ti);
        SendMessageW(tip_, TTM_TRACKACTIVATE, TRUE, (LPARAM)&ti);
        hoverNoteRow_ = visRow;
    }
    // Follow the cursor (offset so it doesn't sit under the pointer).
    POINT p{x + 16, y + 22};
    ClientToScreen(hwnd_, &p);
    SendMessageW(tip_, TTM_TRACKPOSITION, 0, (LPARAM)MAKELPARAM(p.x, p.y));
}

void LogView::SelectAll() {
    int total = displayCount();
    if (total == 0) return;
    anchorRow_ = 0; anchorCol_ = 0;
    caretRow_ = total - 1; caretCol_ = rowPlainLen(displayToVisible(total - 1));
    Invalidate();
}

void LogView::OnKeyDown(WPARAM key) {
    bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    if (ctrl && key == 'C') { CopySelection(); return; }
    if (ctrl && key == 'A') { SelectAll(); return; }

    // Keyboard scrolling.
    int total = displayCount();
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
        UpdateScrollBars();
        Invalidate();
        NotifyUserScroll();
    }
}

// Append one visible row's styled message (UTF-16 columns [from,to)) as a line.
void LogView::appendExportLine(int visRow, int from, int to, ExportLines& lines) const {
    std::vector<Run> runs;
    rowRuns(visRow, runs);

    std::vector<Run> sliced;
    if (copyMeta_) {
        const LogLine& ml = model_.line(model_.visible()[visRow]);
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

// r0..r1 are *display* rows. A folded run contributes all of its underlying lines
// in full (copy fidelity), so selecting/copying never silently drops the hidden
// noise; a normal row is sliced at the selection endpoints.
void LogView::buildExportRange(int r0, int c0, int r1, int c1, ExportLines& lines) const {
    for (int dr = r0; dr <= r1; ++dr) {
        uint32_t vStart, vCount; bool folded; uint32_t runHeadLen, period;
        displayRowInfo(dr, vStart, vCount, folded, runHeadLen, period);
        if (folded) {
            for (uint32_t k = 0; k < vCount; ++k) {
                int v = (int)vStart + (int)k;
                appendExportLine(v, 0, rowPlainLen(v), lines);
            }
        } else {
            int v = (int)vStart;
            int total = rowPlainLen(v);
            int from = (dr == r0) ? c0 : 0;
            int to = (dr == r1) ? c1 : total;
            appendExportLine(v, from, to, lines);
        }
    }
}

bool LogView::BuildExport(ExportLines& out, bool wholeIfNoSelection) const {
    if (hasSelection()) {
        int r0, c0, r1, c1;
        normalizedSelection(r0, c0, r1, c1);
        buildExportRange(r0, c0, r1, c1, out);
    } else if (wholeIfNoSelection) {
        int n = displayCount();
        if (n == 0) return false;
        buildExportRange(0, 0, n - 1, rowPlainLen(displayToVisible(n - 1)), out);
    }
    return !out.empty();
}

void LogView::CopySelection() {
    if (!hasSelection()) return;
    ExportLines lines;
    BuildExport(lines, /*wholeIfNoSelection=*/false);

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

    // Widen per line: Widen() blanks C0 controls (embedded CR/LF inside a record),
    // so the CRLF separators must be appended after it, not run through it.
    // A multi-line copy ends every line with CRLF; a partial single line stays bare.
    std::wstring wplain;
    for (const auto& line : lines) {
        std::string text;
        for (const Run& r : line) text += r.text;
        wplain += Widen(text);
        if (lines.size() > 1) wplain += L"\r\n";
    }
    put(CF_UNICODETEXT, wplain.c_str(), (wplain.size() + 1) * sizeof(wchar_t));
    put(RegisterClipboardFormatW(L"HTML Format"), html.c_str(), html.size() + 1);
    put(RegisterClipboardFormatW(L"Rich Text Format"), rtf.c_str(), rtf.size() + 1);

    CloseClipboard();
}

}  // namespace lv
