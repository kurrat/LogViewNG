// LogView NG — entry point.

#include <windows.h>

#include <string>

#include "app/MainWindow.h"

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR cmdLine, int nCmdShow) {
    lv::MainWindow win;
    if (!win.Create(hInstance, nCmdShow))
        return 1;

    // Optional: a file path on the command line is opened at startup
    // (quote-stripped), handy for testing and for "Open with".
    std::wstring arg = cmdLine ? cmdLine : L"";
    if (!arg.empty()) {
        if (arg.front() == L'"' && arg.back() == L'"' && arg.size() >= 2)
            arg = arg.substr(1, arg.size() - 2);
        win.LoadFile(arg);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(win.hwnd(), win.accel(), &msg))
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
