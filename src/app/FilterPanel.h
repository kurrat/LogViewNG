// Left-hand filter panel, fully owner-drawn (GDI, double-buffered) to match the
// Direct2D canvas and the toolbar in both light and dark — no grey native
// ListView/buttons.
//
// Two collapsible sections, THREADS and TAGS, each with a header (chevron,
// title, count, All/None/Invert text actions) and custom check rows: a rounded
// checkbox, a color swatch for tags (the tag's own log color), the name, and a
// right-aligned count. Toggling rows/actions updates the LogModel visibility
// flags, re-applies the filter, and notifies the host. A single thin custom
// scrollbar covers both sections.
#pragma once

#include <windows.h>

#include <functional>
#include <vector>

#include "parse/Style.h"
#include "view/Theme.h"

namespace lv {

class LogModel;

class FilterPanel {
public:
    FilterPanel(LogModel& model, const Theme& theme) : model_(model), theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return container_; }

    void SetBounds(int x, int y, int w, int h);
    void Rebuild();              // repopulate from the model (resolves swatches)
    void ApplyTheme(bool dark);  // recolor (just repaints; colors come from Theme)

    std::function<void()> onChanged;  // visibility flags changed -> host refilters

private:
    enum Kind { K_TH_HEADER, K_TH_ROW, K_DIVIDER, K_ST_HEADER, K_ST_ROW };
    struct Hit {
        enum Type { None, Header, Row, Action, ScrollThumb } type = None;
        int section = 0;  // 0 = threads, 1 = tags
        int index = -1;   // row index, or action index (0=All,1=None,2=Invert)
    };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    // Threads scroll in a region at the top; Tags are pinned to the bottom. Each
    // region has its own header + independently scrolling body (+ scrollbar).
    struct Geom {
        RECT thHeader, thBody, divider, tgHeader, tgBody;
        int thContentH = 0, tgContentH = 0;  // rows * rowH_
    };

    void BuildFonts();
    int S(int v) const { return MulDiv(v, dpi_, 96); }

    Geom geom() const;
    // Scrollbar thumb for a body; false when the content fits.
    bool thumbFor(const RECT& body, int contentH, int scroll, RECT& out) const;
    void ClampScrolls();

    void Paint(HDC hdc);
    void PaintHeader(HDC hdc, int section, const RECT& rc);
    void PaintBody(HDC hdc, int section, const RECT& body, int contentH, int scroll);
    void PaintRow(HDC hdc, int section, int index, const RECT& rc);
    int ActionRects(HDC hdc, int section, const RECT& header, RECT out[3]) const;

    Hit HitTest(int x, int y) const;
    void OnClick(const Hit& h);
    void ToggleSectionAll(int section, int mode);  // 0=all,1=none,2=invert
    void Refilter();

    LogModel& model_;
    const Theme& theme_;
    HWND container_ = nullptr;
    int dpi_ = 96;

    HFONT nameFont_ = nullptr;
    HFONT smallFont_ = nullptr;
    HFONT titleFont_ = nullptr;
    HFONT iconFont_ = nullptr;

    bool threadsCollapsed_ = false;
    bool tagsCollapsed_ = false;
    std::vector<Color> swatch_;  // parallel to model.styleList(): tag swatch color

    int scrollTh_ = 0, scrollTg_ = 0;  // independent scroll offsets per region
    int dragSection_ = -1;             // which body's thumb is being dragged (0/1/-1)
    int dragOffset_ = 0;

    Hit hover_;
    bool tracking_ = false;

    // Metrics (DPI-scaled), set in BuildFonts.
    int rowH_ = 22, headerH_ = 28, dividerH_ = 16, cbSize_ = 15, swSize_ = 9;
};

}  // namespace lv
