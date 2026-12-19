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

// Generalized two-field prompt (same dialog, custom field labels + an optional
// faint multi-line hint under the second field). Used by the extraction-field
// editor; PromptBookmark forwards here with Name/Description labels.
bool PromptTwoFields(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                     const wchar_t* label1, const wchar_t* label2, const wchar_t* hint,
                     std::wstring& v1, std::wstring& v2);

// The note editor: a short title, roomier free-text details, and a dim
// read-only `context` strip above them (which line the note is pinned to —
// line#, time, thread and the start of the message). Ctrl+Enter saves from
// either field.
bool PromptNote(HINSTANCE hinst, HWND owner, const Theme& theme, const wchar_t* title,
                const std::wstring& context, std::wstring& text, std::wstring& details);

}  // namespace lv
