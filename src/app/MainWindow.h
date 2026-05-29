// Top-level application window: menu, theming, file loading, and hosting the
// LogView canvas, the left filter panel, the top search bar, and the bottom
// search-results list.
#pragma once

#include <windows.h>

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "app/FilterPanel.h"
#include "app/ResultsView.h"
#include "app/StatusBar.h"
#include "app/Toolbar.h"
#include "model/LogModel.h"
#include "parse/ILogParser.h"
#include "parse/Tokenizer.h"
#include "search/Search.h"
#include "view/LogView.h"
#include "view/Theme.h"

namespace lv {

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool Create(HINSTANCE hinst, int nCmdShow);
    void LoadFile(const std::wstring& path, bool keepFileList = false);

    HWND hwnd() const { return hwnd_; }
    HACCEL accel() const { return accel_; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    void OnCommand(int id, int code, HWND ctl);
    void OnOpen();
    void OnSaveAs(bool html);
    void LayoutChildren();
    void ShowOverflowMenu(int screenX, int screenY);  // ⋯ toolbar menu

    void ApplyTheme(bool dark);
    void SetDarkTitleBar(bool dark);
    bool LoadThemePref();
    void SaveThemePref(bool dark);

    void BuildSearcher();
    void OnFind(bool forward);
    void OnFindAll();
    std::wstring PlainPreview(std::string_view msg) const;

    void OnDropFiles(HDROP hdrop);
    void OnFindInFiles();    // scans the current file's folder (or prompts if none)
    void OnFindInFolder();   // always prompts for a folder
    void StartScan(const std::wstring& folder);
    std::wstring PickFolder();
    void ScanWorker(std::wstring root, std::string query, SearchMode mode, bool cs);

    void ToggleFollow();
    void PollTail();

    HWND hwnd_ = nullptr;
    HINSTANCE hinst_ = nullptr;
    HACCEL accel_ = nullptr;

    Theme theme_;
    LogModel model_;
    Tokenizer tok_;
    std::unique_ptr<LogView> view_;
    std::unique_ptr<FilterPanel> panel_;
    std::unique_ptr<Toolbar> toolbar_;
    std::unique_ptr<ResultsView> results_;
    std::unique_ptr<StatusBar> status_;
    bool copyMeta_ = false;       // prepend line#/thread/timestamp when copying
    bool resultsCollapsed_ = false;

    Searcher searcher_;
    std::string lastQuery_;
    int lastMatchRow_ = -1;

    // Follow-tail state.
    std::unique_ptr<ILogParser> parser_;        // resumable parser for the loaded file
    unsigned long long parsedOffset_ = 0;       // bytes parsed so far
    bool following_ = false;
    bool loadedFromZip_ = false;  // can't follow-tail a decompressed zip
    std::wstring loadedPath_;

    // Find-in-files results + worker.
    std::vector<std::wstring> resultFiles_;
    std::thread scanThread_;
    std::atomic<bool> scanAbort_{false};
    bool scanning_ = false;
};

}  // namespace lv
