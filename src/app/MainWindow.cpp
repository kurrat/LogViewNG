#include "app/MainWindow.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "export/ClipboardExport.h"
#include "io/Zip.h"
#include "parse/Detect.h"
#include "resource.h"
#include "search/FileScan.h"

namespace lv {

namespace {
constexpr wchar_t kClass[] = L"LogViewNGMain";
constexpr int kPanelW = 260;
constexpr int kToolbarH = 44;
constexpr int kResultsH = 160;
constexpr int kStatusH = 24;
constexpr wchar_t kRegKey[] = L"Software\\Tecan\\LogView";

enum MenuId : int {
    ID_FILE_OPEN = 1001,
    ID_FILE_EXIT = 1002,
    ID_VIEW_LIGHT = 1010,
    ID_VIEW_DARK = 1011,
    ID_VIEW_COPYMETA = 1012,
    ID_VIEW_FOLLOW = 1013,
    ID_EDIT_FIND = 1020,
    ID_EDIT_FINDNEXT = 1021,
    ID_EDIT_COPY = 1022,
    ID_EDIT_SELECTALL = 1023,
    ID_EDIT_SAVE_RTF = 1024,
    ID_EDIT_SAVE_HTML = 1025,
    ID_EDIT_FINDINFILES = 1026,
    ID_EDIT_FINDINFOLDER = 1027,
};

struct FileHit { std::wstring path; int count; };
constexpr UINT WM_APP_FILEMATCH = WM_APP + 1;  // lParam = new FileHit*
constexpr UINT WM_APP_SCANDONE = WM_APP + 2;
constexpr UINT WM_APP_PROGRESS = WM_APP + 3;   // wParam = files scanned
constexpr UINT_PTR TIMER_TAIL = 1;

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
constexpr DWORD DWMWA_USE_IMMERSIVE_DARK_MODE = 20;
#endif

std::wstring ReadAll(const std::wstring& path, std::string& out) {
    std::ifstream in(std::filesystem::path(path), std::ios::binary);
    if (!in) return L"cannot open file";
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return L"";
}
}  // namespace

MainWindow::MainWindow() : theme_(Theme::Light()), tok_(model_.styles) {}

MainWindow::~MainWindow() {
    scanAbort_ = true;
    if (scanThread_.joinable()) scanThread_.join();
}

bool MainWindow::Create(HINSTANCE hinst, int nCmdShow) {
    hinst_ = hinst;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc = {
        sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES |
                         ICC_TAB_CLASSES};  // ICC_BAR/TAB register the tooltip class
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;  // repaint children regions on resize
    wc.lpfnWndProc = &MainWindow::WndProcThunk;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hIcon = LoadIconW(hinst, MAKEINTRESOURCEW(IDI_APPICON));
    wc.hIconSm = wc.hIcon;
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    LogView::RegisterClass(hinst);
    FilterPanel::RegisterClass(hinst);
    Toolbar::RegisterClass(hinst);
    ResultsView::RegisterClass(hinst);
    StatusBar::RegisterClass(hinst);

    // No menu bar: the toolbar carries everything (less-common actions live in
    // its overflow "⋯" popup). Accelerators still drive the same command IDs.
    hwnd_ = CreateWindowExW(
        0, kClass, L"LogView", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
        nullptr, nullptr, hinst, this);
    if (!hwnd_) return false;

    view_ = std::make_unique<LogView>(model_, tok_, theme_);
    view_->Create(hinst, hwnd_);

    panel_ = std::make_unique<FilterPanel>(model_, theme_);
    panel_->Create(hinst, hwnd_);
    panel_->onChanged = [this] {
        if (view_) view_->OnVisibleChanged();
        lastMatchRow_ = -1;  // visible set changed; restart search position
    };

    toolbar_ = std::make_unique<Toolbar>(theme_);
    toolbar_->Create(hinst, hwnd_);
    toolbar_->onFind = [this](bool fwd) { OnFind(fwd); };
    toolbar_->onFindAll = [this] { OnFindAll(); };
    toolbar_->onFindInFiles = [this] { OnFindInFiles(); };
    toolbar_->onToggleFollow = [this] { ToggleFollow(); };
    toolbar_->onToggleTheme = [this] { ApplyTheme(!theme_.dark); };
    toolbar_->onOverflow = [this](int x, int y) { ShowOverflowMenu(x, y); };

    view_->onFilesDropped = [this](const std::wstring& p) { LoadFile(p); };
    DragAcceptFiles(hwnd_, TRUE);

    results_ = std::make_unique<ResultsView>(theme_);
    results_->Create(hinst, hwnd_);
    results_->onOpenFile = [this](int data) {
        if (data < 0 || data >= (int)resultFiles_.size()) return;
        std::wstring path = resultFiles_[data];  // copy; keep the file list intact
        LoadFile(path, /*keepFileList=*/true);
        OnFindAll();  // list this file's matching lines for the current query
    };
    results_->onJumpLine = [this](int row) {
        if (view_ && row >= 0) {
            view_->GoToVisibleRow(row);
            lastMatchRow_ = row;
        }
    };
    results_->onToggleCollapse = [this] {
        resultsCollapsed_ = !resultsCollapsed_;
        LayoutChildren();
    };

    status_ = std::make_unique<StatusBar>(theme_);
    status_->Create(hinst, hwnd_);

    ACCEL accels[] = {
        {FVIRTKEY | FCONTROL, 'O', ID_FILE_OPEN},
        {FVIRTKEY | FCONTROL, 'F', ID_EDIT_FIND},
        {FVIRTKEY, VK_F3, ID_EDIT_FINDNEXT},
        {FVIRTKEY | FCONTROL, 'C', ID_EDIT_COPY},
        {FVIRTKEY | FCONTROL, VK_INSERT, ID_EDIT_COPY},  // Ctrl+Insert = copy
        {FVIRTKEY | FCONTROL, 'A', ID_EDIT_SELECTALL},
        {FVIRTKEY | FCONTROL | FSHIFT, 'F', ID_EDIT_FINDINFILES},
        {FVIRTKEY | FCONTROL, 'T', ID_VIEW_FOLLOW},
    };
    accel_ = CreateAcceleratorTableW(accels, (int)(sizeof(accels) / sizeof(accels[0])));

    ApplyTheme(LoadThemePref());

    // Restore the "copy with metadata" preference.
    {
        wchar_t buf[8] = L"";
        DWORD cb = sizeof(buf);
        copyMeta_ = (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"CopyMeta", RRF_RT_REG_SZ,
                                  nullptr, buf, &cb) == ERROR_SUCCESS) && buf[0] == L'1';
        view_->SetCopyMeta(copyMeta_);
    }

    LayoutChildren();

    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK MainWindow::WndProcThunk(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::WndProc(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_SIZE:
            LayoutChildren();
            return 0;
        case WM_COMMAND:
            OnCommand(LOWORD(wParam), HIWORD(wParam), (HWND)lParam);
            return 0;
        case WM_SETFOCUS:
            if (view_) SetFocus(view_->hwnd());
            return 0;
        case WM_DROPFILES:
            OnDropFiles((HDROP)wParam);
            return 0;
        case WM_TIMER:
            if (wParam == TIMER_TAIL) PollTail();
            return 0;
        case WM_APP_FILEMATCH: {
            auto* h = reinterpret_cast<FileHit*>(lParam);
            wchar_t buf[16];
            swprintf(buf, 16, L"%5d   ", h->count);
            std::wstring item = buf + h->path;
            resultFiles_.push_back(h->path);
            if (results_) results_->addFile(item, (int)(resultFiles_.size() - 1));
            delete h;
            return 0;
        }
        case WM_APP_PROGRESS: {
            std::wstring s = L"Searching… " + std::to_wstring((int)wParam) + L" files scanned, " +
                             std::to_wstring(resultFiles_.size()) + L" matched";
            if (status_) status_->setText(s);
            return 0;
        }
        case WM_APP_SCANDONE: {
            if (scanThread_.joinable()) scanThread_.join();
            scanning_ = false;
            if (status_) {
                status_->setBusy(false);
                status_->setText(L"Found " + std::to_wstring(resultFiles_.size()) +
                                 L" file(s) with matches");
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

void MainWindow::LayoutChildren() {
    if (!view_ || !panel_ || !toolbar_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;

    // Toolbar spans the top; status bar spans the bottom; panel + canvas +
    // results fill the middle band.
    toolbar_->SetBounds(0, 0, W, kToolbarH);
    if (status_) status_->SetBounds(0, H - kStatusH, W, kStatusH);
    int midTop = kToolbarH, midH = H - kToolbarH - kStatusH;
    panel_->SetBounds(0, midTop, kPanelW, midH);

    int rx = kPanelW, rw = W - kPanelW;
    int resultsH = (results_ && results_->collapsed()) ? results_->headerHeight() : kResultsH;
    int canvasH = midH - resultsH;
    if (canvasH < 60) canvasH = 60;
    MoveWindow(view_->hwnd(), rx, midTop, rw, canvasH, TRUE);
    if (results_) results_->SetBounds(rx, midTop + canvasH, rw, midH - canvasH);
}

void MainWindow::OnCommand(int id, int code, HWND ctl) {
    switch (id) {
        case ID_FILE_OPEN: OnOpen(); return;
        case ID_FILE_EXIT: DestroyWindow(hwnd_); return;
        case ID_VIEW_LIGHT: ApplyTheme(false); return;
        case ID_VIEW_DARK: ApplyTheme(true); return;
        case ID_VIEW_FOLLOW: ToggleFollow(); return;
        case ID_VIEW_COPYMETA: {
            copyMeta_ = !copyMeta_;
            if (view_) view_->SetCopyMeta(copyMeta_);
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"CopyMeta", REG_SZ,
                            copyMeta_ ? L"1" : L"0", 2 * sizeof(wchar_t));
            return;
        }
        case ID_EDIT_FIND: if (toolbar_) toolbar_->Focus(); return;
        case ID_EDIT_FINDNEXT: OnFind(true); return;
        case ID_EDIT_COPY:
            // If the search edit has focus, copy its text; otherwise copy the
            // log selection (works regardless of which child has focus).
            if (toolbar_ && toolbar_->editHasFocus())
                SendMessageW(GetFocus(), WM_COPY, 0, 0);
            else if (view_)
                view_->CopySelection();
            return;
        case ID_EDIT_SELECTALL:
            if (toolbar_ && toolbar_->editHasFocus())
                SendMessageW(GetFocus(), EM_SETSEL, 0, (LPARAM)-1);
            else if (view_)
                view_->SelectAll();
            return;
        case ID_EDIT_SAVE_RTF: OnSaveAs(false); return;
        case ID_EDIT_SAVE_HTML: OnSaveAs(true); return;
        case ID_EDIT_FINDINFILES: OnFindInFiles(); return;
        case ID_EDIT_FINDINFOLDER: OnFindInFolder(); return;
        default: break;
    }
    (void)ctl;
    (void)code;
}

void MainWindow::ShowOverflowMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_FILE_OPEN, L"Open…\tCtrl+O");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EDIT_FINDINFOLDER, L"Find in files in folder…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EDIT_SAVE_RTF, L"Save selection as RTF…");
    AppendMenuW(m, MF_STRING, ID_EDIT_SAVE_HTML, L"Save selection as HTML…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (copyMeta_ ? MF_CHECKED : MF_UNCHECKED), ID_VIEW_COPYMETA,
                L"Copy line # / thread / timestamp too");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (theme_.dark ? MF_UNCHECKED : MF_CHECKED), ID_VIEW_LIGHT,
                L"Light theme");
    AppendMenuW(m, MF_STRING | (theme_.dark ? MF_CHECKED : MF_UNCHECKED), ID_VIEW_DARK,
                L"Dark theme");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_FILE_EXIT, L"Exit");
    // Selecting an item posts WM_COMMAND to the main window, reusing OnCommand.
    TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, hwnd_, nullptr);
    DestroyMenu(m);
}

void MainWindow::OnOpen() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Log files\0*.log;*.ulf;*.trc;*.txt\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (GetOpenFileNameW(&ofn))
        LoadFile(path);
}

void MainWindow::OnSaveAs(bool html) {
    if (!view_) return;
    // Export the current selection, or the whole (filtered) view if none.
    ExportLines lines;
    if (!view_->BuildExport(lines, /*wholeIfNoSelection=*/true)) {
        MessageBeep(MB_ICONWARNING);
        return;
    }

    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = html ? L"HTML files\0*.html;*.htm\0All files\0*.*\0"
                           : L"RTF files\0*.rtf\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = html ? L"html" : L"rtf";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return;

    std::string data = html ? BuildHtmlDocument(lines) : BuildRtf(lines);
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    if (!out) {
        MessageBoxW(hwnd_, L"Could not write the file.", L"LogView", MB_ICONERROR);
        return;
    }
    out.write(data.data(), (std::streamsize)data.size());
}

void MainWindow::LoadFile(const std::wstring& path, bool keepFileList) {
    std::string data;
    std::wstring err = ReadAll(path, data);
    if (!err.empty()) {
        MessageBoxW(hwnd_, err.c_str(), L"LogView", MB_ICONERROR);
        return;
    }

    // Zipped logs (e.g. FluentControl .zlf): transparently decompress.
    bool fromZip = false;
    if (IsZip(data)) {
        std::string un;
        if (!UnzipFirstEntry(data, un)) {
            MessageBoxW(hwnd_, L"Could not read the zipped log file.", L"LogView",
                        MB_ICONERROR);
            return;
        }
        data = std::move(un);
        fromZip = true;
    }

    model_.clear();
    parser_ = MakeParser(data);  // sniff Pegasus vs FluentControl ULF; keep for tailing
    parser_->reset();
    parser_->feed(data, model_, /*final=*/true);
    model_.applyFilter();
    parsedOffset_ = data.size();
    loadedPath_ = path;
    loadedFromZip_ = fromZip;

    lastMatchRow_ = -1;
    lastQuery_.clear();
    if (results_) results_->clearLines();  // line matches belong to the old file
    if (!keepFileList) {
        resultFiles_.clear();
        if (results_) results_->clearFiles();
    }
    if (panel_) {
        panel_->Rebuild();
        panel_->ApplyTheme(theme_.dark);
    }
    if (view_) view_->OnModelChanged();
    if (toolbar_)
        toolbar_->setFile(std::filesystem::path(path).filename().wstring(), model_.lineCount());
    if (status_) {
        status_->setText(L"Ready");
        status_->setInfo(std::to_wstring(model_.lineCount()) + L" lines · " +
                         std::to_wstring(model_.threads().size()) + L" threads");
    }

    std::wstring title = L"LogView — " + path;
    SetWindowTextW(hwnd_, title.c_str());
}

void MainWindow::ApplyTheme(bool dark) {
    theme_ = dark ? Theme::Dark() : Theme::Light();
    SetDarkTitleBar(dark);
    if (panel_) panel_->ApplyTheme(dark);
    if (toolbar_) { toolbar_->setDark(dark); toolbar_->ApplyTheme(dark); }
    if (results_) results_->ApplyTheme(dark);
    if (status_) status_->ApplyTheme(dark);
    if (view_) view_->OnThemeChanged();
    SaveThemePref(dark);
}

void MainWindow::SetDarkTitleBar(bool dark) {
    BOOL v = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &v, sizeof(v));
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

bool MainWindow::LoadThemePref() {
    wchar_t buf[16] = L"";
    DWORD cb = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"Theme", RRF_RT_REG_SZ,
                     nullptr, buf, &cb) == ERROR_SUCCESS)
        return _wcsicmp(buf, L"Dark") == 0;
    return false;
}

void MainWindow::SaveThemePref(bool dark) {
    const wchar_t* v = dark ? L"Dark" : L"Light";
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"Theme", REG_SZ,
                    v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
}

// ---- search ----------------------------------------------------------------

void MainWindow::BuildSearcher() {
    std::string q = toolbar_->text();
    searcher_.setQuery(q, toolbar_->mode(), toolbar_->caseSensitive());
    if (q != lastQuery_) {
        lastQuery_ = q;
        lastMatchRow_ = -1;  // new query -> restart
    }
}

void MainWindow::OnFind(bool forward) {
    if (!toolbar_ || !view_) return;
    BuildSearcher();
    if (searcher_.empty()) return;
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }

    int start = (lastMatchRow_ >= 0) ? lastMatchRow_ + (forward ? 1 : -1)
                                     : (forward ? 0 : (int)model_.visible().size() - 1);
    int row = searcher_.findFrom(model_, start, forward);
    if (row < 0 && lastMatchRow_ >= 0)  // wrap around
        row = searcher_.findFrom(model_, forward ? 0 : (int)model_.visible().size() - 1, forward);
    if (row >= 0) {
        view_->GoToVisibleRow(row);
        lastMatchRow_ = row;
    } else {
        MessageBeep(MB_OK);
    }
}

void MainWindow::OnFindAll() {
    if (!toolbar_ || !results_) return;
    BuildSearcher();
    results_->clearLines();
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }

    std::vector<uint32_t> rows = searcher_.findAll(model_);
    for (uint32_t r : rows) {
        const LogLine& l = model_.line(model_.visible()[r]);
        std::wstring item = std::to_wstring(l.srcLineNo) + L":  " + PlainPreview(model_.msg(l));
        results_->addLine(item, (int)r);
    }
    results_->setActiveTab(1);
    if (status_)
        status_->setText(std::to_wstring(rows.size()) + L" line(s) matched in this file");
}

void MainWindow::OnDropFiles(HDROP hdrop) {
    wchar_t path[MAX_PATH];
    if (DragQueryFileW(hdrop, 0, path, MAX_PATH))
        LoadFile(path);
    DragFinish(hdrop);
}

std::wstring MainWindow::PickFolder() {
    std::wstring result;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dlg))))
        return result;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS);
    if (SUCCEEDED(dlg->Show(hwnd_))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                result = p;
                CoTaskMemFree(p);
            }
            item->Release();
        }
    }
    dlg->Release();
    return result;
}

void MainWindow::OnFindInFiles() {
    if (scanning_) { MessageBeep(MB_ICONWARNING); return; }
    if (toolbar_ && toolbar_->text().empty()) { toolbar_->Focus(); return; }
    // Default to the folder of the currently-open file (the common workflow);
    // only prompt if nothing is loaded.
    std::wstring folder;
    if (!loadedPath_.empty())
        folder = std::filesystem::path(loadedPath_).parent_path().wstring();
    if (folder.empty()) folder = PickFolder();
    if (folder.empty()) return;
    StartScan(folder);
}

void MainWindow::OnFindInFolder() {
    if (scanning_) { MessageBeep(MB_ICONWARNING); return; }
    if (toolbar_ && toolbar_->text().empty()) { toolbar_->Focus(); return; }
    std::wstring folder = PickFolder();
    if (folder.empty()) return;
    StartScan(folder);
}

void MainWindow::StartScan(const std::wstring& folder) {
    resultFiles_.clear();
    if (results_) { results_->clearFiles(); results_->setActiveTab(0); }
    scanAbort_ = false;
    scanning_ = true;
    if (status_) { status_->setBusy(true); status_->setText(L"Searching " + folder + L" …"); }

    std::string q = toolbar_->text();
    SearchMode mode = toolbar_->mode();
    bool cs = toolbar_->caseSensitive();
    if (scanThread_.joinable()) scanThread_.join();
    scanThread_ = std::thread([this, folder, q, mode, cs] { ScanWorker(folder, q, mode, cs); });
}

void MainWindow::ScanWorker(std::wstring root, std::string query, SearchMode mode, bool cs) {
    Searcher s;
    s.setQuery(query, mode, cs);
    ScanFolder(std::filesystem::path(root), s,
               [this](const std::filesystem::path& p, int hits) {
                   PostMessageW(hwnd_, WM_APP_FILEMATCH, 0, (LPARAM)new FileHit{p.wstring(), hits});
               },
               [this](int scanned) {
                   PostMessageW(hwnd_, WM_APP_PROGRESS, (WPARAM)scanned, 0);
               },
               scanAbort_);
    PostMessageW(hwnd_, WM_APP_SCANDONE, 0, 0);
}

void MainWindow::ToggleFollow() {
    following_ = !following_;
    if (following_ && (loadedPath_.empty() || loadedFromZip_)) {
        following_ = false;
        if (loadedFromZip_)
            MessageBoxW(hwnd_, L"Follow-tail is not available for zipped (.zlf) logs.",
                        L"LogView", MB_ICONINFORMATION);
        else
            MessageBeep(MB_ICONWARNING);
        return;
    }
    if (toolbar_) toolbar_->setFollow(following_);
    if (status_) status_->setFollowing(following_);
    if (following_) {
        if (view_) view_->OnLinesAppended(/*scrollToBottom=*/true);
        SetTimer(hwnd_, TIMER_TAIL, 500, nullptr);
        if (status_) status_->setText(L"Following (live)…");
    } else {
        KillTimer(hwnd_, TIMER_TAIL);
        if (status_) status_->setText(L"Follow stopped");
    }
}

void MainWindow::PollTail() {
    if (!following_ || !parser_ || loadedPath_.empty()) return;
    std::error_code ec;
    std::filesystem::path path(loadedPath_);
    auto sz = std::filesystem::file_size(path, ec);
    if (ec) return;

    if (sz < parsedOffset_) {  // truncated / rotated -> full reload
        LoadFile(loadedPath_, /*keepFileList=*/true);
        if (view_) view_->OnLinesAppended(true);
        return;
    }
    if (sz == parsedOffset_) return;  // nothing new

    std::ifstream in(path, std::ios::binary);
    if (!in) return;
    in.seekg((std::streamoff)parsedOffset_);
    std::string chunk((size_t)(sz - parsedOffset_), '\0');
    in.read(chunk.data(), (std::streamsize)chunk.size());
    chunk.resize((size_t)in.gcount());
    if (chunk.empty()) return;

    bool atBottom = view_ ? view_->isAtBottom() : true;
    size_t oldCount = model_.lineCount();
    size_t consumed = parser_->feed(chunk, model_, /*final=*/false);
    parsedOffset_ += consumed;
    if (model_.lineCount() > oldCount) {
        model_.filterNewLines(oldCount);
        if (view_) view_->OnLinesAppended(atBottom);
        if (status_)
            status_->setText(L"Following (live) — " + std::to_wstring(model_.lineCount()) +
                             L" lines");
    }
}

std::wstring MainWindow::PlainPreview(std::string_view msg) const {
    std::vector<Run> runs;
    tok_.tokenize(msg, runs);
    std::string plain;
    for (const Run& r : runs) {
        plain += r.text;
        if (plain.size() > 300) break;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, plain.data(), (int)plain.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, plain.data(), (int)plain.size(), w.data(), n);
    return w;
}

}  // namespace lv
