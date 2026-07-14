// Owner-drawn application toolbar (replaces the old menu bar + SearchBar).
//
// Layout, left to right: app logo, current file name, a flexible spacer, the
// search field (magnifier + edit + ".*" regex / "Aa" case chips), then icon
// buttons for find-in-files, follow-tail, light/dark toggle, and an overflow
// "⋯" menu that carries the less-common actions (Open, Save as…, etc.).
//
// Everything except the text input is drawn by us with GDI from the shared
// Theme, so light and dark match and there is no grey native chrome. The text
// input is a borderless child EDIT laid over the drawn search field.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "search/Search.h"
#include "view/Theme.h"

namespace lv {

class Toolbar {
public:
    explicit Toolbar(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return container_; }

    void SetBounds(int x, int y, int w, int h);
    void OnDpiChanged(int dpi);   // rebuild scaled fonts + re-lay-out after a scale change
    void ApplyTheme(bool dark);   // recolor (rebuilds the edit's bg brush)
    void Focus();                 // focus the search edit
    void openGoTime();            // open the go-to-time popup (e.g. Ctrl+G)

    // Search field state (same contract the old SearchBar exposed).
    std::string text() const;
    SearchMode mode() const;
    bool caseSensitive() const;
    bool editHasFocus() const;
    // Populate the field + mode/case chips programmatically (e.g. a search term
    // passed on the command line). Does not raise onFind.
    void setSearch(const std::string& text, SearchMode mode, bool caseSensitive);

    // Reflect host state in the chrome.
    void setFile(const std::wstring& leafName, size_t lineCount);
    void setFollow(bool on);
    void setFollowPaused(bool on);  // armed but scrolled away (third button state)
    void setCondense(bool on);
    void setFindAllActive(bool on);      // accent the find-all button while it runs
    void setFindAllAborting(bool on);    // amber the find-all button while stopping
    void setFindFilesActive(bool on);    // accent the find-in-files button while scanning
    void setFindFilesAborting(bool on);  // amber the find-in-files button while stopping
    void setFilterActive(bool on);       // accent the filter button while the view is filtered
    void setBuilderActive(bool on);      // accent the query-builder button while its panel is open
    // Enable/disable the simple search field. When advanced search takes over the
    // simple box no longer works, so we clear it, make it read-only, grey it out,
    // and freeze its chips + favourites dropdown to make that unmistakable.
    void setSearchEnabled(bool on);
    void setDark(bool dark);
    void setZoom(int percent);   // update the zoom pill label

    // Callbacks raised on user actions; the host performs the work.
    std::function<void(bool forward)> onFind;  // Enter / Find Next
    std::function<void()> onFindAll;           // (kept for parity; Ctrl+Enter)
    std::function<void()> onFindInFiles;
    std::function<void()> onToggleFilter;      // filter the view by the search term
    std::function<void()> onToggleBuilder;     // open/close the advanced query builder
    std::function<void()> onToggleFollow;
    std::function<void()> onToggleCondense;
    std::function<void()> onToggleTheme;
    std::function<void(int screenX, int screenY)> onGoTime;     // open go-to-time popup
    std::function<void(int screenX, int screenY)> onSearchMenu;  // open search-favourites menu
    std::function<void(int screenX, int screenY)> onZoomMenu;   // open zoom-presets menu
    std::function<void(int screenX, int screenY)> onOverflow;   // open ⋯ menu

private:
    enum Hit {
        H_NONE, H_FAV, H_REGEX, H_CASE, H_ZOOM, H_BUILDER, H_FINDALL, H_FILTER, H_FINDFILES,
        H_GOTIME, H_FOLLOW, H_CONDENSE, H_THEME, H_OVERFLOW
    };

    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void BuildFonts();
    void CreateTips();       // hover tooltips for the chips + icon buttons
    void UpdateTipRects();   // keep tooltip hit-rects in sync with Layout()
    void Layout();
    void Paint(HDC hdc);
    Hit HitTest(int x, int y) const;
    void OnClick(Hit h, int x, int y);
    RECT btnRect(int slotFromRight) const;  // 0 = rightmost icon button

    const Theme& theme_;
    HWND container_ = nullptr;
    HWND edit_ = nullptr;
    HWND tip_ = nullptr;

    HFONT uiFont_ = nullptr;
    HFONT uiBold_ = nullptr;
    HFONT iconFont_ = nullptr;
    HFONT chipFont_ = nullptr;
    HBRUSH editBg_ = nullptr;
    int dpi_ = 96;

    std::wstring file_;       // leaf file name (empty => "LogView")
    size_t lineCount_ = 0;

    bool regexOn_ = true;     // regex default
    bool caseOn_ = false;
    bool followOn_ = false;
    bool followPaused_ = false;  // follow armed but scrolled away from tail
    bool condenseOn_ = false;
    bool findAllActive_ = false;
    bool findAllAborting_ = false;
    bool findFilesActive_ = false;
    bool findFilesAborting_ = false;
    bool filterOn_ = false;
    bool builderOn_ = false;
    bool searchEnabled_ = true;  // false while advanced search overrides the simple box
    bool dark_ = false;
    int zoomPct_ = 100;

    Hit hover_ = H_NONE;
    bool tracking_ = false;

    // Hit rectangles, recomputed in Layout().
    RECT rcSearch_{};         // the rounded search field
    RECT rcFav_{};            // magnifier + chevron dropdown zone (search favourites)
    RECT rcZoom_{};           // zoom pill ("100% ▾"), left of the search field
    RECT rcRegex_{}, rcCase_{};
    RECT rcBuilder_{}, rcFindAll_{}, rcFilter_{}, rcFindFiles_{}, rcGoTime_{}, rcFollow_{},
        rcCondense_{}, rcTheme_{}, rcOverflow_{};
};

}  // namespace lv
