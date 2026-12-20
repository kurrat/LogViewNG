// LogView NG — entry point.

#include <windows.h>

#include <shellapi.h>

#include <string>
#include <vector>

#include "app/MainWindow.h"
#include "search/Search.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    lv::MainWindow win;
    if (!win.Create(hInstance, nCmdShow))
        return 1;

    // Command line: an optional file path (opened at startup — handy for testing
    // and for "Open with"), plus optional switches that pre-fill the search and
    // list its matches. These let a Ctrl+double-click in the Files results open a
    // second window already showing the same find-all:
    //   LogView.exe "<file>" /find "<term>" [/glob] [/case]
    // /find term (default regex, case-insensitive); /glob = glob instead of
    // regex; /case = case-sensitive.
    // --now auto-loads the latest logs around now (as if "Load logs around now"
    // were invoked), regardless of the auto-load preference.
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> files;  // 1+ positional args (a multi-source bookmark)
    std::wstring find;
    bool haveFind = false;
    bool loadNow = false;
    lv::SearchMode mode = lv::SearchMode::Regex;
    bool caseSensitive = false;
    for (int i = 1; argv && i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--now" || a == L"/now" || a == L"-now") {
            loadNow = true;
        } else if ((a == L"/find" || a == L"-find") && i + 1 < argc) {
            find = argv[++i];
            haveFind = true;
        } else if (a == L"/glob" || a == L"-glob") {
            mode = lv::SearchMode::Glob;
        } else if (a == L"/regex" || a == L"-regex") {
            mode = lv::SearchMode::Regex;
        } else if (a == L"/case" || a == L"-case") {
            caseSensitive = true;
        } else if (!a.empty() && a[0] != L'/' && a[0] != L'-') {
            files.push_back(a);  // positional argument = file to open
        }
    }
    if (argv) LocalFree(argv);

    if (loadNow) {
        // --now: load the latest logs around now and tail (positional files, if any,
        // are ignored in favour of the live "around now" view).
        win.LoadLogsAroundNow();
    } else if (!files.empty()) {
        if (files.size() == 1)
            win.LoadFile(files[0]);
        else
            win.OpenMerged(files);  // merge several logs (bookmark restored in a new window)
        if (haveFind && !find.empty()) {
            int n = WideCharToMultiByte(CP_UTF8, 0, find.data(), (int)find.size(),
                                        nullptr, 0, nullptr, nullptr);
            std::string term(n, '\0');
            WideCharToMultiByte(CP_UTF8, 0, find.data(), (int)find.size(), term.data(), n,
                                nullptr, nullptr);
            win.SetSearchAndFindAll(term, mode, caseSensitive);
        }
    } else {
        // No file given: optionally auto-load the latest logs around now and tail.
        win.MaybeAutoLoadOnStartup();
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // Accelerators only for the main window and its children: owned popups
        // (go-to-time, command palette) keep Ctrl+C / Ctrl+A for their edit field.
        if (msg.hwnd && GetAncestor(msg.hwnd, GA_ROOT) == win.hwnd() &&
            TranslateAcceleratorW(win.hwnd(), win.accel(), &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
