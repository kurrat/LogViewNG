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

#include <functional>
#include <string>
#include <vector>

#include "export/ClipboardExport.h"
#include "parse/Style.h"
#include "view/Theme.h"

namespace lv {

class LogModel;
class Tokenizer;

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
    void OnVisibleChanged() { anchorRow_ = caretRow_ = -1; UpdateScrollBars(); Invalidate(); }

    // True if the last visible row is currently on screen (used by follow-tail
    // to decide whether to auto-scroll).
    bool isAtBottom() const;

    // Lines were appended (follow-tail): update scroll range, and jump to the
    // bottom if requested. Preserves the current position otherwise.
    void OnLinesAppended(bool scrollToBottom);

    // Repaint after a theme switch.
    void OnThemeChanged() { Invalidate(); }

    // Invoked when files are dropped on the canvas (host opens the first).
    std::function<void(const std::wstring&)> onFilesDropped;

    // Scroll a visible-row index into view and mark it as the current match.
    void GoToVisibleRow(int row);
    int currentMatch() const { return currentMatch_; }

    // Prepend line# / thread / timestamp to copied lines.
    void SetCopyMeta(bool on) { copyMeta_ = on; }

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
    void CreateDeviceResources();
    void DiscardDeviceResources();
    ID2D1SolidColorBrush* Brush(const Color& c);

    Color adaptFg(const Color& c) const;  // brighten dark colors in dark theme
    void OnPaint();
    void OnSize(int w, int h);
    void OnVScroll(WPARAM wParam);
    void OnHScroll(WPARAM wParam);
    void OnMouseWheel(int delta);

    // Selection (message-area, character-granular, multi-row).
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnKeyDown(WPARAM key);
    void hitTest(int x, int y, int& row, int& col) const;
    void rowRuns(int visRow, std::vector<Run>& runs) const;  // tokenized message
    int rowPlainLen(int visRow) const;                       // UTF-16 length
    bool hasSelection() const;
    void normalizedSelection(int& r0, int& c0, int& r1, int& c1) const;
    void buildExportRange(int r0, int c0, int r1, int c1, ExportLines& out) const;
    void UpdateScrollBars();
    void Invalidate() { if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE); }

    int visibleRows() const;        // rows that fit in the client area
    void DrawColumnText(IDWriteTextFormat* fmt, const Color& color,
                        float x, float y, float w, std::wstring_view s, bool rightAlign);

    LogModel& model_;
    Tokenizer& tok_;
    const Theme& theme_;

    HWND hwnd_ = nullptr;

    // Device-independent.
    ID2D1Factory* d2dFactory_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    IDWriteTextFormat* fmt_[4] = {nullptr, nullptr, nullptr, nullptr};  // [bold][italic]

    // Device-dependent.
    ID2D1HwndRenderTarget* rt_ = nullptr;
    ID2D1SolidColorBrush* scratchBrush_ = nullptr;  // recolored per draw call

    // Metrics (DIP).
    float cellW_ = 8.0f;
    float lineH_ = 16.0f;

    // Layout (DIP), computed in OnModelChanged.
    float xLineNo_ = 0, wLineNo_ = 0;
    float xThread_ = 0, wThread_ = 0;
    float xTime_ = 0, wTime_ = 0;
    float xMsg_ = 0;

    // Scroll state.
    int topRow_ = 0;       // index into model.visible()
    int hScrollCols_ = 0;  // first message column shown
    int clientW_ = 0, clientH_ = 0;
    int currentMatch_ = -1;  // visible-row index of the current search match

    // Selection anchor/caret in (visible-row, message UTF-16 column).
    bool selecting_ = false;   // mouse drag in progress
    int anchorRow_ = -1, anchorCol_ = 0;
    int caretRow_ = -1, caretCol_ = 0;
    bool copyMeta_ = false;    // prepend line# / thread / timestamp when copying
};

}  // namespace lv
