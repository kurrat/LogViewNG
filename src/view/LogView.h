// Virtualized Direct2D/DirectWrite log canvas.
//
// Hosts its own child HWND with native scrollbars. Only the lines currently in
// the viewport are laid out and drawn each frame, so scrolling a multi-million
// line file stays smooth. A monospace font keeps column alignment, horizontal
// scrolling, and (later) selection hit-testing trivial.
#pragma once

#include <windows.h>

#include <d2d1.h>
#include <dwrite.h>

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "export/ClipboardExport.h"
#include "parse/Style.h"
#include "view/Theme.h"

namespace lv {

class LogModel;
class Tokenizer;
class Searcher;

class LogView {
public:
    LogView(LogModel& model, Tokenizer& tok, const Theme& theme);
    ~LogView();

    // Register the window class once per process.
    static void RegisterClass(HINSTANCE hinst);
    static constexpr const wchar_t* kClassName = L"LogViewNGCanvas";

    // Create the child canvas window inside `parent`.
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return hwnd_; }

    // Recompute column widths + scroll ranges after the model changes, then
    // repaint (call after loading a file).
    void OnModelChanged();

    // Lighter refresh after a filter toggle: the visible set changed but the
    // columns/data did not, so keep the scroll position (just clamp it). The
    // selection indexes into the visible set, so it is cleared.
    void OnVisibleChanged();

    // True if the last visible row is currently on screen (used by follow-tail
    // to decide whether to auto-scroll).
    bool isAtBottom() const;

    // Lines were appended (follow-tail): update scroll range, and jump to the
    // bottom if requested. Preserves the current position otherwise.
    void OnLinesAppended(bool scrollToBottom);

    // Repaint after a theme switch.
    void OnThemeChanged();

    // The window moved to a monitor with a different scale (host forwards the
    // top-level WM_DPICHANGED). Rebuild the DPI-scaled font + column metrics so
    // the canvas renders crisply at the new scale.
    void OnDpiChanged(int dpi);

    // Invoked when one or more files are dropped on the canvas (host opens a
    // single file, or merges several as sources).
    std::function<void(const std::vector<std::wstring>&)> onFilesDropped;

    // Double-click on a row: host renders that visible-set row in the Detail tab.
    std::function<void(int visRow)> onShowDetail;

    // Right-click on a row: host shows the line context menu (add/edit/remove
    // note). Coordinates are screen-space (for TrackPopupMenu).
    std::function<void(int visRow, int screenX, int screenY)> onLineContextMenu;

    // Host returns the note text for a visible row (empty if none) — used to show
    // a hover tooltip over annotated rows. Title on line 1, description on line 2.
    std::function<std::wstring(int visRow)> noteTextForRow;

    // Fired when a *user* scroll action (wheel, keys, scrollbar, minimap) moves
    // the view off the bottom. The host drops follow-tail so the next click of
    // the follow button re-engages it and jumps to the end again.
    std::function<void()> onUserScrolledAway;

    // Counterpart: a user scroll just landed exactly on the bottom. The host
    // re-engages follow-tail if it had auto-suspended it (so scrolling back to
    // the end resumes tailing).
    std::function<void()> onUserScrolledToBottom;

    // The active searcher, so the canvas can outline the matched text in every
    // visible row (pass nullptr to stop marking). The pointer is borrowed; the
    // host keeps it alive. Repaints.
    void SetSearchHighlight(const Searcher* s) { search_ = s; Invalidate(); }

    // The set of annotated lines, keyed by (uint64_t(srcFileId)<<32 | srcLineNo),
    // so the canvas can mark them in the gutter. Borrowed; the host keeps it
    // alive and refreshes its contents. Repaints.
    void SetAnnotations(const std::unordered_set<uint64_t>* a) { annotated_ = a; Invalidate(); }

    // Scroll a visible-row index into view and mark it as the current match.
    // If the row sits inside a collapsed run, that run is auto-expanded first.
    void GoToVisibleRow(int row);
    int currentMatch() const { return currentMatch_; }
    int topRow() const;  // first visible-set row on screen (in visible-row space)

    // ---- Zoom -----------------------------------------------------------
    // Scale the canvas font (and everything derived from it — columns, line
    // height, scrollbars, minimap) by a factor. 1.0 == 100% (the default).
    // Clamped to [kZoomMin, kZoomMax]. The host persists the level and shows it
    // in the toolbar via onZoomChanged.
    static constexpr float kZoomMin = 0.5f;   // 50%
    static constexpr float kZoomMax = 3.0f;   // 300%
    void SetZoom(float factor);
    void ZoomBy(int steps);           // step the zoom by ±5% notches (Ctrl+wheel)
    float zoom() const { return zoom_; }
    std::function<void(int percent)> onZoomChanged;  // raised whenever zoom_ changes

    // ---- Condense repeated (feature #9) --------------------------------
    // Fold runs of >= kMinRun consecutive same-template lines into one summary
    // row so high-frequency "noise" lines stop burying the real messages.
    // Default off: when off, display rows are identity with visible rows and the
    // canvas behaves exactly as before. Persisted by the host.
    void SetCondense(bool on);
    bool condensing() const { return condense_; }

    // Muted message templates ("mute this pattern"): the host-provided
    // predicate marks lines whose mined template the user muted; any adjacent
    // run of ≥2 muted lines folds into one summary row even while the global
    // condense toggle is off (a single stray muted line just shows normally).
    // Call MutesChanged whenever the muted set changes.
    std::function<bool(uint32_t lineIdx)> lineMuted;
    void MutesChanged(bool anyMuted);

    // Bookmark capture/restore. Selection is in (visible-row, message UTF-16
    // column) space — the same space a snapshot is later resolved back into.
    // Internally the selection lives in display-row space; these convert at the
    // seam so snapshots stay stable across the condense toggle.
    bool GetSelection(int& aRow, int& aCol, int& bRow, int& bCol) const;
    void SetSelection(int aRow, int aCol, int bRow, int bCol);
    void ClearSelection() { anchorRow_ = caretRow_ = -1; Invalidate(); }
    // Scroll so `row` is the first row on screen (top-aligned); clamps to range.
    void ScrollToTopRow(int row);

    // ---- Data-extraction columns (Extract tab) --------------------------
    // Extra fixed columns pinned to the right edge of the canvas, one per
    // extraction field, with a labeled header band across the top. Values come
    // from the host per (line index, field) via extractValue (the host caches
    // them). Column widths are drag-resizable at their left edge; the host
    // persists the new width via onExtractColResized. Empty vector = off.
    struct ExtractCol {
        std::wstring label;
        int widthChars = 14;
    };
    void SetExtractColumns(std::vector<ExtractCol> cols);
    std::function<std::wstring(uint32_t lineIdx, size_t col)> extractValue;
    std::function<void(size_t col, int widthChars)> onExtractColResized;

    // Prepend line# / thread / timestamp to copied lines.
    void SetCopyMeta(bool on) { copyMeta_ = on; }

    // Compact gutters: shrink the thread column to a few cells and show the
    // timestamp as time-of-day only (no date). Saves horizontal room for the
    // message on small instrument monitors. Persisted by the host.
    void SetCompactColumns(bool on);
    bool compactColumns() const { return compact_; }

    // Time-delta column (roadmap #11), right after the timestamp: 0 = off,
    // 1 = time since the previous visible line, 2 = since the previous visible
    // line of the same thread. Gaps of ≥ 1 s read amber, ≥ 10 s red (per thread:
    // ≥ 10 s / ≥ 60 s).
    void SetDeltaMode(int mode);
    int deltaMode() const { return deltaMode_; }
    // Fired when a mouse selection ends spanning ≥ 2 rows: the visible rows of
    // its first and last line (host shows the elapsed time between them).
    std::function<void(int visFrom, int visTo)> onSelectionSpan;

    // Selection commands (also invoked from the menu/accelerators).
    void SelectAll();
    void CopySelection();

    // Build styled lines for export: the selection if any, else the whole
    // visible view when wholeIfNoSelection is set. Returns false if empty.
    bool BuildExport(ExportLines& out, bool wholeIfNoSelection) const;

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void CreateDeviceIndependentResources();
    void BuildTextFormats();  // (re)create fmt_ at the current DPI; remeasure cellW_/lineH_
    void CreateDeviceResources();
    void DiscardDeviceResources();
    ID2D1SolidColorBrush* Brush(const Color& c);

    Color adaptFg(const Color& c) const;  // brighten dark colors in dark theme
    void OnPaint();
    void OnSize(int w, int h);
    void OnMouseWheel(int delta);
    void DrawScrollbars();          // owner-drawn two-tone track + accent thumb
    void DrawMinimap();             // severity ruler (red=error/exception, amber=warning)
    void DrawExtractPanel();        // right-pinned extraction columns + header band
    float extColX(size_t i) const;  // left x (px) of extraction column i
    int ExtractBoundaryAt(int x, int y) const;  // draggable column edge near x, or -1
    void EnsureSeverity();          // (lazily) classify each line's severity for the ruler
    void MinimapJumpTo(int y);      // scroll so the ruler position at y is centered
    bool OnScrollbarDown(int x, int y);  // true if the press hit a scrollbar
    bool OnScrollbarDrag(int x, int y);  // true while dragging a thumb
    void NotifyUserScroll();             // fire the off-bottom / at-bottom callback

    // Selection (message-area, character-granular, multi-row).
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnLButtonUp(int x, int y);
    void CreateTip();                  // tracking tooltip for note hover
    void UpdateHoverTip(int x, int y); // show/move/hide the note tooltip
    void HideTip();
    void OnKeyDown(WPARAM key);
    void hitTest(int x, int y, int& row, int& col) const;
    void rowRuns(int visRow, std::vector<Run>& runs) const;  // tokenized message
    int rowPlainLen(int visRow) const;                       // UTF-16 length

    // ---- Condense repeated: display-row layer (feature #9) -------------
    // A display row maps 1:1 to a screen row. When condensing is off, disp_ is
    // unused and display rows are identity with model.visible() rows.
    struct DisplayRow {
        uint32_t visStart;    // index into model.visible() of the row / run head
        uint32_t visCount;    // 1 for a normal row; folded line count (period*reps)
        bool folded;          // true => one summary row standing in for visCount lines
        uint32_t runHeadLen;  // >0 on the first row of an *expanded* run (caret hint)
        uint32_t period;      // 1 = single-line run; >1 = repeated block; 0 = muted fold
    };
    // The display-row layer is live when condensing OR any template is muted.
    bool foldActive() const { return condense_ || muteActive_; }
    void RebuildDisplay();                  // (re)group visible() into disp_
    int displayCount() const;               // # display rows (== visible().size() when off)
    void displayRowInfo(int dr, uint32_t& visStart, uint32_t& visCount,
                        bool& folded, uint32_t& runHeadLen, uint32_t& period) const;
    // Smallest period p in [1,kMaxPeriod] whose block repeats >=2x at visible row
    // i, with the repeat count; period 1 with <kMinRun reps counts as "no fold".
    void detectRepeat(size_t i, size_t n, uint32_t& period, uint32_t& reps);
    int displayToVisible(int dr) const;     // representative visible-row of a display row
    int visibleToDisplay(int visRow) const; // display row that contains a visible row
    uint64_t sigHashOf(uint32_t lineIdx);   // cached per-line signature hash
    uint64_t runKeyOf(uint32_t lineIdx) const;  // first-line identity for expandedRuns_
    // Append one visible row's styled message (cols [from,to)) to an export set.
    void appendExportLine(int visRow, int from, int to, ExportLines& out) const;
    bool hasSelection() const;
    void normalizedSelection(int& r0, int& c0, int& r1, int& c1) const;
    void buildExportRange(int r0, int c0, int r1, int c1, ExportLines& out) const;
    void UpdateScrollBars();
    void RecomputeColumns();  // (re)size the fixed gutter columns from the model
    void Invalidate() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }

    int visibleRows() const;        // rows that fit in the client area
    void DrawColumnText(IDWriteTextFormat* fmt, const Color& color,
                        float x, float y, float w, std::wstring_view s, bool rightAlign);
    void DrawTimeColumn(float x, float y, float w, std::string_view ts);

    LogModel& model_;
    Tokenizer& tok_;
    const Theme& theme_;
    const Searcher* search_ = nullptr;  // active search, for marking hits (borrowed)
    const std::unordered_set<uint64_t>* annotated_ = nullptr;  // annotated lines (borrowed)

    HWND hwnd_ = nullptr;

    // Device-independent.
    ID2D1Factory* d2dFactory_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fmt_[4] = {nullptr, nullptr, nullptr, nullptr};  // [bold][italic]

    // Device-dependent.
    ID2D1HwndRenderTarget* rt_ = nullptr;
    ID2D1SolidColorBrush* scratchBrush_ = nullptr;  // recolored per draw call

    // The render target is pinned to 96 dpi so 1 unit == 1 physical pixel; the
    // font is instead scaled by dpi_, and every metric below is in physical px.
    // (Mixing px client sizes with DIP geometry is what pushed the owner-drawn
    // scrollbars off-screen on a scaled display.)
    int dpi_ = 96;
    float zoom_ = 1.0f;   // user zoom factor; folds into the font size (see BuildTextFormats)
    float sc(float v) const { return v * dpi_ / 96.0f; }  // scale a 96-dpi px constant

    // Metrics (px at the current DPI).
    float cellW_ = 8.0f;
    float lineH_ = 16.0f;

    // Layout (px), computed in OnModelChanged.
    float gutterBarW_ = 0;  // per-source color bar width when merged (else 0)
    // Extraction columns: total panel width + header band height (both 0 when
    // no fields are defined). Recomputed in UpdateScrollBars from extCols_.
    std::vector<ExtractCol> extCols_;
    float extW_ = 0;
    float hdrH_ = 0;
    int extDragCol_ = -1;   // column whose left edge is being dragged (sbDrag_ == 4)
    int extDragX_ = 0;      // mouse x at drag start
    int extDragW_ = 0;      // widthChars at drag start
    float xLineNo_ = 0, wLineNo_ = 0;
    float xThread_ = 0, wThread_ = 0;
    int threadCells_ = 6;  // chars that fit in the thread column (for mid-elide)
    float xTime_ = 0, wTime_ = 0;
    float xMsg_ = 0;

    // Condense-repeated state (feature #9). topRow_/caretRow_/anchorRow_/
    // currentMatch_ are display-row indices; they equal visible-row indices when
    // foldActive() is off.
    bool condense_ = false;
    bool muteActive_ = false;  // any muted templates (folds even when !condense_)
    static constexpr uint32_t kMinRun = 3;     // fold runs of at least this many lines
    static constexpr uint32_t kMaxPeriod = 32; // largest repeated-block size we detect
    static constexpr uint64_t kNoSig = ~0ull;  // "uncomputed" sentinel in sigHash_
    std::vector<uint64_t> sigHash_;             // per line index (lazily filled)
    std::unordered_set<uint64_t> expandedRuns_; // runs the user/search has expanded
    std::vector<DisplayRow> disp_;              // built only while foldActive()

    // Scroll state.
    int topRow_ = 0;       // index into the display rows (see condense_)
    int hScrollCols_ = 0;  // first message column shown
    int clientW_ = 0, clientH_ = 0;
    int currentMatch_ = -1;  // visible-row index of the current search match

    // Owner-drawn scrollbars (the window has no native WS_*SCROLL). Geometry is
    // recomputed by UpdateScrollBars(); content* is the client minus whichever
    // scrollbar gutters are currently shown.
    int contentW_ = 0, contentH_ = 0;
    bool vbarOn_ = false, hbarOn_ = false;
    bool mmOn_ = false;   // severity minimap shown (whenever the vertical bar is)
    RECT vTrack_{}, vThumb_{}, hTrack_{}, hThumb_{}, mmTrack_{};
    int sbDrag_ = 0;      // 0 none, 1 vertical thumb, 2 horizontal thumb, 3 minimap
    std::vector<uint8_t> sev_;  // per line index: 0 none, 1 warning, 2 error/exception
    int sbDragOff_ = 0;   // mouse grab offset within the thumb
    int sbHover_ = 0;     // 0 none, 1 v thumb, 2 h thumb (hover highlight)

    // Selection anchor/caret in (visible-row, message UTF-16 column).
    bool selecting_ = false;   // mouse drag in progress

    // Note-hover tooltip (a tracking tooltip the canvas positions itself).
    HWND tip_ = nullptr;
    int hoverNoteRow_ = -1;    // annotated row the tip currently shows (-1 = none)
    bool tipTracking_ = false; // WM_MOUSELEAVE requested for the current hover

    int anchorRow_ = -1, anchorCol_ = 0;
    int caretRow_ = -1, caretCol_ = 0;
    bool copyMeta_ = false;    // prepend line# / thread / timestamp when copying
    bool compact_ = false;     // shrink thread column + show time-of-day only
    int deltaMode_ = 0;        // time-delta column: 0 off, 1 previous line, 2 previous same-thread line
    float xDelta_ = 0, wDelta_ = 0;
    std::vector<int64_t> deltaMs_;  // per visible row; -1 = unknown
    uint64_t deltaGen_ = ~0ull;
    size_t deltaN_ = 0;
    int deltaFor_ = 0;
    void EnsureDeltas();
};

}  // namespace lv
