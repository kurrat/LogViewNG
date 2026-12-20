// Command palette (Ctrl+Shift+P): an owner-drawn popup with a filter field
// over every toolbar / overflow-menu action. Typing filters the list (all
// typed words must appear in the label, in any order; labels whose words start
// with the typed text rank first); Up/Down move, Enter runs, Esc or clicking
// elsewhere closes. The host supplies the actions and runs the picked one.
#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "view/Theme.h"

namespace lv {

class CommandPalette {
 public:
    struct Item {
        std::wstring label;  // "Find in files in folder…"
        std::wstring hint;   // right-aligned: shortcut or state ("Ctrl+Shift+F", "on")
        int id = 0;          // command id passed to onRun
    };

    explicit CommandPalette(const Theme& theme) : theme_(theme) {}
    ~CommandPalette();

    static void RegisterClass(HINSTANCE hinst);
    HWND Create(HINSTANCE hinst, HWND owner);

    // Show centred near the top of `ownerRect` (screen coords) with these items.
    void Show(const RECT& ownerRect, std::vector<Item> items);
    void Hide();
    bool visible() const;
    void ApplyTheme();
    void OnDpiChanged(int dpi);

    std::function<void(int id)> onRun;

 private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM w, LPARAM l);
    static LRESULT CALLBACK EditSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    void BuildFonts();
    void Refilter();
    void Paint(HDC hdc);
    void Run(int filteredIndex);
    void Move(int delta);
    int rowAt(int y) const;
    int listTop() const { return S(12) + S(28) + S(8); }
    int rowH() const { return S(26); }
    int maxRows() const { return 12; }

    const Theme& theme_;
    HWND hwnd_ = nullptr;
    HWND edit_ = nullptr;
    HFONT font_ = nullptr;
    HFONT editFont_ = nullptr;
    HBRUSH editBg_ = nullptr;
    int dpi_ = 96;
    std::vector<Item> items_;
    std::vector<int> filtered_;  // indices into items_
    int sel_ = 0;
    int scroll_ = 0;
    int hover_ = -1;
};

}  // namespace lv
