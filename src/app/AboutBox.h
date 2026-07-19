// About overlay: a semi-transparent scrim over the whole client area with a
// centered card on top — owner-drawn header (app name, version, copyright, ✕)
// above a scrollable read-only RichEdit holding the about blurb and the EULA.
// Both pieces are borderless owned popups (like GoToBar/SourcePicker) so they
// float above the canvas without needing sibling clipping; the host re-Layouts
// them on move/resize. Dismissed by ✕, Esc, or clicking the scrim. Theme-
// cohesive; the license text is baked into RTF with the current theme colors.
#pragma once

#include <windows.h>

#include <string>

#include "view/Theme.h"

namespace lv {

class AboutBox {
public:
    explicit AboutBox(const Theme& theme) : theme_(theme) {}

    static void RegisterClass(HINSTANCE hinst);
    void Create(HINSTANCE hinst, HWND parent);

    void Show();
    void Hide();
    bool visible() const;
    void Layout();               // re-fit scrim + card to the parent's client area
    void ApplyTheme(bool dark);
    void OnDpiChanged(int dpi);  // rebuild scaled fonts after a scale change

private:
    static LRESULT CALLBACK ScrimProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK CardProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT CardProc(UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK ReSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    void BuildFonts();
    int S(int v) const { return MulDiv(v, dpi_, 96); }
    int HeaderH() const { return S(72); }
    void PaintCard(HDC hdc);
    void StreamText();  // bake the about + EULA RTF with the current theme colors

    const Theme& theme_;
    HWND parent_ = nullptr;
    HWND scrim_ = nullptr;  // layered child dimming everything beneath
    HWND card_ = nullptr;   // opaque panel centered on the scrim
    HWND re_ = nullptr;     // scrollable text (RichEdit, read-only)
    HFONT titleFont_ = nullptr;
    HFONT metaFont_ = nullptr;
    HFONT glyphFont_ = nullptr;  // Segoe MDL2 Assets (close ✕)
    HFONT linkFont_ = nullptr;   // meta font, underlined (website link hover)
    int dpi_ = 96;
    bool closeHover_ = false;
    bool linkHover_ = false;
    bool tracking_ = false;
    RECT rcClose_{};          // card-local hit rect of the ✕ button
    RECT rcLink_{};           // card-local hit rect of the website link
    std::wstring version_;    // read once from the exe's version resource
};

}  // namespace lv
