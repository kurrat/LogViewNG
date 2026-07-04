// Advanced-search query builder: a band that docks directly under the toolbar
// (toggled by the toolbar's query-builder button). Each row is one condition —
// an operator chip (contains / regex / glob), a NOT chip, the text, and a match-
// case chip — and the rows combine as ALL (AND) or ANY (OR). The whole query
// runs through the same Searcher as the simple search box, so Find / Find all /
// Find in files / Filter all work on it, and it can be stored as a named preset
// (HKCU) for easy recall. Owner-drawn from the shared Theme like the toolbar.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "search/Search.h"
#include "view/Theme.h"

namespace lv {

class QueryBar {
public:
    explicit QueryBar(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return container_; }

    void SetBounds(int x, int y, int w, int h);
    int desiredHeight() const;   // header + one row per condition + footer
    void OnDpiChanged(int dpi);  // rebuild scaled fonts after a scale change
    void ApplyTheme(bool dark);  // recolor (rebuilds the edits' bg brush)
    void FocusFirst();           // focus the first condition's text field

    // The current query. Rows with empty text are skipped; hasConditions() is
    // true when at least one row carries text (i.e. the query is usable).
    QuerySpec spec() const;
    bool hasConditions() const;
    // Pre-fill the first row from the simple search box when the builder opens
    // empty, so the user starts from what they already typed.
    void seedIfEmpty(const std::string& text, SearchMode mode, bool caseSensitive);

    // Actions (the host runs the actual search with the current spec()).
    std::function<void(bool forward)> onFind;
    std::function<void()> onFindAll;
    std::function<void()> onFindInFiles;
    std::function<void()> onApplyFilter;    // filter the main view by this query
    std::function<void()> onClose;          // ✕ / host hides the band
    std::function<void()> onLayoutChanged;  // row count changed -> host re-lays out

private:
    struct Row {
        QueryOp op = QueryOp::Contains;
        bool negate = false;
        bool cs = false;
        HWND edit = nullptr;
    };

    enum class H {
        None, Mode, Presets, Save, Close, Add, Find, FindAll, FindFiles, Filter,
        Op, Not, Cs, Del
    };
    struct HitId {
        H what = H::None;
        int row = -1;
        bool operator==(const HitId& o) const { return what == o.what && row == o.row; }
    };
    struct Zones {  // all hit rectangles, recomputed on demand
        RECT mode{}, presets{}, save{}, close{};
        RECT add{}, find{}, findAll{}, findFiles{}, filter{};
        std::vector<RECT> op, non, cs, del;
    };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void BuildFonts();
    Zones zones() const;
    void Layout();       // place the child EDITs into the row rects
    void Paint(HDC hdc);
    HitId HitTest(int x, int y) const;
    void OnClick(const HitId& h);
    void AddRow(const QueryCond* init = nullptr);
    void RemoveRow(int i);
    void ClearRows();
    void LoadSpec(const QuerySpec& spec);
    void RowsChanged();  // re-layout + tell the host the height changed

    void ShowModeMenu();
    void ShowOpMenu(int row);
    void ShowPresetsMenu();
    void SavePreset();

    const Theme& theme_;
    HWND container_ = nullptr;
    HINSTANCE hinst_ = nullptr;
    HFONT uiFont_ = nullptr;
    HFONT uiBold_ = nullptr;
    HFONT chipFont_ = nullptr;
    HBRUSH editBg_ = nullptr;
    int dpi_ = 96;

    bool anyMode_ = false;  // false = ALL (AND), true = ANY (OR)
    std::vector<Row> rows_;

    HitId hover_;
    bool tracking_ = false;
};

}  // namespace lv
