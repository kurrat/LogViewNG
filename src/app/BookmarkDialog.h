// A tiny modal prompt for a bookmark's name + description. Self-contained (its
// own transient window class + local modal loop) so it does not entangle the
// MainWindow message pump. Returns true if the user pressed OK/Enter.
#pragma once

#include <windows.h>

#include <string>

#include "view/Theme.h"

namespace lv {

bool PromptBookmark(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                    std::wstring& name, std::wstring& description);

}  // namespace lv
