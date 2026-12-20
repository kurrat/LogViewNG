// Collapsible search-results area: a header with ten tabs ("Files" /
// "Line matches" / "Bookmarks" / "Detail" / "Notes" / "Extract" /
// "Log Activity" / "Tags" / "Top messages" / "Anomalies") + a collapse
// chevron, over owner-drawn list boxes (only the active tab's list is shown).
// The header is GDI-drawn from the Theme; the lists are native LISTBOXes with
// LBS_OWNERDRAWFIXED so we draw their rows in theme colors while keeping native
// (theme-able) scrolling for free. When docked right and too narrow for the tab
// row, the tabs stack vertically so none are clipped. The Bookmarks and Extract
// tabs add a thin action strip (Add/Restore/… buttons) above their lists;
// Bookmarks also draws a per-row availability dot.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "app/ActivityView.h"
#include "app/AnomalyView.h"
#include "app/OpsView.h"
#include "app/Bookmarks.h"  // BmAvail
#include "app/TagChartView.h"
#include "app/TopView.h"
#include "view/Theme.h"

namespace lv {

class StyleTable;  // parse/Tokenizer.h

class ResultsView {
 public:
    explicit ResultsView(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return container_; }

    void SetBounds(int x, int y, int w, int h);
    void OnDpiChanged(int dpi);  // rebuild scaled fonts + row/header metrics after a scale change
    void ApplyTheme(bool dark);

    int headerHeight() const { return headerH_; }
    bool collapsed() const { return collapsed_; }

    void clearFiles();
    void addFile(const std::wstring& text, int data);
    void clearLines();
    // `text` is the full display string (line# prefix + plain message) used for
    // fallback drawing/measuring; `rawMsg` is the original UTF-8 message (with
    // inline markup) tokenized at draw time so the row shows its colors/styles,
    // and `prefixChars` is the length of the dim line# prefix within `text`.
    void addLine(const std::wstring& text, std::string_view rawMsg, int prefixChars, int data);

    // Borrowed style table used to tokenize line-match rows (lives on the model).
    void setLineStyles(const StyleTable& styles) { lineStyles_ = &styles; }

    void clearNotes();
    void addNote(const std::wstring& text, int data);

    void clearBookmarks();
    void addBookmark(const std::wstring& text, int data, BmAvail avail);
    int selectedBookmarkData() const;  // store index of the selected row, or -1

    // Extract tab: the list of defined extraction fields ("name — rule").
    void clearExtract();
    void addExtract(const std::wstring& text, int data);

    // Detail tab: stream RTF bytes (built by BuildRtf) into the RichEdit.
    void setDetail(const std::string& rtf);

    // Log Activity tab: the hosted per-source lines-per-time chart (the host
    // pushes the histogram data and receives click-to-jump callbacks).
    ActivityView* activity() { return activity_.get(); }

    // Tags tab: the hosted per-tag count bar chart (host pushes counts and
    // receives click-to-filter callbacks).
    TagChartView* tagChart() { return tagChart_.get(); }

    // Top-messages tab: the hosted ranked template list (host mines templates
    // and receives click-to-list callbacks).
    TopView* topView() { return topView_.get(); }

    // Anomalies tab: the hosted findings list (host runs the detectors and
    // receives click-to-jump callbacks).
    AnomalyView* anomalies() { return anomView_.get(); }

    // Operations tab: the hosted operation-type list (host runs the detection,
    // owns the expand state and receives clicks).
    OpsView* ops() { return opsView_.get(); }

    static constexpr int kTabCount = 11;

    void setActiveTab(int tab);  // 0=files 1=lines 2=bookmarks 3=detail 4=notes 5=extract 6=activity 7=tags 8=top 9=anomalies 10=operations
    int activeTab() const { return activeTab_; }
    void expand();               // un-collapse (host re-lays out via collapsed())
    void setCollapsed(bool c);   // restore persisted collapse state (host lays out via collapsed())
    void setDockRight(bool r);   // reflect the host's dock mode in the header glyph

    // files tab, double-click; newInstance is true when Ctrl was held (open the
    // file in a separate LogView window for side-by-side comparison).
    std::function<void(int data, bool newInstance)> onOpenFile;
    // Files tab right-click: sort by path (false) or by hit count (true).
    std::function<void(bool byHits)> onFileSort;
    void setFileSortByHits(bool byHits) { fileSortByHits_ = byHits; }
    std::function<void(int data)> onJumpLine;  // lines tab, click
    std::function<void(int data)> onJumpNote;  // notes tab, click
    std::function<void(int data, int screenX, int screenY)> onNoteContextMenu;  // notes tab, right-click
    std::function<void()> onToggleCollapse;
    std::function<void()> onToggleDock;  // header dock button: bottom <-> right
    std::function<void(int tab)> onTabChanged;  // fired by setActiveTab (any caller)

    // Bookmarks tab. Restore mirrors find-in-files: double-click (or the Restore
    // button) replaces the view; Ctrl+double-click opens a new LogView window.
    std::function<void(int data, bool newInstance)> onRestoreBookmark;
    std::function<void()> onAddBookmark;
    std::function<void(int data)> onEditBookmark;
    std::function<void(int data)> onRemoveBookmark;
    std::function<void()> onClearBookmarks;
    std::function<void()> onPruneBookmarks;
    std::function<void()> onRefreshBookmarks;

    // Extract tab actions (host owns the field list + presets).
    std::function<void()> onAddExtract;
    std::function<void(int data)> onEditExtract;
    std::function<void(int data)> onRemoveExtract;
    std::function<void(int screenX, int screenY)> onExtractPresetMenu;
    std::function<void()> onSaveExtractPreset;
    std::function<void()> onClearExtract;

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK lbSubclassThunk(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    // Subclass for the Files / Line-matches lists: Ctrl+C copies the list and a
    // right-click opens a Copy line / Copy all menu (the rows are find results).
    static LRESULT CALLBACK copyLbSubclassThunk(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void ShowCopyMenu(HWND lb, int screenX, int screenY);
    void CopyList(HWND lb, bool selectedOnly) const;  // rows -> CF_UNICODETEXT
    // Subclass for the Detail RichEdit: Ctrl+C / Ctrl+Insert and a right-click
    // Copy / Copy all / Select all menu (copies the pretty-printed message).
    static LRESULT CALLBACK detailSubclassThunk(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void ShowDetailMenu(int screenX, int screenY);
    void CopyDetail(bool all) const;
    bool OnCreate();

    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void Layout();
    void UpdateVisibility();
    void Paint(HDC hdc);
    void DrawItem(const DRAWITEMSTRUCT* di);
    void DrawLineMatch(HDC hdc, const RECT& rc, int idx);  // tokenized, colored row
    void DrawTab(HDC hdc, const RECT& r, const wchar_t* label, bool active);
    void DrawChevron(HDC hdc, const RECT& r);
    static constexpr int kTabs = kTabCount;
    void TabLabels(std::wstring labels[kTabs]) const;  // tab captions incl. live counts
    void HeaderRects(HDC hdc, RECT tabs[kTabs], RECT& dock, RECT& collapse) const;
    // Right dock can get too narrow for the tab row; the tabs then stack as
    // full-width rows under the (buttons-only) header so none are cut off.
    bool tabsVertical() const;
    int bandHeight() const;  // header row + the stacked tabs when vertical
    void OnHeaderClick(int x, int y);
    int itemData(HWND lb, int sel) const;

    // Action strips: bookmarks (tab 2) and extract (tab 5) each show a thin
    // button row above their list; ActionRects lays out whichever is active.
    enum BmAction { BA_ADD, BA_RESTORE, BA_EDIT, BA_REMOVE, BA_REFRESH, BA_PRUNE, BA_CLEAR, BA_COUNT };
    enum ExAction { EA_ADD, EA_EDIT, EA_REMOVE, EA_PRESETS, EA_SAVE, EA_CLEAR, EA_COUNT };
    int actionStripHeight() const;                   // 0 unless an action tab is active
    int ActionRects(HDC hdc, RECT out[BA_COUNT]) const;  // returns count laid out
    void OnActionClick(int x, int y);
    void FireAction(int action);
    void FireExtractAction(int action);
    int selectedExtractData() const;

    const Theme& theme_;
    HWND container_ = nullptr;
    HWND filesLB_ = nullptr;
    bool fileSortByHits_ = false;  // checkmark state of the Files sort menu
    HWND linesLB_ = nullptr;
    HWND bmLB_ = nullptr;
    HWND notesLB_ = nullptr;
    HWND extractLB_ = nullptr;  // Extract tab: defined extraction fields
    HWND detailRE_ = nullptr;  // RichEdit for the Detail tab
    std::unique_ptr<ActivityView> activity_;  // Log Activity tab: the chart
    std::unique_ptr<TagChartView> tagChart_;  // Tags tab: per-tag count bars
    std::unique_ptr<TopView> topView_;        // Top messages tab: ranked templates
    std::unique_ptr<AnomalyView> anomView_;   // Anomalies tab: ranked findings
    std::unique_ptr<OpsView> opsView_;        // Operations tab: start/end span types
    HFONT tabFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HFONT monoBold_ = nullptr;
    HFONT monoItalic_ = nullptr;
    HFONT monoBoldItalic_ = nullptr;
    HBRUSH listBg_ = nullptr;
    int dpi_ = 96;

    std::vector<BmAvail> bmAvail_;  // parallel to bmLB_ rows (insertion order)
    const StyleTable* lineStyles_ = nullptr;       // borrowed; tokenizes line rows
    std::vector<std::string> lineMsgs_;            // parallel to linesLB_ rows: raw UTF-8
    std::vector<int> linePrefixLen_;               // parallel: dim line# prefix length

    int activeTab_ = 6;  // default to Log Activity at startup (find-all switches to 1)
    bool collapsed_ = false;
    bool dockRight_ = false;  // mirrors the host's dock mode (for the header glyph)
    int headerH_ = 30;
    int actionH_ = 28;
    int hoverTab_ = -1;
    int hoverAction_ = -1;
    bool hoverDock_ = false;
    bool hoverCollapse_ = false;
    bool trackingHdr_ = false;
};

}  // namespace lv
