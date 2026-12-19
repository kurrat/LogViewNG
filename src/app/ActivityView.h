// "Log Activity" chart (results-panel tab): log lines per time bucket, one
// series per loaded source drawn in the same hue as its SOURCES swatch, on a
// GDI canvas. X is the merged time axis (tsKey deltas are linear in ms), Y the
// line rate (lines/s or lines/min depending on the bucket width). Hovering
// shows a crosshair + per-source counts for the bucket under the cursor;
// clicking asks the host to jump the main view to that time.
//
// A second view mode (the "heatmap" chip) shows lines per (day, hour) as a
// shaded grid — calendar days for runs up to a month, weekdays beyond — with
// the same warning/error marks and click-to-jump.
#pragma once

#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "analysis/Analytics.h"
#include "parse/Style.h"
#include "view/Theme.h"

namespace lv {

class ActivityView {
 public:
    struct Series {
        std::wstring name;             // source file leaf
        Color color;                   // SourceColor(id) — matches the panel swatch
        std::vector<uint32_t> counts;  // lines per bucket
    };

    explicit ActivityView(const Theme& theme) : theme_(theme) {}
    ~ActivityView();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    void OnDpiChanged(int dpi);
    void ApplyTheme();

    // Replace the chart data. Bucket 0 starts at tsKey `firstKey`; every bucket
    // spans `bucketMs` (an empty series vector clears the chart). `warnCounts` /
    // `errCounts` are per-bucket warning / error line totals across all charted
    // sources; they feed the severity strip along the x axis.
    void setData(std::vector<Series> series, uint64_t firstKey, uint64_t bucketMs,
                 std::vector<uint32_t> warnCounts = {}, std::vector<uint32_t> errCounts = {});

    // Heatmap mode data (ComputeHeatmap; empty rows clear it).
    void setHeatmap(HeatmapData h);
    bool heatmapMode() const { return heatMode_; }
    void setHeatmapMode(bool on);

    std::function<void(uint64_t tsKey)> onJumpToTime;  // click inside the plot
    std::function<void(bool heatmap)> onModeChanged;   // the heatmap chip was toggled

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void RebuildFont();
    void Paint(HDC hdc, const RECT& rc);
    void DrawHover(HDC hdc, const RECT& rc, const RECT& plot, double rateScale, bool perMin);
    void DrawChips(HDC hdc, const RECT& rc);  // heatmap + lin/log chips, legend row right
    void PaintHeatmap(HDC hdc, const RECT& rc);
    void DrawHeatHover(HDC hdc, const RECT& rc, int cell);
    int HeatCellAt(POINT p) const;  // cell index under p, -1 = none
    uint64_t spanMs() const { return (uint64_t)buckets_ * bucketMs_; }
    uint64_t KeyAtX(int x) const;  // plot x -> tsKey (clamped to the data span)

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;  // axis labels / legend / hover readout
    int dpi_ = 96;

    std::vector<Series> series_;
    std::vector<uint32_t> warn_, err_;  // per-bucket severity totals (x-axis strip)
    uint64_t firstKey_ = 0;
    uint64_t bucketMs_ = 1000;
    size_t buckets_ = 0;
    uint32_t maxCount_ = 0;

    // Y scale: log10(1+count) by default so a startup burst (thousands of
    // lines/s) can't flatten the main run's activity into the baseline; the
    // legend-row chip toggles back to linear.
    bool logScale_ = true;

    RECT plot_{};      // data area of the last paint (mouse hit-testing)
    RECT scaleBtn_{};  // lin/log toggle chip (legend row, right edge)
    RECT modeBtn_{};   // chart/heatmap toggle chip (left of the lin/log chip)

    HeatmapData heat_;
    bool heatMode_ = false;
    RECT heatGrid_{};          // cell area of the last heatmap paint
    double heatCellW_ = 0;     // px per hour column
    int heatRowH_ = 0;         // px per row
    bool hover_ = false;
    POINT hoverPt_{};
    bool tracking_ = false;
};

}  // namespace lv
