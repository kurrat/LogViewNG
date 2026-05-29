// Collapsible search-results area: a header with two tabs ("Files" /
// "Line matches") + a collapse chevron, over two owner-drawn list boxes (only
// the active tab's list is shown). The header is GDI-drawn from the Theme; the
// lists are native LISTBOXes with LBS_OWNERDRAWFIXED so we draw their rows in
// theme colors while keeping native (theme-able) scrolling for free.
#pragma once

#include <windows.h>

#include <functional>
#include <string>

#include "view/Theme.h"

namespace lv {

class ResultsView {
public:
    explicit ResultsView(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND parent);
    HWND hwnd() const { return container_; }

    void SetBounds(int x, int y, int w, int h);
    void ApplyTheme(bool dark);

    int headerHeight() const { return headerH_; }
    bool collapsed() const { return collapsed_; }

    void clearFiles();
    void addFile(const std::wstring& text, int data);
    void clearLines();
    void addLine(const std::wstring& text, int data);
    void setActiveTab(int tab);  // 0 = files, 1 = lines

    std::function<void(int data)> onOpenFile;  // files tab, double-click
    std::function<void(int data)> onJumpLine;  // lines tab, click
    std::function<void()> onToggleCollapse;

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void Layout();
    void Paint(HDC hdc);
    void DrawItem(const DRAWITEMSTRUCT* di);
    void HeaderRects(HDC hdc, RECT& tab0, RECT& tab1, RECT& collapse) const;
    void OnHeaderClick(int x, int y);
    int itemData(HWND lb, int sel) const;

    const Theme& theme_;
    HWND container_ = nullptr;
    HWND filesLB_ = nullptr;
    HWND linesLB_ = nullptr;
    HFONT tabFont_ = nullptr;
    HFONT monoFont_ = nullptr;
    HBRUSH listBg_ = nullptr;
    int dpi_ = 96;

    int activeTab_ = 1;  // default to line matches
    bool collapsed_ = false;
    int headerH_ = 30;
    int hoverTab_ = -1;
    bool trackingHdr_ = false;
};

}  // namespace lv
