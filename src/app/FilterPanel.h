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
#include <string>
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
    void OnDpiChanged(int dpi);  // rebuild scaled fonts + row metrics after a scale change
    void Rebuild();              // repopulate from the model (resolves swatches)
    void Refresh();              // follow-tail: pick up new threads/tags + counts
    void ApplyTheme(bool dark);  // recolor (just repaints; colors come from Theme)

    // Whole-panel collapse: the host lays the panel out as a narrow rail and the
    // panel paints just an expand chevron (+ vertical FILTERS label). The host
    // owns/persists the state; the chevron raises onToggleCollapse.
    void setPanelCollapsed(bool c);
    bool panelCollapsed() const { return panelCollapsed_; }
    // Width of the collapsed rail in px at the current DPI (for the host layout).
    int railWidth() const { return S(26); }

    std::function<void()> onChanged;     // visibility flags changed -> host refilters
    std::function<void()> onAddSources;  // SOURCES "+ Add" -> host discovers & merges
    std::function<void()> onToggleCollapse;  // collapse chevron / rail clicked

private:
    // Three sections, indexed: 0 = SOURCES, 1 = THREADS, 2 = TAGS. SOURCES is
    // shown only when more than one log is merged.
    enum { SEC_SOURCES = 0, SEC_THREADS = 1, SEC_TAGS = 2, SEC_COUNT = 3 };

    struct Hit {
        enum Type { None, Header, Row, Action, ScrollThumb, Collapse } type = None;
        int section = 0;  // 0 = sources, 1 = threads, 2 = tags
        int index = -1;   // row index, or action index (0=All,1=None,2=Invert)
    };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    // SOURCES sits compact at the top, THREADS scrolls in the middle, TAGS is
    // pinned to the bottom. Each section has its own header + independently
    // scrolling body (+ scrollbar); dividers separate consecutive sections.
    struct Geom {
        RECT topStrip{};    // FILTERS title + panel-collapse chevron
        RECT collapseBtn{}; // the chevron's hit zone (right end of the strip)
        RECT header[SEC_COUNT] = {};
        RECT body[SEC_COUNT] = {};
        RECT dividerTh{};   // hairline above THREADS (only when SOURCES shown)
        RECT dividerTg{};   // hairline above TAGS
        int contentH[SEC_COUNT] = {0, 0, 0};  // rows * rowH_ (0 when collapsed)
        bool shown[SEC_COUNT] = {true, true, true};
    };

    void BuildFonts();
    void RebuildLists();  // (re)resolve swatches + sorted display order
    int S(int v) const { return MulDiv(v, dpi_, 96); }

    int SectionCount(int section) const;  // # of model rows in a section

    Geom geom() const;
    // Scrollbar thumb for a body; false when the content fits.
    bool thumbFor(const RECT& body, int contentH, int scroll, RECT& out) const;
    void ClampScrolls();

    void Paint(HDC hdc);
    void PaintHeader(HDC hdc, int section, const RECT& rc);
    void PaintBody(HDC hdc, int section, const RECT& body, int contentH, int scroll);
    void PaintRow(HDC hdc, int section, int displayPos, const RECT& rc);
    int ActionRects(HDC hdc, int section, const RECT& header, RECT out[3]) const;
    // The extra "+ Add" action shown in the SOURCES header (left of All). Returns
    // false for other sections.
    bool AddActionRect(HDC hdc, int section, const RECT& header, const RECT acts[3],
                       RECT& out) const;
    // Map a sorted display row to its model index (threads_/styleInfo_).
    int modelIndex(int section, int displayPos) const;

    Hit HitTest(int x, int y) const;
    // Full name + available pixel width for a row, to decide whether its name is
    // truncated (mirrors PaintRow's layout). Returns false for non-rows.
    bool RowNameInfo(const Hit& h, std::wstring& fullName, int& availW) const;
    // Show/hide the hover tooltip carrying a truncated row's full name.
    void UpdateRowTip(int x, int y);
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

    bool collapsed_[SEC_COUNT] = {false, false, false};
    bool panelCollapsed_ = false;  // whole panel folded to a narrow rail
    std::vector<Color> swatch_;        // parallel to model.styleList(): tag swatch color
    std::vector<int> order_[SEC_COUNT];  // sorted display row -> model index, per section

    int scroll_[SEC_COUNT] = {0, 0, 0};  // independent scroll offsets per section
    int dragSection_ = -1;               // which body's thumb is being dragged (-1 = none)
    int dragOffset_ = 0;

    Hit hover_;
    bool tracking_ = false;

    HWND tip_ = nullptr;   // tracking tooltip: a truncated row's full name on hover
    Hit tipHit_;           // row the tooltip currently shows for
    bool tipUp_ = false;   // tooltip currently visible

    // Metrics (DPI-scaled), set in BuildFonts.
    int rowH_ = 22, headerH_ = 28, dividerH_ = 16, cbSize_ = 15, swSize_ = 9, topH_ = 26;
};

}  // namespace lv
