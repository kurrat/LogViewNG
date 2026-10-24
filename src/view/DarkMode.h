// Native dark mode for the bits of chrome that stay stock Win32: popup menus
// (TrackPopupMenu) and tooltips. Everything else is owner-drawn from Theme.
//
// Menus follow the process-wide "preferred app mode", which uxtheme only exposes
// by ordinal (135 SetPreferredAppMode, 136 FlushMenuThemes; stable since Win10
// 1903, what Notepad++/Explorer use). Forcing light/dark rather than following
// the OS keeps menus in step with the app's own toggle. On a Windows without the
// ordinals the lookups fail and menus simply stay light. Header-only.
#pragma once

#include <windows.h>
#include <uxtheme.h>

namespace lv::darkmode {

inline void SetAppDark(bool dark) {
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    using SetModeFn = int(WINAPI*)(int);  // PreferredAppMode: 2 = ForceDark, 3 = ForceLight
    using FlushFn = void(WINAPI*)();
    static auto setMode = (SetModeFn)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    static auto flush = (FlushFn)(void*)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (setMode) setMode(dark ? 2 : 3);
    if (flush) flush();
}

// Tooltip windows take the dark Explorer visual style; nullptr restores the default.
inline void ThemeTooltip(HWND tip, bool dark) {
    if (tip) SetWindowTheme(tip, dark ? L"DarkMode_Explorer" : nullptr, nullptr);
}

}  // namespace lv::darkmode
