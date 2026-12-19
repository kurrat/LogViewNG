#include "app/ActivityView.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "app/DrawUtil.h"
#include "model/Severity.h"
#include "model/TimeKey.h"

namespace lv {

using draw::CR;

namespace {
constexpr wchar_t kClass[] = L"LogViewNGActivity";

// Round a positive value up to the next 1/2/5 x 10^k step (chart y maximum).
double Nice125(double v) {
    if (v <= 0) return 1;
    double p = std::pow(10.0, std::floor(std::log10(v)));
    double m = v / p;
    double n = (m <= 1) ? 1 : (m <= 2) ? 2 : (m <= 5) ? 5 : 10;
    return n * p;
}

std::wstring FmtRate(double r, bool perMin) {
    wchar_t b[32];
    if (r >= 10) swprintf(b, 32, L"%.0f", r);
    else swprintf(b, 32, L"%.3g", r);
    return std::wstring(b) + (perMin ? L"/min" : L"/s");
}

std::wstring FmtKey(uint64_t k, bool withDate, bool withSecs) {
    TsParts p = UnpackTsKey(k);
    wchar_t b[40];
    if (withDate && withSecs)
        swprintf(b, 40, L"%02llu-%02llu %02llu:%02llu:%02llu", p.M, p.D, p.h, p.m, p.s);
    else if (withDate)
        swprintf(b, 40, L"%02llu-%02llu %02llu:%02llu", p.M, p.D, p.h, p.m);
    else if (withSecs)
        swprintf(b, 40, L"%02llu:%02llu:%02llu", p.h, p.m, p.s);
    else
        swprintf(b, 40, L"%02llu:%02llu", p.h, p.m);
    return b;
}

// Linear blend of two theme colors (t = 0 -> a, 1 -> b).
Color Mix(const Color& a, const Color& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    auto ch = [&](uint8_t x, uint8_t y) { return (uint8_t)std::lround(x + (y - x) * t); };
    return Color(ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b));
}

const wchar_t* kWeekday[7] = {L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat", L"Sun"};

std::wstring FmtDur(uint64_t ms) {
    if (ms >= 3600000 && ms % 3600000 == 0) return std::to_wstring(ms / 3600000) + L" h";
    if (ms >= 60000 && ms % 60000 == 0) return std::to_wstring(ms / 60000) + L" min";
    return std::to_wstring(ms / 1000) + L" s";
}
}  // namespace

ActivityView::~ActivityView() {
    if (font_) DeleteObject(font_);
}

void ActivityView::RegisterClass(HINSTANCE hinst) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &ActivityView::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    ::RegisterClassExW(&wc);
}

HWND ActivityView::Create(HINSTANCE hinst, HWND parent) {
    hwnd_ = CreateWindowExW(0, kClass, L"", WS_CHILD, 0, 0, 10, 10, parent, nullptr, hinst, this);
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    RebuildFont();
    return hwnd_;
}

void ActivityView::RebuildFont() {
    if (font_) DeleteObject(font_);
    font_ = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void ActivityView::OnDpiChanged(int dpi) {
    if (dpi <= 0) dpi = 96;
    dpi_ = dpi;
    RebuildFont();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ActivityView::ApplyTheme() {
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ActivityView::setData(std::vector<Series> series, uint64_t firstKey, uint64_t bucketMs,
                           std::vector<uint32_t> warnCounts, std::vector<uint32_t> errCounts) {
    series_ = std::move(series);
    warn_ = std::move(warnCounts);
    err_ = std::move(errCounts);
    firstKey_ = firstKey;
    bucketMs_ = bucketMs ? bucketMs : 1000;
    buckets_ = 0;
    maxCount_ = 0;
    for (const Series& s : series_) {
        buckets_ = std::max(buckets_, s.counts.size());
        for (uint32_t c : s.counts) maxCount_ = std::max(maxCount_, c);
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ActivityView::setHeatmap(HeatmapData h) {
    heat_ = std::move(h);
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void ActivityView::setHeatmapMode(bool on) {
    heatMode_ = on;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

int ActivityView::HeatCellAt(POINT p) const {
    if (!heatMode_ || heat_.rows == 0 || heatRowH_ <= 0 || heatCellW_ <= 0 ||
        !PtInRect(&heatGrid_, p))
        return -1;
    int col = (int)((p.x - heatGrid_.left) / heatCellW_);
    int row = (p.y - heatGrid_.top) / heatRowH_;
    if (col < 0 || col >= 24 || row < 0 || row >= (int)heat_.rows) return -1;
    return row * 24 + col;
}

uint64_t ActivityView::KeyAtX(int x) const {
    int w = plot_.right - plot_.left;
    if (w <= 0 || spanMs() == 0) return firstKey_;
    x = std::clamp(x, (int)plot_.left, (int)plot_.right - 1);
    return firstKey_ + (uint64_t)(x - plot_.left) * spanMs() / (uint64_t)w;
}

LRESULT CALLBACK ActivityView::WndProcThunk(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    ActivityView* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        self = static_cast<ActivityView*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ActivityView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, w, l);
    return DefWindowProcW(hwnd, msg, w, l);
}

LRESULT ActivityView::WndProc(UINT msg, WPARAM w, LPARAM l) {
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
            Paint(mem, rc);
            BitBlt(hdc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, ob);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!tracking_) {
                TRACKMOUSEEVENT tme = {sizeof(tme), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&tme);
                tracking_ = true;
            }
            hover_ = true;
            hoverPt_ = POINT{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSELEAVE:
            tracking_ = false;
            if (hover_) {
                hover_ = false;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            if (PtInRect(&scaleBtn_, p)) {
                logScale_ = !logScale_;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&modeBtn_, p)) {
                heatMode_ = !heatMode_;
                InvalidateRect(hwnd_, nullptr, FALSE);
                if (onModeChanged) onModeChanged(heatMode_);
                return 0;
            }
            if (heatMode_) {
                int c = HeatCellAt(p);
                if (c >= 0 && heat_.firstKey[(size_t)c] && onJumpToTime)
                    onJumpToTime(heat_.firstKey[(size_t)c]);
                return 0;
            }
            if (maxCount_ && onJumpToTime && PtInRect(&plot_, p)) onJumpToTime(KeyAtX(p.x));
            return 0;
        }
        case WM_SETCURSOR: {
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            int hc = HeatCellAt(p);
            bool hot = heatMode_ ? (hc >= 0 && heat_.firstKey[(size_t)hc] != 0)
                                 : (maxCount_ && PtInRect(&plot_, p));
            if (PtInRect(&scaleBtn_, p) || PtInRect(&modeBtn_, p) || hot) {
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, w, l);
}

void ActivityView::Paint(HDC hdc, const RECT& rc) {
    HBRUSH bg = CreateSolidBrush(CR(theme_.chromeBg));
    FillRect(hdc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ of = SelectObject(hdc, font_);
    plot_ = RECT{0, 0, 0, 0};
    heatGrid_ = RECT{0, 0, 0, 0};
    DrawChips(hdc, rc);
    if (heatMode_) {
        PaintHeatmap(hdc, rc);
        SelectObject(hdc, of);
        return;
    }

    if (series_.empty() || buckets_ == 0 || maxCount_ == 0) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc, L"No timestamped lines to chart", -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(hdc, of);
        return;
    }

    // Y scale: lines per bucket shown as a rate; the unit follows the bucket
    // width so numbers stay readable (a 5 min bucket reads better in lines/min).
    bool perMin = bucketMs_ >= 60000;
    double rateScale = (perMin ? 60000.0 : 1000.0) / (double)bucketMs_;
    double niceMax = Nice125((double)maxCount_ * rateScale);
    double logDen = std::log10(1.0 + (double)maxCount_);
    // Baseline-relative height fraction for a per-bucket line count. The log
    // form is log10(1+count): zero stays exactly on the baseline and a single
    // line still shows as a bump.
    auto yFrac = [&](double count) {
        if (logScale_) return std::log10(1.0 + count) / logDen;
        return count * rateScale / niceMax;
    };

    // Gridline ticks (height fraction + rate label). Linear: 0 / 50% / 100% of
    // the nice max. Log: the count decades up to the max, plus the max itself.
    struct Tick { double frac; std::wstring label; };
    std::vector<Tick> ticks;
    ticks.push_back({0.0, L"0"});
    if (logScale_) {
        for (double c = 1; c < (double)maxCount_; c *= 10)
            ticks.push_back({yFrac(c), FmtRate(c * rateScale, perMin)});
        ticks.push_back({1.0, FmtRate((double)maxCount_ * rateScale, perMin)});
    } else {
        ticks.push_back({0.5, FmtRate(niceMax / 2, perMin)});
        ticks.push_back({1.0, FmtRate(niceMax, perMin)});
    }

    int padL = 0;
    for (const Tick& t : ticks) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, t.label.c_str(), (int)t.label.size(), &sz);
        padL = std::max(padL, (int)sz.cx);
    }
    padL += S(12);
    int legendH = S(20);
    RECT plot{padL, legendH + S(4), rc.right - S(12), rc.bottom - S(20)};
    if (plot.right - plot.left < S(24) || plot.bottom - plot.top < S(24)) {
        SelectObject(hdc, of);
        return;
    }
    plot_ = plot;
    int plotW = plot.right - plot.left, plotH = plot.bottom - plot.top;

    // Legend: swatch + source name per series (identity also lives in the
    // SOURCES panel, whose swatches use the same hues).
    {
        int x = plot.left, y = S(3);
        for (const Series& s : series_) {
            SIZE ts{};
            GetTextExtentPoint32W(hdc, s.name.c_str(), (int)s.name.size(), &ts);
            int w = S(10) + S(5) + ts.cx + S(14);
            if (x + w > modeBtn_.left - S(8)) break;
            RECT sw{x, y + S(3), x + S(10), y + S(13)};
            HBRUSH b = CreateSolidBrush(CR(s.color));
            FillRect(hdc, &sw, b);
            DeleteObject(b);
            SetTextColor(hdc, CR(theme_.muted));
            RECT tr{x + S(15), y, plot.right, y + S(16)};
            DrawTextW(hdc, s.name.c_str(), -1, &tr,
                      DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            x += w;
        }
    }

    // Horizontal gridlines. Drawn top-down; a tick that would crowd the one
    // above it (many decades in a short panel) is skipped — except the baseline.
    HPEN grid = CreatePen(PS_SOLID, 1, CR(theme_.gridLine));
    HGDIOBJ op = SelectObject(hdc, grid);
    SetTextColor(hdc, CR(theme_.faint));
    int lastY = INT_MIN;
    for (size_t i = ticks.size(); i-- > 0;) {
        int y = plot.bottom - (int)std::lround(ticks[i].frac * plotH);
        if (ticks[i].frac > 0.0 && lastY != INT_MIN && y - lastY < S(14)) continue;
        lastY = y;
        MoveToEx(hdc, plot.left, y, nullptr);
        LineTo(hdc, plot.right, y);
        RECT lr{0, y - S(8), plot.left - S(6), y + S(8)};
        DrawTextW(hdc, ticks[i].label.c_str(), -1, &lr,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Vertical time ticks: the smallest "nice" step that keeps labels apart.
    // Every step divides a day, so ticks align to wall-clock boundaries (tsKey
    // arithmetic is ms-linear; a day is exactly 86'400'000).
    static const uint64_t kTickSteps[] = {1000,    5000,     15000,    30000,    60000,
                                          300000,  900000,   1800000,  3600000,  10800000,
                                          21600000, 43200000, 86400000};
    uint64_t span = spanMs();
    uint64_t maxTicks = (uint64_t)std::max(2, plotW / S(90));
    uint64_t tick = kTickSteps[std::size(kTickSteps) - 1];
    for (uint64_t s : kTickSteps)
        if (span / s <= maxTicks) { tick = s; break; }
    while (span / tick > maxTicks) tick *= 2;
    bool withDate = span > 86400000 || tick >= 86400000;
    bool withSecs = tick < 60000;
    uint64_t t0 = firstKey_ - firstKey_ % tick;
    if (t0 < firstKey_) t0 += tick;
    for (uint64_t t = t0; t <= firstKey_ + span; t += tick) {
        int x = plot.left + (int)((t - firstKey_) * (uint64_t)plotW / span);
        if (x <= plot.left || x >= plot.right) continue;
        MoveToEx(hdc, x, plot.top, nullptr);
        LineTo(hdc, x, plot.bottom);
        std::wstring lbl = FmtKey(t, withDate, withSecs);
        RECT lr{x - S(60), plot.bottom + S(3), x + S(60), rc.bottom};
        DrawTextW(hdc, lbl.c_str(), -1, &lr, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(hdc, op);
    DeleteObject(grid);

    // Severity strip along the x axis (the canvas minimap's colors): a thin
    // band just under the baseline marks buckets holding warnings (amber) or
    // errors/exceptions (red); red wins where both land on one pixel column.
    if (!warn_.empty() || !err_.empty()) {
        std::vector<uint8_t> colSev((size_t)plotW, 0);
        for (int px = 0; px < plotW; ++px) {
            size_t b0 = (size_t)((uint64_t)px * buckets_ / (uint64_t)plotW);
            size_t b1 = (size_t)((uint64_t)(px + 1) * buckets_ / (uint64_t)plotW);
            if (b1 <= b0) b1 = b0 + 1;
            uint8_t s = 0;
            for (size_t b = b0; b < b1 && b < buckets_; ++b) {
                if (b < err_.size() && err_[b]) { s = 2; break; }
                if (b < warn_.size() && warn_[b]) s = 1;
            }
            colSev[(size_t)px] = s;
        }
        int sy0 = plot.bottom + 1, sy1 = plot.bottom + 1 + S(2);
        for (int px = 0; px < plotW;) {
            uint8_t s = colSev[(size_t)px];
            if (!s) { ++px; continue; }
            int px2 = px + 1;
            while (px2 < plotW && colSev[(size_t)px2] == s) ++px2;
            RECT sr{plot.left + px, sy0, plot.left + px2, sy1};
            HBRUSH sb = CreateSolidBrush(CR(s == 2 ? kSevErrorColor : kSevWarnColor));
            FillRect(hdc, &sr, sb);
            DeleteObject(sb);
            px = px2;
        }
    }

    // Series polylines (2 px, swatch color). One point per pixel column taking
    // the max of the buckets that land in it, so short spikes stay visible even
    // when many buckets share a column.
    std::vector<POINT> pts;
    pts.reserve((size_t)plotW);
    for (const Series& s : series_) {
        uint32_t smax = 0;
        for (uint32_t c : s.counts) smax = std::max(smax, c);
        if (!smax) continue;  // an undated source would just retrace the baseline
        pts.clear();
        for (int px = 0; px < plotW; ++px) {
            size_t b0 = (size_t)((uint64_t)px * buckets_ / (uint64_t)plotW);
            size_t b1 = (size_t)((uint64_t)(px + 1) * buckets_ / (uint64_t)plotW);
            if (b1 <= b0) b1 = b0 + 1;
            uint32_t v = 0;
            for (size_t b = b0; b < b1 && b < s.counts.size(); ++b) v = std::max(v, s.counts[b]);
            int y = plot.bottom - (int)std::lround(yFrac((double)v) * plotH);
            pts.push_back(POINT{plot.left + px, std::max((int)plot.top, y)});
        }
        HPEN pen = CreatePen(PS_SOLID, S(2), CR(s.color));
        HGDIOBJ osp = SelectObject(hdc, pen);
        Polyline(hdc, pts.data(), (int)pts.size());
        SelectObject(hdc, osp);
        DeleteObject(pen);
    }

    if (hover_ && PtInRect(&plot, hoverPt_)) DrawHover(hdc, rc, plot, rateScale, perMin);
    SelectObject(hdc, of);
}

// Crosshair + readout for the bucket under the cursor: the bucket's time (and
// width) on top, then each source's line count with its swatch dot.
void ActivityView::DrawHover(HDC hdc, const RECT& rc, const RECT& plot, double /*rateScale*/,
                             bool /*perMin*/) {
    HPEN hair = CreatePen(PS_SOLID, 1, CR(theme_.borderStrong));
    HGDIOBJ op = SelectObject(hdc, hair);
    MoveToEx(hdc, hoverPt_.x, plot.top, nullptr);
    LineTo(hdc, hoverPt_.x, plot.bottom);
    SelectObject(hdc, op);
    DeleteObject(hair);

    uint64_t key = KeyAtX(hoverPt_.x);
    size_t b = (size_t)((key - firstKey_) / bucketMs_);
    if (b >= buckets_) b = buckets_ - 1;

    uint64_t span = spanMs();
    std::wstring title = FmtKey(firstKey_ + (uint64_t)b * bucketMs_, span > 86400000,
                                bucketMs_ < 60000) +
                         L"  \x00B7  " + FmtDur(bucketMs_);
    std::vector<std::wstring> lines;
    std::vector<Color> dots;  // parallel: the row's swatch color
    for (const Series& s : series_) {
        uint32_t v = (b < s.counts.size()) ? s.counts[b] : 0;
        lines.push_back(s.name + L"   " + draw::Grouped(v));
        dots.push_back(s.color);
    }
    // Severity row (only when the bucket has any): matches the x-axis strip.
    uint32_t nErr = (b < err_.size()) ? err_[b] : 0;
    uint32_t nWarn = (b < warn_.size()) ? warn_[b] : 0;
    if (nErr || nWarn) {
        std::wstring t;
        if (nErr) t = draw::Grouped(nErr) + (nErr == 1 ? L" error" : L" errors");
        if (nWarn) {
            if (!t.empty()) t += L"  \x00B7  ";
            t += draw::Grouped(nWarn) + (nWarn == 1 ? L" warning" : L" warnings");
        }
        lines.push_back(std::move(t));
        dots.push_back(nErr ? kSevErrorColor : kSevWarnColor);
    }

    int rowH = S(16), pad = S(8);
    SIZE ts{};
    GetTextExtentPoint32W(hdc, title.c_str(), (int)title.size(), &ts);
    int w = ts.cx;
    for (const std::wstring& t : lines) {
        GetTextExtentPoint32W(hdc, t.c_str(), (int)t.size(), &ts);
        w = std::max(w, S(14) + (int)ts.cx);  // room for the swatch dot
    }
    int boxW = w + 2 * pad;
    int boxH = (1 + (int)lines.size()) * rowH + 2 * S(6);
    int bx = hoverPt_.x + S(14);
    if (bx + boxW > rc.right - S(4)) bx = hoverPt_.x - S(14) - boxW;
    int by = std::clamp((int)hoverPt_.y - boxH / 2, (int)plot.top, std::max((int)plot.top, (int)plot.bottom - boxH));

    RECT box{bx, by, bx + boxW, by + boxH};
    draw::FillRound(hdc, box, S(6), CR(theme_.chromeSoft));
    draw::FrameRound(hdc, box, S(6), CR(theme_.borderStrong), 1);

    int y = by + S(6);
    SetTextColor(hdc, CR(theme_.muted));
    RECT tr{bx + pad, y, bx + boxW - pad, y + rowH};
    DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += rowH;
    for (size_t i = 0; i < lines.size(); ++i) {
        RECT dot{bx + pad, y + S(4), bx + pad + S(8), y + S(12)};
        HBRUSH db = CreateSolidBrush(CR(dots[i]));
        FillRect(hdc, &dot, db);
        DeleteObject(db);
        SetTextColor(hdc, CR(theme_.chromeText));
        RECT lr{bx + pad + S(14), y, bx + boxW - pad, y + rowH};
        DrawTextW(hdc, lines[i].c_str(), -1, &lr,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        y += rowH;
    }
}

// Legend-row chips at the right edge: [heatmap] [lin|log]. The heatmap chip
// accents while the grid shows, the scale chip while the log scale is active
// (it shades the heatmap cells too).
void ActivityView::DrawChips(HDC hdc, const RECT& rc) {
    auto chip = [&](const wchar_t* lbl, int right, bool on) {
        SIZE sz{};
        GetTextExtentPoint32W(hdc, lbl, (int)wcslen(lbl), &sz);
        RECT r{right - sz.cx - 2 * S(7), S(2), right, S(2) + S(17)};
        draw::FrameRound(hdc, r, S(6), CR(on ? theme_.accent : theme_.borderStrong), 1);
        SetTextColor(hdc, CR(on ? theme_.accent : theme_.muted));
        RECT tr = r;
        DrawTextW(hdc, lbl, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return r;
    };
    scaleBtn_ = chip(logScale_ ? L"log" : L"lin", rc.right - S(12), logScale_);
    modeBtn_ = chip(L"heatmap", scaleBtn_.left - S(6), heatMode_);
}

// Lines per (day, hour): one row per calendar day (or weekday on long spans),
// 24 hour columns, cell shade = line count (log or linear, like the chart's
// y axis), a red/amber foot on cells holding errors/warnings.
void ActivityView::PaintHeatmap(HDC hdc, const RECT& rc) {
    if (heat_.rows == 0 || heat_.maxCount == 0) {
        SetTextColor(hdc, CR(theme_.faint));
        RECT r = rc;
        DrawTextW(hdc, L"No timestamped lines to chart", -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        return;
    }
    auto rowLabel = [&](size_t r) -> std::wstring {
        std::wstring wd = kWeekday[heat_.rowWeekday[r] % 7];
        if (heat_.byWeekday) return wd;
        TsParts p = UnpackTsKey(heat_.rowKey[r]);
        wchar_t b[24];
        swprintf(b, 24, L"%ls %02llu-%02llu", wd.c_str(), p.M, p.D);
        return b;
    };

    // Title + shade ramp on the legend row (left of the chips).
    int x = S(12);
    {
        std::wstring title = heat_.byWeekday ? L"Lines per hour \x00B7 by weekday, all weeks summed"
                                             : L"Lines per hour";
        SIZE ts{};
        GetTextExtentPoint32W(hdc, title.c_str(), (int)title.size(), &ts);
        SetTextColor(hdc, CR(theme_.muted));
        RECT tr{x, S(3), modeBtn_.left - S(8), S(3) + S(16)};
        DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        int rx = x + ts.cx + S(16);
        const wchar_t* lo = L"fewer";
        const wchar_t* hi = L"more";
        SIZE lz{}, hz{};
        GetTextExtentPoint32W(hdc, lo, 5, &lz);
        GetTextExtentPoint32W(hdc, hi, 4, &hz);
        int need = lz.cx + S(6) + 5 * S(12) + S(6) + hz.cx;
        if (rx + need < modeBtn_.left - S(8)) {
            SetTextColor(hdc, CR(theme_.faint));
            RECT lr{rx, S(3), rx + lz.cx, S(19)};
            DrawTextW(hdc, lo, -1, &lr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            rx += lz.cx + S(6);
            for (int i = 0; i < 5; ++i) {
                RECT sw{rx, S(5), rx + S(10), S(15)};
                HBRUSH b = CreateSolidBrush(CR(Mix(theme_.chromeSoft, theme_.accent, 0.15 + 0.85 * i / 4.0)));
                FillRect(hdc, &sw, b);
                DeleteObject(b);
                rx += S(12);
            }
            rx += S(6) - S(2);
            RECT hr{rx, S(3), rx + hz.cx, S(19)};
            DrawTextW(hdc, hi, -1, &hr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        }
    }

    // Row-label column width.
    int labW = 0;
    for (size_t r = 0; r < heat_.rows; ++r) {
        std::wstring l = rowLabel(r);
        SIZE sz{};
        GetTextExtentPoint32W(hdc, l.c_str(), (int)l.size(), &sz);
        labW = std::max(labW, (int)sz.cx);
    }
    int left = S(12) + labW + S(8);
    int top = S(20) + S(6);
    int right = rc.right - S(12);
    int bottom = rc.bottom - S(20);
    if (right - left < 24 * 2 || bottom - top < (int)heat_.rows) return;
    heatCellW_ = (double)(right - left) / 24.0;
    heatRowH_ = std::min((bottom - top) / (int)heat_.rows, S(26));
    if (heatRowH_ < 1) return;
    heatGrid_ = RECT{left, top, right, top + heatRowH_ * (int)heat_.rows};

    double logDen = std::log10(1.0 + (double)heat_.maxCount);
    auto frac = [&](uint32_t c) {
        return logScale_ ? std::log10(1.0 + (double)c) / logDen : (double)c / heat_.maxCount;
    };
    bool gap = heatCellW_ >= S(8) && heatRowH_ >= S(6);  // 1 px gutter between cells
    for (size_t r = 0; r < heat_.rows; ++r) {
        for (int h = 0; h < 24; ++h) {
            size_t c = r * 24 + (size_t)h;
            RECT cr{left + (int)std::lround(h * heatCellW_), top + (int)r * heatRowH_,
                    left + (int)std::lround((h + 1) * heatCellW_), top + ((int)r + 1) * heatRowH_};
            if (gap) { cr.right -= 1; cr.bottom -= 1; }
            uint32_t n = heat_.count[c];
            Color fill = n ? Mix(theme_.chromeSoft, theme_.accent, 0.15 + 0.85 * frac(n))
                           : theme_.chromeSoft;
            HBRUSH b = CreateSolidBrush(CR(fill));
            FillRect(hdc, &cr, b);
            DeleteObject(b);
            if (heat_.err[c] || heat_.warn[c]) {  // severity foot (minimap colors)
                int fh = std::max(2, (int)(cr.bottom - cr.top) / 5);
                RECT fr{cr.left, cr.bottom - fh, cr.right, cr.bottom};
                HBRUSH sb = CreateSolidBrush(CR(heat_.err[c] ? kSevErrorColor : kSevWarnColor));
                FillRect(hdc, &fr, sb);
                DeleteObject(sb);
            }
        }
    }

    // Row labels: thin out when rows are shorter than the text.
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    int every = std::max(1, (int)((tm.tmHeight + heatRowH_ - 1) / heatRowH_));
    SetTextColor(hdc, CR(theme_.muted));
    for (size_t r = 0; r < heat_.rows; r += (size_t)every) {
        std::wstring l = rowLabel(r);
        int cy = top + (int)r * heatRowH_ + heatRowH_ / 2;
        RECT lr{S(12), cy - S(8), left - S(8), cy + S(8)};
        DrawTextW(hdc, l.c_str(), -1, &lr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    // Hour labels under the grid, every 1/2/3/6 h so they never touch.
    int step = 1;
    for (int s : {1, 2, 3, 6}) {
        step = s;
        if (heatCellW_ * s >= S(26)) break;
    }
    SetTextColor(hdc, CR(theme_.faint));
    for (int h = 0; h < 24; h += step) {
        int cx = left + (int)std::lround((h + 0.5) * heatCellW_);
        wchar_t b[4];
        swprintf(b, 4, L"%02d", h);
        RECT lr{cx - S(20), heatGrid_.bottom + S(3), cx + S(20), rc.bottom};
        DrawTextW(hdc, b, -1, &lr, DT_CENTER | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
    }

    if (hover_) {
        int c = HeatCellAt(hoverPt_);
        if (c >= 0) DrawHeatHover(hdc, rc, c);
    }
}

// Hover readout for one heatmap cell: day + hour range, line count, and the
// cell's error/warning counts; the cell itself gets an outline.
void ActivityView::DrawHeatHover(HDC hdc, const RECT& rc, int cell) {
    size_t r = (size_t)cell / 24;
    int h = cell % 24;
    RECT cr{heatGrid_.left + (int)std::lround(h * heatCellW_), heatGrid_.top + (int)r * heatRowH_,
            heatGrid_.left + (int)std::lround((h + 1) * heatCellW_), heatGrid_.top + ((int)r + 1) * heatRowH_};
    HBRUSH fb = CreateSolidBrush(CR(theme_.chromeText));
    FrameRect(hdc, &cr, fb);
    DeleteObject(fb);

    wchar_t b[64];
    std::wstring day;
    if (heat_.byWeekday) {
        day = std::wstring(kWeekday[heat_.rowWeekday[r] % 7]) + L" (all weeks)";
    } else {
        TsParts p = UnpackTsKey(heat_.rowKey[r]);
        swprintf(b, 64, L"%ls %04llu-%02llu-%02llu", kWeekday[heat_.rowWeekday[r] % 7], p.Y, p.M, p.D);
        day = b;
    }
    swprintf(b, 64, L"  \x00B7  %02d:00\x2013%02d:00", h, (h + 1) % 24);
    std::wstring title = day + b;
    uint32_t n = heat_.count[(size_t)cell], ne = heat_.err[(size_t)cell], nw = heat_.warn[(size_t)cell];
    std::vector<std::wstring> lines{draw::Grouped(n) + (n == 1 ? L" line" : L" lines")};
    std::vector<Color> dots{Mix(theme_.chromeSoft, theme_.accent, 0.85)};
    if (ne || nw) {
        std::wstring t;
        if (ne) t = draw::Grouped(ne) + (ne == 1 ? L" error" : L" errors");
        if (nw) {
            if (!t.empty()) t += L"  \x00B7  ";
            t += draw::Grouped(nw) + (nw == 1 ? L" warning" : L" warnings");
        }
        lines.push_back(std::move(t));
        dots.push_back(ne ? kSevErrorColor : kSevWarnColor);
    }
    if (n) {
        lines.push_back(L"click to jump to the first line");
        dots.push_back(Color());
    }

    int rowH = S(16), pad = S(8);
    SIZE ts{};
    GetTextExtentPoint32W(hdc, title.c_str(), (int)title.size(), &ts);
    int w = ts.cx;
    for (const std::wstring& t : lines) {
        GetTextExtentPoint32W(hdc, t.c_str(), (int)t.size(), &ts);
        w = std::max(w, S(14) + (int)ts.cx);
    }
    int boxW = w + 2 * pad;
    int boxH = (1 + (int)lines.size()) * rowH + 2 * S(6);
    int bx = cr.right + S(10);
    if (bx + boxW > rc.right - S(4)) bx = cr.left - S(10) - boxW;
    bx = std::max(bx, (int)S(4));
    int by = std::clamp((int)cr.top - boxH / 2, 0, std::max(0, (int)rc.bottom - boxH));

    RECT box{bx, by, bx + boxW, by + boxH};
    draw::FillRound(hdc, box, S(6), CR(theme_.chromeSoft));
    draw::FrameRound(hdc, box, S(6), CR(theme_.borderStrong), 1);
    int y = by + S(6);
    SetTextColor(hdc, CR(theme_.muted));
    RECT tr{bx + pad, y, bx + boxW - pad, y + rowH};
    DrawTextW(hdc, title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    y += rowH;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (dots[i].set) {
            RECT dot{bx + pad, y + S(4), bx + pad + S(8), y + S(12)};
            HBRUSH db = CreateSolidBrush(CR(dots[i]));
            FillRect(hdc, &dot, db);
            DeleteObject(db);
        }
        SetTextColor(hdc, CR(dots[i].set ? theme_.chromeText : theme_.faint));
        RECT lr{bx + pad + S(14), y, bx + boxW - pad, y + rowH};
        DrawTextW(hdc, lines[i].c_str(), -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        y += rowH;
    }
}

}  // namespace lv
