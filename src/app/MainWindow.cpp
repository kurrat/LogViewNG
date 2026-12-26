#include "app/MainWindow.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <vector>

#include "analysis/Analytics.h"
#include "app/ActivityView.h"
#include "app/BookmarkDialog.h"
#include "app/DetailRender.h"
#include "app/DrawUtil.h"
#include "app/HtmlReport.h"
#include "app/TagChartView.h"
#include "io/Decode.h"
#include "app/TopView.h"
#include "export/ClipboardExport.h"
#include "io/LogFiles.h"
#include "io/LogTimeRange.h"
#include "io/Zip.h"
#include "model/Severity.h"
#include "model/TimeKey.h"
#include "parse/Detect.h"
#include "resource.h"
#include "search/FileScan.h"
#include "view/DarkMode.h"
#include "view/SourceColors.h"

namespace lv {

namespace {
constexpr wchar_t kClass[] = L"LogViewNGMain";
constexpr wchar_t kSplitterClass[] = L"LogViewNGSplitter";
constexpr wchar_t kVSplitterClass[] = L"LogViewNGVSplitter";
constexpr int kPanelW = 260;
constexpr int kToolbarH = 44;
constexpr int kResultsH = 160;          // default results height (first run)
constexpr int kSplitterH = 6;           // drag handle between canvas and results
constexpr int kSplitterW = 6;           // drag handle between panel and canvas
constexpr int kStatusH = 24;
constexpr int kGraceChoices[] = {7, 14, 30, 90, 0};  // ⋯ menu; 0 = never delete
constexpr wchar_t kRegKey[] = L"Software\\LogViewNG";
// Pre-rebrand locations (settings + bookmarks/annotations); migrated once below.
constexpr wchar_t kLegacyRegKey[] = L"Software\\Tecan\\LogView";

enum MenuId : int {
    ID_FILE_OPEN = 1001,
    ID_FILE_EXIT = 1002,
    ID_VIEW_LIGHT = 1010,
    ID_VIEW_DARK = 1011,
    ID_VIEW_COPYMETA = 1012,
    ID_VIEW_FOLLOW = 1013,
    ID_VIEW_COMPACT = 1014,
    ID_EDIT_FIND = 1020,
    ID_EDIT_FINDNEXT = 1021,
    ID_EDIT_COPY = 1022,
    ID_EDIT_SELECTALL = 1023,
    ID_EDIT_SAVE_RTF = 1024,
    ID_EDIT_SAVE_HTML = 1025,
    ID_EDIT_FINDINFILES = 1026,
    ID_EDIT_FINDINFOLDER = 1027,
    ID_EDIT_MERGE = 1028,
    ID_LOAD_NOW = 1029,
    ID_COMPLETE = 1035,
    ID_AUTOLOAD_TOGGLE = 1030,
    ID_FOLDER_ADD = 1031,
    ID_FOLDER_DETECT = 1032,
    ID_GOTO = 1036,
    ID_FAV_ADD = 1037,
    ID_FAV_REMOVE = 1038,
    ID_BOOKMARK_ADD = 1039,
    ID_ZOOM_RESET = 1040,
    ID_SAVEWINPOS_TOGGLE = 1041,
    ID_HELP_ABOUT = 1042,
    ID_HELP_MANUAL = 1043,
    ID_MUTES_FORGET = 1044,
    ID_SCAN_ZLF = 1045,
    ID_RECENT_CLEAR = 1046,
    ID_ALERT_ERRORS = 1047,
    ID_ALERT_FAVS = 1048,
    ID_ALERT_TOAST = 1049,
    ID_NOTE_GRACE_BASE = 1050,  // ..1054: orphaned-note grace choices (kGraceChoices)
    ID_EXPORT_REPORT = 1056,
    ID_PALETTE = 1057,
    ID_DELTA_BASE = 1060,       // ..1062: time-delta column off / previous line / same thread
    ID_PAL_FINDALL = 1070,      // palette-only actions (toolbar buttons)
    ID_PAL_FILTER = 1071,
    ID_PAL_BUILDER = 1072,
    ID_PAL_CONDENSE = 1073,
    ID_PAL_TAB_BASE = 1080,     // ..1090: show results tab i
    ID_RECENT_BASE = 1400,      // 1400+i = open recent entry i
    ID_FOLDER_BASE = 1100,  // 1100+i = remove configured folder i
    ID_FAV_BASE = 1200,     // 1200+i = run find-all for favourite i
    ID_ZOOM_BASE = 1300,    // 1300+i = set zoom to kZoomPresets[i]
};

// Zoom levels offered in the toolbar pill's dropdown (percent).
constexpr int kZoomPresets[] = {50, 75, 90, 100, 110, 125, 150, 175, 200};

struct FileHit { std::wstring path; int count; };
constexpr UINT WM_APP_FILEMATCH = WM_APP + 1;  // lParam = new FileHit*
constexpr UINT WM_APP_SCANDONE = WM_APP + 2;
constexpr UINT WM_APP_PROGRESS = WM_APP + 3;   // wParam = files scanned
constexpr UINT WM_APP_BM_AVAIL = WM_APP + 4;   // bookmark availability scan finished
constexpr UINT WM_APP_RELATED = WM_APP + 5;    // lParam = new MainWindow::RelatedScan*
constexpr UINT WM_APP_FINDALLDONE = WM_APP + 6;  // lParam = new MainWindow::FindAllResult*
// Related-log scan progress: wParam = files checked, lParam = total (0 = still
// listing folders). WM_APP_RELITEM: lParam = new SourcePicker::Item* (a hit,
// Add-sources scans only), so the picker fills while the scan runs.
constexpr UINT WM_APP_RELPROGRESS = WM_APP + 30;
constexpr UINT WM_APP_RELITEM = WM_APP + 31;
constexpr UINT WM_APP_TRAY = WM_APP + 33;       // notification-area icon callback (alerts)
constexpr UINT WM_APP_NOTESWEEP = WM_APP + 32;  // lParam = new vector<AnnotationStore::Presence>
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

std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

// Case-insensitive equality (for matching/dedup of search favourites).
bool IEqual(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), TRUE) ==
           CSTR_EQUAL;
}

// For each (folder, family), the single newest (most recently written) log file
// — i.e. the log currently being written. Skips zipped/rotated (.zlf) logs.
// Families that went dormant (a User_<name>_ or Quote_ log last written weeks
// ago) still have a "newest" file; merging it would stretch the timeline back
// to that date. So only families whose newest file overlaps the *current*
// session are kept: written at/after the start (creation) of the most recently
// written file, minus a few minutes' slop.
std::vector<std::wstring> NewestLogsPerFamily(const std::vector<std::wstring>& folders) {
    namespace fs = std::filesystem;
    auto u64 = [](const FILETIME& ft) {
        return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
    };
    struct Best { std::wstring path; uint64_t written = 0, created = 0; };
    std::map<std::wstring, Best> best;
    for (const std::wstring& folder : folders) {
        std::error_code ec;
        if (!fs::is_directory(folder, ec)) continue;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_regular_file(ec2)) continue;
            const fs::path& p = it->path();
            if (!IsLogExtension(p.extension().wstring())) continue;
            WIN32_FILE_ATTRIBUTE_DATA fa{};
            if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &fa)) continue;
            uint64_t w = u64(fa.ftLastWriteTime);
            // A copied file gets a fresh creation time later than its last write.
            uint64_t c = std::min(u64(fa.ftCreationTime), w);
            std::wstring fam = folder + L"|" + FamilyKey(p.filename().wstring());
            auto f = best.find(fam);
            if (f == best.end() || w > f->second.written) best[fam] = Best{p.wstring(), w, c};
        }
    }
    // Anchor = the most recently written file; its life span is "now".
    const Best* anchor = nullptr;
    for (auto& kv : best)
        if (!anchor || kv.second.written > anchor->written) anchor = &kv.second;
    constexpr uint64_t kSlop = 5ull * 60 * 10'000'000;  // 5 min in 100 ns FILETIME units
    const uint64_t cutoff =
        anchor && anchor->created > kSlop ? anchor->created - kSlop : 0;
    std::vector<std::wstring> out;
    out.reserve(best.size());
    for (auto& kv : best)
        if (kv.second.written >= cutoff) out.push_back(kv.second.path);
    std::sort(out.begin(), out.end());  // stable order -> stable per-source colors
    return out;
}

std::wstring FormatClock(uint64_t key) {
    if (!key) return L"?";
    TsParts p = UnpackTsKey(key);
    wchar_t b[16];
    swprintf(b, 16, L"%02llu:%02llu:%02llu", (unsigned long long)p.h, (unsigned long long)p.m,
             (unsigned long long)p.s);
    return b;
}

std::wstring FormatSize(uintmax_t bytes) {
    wchar_t b[32];
    if (bytes >= 1024 * 1024)
        swprintf(b, 32, L"%.1f MB", (double)bytes / (1024.0 * 1024.0));
    else
        swprintf(b, 32, L"%.0f KB", (double)bytes / 1024.0);
    return b;
}

// Picker row label: "filename   HH:MM:SS–HH:MM:SS   size".
std::wstring CandidateLabel(const std::wstring& path, const LogTimeRange& r) {
    std::error_code ec;
    uintmax_t sz = std::filesystem::file_size(std::filesystem::path(path), ec);
    std::wstring leaf = std::filesystem::path(path).filename().wstring();
    std::wstring label = leaf + L"    " + FormatClock(r.firstKey) + L"–" + FormatClock(r.lastKey);
    if (!ec) label += L"    " + FormatSize(sz);
    return label;
}

// All log files in the configured folders (incl. rotated .zlf, unlike the
// "around now" scan) — candidates for completing the current view with history.
std::vector<std::wstring> EnumerateLogFiles(const std::vector<std::wstring>& folders) {
    namespace fs = std::filesystem;
    std::vector<std::wstring> out;
    for (const std::wstring& folder : folders) {
        std::error_code ec;
        if (!fs::is_directory(folder, ec)) continue;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_regular_file(ec2)) continue;
            const fs::path& p = it->path();
            std::wstring ext;
            for (wchar_t c : p.extension().wstring()) ext += (wchar_t)towlower(c);
            if (IsLogExtension(p.extension().wstring()) || ext == L".zlf" || ext == L".gz") out.push_back(p.wstring());
        }
    }
    return out;
}

// Return the subset of `files` whose tsKey span overlaps [lo,hi]. FileTimeRange
// does real per-file work (parses a head+tail chunk; fully inflates a .zlf), so
// for the thousands of logs a support box accumulates this is worth fanning out
// across a CPU-bounded pool. FileTimeRange is already thread-safe (its cache is
// mutex-guarded and the compute path touches only locals), so workers just call
// it concurrently. Order is not preserved — callers sort.
// "Name — description" for a note's one-line Notes-tab row (description omitted
// when empty).
std::wstring NoteLabel(const Annotation& a) {
    std::wstring s = a.text;
    if (!a.description.empty()) s += (s.empty() ? L"" : L" — ") + a.description;
    // One row: fold the description's line breaks into " · ".
    std::wstring out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\r') continue;
        if (s[i] == L'\n') { if (!out.empty() && i + 1 < s.size()) out += L" · "; continue; }
        out += s[i];
    }
    return out;
}

// `onStep` (optional, called from the pool threads — keep it to PostMessage)
// reports each finished file: how many are done so far, and the path when it
// overlaps (nullptr otherwise), so the UI can count along and list hits early.
std::vector<std::wstring> OverlappingLogs(
    const std::vector<std::wstring>& files, uint64_t lo, uint64_t hi,
    const std::atomic<bool>* abort = nullptr,
    const std::function<void(size_t done, const std::wstring* hit)>& onStep = {}) {
    std::vector<std::wstring> out;
    if (files.empty()) return out;
    std::atomic<size_t> next{0}, done{0};
    std::mutex outMx;
    auto worker = [&]() {
        for (;;) {
            if (abort && abort->load(std::memory_order_relaxed)) return;
            size_t i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= files.size()) return;
            bool hit = RangeOverlaps(FileTimeRange(files[i]), lo, hi);
            if (hit) {
                std::lock_guard<std::mutex> lk(outMx);
                out.push_back(files[i]);
            }
            size_t d = done.fetch_add(1, std::memory_order_relaxed) + 1;
            if (onStep) onStep(d, hit ? &files[i] : nullptr);
        }
    };
    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) hw = 4;
    unsigned n = (unsigned)std::min<size_t>(hw, files.size());
    std::vector<std::thread> pool;
    pool.reserve(n > 0 ? n - 1 : 0);
    for (unsigned t = 1; t < n; ++t) pool.emplace_back(worker);
    worker();  // also use the calling thread
    for (std::thread& th : pool) th.join();
    return out;
}

// Read a REG_SZ value, or "" if absent.
std::wstring RegReadString(HKEY root, const wchar_t* subkey, const wchar_t* value) {
    wchar_t buf[1024];
    DWORD cb = sizeof(buf);
    if (RegGetValueW(root, subkey, value, RRF_RT_REG_SZ, nullptr, buf, &cb) == ERROR_SUCCESS)
        return buf;
    return L"";
}

// One-time migration of persisted state from the pre-rebrand locations to the
// LogViewNG ones. Copies the old registry tree and moves the old appdata folder
// (bookmarks/annotations), but only while the new locations don't exist yet, so
// it is a no-op on every later start. The old registry key is left in place.
void MigrateLegacyState() {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        RegCloseKey(k);  // already migrated (or fresh install that ran before)
    } else if (RegOpenKeyExW(HKEY_CURRENT_USER, kLegacyRegKey, 0, KEY_READ, &k) ==
               ERROR_SUCCESS) {
        HKEY dst;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_ALL_ACCESS,
                            nullptr, &dst, nullptr) == ERROR_SUCCESS) {
            RegCopyTreeW(k, nullptr, dst);
            RegCloseKey(dst);
        }
        RegCloseKey(k);
    }

    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring base(buf);
        std::error_code ec;
        std::wstring dst = base + L"\\LogViewNG";
        std::wstring src = base + L"\\Tecan\\LogView";
        if (!std::filesystem::exists(dst, ec) && std::filesystem::is_directory(src, ec))
            MoveFileW(src.c_str(), dst.c_str());
    }
}

// Known instrument-log folders that exist on this machine (used to seed the
// config on first run / via "Auto-detect"). Wrong guesses are simply skipped.
std::vector<std::wstring> DetectKnownLogFolders() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"ProgramData", buf, MAX_PATH);
    std::wstring pd = (n > 0 && n < MAX_PATH) ? std::wstring(buf) : L"C:\\ProgramData";

    std::vector<std::wstring> out;
    std::error_code ec;
    auto addIfDir = [&](const std::wstring& p) {
        if (!p.empty() && std::filesystem::is_directory(p, ec)) out.push_back(p);
    };

    // Pegasus is the primary use case, so it goes first. Its log folder is
    // configurable via the vendor's LogPath registry value (key below); almost
    // nobody changes it, but if the key is present it's authoritative —
    // otherwise the install default applies.
    std::wstring pegasus = RegReadString(HKEY_CURRENT_USER, L"Software\\Tecan\\Pegasus", L"LogPath");
    if (pegasus.empty()) pegasus = pd + L"\\Tecan\\Pegasus\\Log";
    addIfDir(pegasus);

    // FluentControl logs through the DataStore IoT logging service. No registry
    // key points at the path, so the known default is used directly.
    addIfDir(pd + L"\\Tecan\\DataStore\\IoT-Client\\MAP.Services.Logging.Service\\LogFile");

    // FlowPilot has no fixed install location ("copy wherever you want"), so it
    // can't be auto-detected — add its folder manually via SOURCES / the menu.
    return out;
}

std::vector<std::wstring> ReadMultiSz(const wchar_t* name) {
    std::vector<std::wstring> out;
    DWORD cb = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_MULTI_SZ, nullptr, nullptr,
                     &cb) != ERROR_SUCCESS ||
        cb < sizeof(wchar_t))
        return out;
    std::vector<wchar_t> data(cb / sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_MULTI_SZ, nullptr, data.data(),
                     &cb) != ERROR_SUCCESS)
        return out;
    for (const wchar_t* p = data.data(); *p; p += wcslen(p) + 1) out.push_back(p);
    return out;
}

void WriteMultiSz(const wchar_t* name, const std::vector<std::wstring>& v) {
    std::wstring blob;
    for (const std::wstring& s : v) {
        blob += s;
        blob.push_back(L'\0');
    }
    blob.push_back(L'\0');  // terminating empty string
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, name, REG_MULTI_SZ, blob.data(),
                    (DWORD)(blob.size() * sizeof(wchar_t)));
}

// Pull our window to the foreground at startup. When LogView is launched by
// another app (the "Log" button), Windows' foreground lock lets us show but
// keeps the launching window on top, so we can land completely hidden behind
// it. SetForegroundWindow alone is ignored in that case; briefly attaching to
// the current foreground thread's input queue lifts the restriction. Falls
// back to a topmost flip so we at least pop above the other window.
void ForceForeground(HWND hwnd) {
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);

    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD myThread = GetCurrentThreadId();

    bool attached = fgThread && fgThread != myThread &&
                    AttachThreadInput(myThread, fgThread, TRUE);
    SetForegroundWindow(hwnd);
    BringWindowToTop(hwnd);
    SetFocus(hwnd);
    if (attached) AttachThreadInput(myThread, fgThread, FALSE);

    if (GetForegroundWindow() != hwnd) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}
}  // namespace

MainWindow::MainWindow() : theme_(Theme::Light()), tok_(model_.styles) {}

MainWindow::~MainWindow() {
    scanAbort_ = true;
    relAbort_ = true;
    findAllAbort_ = true;
    if (scanThread_.joinable()) scanThread_.join();
    if (relThread_.joinable()) relThread_.join();
    if (bmThread_.joinable()) bmThread_.join();
    if (findAllThread_.joinable()) findAllThread_.join();
    if (noteThread_.joinable()) noteThread_.join();
}

bool MainWindow::Create(HINSTANCE hinst, int nCmdShow) {
    hinst_ = hinst;

    MigrateLegacyState();  // before any settings/bookmarks are read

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

    WNDCLASSEXW sc = {};
    sc.cbSize = sizeof(sc);
    sc.lpfnWndProc = &MainWindow::SplitterProc;
    sc.hInstance = hinst;
    sc.hCursor = nullptr;  // cursor depends on dock mode; set in WM_SETCURSOR
    sc.lpszClassName = kSplitterClass;
    RegisterClassExW(&sc);

    WNDCLASSEXW vsc = {};
    vsc.cbSize = sizeof(vsc);
    vsc.lpfnWndProc = &MainWindow::VSplitterProc;
    vsc.hInstance = hinst;
    vsc.hCursor = LoadCursorW(nullptr, IDC_SIZEWE);  // left/right resize cursor
    vsc.lpszClassName = kVSplitterClass;
    RegisterClassExW(&vsc);

    LogView::RegisterClass(hinst);
    FilterPanel::RegisterClass(hinst);
    Toolbar::RegisterClass(hinst);
    QueryBar::RegisterClass(hinst);
    GoToBar::RegisterClass(hinst);
    SourcePicker::RegisterClass(hinst);
    ResultsView::RegisterClass(hinst);
    ActivityView::RegisterClass(hinst);
    TagChartView::RegisterClass(hinst);
    TopView::RegisterClass(hinst);
    AnomalyView::RegisterClass(hinst);
    OpsView::RegisterClass(hinst);
    CommandPalette::RegisterClass(hinst);
    StatusBar::RegisterClass(hinst);
    AboutBox::RegisterClass(hinst);

    // No menu bar: the toolbar carries everything (less-common actions live in
    // its overflow "⋯" popup). Accelerators still drive the same command IDs.
    hwnd_ = CreateWindowExW(
        0, kClass, L"LogViewNG", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1180, 760,
        nullptr, nullptr, hinst, this);
    if (!hwnd_) return false;

    // PerMonitorV2: the create size above is in physical px on the launch
    // monitor. Scale the default extent to the monitor DPI so the window opens at
    // a consistent visual size (and the per-DPI children lay out into it).
    dpi_ = (int)GetDpiForWindow(hwnd_);
    if (dpi_ <= 0) dpi_ = 96;
    if (dpi_ != 96)
        SetWindowPos(hwnd_, nullptr, 0, 0, S(1180), S(760),
                     SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);

    view_ = std::make_unique<LogView>(model_, tok_, theme_);
    view_->Create(hinst, hwnd_);

    panel_ = std::make_unique<FilterPanel>(model_, theme_);
    panel_->Create(hinst, hwnd_);
    panel_->onChanged = [this] {
        if (view_) view_->OnVisibleChanged();
        lastMatchRow_ = -1;  // visible set changed; restart search position
        MarkAnalyticsChanged();  // source checks gate both charts; tag checks restyle the bars
    };
    panel_->onAddSources = [this] { OnAddSources(); };
    panel_->onToggleCollapse = [this] {
        panelCollapsed_ = !panelCollapsed_;
        panel_->setPanelCollapsed(panelCollapsed_);
        DWORD v = panelCollapsed_ ? 1u : 0u;
        RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"PanelCollapsed", REG_DWORD, &v, sizeof(v));
        LayoutChildren();
    };

    toolbar_ = std::make_unique<Toolbar>(theme_);
    toolbar_->Create(hinst, hwnd_);
    toolbar_->onFind = [this](bool fwd) { OnFind(fwd); };
    toolbar_->onFindAll = [this] { OnFindAll(); };
    toolbar_->onFindInFiles = [this] { OnFindInFiles(); };
    toolbar_->onToggleFilter = [this] { OnToggleSearchFilter(); };
    toolbar_->onToggleBuilder = [this] { ToggleQueryBuilder(); };

    queryBar_ = std::make_unique<QueryBar>(theme_);
    queryBar_->Create(hinst, hwnd_);
    queryBar_->onFind = [this](bool fwd) { OnFind(fwd); };
    queryBar_->onFindAll = [this] { OnFindAll(); };
    queryBar_->onFindInFiles = [this] { OnFindInFiles(); };
    queryBar_->onApplyFilter = [this] { ApplySearchFilter(); };
    queryBar_->onClose = [this] { ToggleQueryBuilder(); };
    queryBar_->onLayoutChanged = [this] { LayoutChildren(); };
    toolbar_->onToggleFollow = [this] { ToggleFollow(); };
    toolbar_->onToggleCondense = [this] {
        bool on = !view_->condensing();
        view_->SetCondense(on);
        toolbar_->setCondense(on);
        RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"Condense", REG_SZ,
                        on ? L"1" : L"0", (DWORD)(2 * sizeof(wchar_t)));
        if (status_)
            status_->setText(on ? L"Condensing repeated lines"
                                : L"Showing all lines");
    };
    toolbar_->onToggleTheme = [this] { ApplyTheme(!theme_.dark); };
    toolbar_->onGoTime = [this](int x, int y) { ShowGoTo(x, y); };
    toolbar_->onSearchMenu = [this](int x, int y) { ShowSearchMenu(x, y); };
    toolbar_->onZoomMenu = [this](int x, int y) { ShowZoomMenu(x, y); };
    toolbar_->onOverflow = [this](int x, int y) { ShowOverflowMenu(x, y); };

    // Canvas zoom (Ctrl+wheel or the pill menu) reflects back into the pill label
    // and is persisted so it survives restarts.
    view_->onZoomChanged = [this](int percent) {
        if (toolbar_) toolbar_->setZoom(percent);
        DWORD pct = (DWORD)percent;
        RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"Zoom", REG_DWORD, &pct, sizeof(pct));
        if (status_) status_->setText(L"Zoom " + std::to_wstring(percent) + L"%");
    };

    goto_ = std::make_unique<GoToBar>(theme_);
    goto_->Create(hinst, hwnd_);
    goto_->onGo = [this](const std::wstring& t) { GoToTime(t); };
    goto_->onLoad = [this](const std::wstring& t, int win) { LoadAroundTime(t, win); };

    about_ = std::make_unique<AboutBox>(theme_);
    about_->Create(hinst, hwnd_);

    palette_ = std::make_unique<CommandPalette>(theme_);
    palette_->Create(hinst, hwnd_);
    palette_->onRun = [this](int id) { PostMessageW(hwnd_, WM_COMMAND, (WPARAM)id, 0); };

    picker_ = std::make_unique<SourcePicker>(theme_);
    picker_->Create(hinst, hwnd_);
    // The picker is only populated by a related-logs scan, so its picks must not
    // widen the RelatedWindow anchor either.
    picker_->onAdd = [this](const std::vector<std::wstring>& paths) {
        for (const std::wstring& p : paths) MergeFile(p, /*related=*/true);
        if (status_) status_->setText(L"Added " + std::to_wstring(paths.size()) + L" log(s)");
    };

    view_->onFilesDropped = [this](const std::vector<std::wstring>& paths) {
        if (paths.size() == 1) {
            LoadFile(paths[0]);
        } else {
            for (const std::wstring& p : paths) MergeFile(p);
        }
    };
    view_->onShowDetail = [this](int row) { ShowDetail(row); };
    // Scrolling away from the tail drops follow-tail (and unchecks the button);
    // scrolling back to the very end re-engages it. followSuspended_ remembers it
    // was auto-dropped so a static/historical view never spuriously starts tailing.
    view_->onUserScrolledAway = [this] {
        if (following_) {
            ToggleFollow();
            followSuspended_ = true;
            if (toolbar_) toolbar_->setFollowPaused(true);  // show the "armed" state
        }
    };
    view_->onUserScrolledToBottom = [this] {
        if (followSuspended_ && !following_) ToggleFollow();  // ToggleFollow clears the flag
    };
    view_->onLineContextMenu = [this](int row, int x, int y) { ShowLineMenu(row, x, y); };
    view_->noteTextForRow = [this](int row) -> std::wstring {
        const Annotation* a = AnnotationForRow(row);
        if (!a) return std::wstring();
        std::wstring s = a->text;  // title on line 1, description (if any) on line 2
        if (!a->description.empty()) s += (s.empty() ? L"" : L"\n") + a->description;
        return s;
    };
    view_->SetAnnotations(&annotatedKeys_);  // borrowed; rebuilt as notes/sources change
    DragAcceptFiles(hwnd_, TRUE);

    results_ = std::make_unique<ResultsView>(theme_);
    results_->Create(hinst, hwnd_);
    results_->setLineStyles(model_.styles);  // tokenize line-match rows with the model's styles
    // Find-in-files preferences: Files-tab sort order and the .zlf toggle.
    {
        DWORD v = 0, cb = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"FileResultsByHits", RRF_RT_REG_DWORD, nullptr,
                         &v, &cb) == ERROR_SUCCESS)
            fileSortByHits_ = v != 0;
        cb = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"FindInFilesZlf", RRF_RT_REG_DWORD, nullptr,
                         &v, &cb) == ERROR_SUCCESS)
            scanZlf_ = v != 0;
        auto rd = [&](const wchar_t* name, bool& out) {
            DWORD x = 0, c = sizeof(x);
            if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, name, RRF_RT_REG_DWORD, nullptr, &x, &c) ==
                ERROR_SUCCESS)
                out = x != 0;
        };
        rd(L"AlertErrors", alertErrors_);
        rd(L"AlertFavourites", alertFavs_);
        rd(L"AlertToast", alertToast_);
        recent_ = ReadMultiSz(L"RecentFiles");
    }
    results_->setFileSortByHits(fileSortByHits_);
    results_->onFileSort = [this](bool byHits) {
        fileSortByHits_ = byHits;
        results_->setFileSortByHits(byHits);
        DWORD v = byHits ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"FileResultsByHits", REG_DWORD, &v, sizeof(v));
        RebuildFileResults();
    };
    results_->onOpenFile = [this](int data, bool newInstance) {
        if (data < 0 || data >= (int)resultFiles_.size()) return;
        std::wstring path = resultFiles_[data];  // copy; keep the file list intact
        if (newInstance) {
            // Ctrl+double-click: open in a separate LogView window so two logs
            // can be viewed side by side. Re-launch our own exe with the file,
            // forwarding the current search so the new window lists matches too.
            wchar_t exe[MAX_PATH];
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring params = L"\"" + path + L"\"";
            std::string q = toolbar_ ? toolbar_->text() : std::string();
            if (!q.empty()) {
                int n = MultiByteToWideChar(CP_UTF8, 0, q.data(), (int)q.size(), nullptr, 0);
                std::wstring qw(n, L'\0');
                MultiByteToWideChar(CP_UTF8, 0, q.data(), (int)q.size(), qw.data(), n);
                params += L" /find \"" + qw + L"\"";
                if (toolbar_->mode() == SearchMode::Glob) params += L" /glob";
                if (toolbar_->caseSensitive()) params += L" /case";
            }
            ShellExecuteW(hwnd_, L"open", exe, params.c_str(), nullptr, SW_SHOWNORMAL);
            return;
        }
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
        resultsCollapsed_ = results_->collapsed();  // mirror; LayoutChildren reads collapsed()
        SaveResultsCollapsed();
        LayoutChildren();
        // Expanding onto a stale analytics tab: bring its chart up to date.
        if (!resultsCollapsed_ && results_->activeTab() == 6 && activityDirty_) RebuildActivity();
        if (!resultsCollapsed_ && results_->activeTab() == 7 && tagChartDirty_) RebuildTagChart();
        if (!resultsCollapsed_ && results_->activeTab() == 8 && topDirty_) RebuildTopList();
        if (!resultsCollapsed_ && results_->activeTab() == 9 && anomaliesDirty_) RebuildAnomalies();
        if (!resultsCollapsed_ && results_->activeTab() == 10 && opsDirty_) RebuildOps();
    };
    results_->onToggleDock = [this] {
        resultsDockRight_ = !resultsDockRight_;
        results_->setDockRight(resultsDockRight_);
        SaveResultsDock();
        LayoutChildren();
        InvalidateRect(hwnd_, nullptr, TRUE);
    };
    results_->onAddBookmark = [this] { AddBookmark(); };
    results_->onRestoreBookmark = [this](int data, bool newInstance) {
        const auto& items = bmStore_.items();
        if (data >= 0 && data < (int)items.size()) RestoreBookmark(items[data], newInstance);
    };
    results_->onEditBookmark = [this](int data) { EditBookmark(data); };
    results_->onRemoveBookmark = [this](int data) {
        const auto& items = bmStore_.items();
        if (data < 0 || data >= (int)items.size()) return;
        std::string id = items[data].id;  // copy before erase
        JoinBmThread();
        bmStore_.remove(id);
        RefreshBookmarkTab();
    };
    results_->onClearBookmarks = [this] {
        if (bmStore_.items().empty()) return;
        if (MessageBoxW(hwnd_, L"Remove all bookmarks?", L"LogViewNG",
                        MB_YESNO | MB_ICONQUESTION) != IDYES)
            return;
        JoinBmThread();
        bmStore_.clear();
        RefreshBookmarkTab();
    };
    results_->onPruneBookmarks = [this] {
        JoinBmThread();
        int n = bmStore_.pruneNonGreen();
        RefreshBookmarkTab();
        if (status_) status_->setText(std::to_wstring(n) + L" bookmark(s) pruned");
    };
    results_->onRefreshBookmarks = [this] { StartBookmarkAvailabilityScan(); };
    results_->onJumpNote = [this](int data) {
        const auto& items = annStore_.items();
        if (data < 0 || data >= (int)items.size() || !view_) return;
        int row = ResolveAnchor(items[data].anchor);
        if (row >= 0) { view_->GoToVisibleRow(row); lastMatchRow_ = row; }
    };
    results_->onNoteContextMenu = [this](int data, int x, int y) {
        const auto& items = annStore_.items();
        if (data >= 0 && data < (int)items.size()) ShowNoteMenu(items[data].id, x, y);
    };
    results_->onAddExtract = [this] { AddExtractField(); };
    results_->onEditExtract = [this](int data) { EditExtractField(data); };
    results_->onRemoveExtract = [this](int data) {
        if (data < 0 || data >= (int)extractFields_.size()) return;
        extractFields_.erase(extractFields_.begin() + data);
        ApplyExtractFields(/*save=*/true);
    };
    results_->onExtractPresetMenu = [this](int x, int y) { ShowExtractPresetMenu(x, y); };
    results_->onSaveExtractPreset = [this] { SaveExtractPreset(); };
    results_->onClearExtract = [this] {
        if (extractFields_.empty()) return;
        extractFields_.clear();
        ApplyExtractFields(/*save=*/true);
    };
    // Analytics tabs: build the charts lazily when their tab is opened;
    // clicking the activity chart jumps the canvas to the first line at/after
    // that time, clicking a Tags bar solos/restores that tag filter.
    results_->onTabChanged = [this](int tab) {
        if (tab == 6 && activityDirty_) RebuildActivity();
        if (tab == 7 && tagChartDirty_) RebuildTagChart();
        if (tab == 8 && topDirty_) RebuildTopList();
        if (tab == 9 && anomaliesDirty_) RebuildAnomalies();
        if (tab == 10 && opsDirty_) RebuildOps();
    };
    results_->tagChart()->onTagClick = [this](int styleId) { OnTagChartClick(styleId); };
    results_->topView()->onPick = [this](int32_t cluster) { OnTopPick(cluster); };
    results_->topView()->onContextMenu = [this](int32_t cluster, int x, int y) {
        ShowTopMenu(cluster, x, y);
    };
    results_->anomalies()->onPick = [this](int index) { OnAnomalyPick(index); };
    results_->ops()->onPick = [this](int index) { OnOpsPick(index); };
    results_->ops()->onContextMenu = [this](int index, int x, int y) { ShowOpsMenu(index, x, y); };
    results_->anomalies()->onContextMenu = [this](int index, int x, int y) {
        ShowAnomalyMenu(index, x, y);
    };
    // Muted-template predicate for the canvas fold layer. EnsureTemplates keeps
    // lineTpl_ covering tail-appended lines; the set is only non-empty (and the
    // fold layer only active) after the user muted something.
    view_->lineMuted = [this](uint32_t lineIdx) {
        if (lineIdx >= lineTpl_.size()) EnsureTemplates();
        return lineIdx < lineTpl_.size() && mutedTpl_.count(lineTpl_[lineIdx]) != 0;
    };
    results_->activity()->onJumpToTime = [this](uint64_t key) {
        if (!view_) return;
        const auto& vis = model_.visible();
        int target = -1;
        for (int i = 0; i < (int)vis.size(); ++i)
            if (model_.line(vis[i]).tsKey >= key) { target = i; break; }
        if (target < 0) target = (int)vis.size() - 1;  // past the end -> last line
        if (target >= 0) {
            view_->GoToVisibleRow(target);
            lastMatchRow_ = target;
        }
    };
    // Activity tab view mode (line chart / time-of-day heatmap) persists.
    {
        DWORD hm = 0, cb = sizeof(hm);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"ActivityHeatmap", RRF_RT_REG_DWORD, nullptr,
                         &hm, &cb) == ERROR_SUCCESS)
            results_->activity()->setHeatmapMode(hm != 0);
    }
    results_->activity()->onModeChanged = [this](bool on) {
        DWORD v = on ? 1 : 0;
        RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"ActivityHeatmap", REG_DWORD, &v, sizeof(v));
        RebuildActivity();  // the hidden mode's data is only computed on demand
    };

    // Canvas provider for the extraction columns (values cached per line/field).
    view_->extractValue = [this](uint32_t lineIdx, size_t f) { return ExtractCell(lineIdx, f); };
    view_->onExtractColResized = [this](size_t col, int widthChars) {
        if (col < extractFields_.size()) {
            extractFields_[col].width = widthChars;
            SaveExtractFields();
        }
    };

    splitter_ = CreateWindowExW(0, kSplitterClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                hwnd_, nullptr, hinst, this);
    vsplitter_ = CreateWindowExW(0, kVSplitterClass, L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10,
                                 hwnd_, nullptr, hinst, this);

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
        {FVIRTKEY | FCONTROL, 'G', ID_GOTO},
        {FVIRTKEY | FCONTROL, 'B', ID_BOOKMARK_ADD},
        {FVIRTKEY | FCONTROL, '0', ID_ZOOM_RESET},
        {FVIRTKEY | FCONTROL | FSHIFT, 'P', ID_PALETTE},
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

    // Restore the "compact columns" preference. Default off.
    {
        wchar_t buf[8] = L"";
        DWORD cb = sizeof(buf);
        compactCols_ = (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"CompactColumns",
                                     RRF_RT_REG_SZ, nullptr, buf, &cb) == ERROR_SUCCESS) &&
                       buf[0] == L'1';
        view_->SetCompactColumns(compactCols_);
    }

    // Time-delta column (roadmap #11). Default off.
    {
        DWORD v = 0, cb = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"DeltaColumn", RRF_RT_REG_DWORD, nullptr, &v,
                         &cb) == ERROR_SUCCESS)
            deltaMode_ = (int)std::min<DWORD>(v, 2);
        view_->SetDeltaMode(deltaMode_);
    }
    // Selecting a range of lines shows the elapsed time between its ends.
    view_->onSelectionSpan = [this](int a, int b) {
        const auto& vis = model_.visible();
        if (!status_ || a < 0 || b >= (int)vis.size()) return;
        const LogLine& la = model_.line(vis[(size_t)a]);
        const LogLine& lb = model_.line(vis[(size_t)b]);
        if (!PlausibleTsKey(la.tsKey) || !PlausibleTsKey(lb.tsKey)) return;
        int64_t d = TsSpanMs(la.tsKey, lb.tsKey);
        std::wstring dur = d >= 0 ? draw::Widen(FormatMs((uint64_t)d)) : L"-" + draw::Widen(FormatMs((uint64_t)-d));
        status_->setText(L"\x0394 " + dur + L" from line #" + std::to_wstring(la.srcLineNo) + L" to #" +
                         std::to_wstring(lb.srcLineNo) + L" (" + std::to_wstring(b - a + 1) + L" lines selected)");
    };

    // Restore the "condense repeated lines" preference (feature #9). Default off.
    {
        wchar_t buf[8] = L"";
        DWORD cb = sizeof(buf);
        bool on = (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"Condense", RRF_RT_REG_SZ,
                                nullptr, buf, &cb) == ERROR_SUCCESS) && buf[0] == L'1';
        view_->SetCondense(on);
        toolbar_->setCondense(on);
    }

    // Restore the canvas zoom level (percent). Default 100%.
    {
        DWORD pct = 100, cb = sizeof(pct);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"Zoom", RRF_RT_REG_DWORD, nullptr, &pct,
                         &cb) == ERROR_SUCCESS && pct >= 50 && pct <= 300) {
            view_->SetZoom(pct / 100.0f);   // fires onZoomChanged -> updates the pill
        }
        if (toolbar_) toolbar_->setZoom((int)std::lround(view_->zoom() * 100.0f));
    }

    LoadConfig();
    if (results_) {
        results_->setDockRight(resultsDockRight_);   // reflect persisted dock mode in the header
        results_->setCollapsed(resultsCollapsed_);   // restore persisted collapse state
    }
    if (panel_) panel_->setPanelCollapsed(panelCollapsed_);  // restore the rail state
    ApplyExtractFields(/*save=*/false);  // compile + show the persisted extraction fields

    // Restore the saved window position/size (if the preference is on); the returned
    // show command overrides nCmdShow so a maximized window reopens maximized.
    if (int show = RestoreWindowPlacement())
        nCmdShow = show;

    // Bookmarks: load the store, populate the tab (grey "Unknown" dots), then
    // verify each bookmark's source files on a worker (recolors the dots).
    bmStore_.Load();
    RefreshBookmarkTab();
    StartBookmarkAvailabilityScan();

    // Per-line annotations: load the store, garbage-collect notes whose source log
    // has been gone past the grace period (support logs get deleted when a case
    // closes), then populate the Notes tab. The tab lists only notes for the
    // currently-loaded file(s), so it stays empty until a log is open; the canvas
    // markers light up via RebuildAnnotationIndex once a log loads.
    annStore_.Load();
    {
        DWORD v = 0, cb = sizeof(v);
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"NoteGraceDays", RRF_RT_REG_DWORD, nullptr, &v,
                         &cb) == ERROR_SUCCESS)
            noteGraceDays_ = (int)v;
    }
    // The orphan sweep stats every note's source (network shares can stall),
    // so it runs on a worker; WM_APP_NOTESWEEP applies the result.
    noteThread_ = std::thread([this, paths = annStore_.SourcePaths()] {
        auto* r = new std::vector<AnnotationStore::Presence>(AnnotationStore::ProbeSources(paths));
        PostMessageW(hwnd_, WM_APP_NOTESWEEP, 0, (LPARAM)r);
    });
    RefreshNotesTab();

    RenderDetail();  // seed the Detail tab with its "double-click a line" hint

    LayoutChildren();

    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);
    if (nCmdShow != SW_HIDE && nCmdShow != SW_SHOWMINIMIZED && nCmdShow != SW_SHOWMINNOACTIVE)
        ForceForeground(hwnd_);  // beat the launching app's window to the front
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
        case WM_MOVE:
            // The About overlay is a pair of owned popups in screen coords —
            // keep them glued to the client area while the window is dragged.
            if (about_ && about_->visible()) about_->Layout();
            return 0;
        case WM_DPICHANGED: {
            // The window crossed onto a monitor with a different scale (e.g.
            // dock/undock). Adopt Windows' suggested rect, push the new DPI to the
            // owner-drawn children so they rebuild their scaled fonts/metrics, then
            // re-lay-out. (The transient popups re-query DPI when next opened.)
            dpi_ = HIWORD(wParam);
            if (dpi_ <= 0) dpi_ = 96;
            if (view_) view_->OnDpiChanged(dpi_);
            if (toolbar_) toolbar_->OnDpiChanged(dpi_);
            if (queryBar_) queryBar_->OnDpiChanged(dpi_);
            if (panel_) panel_->OnDpiChanged(dpi_);
            if (results_) results_->OnDpiChanged(dpi_);
            if (status_) status_->OnDpiChanged(dpi_);
            if (goto_) goto_->OnDpiChanged(dpi_);
            if (picker_) picker_->OnDpiChanged(dpi_);
            if (about_) about_->OnDpiChanged(dpi_);
            if (palette_) palette_->OnDpiChanged(dpi_);
            const RECT* r = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left,
                         r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            LayoutChildren();
            return 0;
        }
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
            // Insert keeping resultFiles_ sorted by path (case-insensitive) so the
            // list stays alphabetical no matter the order matches arrive in.
            auto pos = std::upper_bound(resultFiles_.begin(), resultFiles_.end(), h->path,
                                        [](const std::wstring& a, const std::wstring& b) {
                                            return lstrcmpiW(a.c_str(), b.c_str()) < 0;
                                        });
            size_t i = (size_t)(pos - resultFiles_.begin());
            resultFiles_.insert(pos, h->path);
            resultCounts_.insert(resultCounts_.begin() + i, h->count);
            RebuildFileResults();
            delete h;
            return 0;
        }
        case WM_APP_PROGRESS: {
            std::wstring s = L"Searching… " + std::to_wstring((int)wParam) + L" files scanned, " +
                             std::to_wstring(resultFiles_.size()) + L" matched";
            if (status_) status_->setText(s);
            return 0;
        }
        case WM_APP_BM_AVAIL:
            if (bmThread_.joinable()) bmThread_.join();
            RefreshBookmarkTab();  // redraw rows with the freshly computed dot colors
            return 0;
        case WM_APP_NOTESWEEP: {
            std::unique_ptr<std::vector<AnnotationStore::Presence>> r(
                reinterpret_cast<std::vector<AnnotationStore::Presence>*>(lParam));
            if (noteThread_.joinable()) noteThread_.join();
            if (annStore_.ApplyPresence(*r, noteGraceDays_) > 0) RebuildAnnotationIndex();
            return 0;
        }
        case WM_APP_RELPROGRESS: {
            if (!relScanning_) return 0;
            size_t done = (size_t)wParam, total = (size_t)lParam;
            std::wstring s = total == 0
                ? L"Listing the log folders…"
                : L"Scanning logs for the matching time range… " + std::to_wstring(done) + L" of " +
                      std::to_wstring(total) + L" checked, " + std::to_wstring(relHits_) +
                      L" overlap";
            if (status_) status_->setText(s);
            if (picker_ && relPickerShown_) picker_->SetProgress((int)done, (int)total);
            return 0;
        }
        case WM_APP_RELITEM: {
            std::unique_ptr<SourcePicker::Item> it(reinterpret_cast<SourcePicker::Item*>(lParam));
            if (!relScanning_ || !picker_ || !panel_) return 0;
            ++relHits_;
            if (!relPickerShown_) {
                // First hit: open the picker now; later hits are appended to it.
                // If the user closes it mid-scan, the rest are not forced back up.
                relPickerShown_ = true;
                RECT pr;
                GetWindowRect(panel_->hwnd(), &pr);
                picker_->Show(pr.right + 8, pr.top + 36, {std::move(*it)});
                picker_->SetProgress(0, 1);  // "scanning…" until the next progress post
            } else if (picker_->visible()) {
                picker_->Add(std::move(*it));
            }
            return 0;
        }
        case WM_APP_RELATED: {
            auto* r = reinterpret_cast<RelatedScan*>(lParam);
            if (relThread_.joinable()) relThread_.join();
            relScanning_ = false;
            if (status_) status_->setBusy(false);
            OnRelatedScanDone(*r);
            delete r;
            return 0;
        }
        case WM_APP_SCANDONE: {
            if (scanThread_.joinable()) scanThread_.join();
            bool aborted = scanAbort_.load(std::memory_order_relaxed);
            scanning_ = false;
            if (toolbar_) {
                toolbar_->setFindFilesActive(false);
                toolbar_->setFindFilesAborting(false);
            }
            if (status_) {
                status_->setBusy(false);
                std::wstring tail = L" file(s) with matches";
                status_->setText((aborted ? L"Search stopped — " : L"Found ") +
                                 std::to_wstring(resultFiles_.size()) + tail);
            }
            return 0;
        }
        case WM_APP_FINDALLDONE: {
            auto* r = reinterpret_cast<FindAllResult*>(lParam);
            if (findAllThread_.joinable()) findAllThread_.join();
            findAllScanning_ = false;
            if (toolbar_) { toolbar_->setFindAllActive(false); toolbar_->setFindAllAborting(false); }
            if (status_) status_->setBusy(false);
            // A reload/re-filter while the scan was running (r->gen stale) means the
            // snapshot's row indices no longer mean anything against the current
            // model — drop the results rather than show matches for a different file.
            bool stale = r->gen != model_.generation();
            if (!r->aborted && !stale) {
                // Chronological result order: a merged visible[] is already
                // (tsKey, append-index) sorted, but a single file's parse order
                // may hold out-of-order stamps — a stable sort covers both.
                std::stable_sort(r->rows.begin(), r->rows.end(), [&](uint32_t a, uint32_t b) {
                    return r->keys[a] < r->keys[b];
                });
                for (uint32_t row : r->rows) {
                    // Dim prefix: per-file line# + the timestamp (time-of-day
                    // only when the canvas is in compact-columns mode).
                    std::string_view tsv = r->tss[row];
                    if (compactCols_) {
                        size_t c = tsv.find(':');
                        if (c != std::string_view::npos && c >= 2) tsv.remove_prefix(c - 2);
                    }
                    std::wstring prefix = std::to_wstring(r->lineNos[row]) + L":  ";
                    if (!tsv.empty()) prefix += draw::Widen(tsv) + L"  ";
                    std::wstring item = prefix + PlainPreview(r->msgs[row]);
                    results_->addLine(item, r->msgs[row], (int)prefix.size(), (int)row);
                }
                results_->setActiveTab(1);
                ExpandResultsIfCollapsed();
                if (!r->rows.empty() && view_) {
                    view_->GoToVisibleRow((int)r->rows.front());
                    lastMatchRow_ = (int)r->rows.front();
                }
                if (status_)
                    status_->setText(std::to_wstring(r->rows.size()) + L" line(s) matched in this file");
            } else if (r->aborted && status_) {
                status_->setText(L"Search stopped");
            }
            delete r;
            return 0;
        }
        case WM_APP_TRAY: {
            // NOTIFYICON_VERSION_4: the event is in LOWORD(lParam).
            UINT ev = LOWORD(lParam);
            if (ev == NIN_BALLOONUSERCLICK || ev == WM_LBUTTONUP || ev == NIN_SELECT) {
                if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
                SetForegroundWindow(hwnd_);
                if (alertLine_ != UINT32_MAX) JumpToLine(alertLine_);
            }
            return 0;
        }
        case WM_DESTROY:
            RemoveTray();
            if (saveWinPos_) SaveWindowPlacement();
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

void MainWindow::LayoutChildren() {
    if (!view_ || !panel_ || !toolbar_) return;
    // While minimized the client area is ~0; laying out now would clamp the panel
    // sizes down to that degenerate size and persist the shrunk values. Skip it so
    // the panels keep their sizes across a minimize/restore.
    if (IsIconic(hwnd_)) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;
    if (about_ && about_->visible()) about_->Layout();  // keep the overlay covering everything

    // Toolbar spans the top; status bar spans the bottom; panel + canvas +
    // results fill the middle band. Layout constants are 96-dpi px, scaled to the
    // window's monitor DPI (PerMonitorV2).
    const int toolbarH = S(kToolbarH), statusH = S(kStatusH);
    const int splitterH = S(kSplitterH), splitterW = S(kSplitterW);
    toolbar_->SetBounds(0, 0, W, toolbarH);
    if (status_) status_->SetBounds(0, H - statusH, W, statusH);
    // The advanced-search builder docks directly under the toolbar when open.
    int qbH = 0;
    if (queryVisible_ && queryBar_) {
        qbH = queryBar_->desiredHeight();
        queryBar_->SetBounds(0, toolbarH, W, qbH);
    }
    int midTop = toolbarH + qbH, midH = H - midTop - statusH;

    // Filter-panel width is drag-resizable; keep the panel and the canvas to the
    // right of it both usable. panelW_ == 0 means "first run, use the DPI default".
    // When collapsed the panel is a fixed narrow rail and the splitter hides
    // (panelW_ keeps the expanded width for the next expand).
    int panelW;
    if (panelCollapsed_) {
        panelW = panel_->railWidth();
        panel_->SetBounds(0, midTop, panelW, midH);
        if (vsplitter_) ShowWindow(vsplitter_, SW_HIDE);
    } else {
        panelW = panelW_ > 0 ? panelW_ : S(kPanelW);
        int maxPanel = std::max(S(120), W - splitterW - S(200));
        panelW = std::clamp(panelW, S(120), maxPanel);
        panelW_ = panelW;  // remember the clamped value (mirrors resultsH_)
        panel_->SetBounds(0, midTop, panelW, midH);
        if (vsplitter_) {
            MoveWindow(vsplitter_, panelW, midTop, splitterW, midH, TRUE);
            ShowWindow(vsplitter_, SW_SHOW);
        }
    }
    int rightGap = panelCollapsed_ ? 0 : splitterW;

    int rx = panelW + rightGap, rw = W - panelW - rightGap;
    bool collapsed = results_ && results_->collapsed();
    int hdrH = results_ ? results_->headerHeight() : 0;

    // Collapsed in either dock: render the results as a full-width horizontal
    // header strip across the top of the right region, canvas fills below. This
    // keeps the header (tabs + dock/collapse buttons) reachable without dead space.
    if (collapsed) {
        if (splitter_) ShowWindow(splitter_, SW_HIDE);
        int canvasY = midTop + hdrH;
        int canvasH = std::max(S(60), midH - hdrH);
        if (results_) results_->SetBounds(rx, midTop, rw, hdrH);
        MoveWindow(view_->hwnd(), rx, canvasY, rw, canvasH, TRUE);
        return;
    }

    if (resultsDockRight_) {
        // Right dock: canvas | vertical splitter | results column.
        int splitW = splitterW;
        int maxResults = std::max(S(160), rw - splitW - S(200));
        resultsW_ = std::clamp(resultsW_, S(160), maxResults);
        int resultsW = resultsW_;
        int canvasW = rw - resultsW - splitW;
        if (canvasW < S(60)) canvasW = S(60);
        MoveWindow(view_->hwnd(), rx, midTop, canvasW, midH, TRUE);
        if (splitter_) {
            MoveWindow(splitter_, rx + canvasW, midTop, splitW, midH, TRUE);
            ShowWindow(splitter_, SW_SHOW);
        }
        if (results_) results_->SetBounds(rx + canvasW + splitW, midTop, rw - canvasW - splitW, midH);
        return;
    }

    // Bottom dock: canvas / horizontal splitter / results.
    int splitH = splitterH;
    // Clamp the user-chosen height: keep the canvas usable and the results
    // panel at least its header + a couple of rows.
    int maxResults = std::max(hdrH, midH - S(60) - splitH);
    int minResults = std::min(hdrH + S(48), maxResults);
    resultsH_ = std::clamp(resultsH_, minResults, maxResults);
    int resultsH = resultsH_;
    int canvasH = midH - resultsH - splitH;
    if (canvasH < S(60)) canvasH = S(60);
    MoveWindow(view_->hwnd(), rx, midTop, rw, canvasH, TRUE);
    if (splitter_) {
        MoveWindow(splitter_, rx, midTop + canvasH, rw, splitH, TRUE);
        ShowWindow(splitter_, SW_SHOW);
    }
    if (results_) results_->SetBounds(rx, midTop + canvasH + splitH, rw, midH - canvasH - splitH);
}

LRESULT CALLBACK MainWindow::SplitterProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(h, m, w, l);
    }
    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_SETCURSOR:
            // Cursor axis tracks the dock mode (↔ for right dock, ↕ for bottom).
            SetCursor(LoadCursorW(nullptr, self->resultsDockRight_ ? IDC_SIZEWE : IDC_SIZENS));
            return TRUE;
        case WM_LBUTTONDOWN: {
            POINT pt;
            GetCursorPos(&pt);
            self->splitDragging_ = true;
            self->splitDragY_ = pt.y;
            self->splitDragH_ = self->resultsH_;
            self->splitDragX_ = pt.x;
            self->splitDragW_ = self->resultsW_;
            SetCapture(h);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->splitDragging_) {
                POINT pt;
                GetCursorPos(&pt);
                // LayoutChildren re-clamps. Bottom: dragging up grows the panel.
                // Right: dragging left grows the panel (it sits on the right edge).
                if (self->resultsDockRight_)
                    self->resultsW_ = self->splitDragW_ + (self->splitDragX_ - pt.x);
                else
                    self->resultsH_ = self->splitDragH_ + (self->splitDragY_ - pt.y);
                self->LayoutChildren();
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->splitDragging_) {
                self->splitDragging_ = false;
                ReleaseCapture();
                if (self->resultsDockRight_)
                    self->SaveResultsWidth();
                else
                    self->SaveResultsHeight();
            }
            return 0;
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(h, &rc);
            HBRUSH b = CreateSolidBrush(draw::CR(self->theme_.border));
            FillRect((HDC)w, &rc, b);
            DeleteObject(b);
            return 1;
        }
    }
    return DefWindowProcW(h, m, w, l);
}

void MainWindow::SaveResultsHeight() {
    DWORD v = (DWORD)std::max(0, resultsH_);
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsHeight", REG_DWORD, &v, sizeof(v));
}

void MainWindow::SaveResultsWidth() {
    DWORD v = (DWORD)std::max(0, resultsW_);
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsWidth", REG_DWORD, &v, sizeof(v));
}

void MainWindow::SaveResultsDock() {
    DWORD v = resultsDockRight_ ? 1u : 0u;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsDockRight", REG_DWORD, &v, sizeof(v));
}

void MainWindow::SaveResultsCollapsed() {
    DWORD v = resultsCollapsed_ ? 1u : 0u;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsCollapsed", REG_DWORD, &v, sizeof(v));
}

LRESULT CALLBACK MainWindow::VSplitterProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return DefWindowProcW(h, m, w, l);
    }
    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) return DefWindowProcW(h, m, w, l);
    switch (m) {
        case WM_LBUTTONDOWN: {
            POINT pt;
            GetCursorPos(&pt);
            self->vsplitDragging_ = true;
            self->vsplitDragX_ = pt.x;
            self->vsplitDragW_ = self->panelW_;  // already the clamped px width by now
            SetCapture(h);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (self->vsplitDragging_) {
                POINT pt;
                GetCursorPos(&pt);
                // Dragging right widens the panel; LayoutChildren re-clamps.
                self->panelW_ = self->vsplitDragW_ + (pt.x - self->vsplitDragX_);
                self->LayoutChildren();
            }
            return 0;
        case WM_LBUTTONUP:
            if (self->vsplitDragging_) {
                self->vsplitDragging_ = false;
                ReleaseCapture();
                self->SavePanelWidth();
            }
            return 0;
        case WM_ERASEBKGND: {
            RECT rc;
            GetClientRect(h, &rc);
            HBRUSH b = CreateSolidBrush(draw::CR(self->theme_.border));
            FillRect((HDC)w, &rc, b);
            DeleteObject(b);
            return 1;
        }
    }
    return DefWindowProcW(h, m, w, l);
}

void MainWindow::SavePanelWidth() {
    DWORD v = (DWORD)std::max(0, panelW_);
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"PanelWidth", REG_DWORD, &v, sizeof(v));
}

void MainWindow::OnCommand(int id, int code, HWND ctl) {
    // Dynamic folder-removal items (ID_FOLDER_BASE + index).
    if (id >= ID_FOLDER_BASE && id < ID_FOLDER_BASE + (int)logFolders_.size()) {
        logFolders_.erase(logFolders_.begin() + (id - ID_FOLDER_BASE));
        SaveLogFolders();
        return;
    }
    // A zoom preset was chosen from the toolbar pill's dropdown.
    if (id >= ID_ZOOM_BASE && id < ID_ZOOM_BASE + (int)(sizeof(kZoomPresets) / sizeof(int))) {
        if (view_) view_->SetZoom(kZoomPresets[id - ID_ZOOM_BASE] / 100.0f);
        return;
    }
    // A search favourite was chosen: load it into the field and list all matches.
    if (id >= ID_RECENT_BASE && id < ID_RECENT_BASE + (int)recent_.size()) {
        OpenRecent((size_t)(id - ID_RECENT_BASE));
        return;
    }
    if (id >= ID_PAL_TAB_BASE && id < ID_PAL_TAB_BASE + ResultsView::kTabCount) {
        if (results_) {
            if (results_->collapsed()) results_->expand();
            results_->setActiveTab(id - ID_PAL_TAB_BASE);
            resultsCollapsed_ = results_->collapsed();
            SaveResultsCollapsed();
            LayoutChildren();
        }
        return;
    }
    if (id >= ID_FAV_BASE && id < ID_FAV_BASE + (int)favourites_.size()) {
        if (toolbar_) {
            toolbar_->setSearch(ToUtf8(favourites_[id - ID_FAV_BASE]), toolbar_->mode(),
                                toolbar_->caseSensitive());
            OnFindAll();
        }
        return;
    }
    switch (id) {
        case ID_FILE_OPEN: OnOpen(); return;
        case ID_FILE_EXIT: DestroyWindow(hwnd_); return;
        case ID_HELP_ABOUT:
            if (about_) about_->Show();
            return;
        case ID_MUTES_FORGET: ForgetMutedTemplates(); return;
        case ID_EXPORT_REPORT: ExportReport(); return;
        case ID_PALETTE: ShowPalette(); return;
        case ID_PAL_FINDALL: OnFindAll(); return;
        case ID_PAL_FILTER: OnToggleSearchFilter(); return;
        case ID_PAL_BUILDER: ToggleQueryBuilder(); return;
        case ID_PAL_CONDENSE: if (toolbar_ && toolbar_->onToggleCondense) toolbar_->onToggleCondense(); return;
        case ID_RECENT_CLEAR:
            recent_.clear();
            WriteMultiSz(L"RecentFiles", recent_);
            return;
        case ID_DELTA_BASE: case ID_DELTA_BASE + 1: case ID_DELTA_BASE + 2: {
            deltaMode_ = id - ID_DELTA_BASE;
            if (view_) view_->SetDeltaMode(deltaMode_);
            DWORD v = (DWORD)deltaMode_;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"DeltaColumn", REG_DWORD, &v, sizeof(v));
            if (status_)
                status_->setText(deltaMode_ == 0 ? L"Time-delta column off"
                                 : deltaMode_ == 1 ? L"Time-delta column: time since the previous line"
                                                   : L"Time-delta column: time since the previous line of the same thread");
            return;
        }
        case ID_ALERT_ERRORS: case ID_ALERT_FAVS: case ID_ALERT_TOAST: {
            bool& flag = id == ID_ALERT_ERRORS ? alertErrors_ : id == ID_ALERT_FAVS ? alertFavs_ : alertToast_;
            flag = !flag;
            DWORD v = flag ? 1 : 0;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey,
                            id == ID_ALERT_ERRORS ? L"AlertErrors" : id == ID_ALERT_FAVS ? L"AlertFavourites" : L"AlertToast",
                            REG_DWORD, &v, sizeof(v));
            if (id == ID_ALERT_TOAST && !alertToast_) RemoveTray();
            if (status_)
                status_->setText(id == ID_ALERT_TOAST
                                     ? (alertToast_ ? L"Alerts also show a Windows notification"
                                                    : L"Alerts only flash the taskbar button")
                                     : (flag ? L"While following, new matching lines flash the taskbar button"
                                             : L"Alert turned off"));
            return;
        }
        case ID_NOTE_GRACE_BASE: case ID_NOTE_GRACE_BASE + 1: case ID_NOTE_GRACE_BASE + 2:
        case ID_NOTE_GRACE_BASE + 3: case ID_NOTE_GRACE_BASE + 4: {
            noteGraceDays_ = kGraceChoices[id - ID_NOTE_GRACE_BASE];
            DWORD v = (DWORD)noteGraceDays_;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"NoteGraceDays", REG_DWORD, &v, sizeof(v));
            if (status_)
                status_->setText(noteGraceDays_ <= 0
                                     ? L"Notes are kept even after their log is deleted"
                                     : L"Notes are deleted " + std::to_wstring(noteGraceDays_) +
                                           L" days after their log is gone (checked at startup)");
            return;
        }
        case ID_SCAN_ZLF: {
            scanZlf_ = !scanZlf_;
            DWORD v = scanZlf_ ? 1 : 0;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"FindInFilesZlf", REG_DWORD, &v, sizeof(v));
            if (status_)
                status_->setText(scanZlf_ ? L"Find in files searches zipped .zlf logs too"
                                          : L"Find in files skips zipped .zlf logs (faster)");
            return;
        }
        case ID_HELP_MANUAL:
            ShellExecuteW(nullptr, L"open", L"http://www.kurrat.ch/logview/manual.html",
                          nullptr, nullptr, SW_SHOWNORMAL);
            return;
        case ID_VIEW_LIGHT: ApplyTheme(false); return;
        case ID_VIEW_DARK: ApplyTheme(true); return;
        case ID_VIEW_FOLLOW: ToggleFollow(); return;
        case ID_ZOOM_RESET: if (view_) view_->SetZoom(1.0f); return;
        case ID_VIEW_COPYMETA: {
            copyMeta_ = !copyMeta_;
            if (view_) view_->SetCopyMeta(copyMeta_);
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"CopyMeta", REG_SZ,
                            copyMeta_ ? L"1" : L"0", 2 * sizeof(wchar_t));
            return;
        }
        case ID_VIEW_COMPACT: {
            compactCols_ = !compactCols_;
            if (view_) view_->SetCompactColumns(compactCols_);
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"CompactColumns", REG_SZ,
                            compactCols_ ? L"1" : L"0", 2 * sizeof(wchar_t));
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
        case ID_EDIT_MERGE: OnMergeLogs(); return;
        case ID_LOAD_NOW: OnLoadAroundNow(); return;
        case ID_COMPLETE: OnCompleteWithRelated(); return;
        case ID_GOTO: if (toolbar_) toolbar_->openGoTime(); return;
        case ID_BOOKMARK_ADD: AddBookmark(); return;
        case ID_FAV_ADD: {
            std::wstring cur = toolbar_ ? draw::Widen(toolbar_->text()) : std::wstring();
            if (!cur.empty()) {
                bool present = false;
                for (const std::wstring& f : favourites_)
                    if (IEqual(f, cur)) { present = true; break; }
                if (!present) {
                    favourites_.push_back(cur);
                    SaveFavourites();
                    if (status_) status_->setText(L"Added search favourite: " + cur);
                }
            }
            return;
        }
        case ID_FAV_REMOVE: {
            std::wstring cur = toolbar_ ? draw::Widen(toolbar_->text()) : std::wstring();
            auto it = std::remove_if(favourites_.begin(), favourites_.end(),
                                     [&](const std::wstring& f) { return IEqual(f, cur); });
            if (it != favourites_.end()) {
                favourites_.erase(it, favourites_.end());
                SaveFavourites();
                if (status_) status_->setText(L"Removed search favourite: " + cur);
            }
            return;
        }
        case ID_AUTOLOAD_TOGGLE:
            autoLoadNow_ = !autoLoadNow_;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"AutoLoadNow", REG_SZ,
                            autoLoadNow_ ? L"1" : L"0", 2 * sizeof(wchar_t));
            return;
        case ID_SAVEWINPOS_TOGGLE:
            saveWinPos_ = !saveWinPos_;
            RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"SaveWindowPos", REG_SZ,
                            saveWinPos_ ? L"1" : L"0", 2 * sizeof(wchar_t));
            // Capture the current placement now so enabling it takes effect even if
            // the window isn't moved again before exit; clear it when turning off.
            if (saveWinPos_)
                SaveWindowPlacement();
            else
                RegDeleteKeyValueW(HKEY_CURRENT_USER, kRegKey, L"WindowPlacement");
            return;
        case ID_FOLDER_ADD: {
            std::wstring f = PickFolder();
            if (!f.empty()) {
                if (std::find(logFolders_.begin(), logFolders_.end(), f) == logFolders_.end())
                    logFolders_.push_back(f);
                SaveLogFolders();
            }
            return;
        }
        case ID_FOLDER_DETECT: {
            for (const std::wstring& d : DetectKnownLogFolders())
                if (std::find(logFolders_.begin(), logFolders_.end(), d) == logFolders_.end())
                    logFolders_.push_back(d);
            SaveLogFolders();
            return;
        }
        default: break;
    }
    (void)ctl;
    (void)code;
}

void MainWindow::ShowOverflowMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_FILE_OPEN, L"Open…\tCtrl+O");
    AppendMenuW(m, MF_STRING, ID_EDIT_MERGE, L"Merge logs…");
    {
        HMENU rm = CreatePopupMenu();
        for (size_t i = 0; i < recent_.size(); ++i) {
            std::vector<std::wstring> parts;
            size_t a = 0;
            while (a <= recent_[i].size()) {
                size_t b = recent_[i].find(L'|', a);
                if (b == std::wstring::npos) b = recent_[i].size();
                if (b > a) parts.push_back(recent_[i].substr(a, b - a));
                a = b + 1;
            }
            if (parts.empty()) continue;
            std::filesystem::path p(parts[0]);
            std::wstring label = p.filename().wstring();
            if (parts.size() > 1) label += L" + " + std::to_wstring(parts.size() - 1) + L" more";
            label += L"   \x2014 " + p.parent_path().wstring();
            if (label.size() > 90) label = label.substr(0, 87) + L"…";
            std::wstring esc;
            for (wchar_t c : label) { esc += c; if (c == L'&') esc += L'&'; }
            AppendMenuW(rm, MF_STRING, ID_RECENT_BASE + (UINT)i, esc.c_str());
        }
        if (recent_.empty()) AppendMenuW(rm, MF_STRING | MF_GRAYED, 0, L"(no recent logs)");
        else {
            AppendMenuW(rm, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(rm, MF_STRING, ID_RECENT_CLEAR, L"Clear list");
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)rm, L"Recent");
    }
    AppendMenuW(m, MF_STRING, ID_LOAD_NOW, L"Load logs around now");
    AppendMenuW(m, MF_STRING | (sources_.empty() ? MF_GRAYED : MF_ENABLED), ID_COMPLETE,
                L"Complete with related logs");
    AppendMenuW(m, MF_STRING | (sources_.empty() ? MF_GRAYED : MF_ENABLED), ID_BOOKMARK_ADD,
                L"Add bookmark…\tCtrl+B");

    // Log-folder configuration submenu (each folder is clickable to remove it).
    HMENU fm = CreatePopupMenu();
    for (size_t i = 0; i < logFolders_.size(); ++i)
        AppendMenuW(fm, MF_STRING, ID_FOLDER_BASE + (UINT)i,
                    (L"Remove: " + logFolders_[i]).c_str());
    if (!logFolders_.empty()) AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(fm, MF_STRING, ID_FOLDER_ADD, L"Add folder…");
    AppendMenuW(fm, MF_STRING, ID_FOLDER_DETECT, L"Auto-detect log folders");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)fm, L"Log folders");
    AppendMenuW(m, MF_STRING | (autoLoadNow_ ? MF_CHECKED : MF_UNCHECKED), ID_AUTOLOAD_TOGGLE,
                L"Auto-load latest logs at startup");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EDIT_FINDINFOLDER, L"Find in files in folder…");
    AppendMenuW(m, MF_STRING | (scanZlf_ ? MF_CHECKED : MF_UNCHECKED), ID_SCAN_ZLF,
                L"Find in files: include zipped .zlf logs");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EDIT_SAVE_RTF, L"Save selection as RTF…");
    AppendMenuW(m, MF_STRING, ID_EDIT_SAVE_HTML, L"Save selection as HTML…");
    AppendMenuW(m, MF_STRING | (sources_.empty() ? MF_GRAYED : MF_ENABLED), ID_EXPORT_REPORT,
                L"Export analysis report (HTML)…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (copyMeta_ ? MF_CHECKED : MF_UNCHECKED), ID_VIEW_COPYMETA,
                L"Copy line # / thread / timestamp too");
    AppendMenuW(m, MF_STRING | (compactCols_ ? MF_CHECKED : MF_UNCHECKED), ID_VIEW_COMPACT,
                L"Compact columns (thread + time only)");
    {
        HMENU dm = CreatePopupMenu();
        const wchar_t* labels[3] = {L"Off", L"Time since the previous line",
                                    L"Time since the previous line of the same thread"};
        for (int i = 0; i < 3; ++i)
            AppendMenuW(dm, MF_STRING | (deltaMode_ == i ? MF_CHECKED : 0), ID_DELTA_BASE + i, labels[i]);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)dm, L"Time-delta column");
    }
    {
        HMENU am = CreatePopupMenu();
        AppendMenuW(am, MF_STRING | (alertErrors_ ? MF_CHECKED : 0), ID_ALERT_ERRORS,
                    L"Alert on new error lines");
        AppendMenuW(am, MF_STRING | (alertFavs_ ? MF_CHECKED : 0), ID_ALERT_FAVS,
                    L"Alert on new lines matching a search favourite");
        AppendMenuW(am, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(am, MF_STRING | (alertToast_ ? MF_CHECKED : 0), ID_ALERT_TOAST,
                    L"Also show a Windows notification");
        AppendMenuW(m, MF_POPUP, (UINT_PTR)am, L"Alerts while following");
    }
    AppendMenuW(m, MF_STRING | (saveWinPos_ ? MF_CHECKED : MF_UNCHECKED), ID_SAVEWINPOS_TOGGLE,
                L"Remember window position");
    AppendMenuW(m, MF_STRING | (muteText_.empty() ? MF_GRAYED : MF_ENABLED), ID_MUTES_FORGET,
                (L"Forget muted templates (" + std::to_wstring(muteText_.size()) + L")").c_str());
    HMENU gm = CreatePopupMenu();
    for (int i = 0; i < (int)std::size(kGraceChoices); ++i) {
        int d = kGraceChoices[i];
        std::wstring t = d <= 0 ? L"Never delete them" : L"After " + std::to_wstring(d) + L" days";
        AppendMenuW(gm, MF_STRING | (d == noteGraceDays_ ? MF_CHECKED : 0), ID_NOTE_GRACE_BASE + i,
                    t.c_str());
    }
    AppendMenuW(m, MF_POPUP, (UINT_PTR)gm, L"Notes whose log was deleted");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING | (theme_.dark ? MF_UNCHECKED : MF_CHECKED), ID_VIEW_LIGHT,
                L"Light theme");
    AppendMenuW(m, MF_STRING | (theme_.dark ? MF_CHECKED : MF_UNCHECKED), ID_VIEW_DARK,
                L"Dark theme");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_PALETTE, L"Command palette…\tCtrl+Shift+P");
    AppendMenuW(m, MF_STRING, ID_HELP_MANUAL, L"Manual (online)");
    AppendMenuW(m, MF_STRING, ID_HELP_ABOUT, L"About LogViewNG…");
    AppendMenuW(m, MF_STRING, ID_FILE_EXIT, L"Exit");
    // Selecting an item posts WM_COMMAND to the main window, reusing OnCommand.
    TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, hwnd_, nullptr);
    DestroyMenu(m);
}

void MainWindow::ShowSearchMenu(int x, int y) {
    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < favourites_.size(); ++i)
        AppendMenuW(m, MF_STRING, ID_FAV_BASE + (UINT)i, favourites_[i].c_str());

    std::wstring cur = toolbar_ ? draw::Widen(toolbar_->text()) : std::wstring();
    bool present = false;
    for (const std::wstring& f : favourites_)
        if (IEqual(f, cur)) { present = true; break; }

    if (!favourites_.empty()) AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (!cur.empty() && !present)
        AppendMenuW(m, MF_STRING, ID_FAV_ADD, (L"Add “" + cur + L"”").c_str());
    if (present)
        AppendMenuW(m, MF_STRING, ID_FAV_REMOVE, (L"Remove “" + cur + L"”").c_str());
    if (cur.empty() && favourites_.empty())
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(type a term, then Add)");

    // Selecting an item posts WM_COMMAND to the main window, reusing OnCommand.
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, hwnd_, nullptr);
    DestroyMenu(m);
}

void MainWindow::ShowZoomMenu(int x, int y) {
    int cur = view_ ? (int)std::lround(view_->zoom() * 100.0f) : 100;
    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < sizeof(kZoomPresets) / sizeof(int); ++i) {
        UINT flags = MF_STRING | (kZoomPresets[i] == cur ? MF_CHECKED : 0);
        AppendMenuW(m, flags, ID_ZOOM_BASE + (UINT)i, (std::to_wstring(kZoomPresets[i]) + L"%").c_str());
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_ZOOM_RESET, L"Reset to 100%\tCtrl+0");
    TrackPopupMenu(m, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, x, y, 0, hwnd_, nullptr);
    DestroyMenu(m);
}

void MainWindow::OnOpen() {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Log files\0*.log;*.ulf;*.zlf;*.trc;*.txt;*.jsonl;*.evtx;*.gz\0All files\0*.*\0";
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
        MessageBoxW(hwnd_, L"Could not write the file.", L"LogViewNG", MB_ICONERROR);
        return;
    }
    out.write(data.data(), (std::streamsize)data.size());
}

// Read a file into `data`, transparently decompressing a zipped (.zlf) log.
// Returns false (after showing an error) on failure.
bool MainWindow::ReadSource(const std::wstring& path, std::string& data, bool& fromZip) {
    std::wstring err = ReadAll(path, data);
    if (!err.empty()) {
        MessageBoxW(hwnd_, err.c_str(), L"LogViewNG", MB_ICONERROR);
        return false;
    }
    // A zip or gzip is unpacked, UTF-16 text becomes UTF-8.
    lastReadSize_ = data.size();
    DecodeInfo info;
    if (!DecodeLogBytes(data, &info)) {
        MessageBoxW(hwnd_, L"Could not read the compressed log file.", L"LogViewNG",
                    MB_ICONERROR);
        return false;
    }
    fromZip = info.compressed;
    lastReadUtf16_ = info.encoding == TextEncoding::Utf16LE ? 1
                     : info.encoding == TextEncoding::Utf16BE ? 2 : 0;
    return true;
}

// Intern `path` as a new source, parse `data` into the (already-cleared or
// existing) model under that source id, and record a SourceFile for tailing.
// Does not clear the model — the caller decides single-file vs merge.
void MainWindow::AddSourceFromData(const std::wstring& path, std::string& data, bool fromZip) {
    SourceFile sf;
    sf.path = path;
    sf.fromZip = fromZip;
    sf.sourceId = model_.internSource(ToUtf8(path));
    model_.setCurrentSource(sf.sourceId);
    sf.parser = MakeParser(data);  // sniff format per file; keep for tailing
    sf.parser->reset();
    if (int y, m, d; FileLocalDate(path, y, m, d)) sf.parser->setFileDate(y, m, d);
    sf.parser->feed(data, model_, /*final=*/true);
    if (sf.parser->wholeFile()) sf.fromZip = true;  // an event log is not followed either
    sf.utf16 = lastReadUtf16_;
    // Follow-tail goes on where the file ended (its size on disk: the text in
    // `data` may be unpacked or converted).
    sf.parsedOffset = lastReadSize_;
    sources_.push_back(std::move(sf));
}

void MainWindow::LoadFile(const std::wstring& path, bool keepFileList) {
    std::string data;
    bool fromZip = false;
    if (!ReadSource(path, data, fromZip)) return;

    model_.clear();
    sources_.clear();
    model_.setMerged(false);
    detailRow_ = -1;  // visible-set indices are about to change; drop the stale snapshot
    AddSourceFromData(path, data, fromZip);
    model_.applyFilter();

    lastMatchRow_ = -1;
    lastQuery_.clear();
    if (results_) results_->clearLines();  // line matches belong to the old file
    drain_.clear();      // template ids (and thus mutes) belong to the old model too
    lineTpl_.clear();
    mutedTpl_.clear();   // re-derived from the remembered patterns (ApplyPersistedMutes)
    muteScanLines_ = 0;
    anomFindings_.clear();  // findings reference the old model's line ids/clusters
    if (view_) view_->MutesChanged(false);
    if (!keepFileList) {
        resultFiles_.clear();
        resultCounts_.clear();
        if (results_) results_->clearFiles();
    }
    RefreshAfterModelChange();
    // Loading while a tail is active replaces the watched (folder, family) set;
    // re-baseline so the new family's pre-existing rotations aren't "new".
    if (following_) SnapshotTailFiles();
    NoteRecent();
}

void MainWindow::MergeFile(const std::wstring& path, bool related) {
    std::string data;
    bool fromZip = false;
    if (!ReadSource(path, data, fromZip)) return;
    if (sources_.empty()) {  // nothing loaded yet: behave like a plain open
        LoadFile(path);
        return;
    }
    AddSourceFromData(path, data, fromZip);
    sources_.back().related = related;
    model_.setMerged(sources_.size() > 1);
    model_.applyFilter();  // re-sorts visible_ chronologically

    lastMatchRow_ = -1;
    lastQuery_.clear();
    if (results_) results_->clearLines();
    RefreshAfterModelChange();
    // A new source may widen the rotation monitor's (folder, family) watch set;
    // re-baseline so the files already on disk for those families don't all get
    // slurped in as "newly appeared" on the next monitor tick.
    if (following_) SnapshotTailFiles();
    NoteRecent();
}

void MainWindow::OnMergeLogs() {
    // Multi-select: a double-NUL-terminated buffer holds <dir>\0<f1>\0<f2>\0\0
    // when several files are picked, or just the full path for a single pick.
    std::vector<wchar_t> buf(64 * 1024, L'\0');
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Log files\0*.log;*.ulf;*.zlf;*.trc;*.txt;*.jsonl;*.evtx;*.gz\0All files\0*.*\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&ofn)) return;

    const wchar_t* p = buf.data();
    std::wstring dir = p;
    p += dir.size() + 1;
    if (*p == L'\0') {
        MergeFile(dir);  // single selection: `dir` is the full path
    } else {
        for (; *p; p += wcslen(p) + 1) {
            std::wstring full = dir;
            if (!full.empty() && full.back() != L'\\') full += L'\\';
            full += p;
            MergeFile(full);
        }
    }
}

// Toolbar file label + status info + window title from sources_/model_.
void MainWindow::UpdateChromeCounts() {
    bool merged = sources_.size() > 1;
    std::wstring leaf;
    if (merged) {
        leaf = std::to_wstring(sources_.size()) + L" sources";
    } else if (!sources_.empty()) {
        leaf = std::filesystem::path(sources_.front().path).filename().wstring();
    }
    if (toolbar_) toolbar_->setFile(leaf, model_.lineCount());
    if (status_) {
        std::wstring info = std::to_wstring(model_.lineCount()) + L" lines · " +
                            std::to_wstring(model_.threads().size()) + L" threads";
        if (merged) info += L" · " + std::to_wstring(sources_.size()) + L" sources";
        status_->setInfo(info);
    }
    std::wstring title = L"LogViewNG";
    if (merged)
        title += L" — " + std::to_wstring(sources_.size()) + L" sources";
    else if (!sources_.empty())
        title += L" — " + sources_.front().path;
    SetWindowTextW(hwnd_, title.c_str());
}

// Shared UI refresh after the model's contents change (load or merge).
void MainWindow::RefreshAfterModelChange() {
    // Line indices were reassigned (load/merge/reload) — drop the cached
    // extraction values so the columns recompute against the new lines.
    extractCache_.clear();
    extractCacheOk_.clear();
    if (panel_) {
        panel_->Rebuild();
        panel_->ApplyTheme(theme_.dark);
    }
    if (view_) view_->OnModelChanged();
    RebuildAnnotationIndex();  // source set changed -> re-resolve note line ids
    ApplyPersistedMutes();     // remembered mutes find their templates in the new lines
    MarkAnalyticsChanged();
    if (status_) status_->setText(L"Ready");
    UpdateChromeCounts();
}

// ---- Log Activity chart ------------------------------------------------------

// Both analytics charts are one-pass scans over every parsed line, so a rebuild
// is cheap but pointless while its tab is hidden: defer behind dirty flags and
// rebuild only the tab that's showing (the other catches up when opened).
void MainWindow::MarkAnalyticsChanged() {
    activityDirty_ = true;
    tagChartDirty_ = true;
    topDirty_ = true;
    anomaliesDirty_ = true;
    opsDirty_ = true;
    if (!results_ || results_->collapsed()) return;
    if (results_->activeTab() == 6) RebuildActivity();
    if (results_->activeTab() == 7) RebuildTagChart();
    if (results_->activeTab() == 8) RebuildTopList();
    if (results_->activeTab() == 9) RebuildAnomalies();
    if (results_->activeTab() == 10) RebuildOps();
}

// The anomaly detectors run over the visible set, so they also go stale on
// visible-set changes the other analytics tabs don't care about (text filter,
// tag solo) — those paths call this narrower hook instead.
void MainWindow::MarkAnomaliesChanged() {
    anomaliesDirty_ = true;
    opsDirty_ = true;  // same scope (the visible set)
    if (results_ && !results_->collapsed() && results_->activeTab() == 9) RebuildAnomalies();
    if (results_ && !results_->collapsed() && results_->activeTab() == 10) RebuildOps();
}

// Count lines per (source, time bucket) and hand the series to the chart. Only
// the *checked* sources chart (unchecked logs are omitted and the time axis
// shrinks to the remainder); thread/tag filters don't apply — the chart shows
// each file's raw activity. Lines without a plausible timestamp (no date
// header yet, digit-run mis-parses) are skipped.
void MainWindow::RebuildActivity() {
    if (!results_) return;
    activityDirty_ = false;
    if (results_->activity()->heatmapMode()) {  // same scope, (day, hour) cells
        results_->activity()->setHeatmap(ComputeHeatmap(model_));
        return;
    }
    ActivityData a = ComputeActivity(model_);
    if (!a.firstKey) {
        results_->activity()->setData({}, 0, 1000);
        return;
    }
    const auto& srcs = model_.sources();
    std::vector<ActivityView::Series> series;
    for (size_t i = 0; i < a.sourceIds.size(); ++i) {
        ActivityView::Series& s = series.emplace_back();
        s.name = draw::Widen(srcs[a.sourceIds[i]].name);
        s.color = SourceColor(a.sourceIds[i]);  // same hue as the SOURCES swatch
        s.counts = std::move(a.counts[i]);
    }
    results_->activity()->setData(std::move(series), a.firstKey, a.bucketMs, std::move(a.warn),
                                  std::move(a.err));
}

// Count lines per named style/tag and hand the bars to the Tags chart. Like
// the activity chart: checked sources only, thread/tag filters don't shrink
// the counts (the chart is an overview of what's *in* the logs — the current
// tag-filter state shows as filled vs outlined bars instead). A line carrying
// several tags counts once per tag, matching the tag filter's "≥1 checked
// tag" semantics, so percentages can sum past 100.
void MainWindow::RebuildTagChart() {
    if (!results_) return;
    tagChartDirty_ = false;
    const auto& styles = model_.styleList();
    TagCounts tc = CountTags(model_);
    std::vector<TagChartView::Bar> bars;
    for (const TagCounts::Tag& t : tc.tags) {  // already sorted by count, descending
        TagChartView::Bar& b = bars.emplace_back();
        b.styleId = (int)t.styleId;
        b.name = draw::Widen(styles[t.styleId].name);
        b.count = t.count;
        b.checked = styles[t.styleId].visible;
        // Same swatch resolution as the FILTERS panel: probe the tokenizer
        // with "<NAME>x" and take the run's background (highlight tags) or
        // foreground color.
        std::vector<Run> runs;
        tok_.tokenize("<" + styles[t.styleId].name + ">x", runs);
        for (const Run& r : runs) {
            if (r.bg.set) { b.color = r.bg; break; }
            if (r.fg.set) { b.color = r.fg; break; }
        }
    }
    if (tc.untagged) {  // context row so the percentages have a visible base
        TagChartView::Bar& b = bars.emplace_back();
        b.styleId = -1;
        b.name = L"(no tag)";
        b.count = (uint32_t)std::min<uint64_t>(tc.untagged, UINT32_MAX);
    }
    results_->tagChart()->setData(std::move(bars), tc.total);
}

// A Tags-tab bar was clicked: show only that tag; clicking the already-soloed
// tag restores all tags. Mirrors the panel's TAGS checkboxes (Refresh syncs
// them) and rides the same refilter path as a checkbox toggle.
void MainWindow::OnTagChartClick(int styleId) {
    const auto& styles = model_.styleList();
    if (styleId < 0 || styleId >= (int)styles.size()) return;
    bool solo = styles[(size_t)styleId].visible;
    for (size_t i = 0; solo && i < styles.size(); ++i)
        if ((int)i != styleId && styles[i].visible) solo = false;
    for (size_t i = 0; i < styles.size(); ++i)
        model_.setStyleVisible((uint16_t)i, solo || (int)i == styleId);
    model_.applyFilter();
    if (panel_) panel_->Refresh();
    if (view_) view_->OnVisibleChanged();
    lastMatchRow_ = -1;
    MarkAnomaliesChanged();  // the anomaly scope follows the visible set
    RebuildTagChart();  // repaint filled/outlined bar states
    if (status_)
        status_->setText(solo ? L"Tag filter cleared — all tags shown"
                              : L"Showing only lines tagged " +
                                    draw::Widen(styles[(size_t)styleId].name));
}

// Mine message templates (Drain) and hand the ranked list to the Top-messages
// tab. Drain is online and cluster ids are stable, so only lines that appeared
// since the last pass are fed — a follow-tail rebuild classifies just the new
// tail. Counts follow the other analytics tabs' convention: checked sources
// only, thread/tag filters don't shrink them.
// Classify any lines the miner hasn't seen yet (also the "find similar" /
// mute paths' entry point, so lineTpl_ is usable before the tab ever opened).
void MainWindow::EnsureTemplates() { lv::EnsureTemplates(model_, drain_, lineTpl_); }

void MainWindow::RebuildTopList() {
    if (!results_) return;
    topDirty_ = false;
    EnsureTemplates();
    // Rank ids by count first — template text (tokenizer strip + widen) is only
    // materialized for the rows that make the cut.
    uint64_t total = 0;
    constexpr size_t kMaxRows = 500;
    std::vector<TemplateCount> ranked =
        RankTemplates(model_, lineTpl_, drain_.clusters().size(), kMaxRows, &total);
    std::vector<TopView::Row> rows;
    rows.reserve(ranked.size());
    for (const TemplateCount& t : ranked) {
        TopView::Row& r = rows.emplace_back();
        r.cluster = t.cluster;
        r.count = t.count;
        r.text = PlainPreview(drain_.templateText(t.cluster));  // markup stripped, <*> kept
        if (r.text.empty()) r.text = L"(empty line)";
        r.muted = mutedTpl_.count(t.cluster) != 0;
    }
    results_->topView()->setData(std::move(rows), total);
}

// Fold (or unfold) every run of this template in the canvas — the "mute this
// pattern" affordance. Cluster ids reset with the model, so the mute is also
// remembered by template text (HKCU MutedTemplates) and reapplied to whatever
// cluster carries that template after a reload, a merge or a restart.
void MainWindow::ToggleMuteTemplate(int32_t cluster) {
    if (cluster < 0 || (size_t)cluster >= drain_.clusters().size()) return;
    bool muted = mutedTpl_.count(cluster) != 0;
    const std::vector<std::string>& tpl = drain_.clusters()[(size_t)cluster].tokens;
    if (muted) {
        mutedTpl_.erase(cluster);
        // Forget every remembered pattern that would re-mute this template.
        for (size_t i = mutePats_.size(); i-- > 0;)
            if (TemplateMatchesPattern(mutePats_[i], tpl)) {
                mutePats_.erase(mutePats_.begin() + (ptrdiff_t)i);
                muteText_.erase(muteText_.begin() + (ptrdiff_t)i);
            }
    } else {
        mutedTpl_.insert(cluster);
        bool known = false;
        for (const auto& p : mutePats_)
            if (TemplateMatchesPattern(p, tpl)) { known = true; break; }
        if (!known && !tpl.empty()) {  // (an empty template can't be stored in a MULTI_SZ)
            mutePats_.push_back(tpl);
            muteText_.push_back(draw::Widen(drain_.templateText(cluster)));
        }
    }
    SaveMutePatterns();
    if (view_) view_->MutesChanged(!mutedTpl_.empty());
    if (results_ && !results_->collapsed() && results_->activeTab() == 8)
        RebuildTopList();  // re-dim the row's muted state
    if (results_ && !results_->collapsed() && results_->activeTab() == 9)
        RebuildAnomalies();  // the Anomalies tab dims muted templates too
    if (status_)
        status_->setText(muted ? L"Template unmuted — its lines show normally again"
                               : L"Template muted — its runs fold in the view, also after "
                                 L"a reload (right-click to unmute)");
}

void MainWindow::SaveMutePatterns() { WriteMultiSz(L"MutedTemplates", muteText_); }

// Mute the cluster(s) each remembered pattern fits best (BestPatternClusters).
// Runs after loads, merges and tail growth; Drain generalizes templates as
// lines arrive, so the patterns are re-checked whenever the miner saw new
// lines. Mutes found here are sticky for the session.
void MainWindow::ApplyPersistedMutes() {
    if (mutePats_.empty()) return;
    EnsureTemplates();
    if (lineTpl_.size() == muteScanLines_) return;  // no new lines since the last pass
    muteScanLines_ = lineTpl_.size();
    bool changed = false;
    for (const auto& p : mutePats_)
        for (int32_t c : BestPatternClusters(p, drain_.clusters()))
            changed |= mutedTpl_.insert(c).second;
    if (changed && view_) view_->MutesChanged(true);
}

// ⋯ menu: forget all remembered mutes and unfold everything muted now.
void MainWindow::ForgetMutedTemplates() {
    size_t n = muteText_.size();
    muteText_.clear();
    mutePats_.clear();
    SaveMutePatterns();
    mutedTpl_.clear();
    if (view_) view_->MutesChanged(false);
    MarkAnalyticsChanged();  // un-dim the Top messages / Anomalies rows
    if (status_)
        status_->setText(L"Forgot " + std::to_wstring(n) +
                         (n == 1 ? L" muted template" : L" muted templates") +
                         L" — all lines show normally");
}

// Right-click on a Top-messages row: list its lines or toggle its mute.
void MainWindow::ShowTopMenu(int32_t cluster, int screenX, int screenY) {
    if (cluster < 0) return;
    bool muted = mutedTpl_.count(cluster) != 0;
    enum { T_LIST = 1, T_MUTE };
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, T_LIST, L"List matching lines");
    AppendMenuW(m, MF_STRING, T_MUTE,
                muted ? L"Unmute this template" : L"Mute this template (fold its runs)");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0,
                                  hwnd_, nullptr);
    DestroyMenu(m);
    if (cmd == T_LIST) OnTopPick(cluster);
    if (cmd == T_MUTE) ToggleMuteTemplate(cluster);
}

// A Top-messages row was clicked: fill the Line-matches tab with that
// template's lines from the current visible set (already chronological), the
// same dim line#+timestamp prefix as find-all results, and switch to it.
void MainWindow::OnTopPick(int32_t cluster) {
    if (!results_) return;
    results_->clearLines();
    const auto& vis = model_.visible();
    size_t shown = 0;
    int firstRow = -1;
    for (uint32_t row = 0; row < (uint32_t)vis.size(); ++row) {
        uint32_t idx = vis[row];
        if (idx >= lineTpl_.size() || lineTpl_[idx] != cluster) continue;
        const LogLine& l = model_.line(idx);
        std::string_view tsv = model_.ts(l);
        if (compactCols_) {
            size_t c = tsv.find(':');
            if (c != std::string_view::npos && c >= 2) tsv.remove_prefix(c - 2);
        }
        std::wstring prefix = std::to_wstring(l.srcLineNo) + L":  ";
        if (!tsv.empty()) prefix += draw::Widen(tsv) + L"  ";
        std::string msg(model_.msg(l));
        std::wstring item = prefix + PlainPreview(msg);
        results_->addLine(item, msg, (int)prefix.size(), (int)row);
        if (firstRow < 0) firstRow = (int)row;
        ++shown;
    }
    results_->setActiveTab(1);
    if (firstRow >= 0 && view_) {  // jump the canvas to the first listed line
        view_->GoToVisibleRow(firstRow);
        lastMatchRow_ = firstRow;
    }
    if (status_)
        status_->setText(std::to_wstring(shown) +
                         L" visible line(s) match this message template");
}

// ---- Anomalies tab -------------------------------------------------------------

// Run the self-baseline detectors (analysis/Anomaly.h) over the *visible* set.
// Unlike the other analytics tabs this honors every filter on purpose: hiding
// threads/sources or applying a text filter scopes the analysis, per the
// design ("runs over visible() so the user can scope it").
void MainWindow::RebuildAnomalies() {
    if (!results_) return;
    anomaliesDirty_ = false;
    EnsureTemplates();
    const size_t analyzed = model_.visible().size();
    const AnomalyInput in = BuildAnomalyInput(model_, lineTpl_, drain_.clusters().size());
    anomFindings_ = DetectAnomalies(in, [this](int32_t id) { return drain_.templateText(id); });
    // Slow / never-finished operations (analysis/Operations.h) join the list.
    {
        uint64_t lastKey = 0;
        for (uint64_t k : in.tsKey)
            if (PlausibleTsKey(k)) lastKey = std::max(lastKey, k);
        MergeFindings(anomFindings_, SlowSpanFindings(DetectOps(in), lastKey));
    }
    anomGen_ = model_.generation();

    std::vector<AnomalyView::Row> rows;
    rows.reserve(anomFindings_.size());
    for (const AnomalyFinding& f : anomFindings_) {
        AnomalyView::Row& r = rows.emplace_back();
        r.cluster = f.cluster;
        r.value = draw::Widen(FormatTimeOfDay(f.atKey));
        r.kind = (int)f.kind;  // Rare/Gap/Late/Run/RareError/ThreadGap/SlowSpan = chip 0..6
        if (f.kind == AnomalyFinding::Kind::Gap || f.kind == AnomalyFinding::Kind::ThreadGap ||
            f.kind == AnomalyFinding::Kind::SlowSpan) {
            r.text = draw::Widen(AnomalyHeadline(model_, f, nullptr));
        } else {
            r.text = PlainPreview(drain_.templateText(f.cluster));
            if (r.text.empty()) r.text = L"(empty line)";
        }
        r.note = draw::Widen(AnomalyReason(f));
        r.muted = f.kind != AnomalyFinding::Kind::SlowSpan && f.cluster >= 0 &&
                  mutedTpl_.count(f.cluster) != 0;
    }
    results_->anomalies()->setData(std::move(rows), analyzed);
}

// A findings row was clicked: jump the canvas to the anchor line (for a gap,
// the line *after* the silence) and put the full explanation on the status bar.
void MainWindow::OnAnomalyPick(int index) {
    if (index < 0 || index >= (int)anomFindings_.size() || !view_) return;
    const AnomalyFinding f = anomFindings_[(size_t)index];  // copy — rebuild below invalidates refs
    const auto& vis = model_.visible();
    int row = -1;
    for (size_t i = 0; i < vis.size(); ++i)
        if (vis[i] == f.line) { row = (int)i; break; }
    if (row < 0) {
        // The anchor left the visible set (filters changed since the list was
        // built). Recompute so the tab matches the view again.
        RebuildAnomalies();
        if (status_) status_->setText(L"View changed — anomalies recomputed");
        return;
    }
    view_->GoToVisibleRow(row);
    lastMatchRow_ = row;
    if (!status_) return;
    switch (f.kind) {
        case AnomalyFinding::Kind::Rare:
            status_->setText(L"Rare message: seen " + std::to_wstring(f.count) +
                             L"× while most message templates here repeat ≥ " +
                             std::to_wstring(f.medianCount) + L"×");
            break;
        case AnomalyFinding::Kind::Gap:
            status_->setText(draw::Widen(FormatMs(f.gapMs)) +
                             L" of silence before this line (typical gap " +
                             draw::Widen(FormatMs(f.typicalMs)) + L")");
            break;
        case AnomalyFinding::Kind::Late:
            status_->setText(L"Late first appearance: this message first shows up " +
                             std::to_wstring((int)(f.posPct + 0.5)) +
                             L"% into the run (" + std::to_wstring(f.count) +
                             L"× total)");
            break;
        case AnomalyFinding::Kind::Run:
            status_->setText(L"Run-length outlier: this message repeats " +
                             std::to_wstring(f.count) +
                             L"× consecutively here (its typical run is " +
                             std::to_wstring(f.medianCount) + L"×)");
            break;
        case AnomalyFinding::Kind::ThreadGap:
            status_->setText(draw::Widen(AnomalyHeadline(model_, f, nullptr)) +
                             (f.toEnd ? L" (this is its last line)" : L" (before this line)") +
                             L" while other threads logged " + std::to_wstring(f.others) +
                             L" lines — its typical gap is " + draw::Widen(FormatMs(f.typicalMs)));
            break;
        case AnomalyFinding::Kind::SlowSpan:
            status_->setText(draw::Widen(AnomalySlowSpanText(f)) +
                             (f.toEnd ? L" — " + std::to_wstring(f.count) +
                                            L" other runs of this operation did finish"
                                      : L" — its typical duration is " +
                                            draw::Widen(FormatMs(f.typicalMs)) + L" over " +
                                            std::to_wstring(f.count) + L" runs (Operations tab)"));
            break;
        case AnomalyFinding::Kind::RareError:
            status_->setText(L"Rare error: this error message occurs only " +
                             (f.count == 1 ? std::wstring(L"once") : std::to_wstring(f.count) + L"×") +
                             L" in the analyzed lines — one-off errors are often the root cause");
            break;
    }
}

// Right-click on a findings row: template findings reuse the Top-messages menu
// (list matching lines / mute); gap/stall findings have no template to act on.
void MainWindow::ShowAnomalyMenu(int index, int screenX, int screenY) {
    if (index < 0 || index >= (int)anomFindings_.size()) return;
    int32_t cluster = anomFindings_[(size_t)index].cluster;
    if (cluster >= 0) ShowTopMenu(cluster, screenX, screenY);
}

// ---- Operations tab ------------------------------------------------------------

OpsResult MainWindow::DetectOps(const AnomalyInput& in) {
    return DetectOperations(model_, in, [this](int32_t c) -> const std::vector<std::string>* {
        return (c >= 0 && (size_t)c < drain_.clusters().size()) ? &drain_.clusters()[(size_t)c].tokens
                                                                : nullptr;
    });
}

void MainWindow::RebuildOps() {
    if (!results_) return;
    opsDirty_ = false;
    EnsureTemplates();
    ops_ = DetectOps(BuildAnomalyInput(model_, lineTpl_, drain_.clusters().size()));
    opsGen_ = model_.generation();
    RenderOpsRows(/*keepScroll=*/false);
}

namespace {
std::wstring OpsStats(const OpType& t) {
    std::wstring s;
    if (t.medianMs >= 0)
        s = L"median " + draw::Widen(FormatMs((uint64_t)t.medianMs)) + L" \x00B7 p95 " +
            draw::Widen(FormatMs((uint64_t)t.p95Ms)) + L" \x00B7 max " +
            draw::Widen(FormatMs((uint64_t)t.maxMs));
    auto add = [&](const std::wstring& x) { s += (s.empty() ? L"" : L" \x00B7 ") + x; };
    if (t.failed) add(std::to_wstring(t.failed) + L" failed");
    if (t.unfinished) add(std::to_wstring(t.unfinished) + L" never ended");
    if (t.withErrors) add(std::to_wstring(t.withErrors) + L" with errors inside");
    if (t.crossThread) add(L"ends on other threads");
    return s;
}
}  // namespace

// Flatten ops_ into the tab's rows: one per type, and for expanded types their
// instances — failed / never-ended first (chronological), then by duration.
void MainWindow::RenderOpsRows(bool keepScroll) {
    std::vector<OpsView::Row> rows;
    opsRows_.clear();
    for (size_t ti = 0; ti < ops_.types.size(); ++ti) {
        const OpType& t = ops_.types[ti];
        const bool exp = opsExpanded_.count(t.label) != 0;
        OpsView::Row& r = rows.emplace_back();
        r.level = 0;
        r.chip = t.source == OpType::Source::UnitTest ? OpsView::kChipTest : OpsView::kChipOp;
        r.expanded = exp;
        r.text = PlainPreview(t.label);
        r.note = OpsStats(t);
        r.value = draw::Grouped(t.spans.size()) + L"\x00D7";
        r.alert = t.failed || t.unfinished;
        opsRows_.push_back({(int)ti, -1});
        if (!exp) continue;
        std::vector<int> order(t.spans.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            const OpSpan& x = t.spans[(size_t)a];
            const OpSpan& y = t.spans[(size_t)b];
            bool px = x.failed || x.unfinished, py = y.failed || y.unfinished;
            if (px != py) return px;
            if (px) return false;  // problems keep chronological order
            return x.ms > y.ms;
        });
        const int64_t slowFloor = t.medianMs >= 0 ? std::max<int64_t>(1000, 10 * std::max<int64_t>(t.medianMs, 1)) : -1;
        for (int si : order) {
            const OpSpan& s = t.spans[(size_t)si];
            OpsView::Row& ir = rows.emplace_back();
            ir.level = 1;
            ir.chip = s.unfinished ? OpsView::kChipOpen : s.failed ? OpsView::kChipFail : OpsView::kChipOk;
            uint32_t anchor = t.source == OpType::Source::UnitTest ? s.endLine : s.startLine;
            ir.text = !s.name.empty() ? draw::Widen(s.name)
                                      : PlainPreview(model_.msg(model_.line(anchor)));
            if (ir.text.size() > 300) ir.text.resize(300);
            std::wstring note = L"#" + std::to_wstring(model_.line(anchor).srcLineNo);
            if (s.errorsInside) note += L" \x00B7 " + std::to_wstring(s.errorsInside) + L" error line(s) inside";
            if (s.unfinished) note += L" \x00B7 never ended";
            ir.note = note;
            ir.value = s.ms >= 0 ? draw::Widen(FormatMs((uint64_t)s.ms)) : (s.unfinished ? L"open" : L"");
            ir.alert = s.failed || (slowFloor > 0 && s.ms >= slowFloor);
            opsRows_.push_back({(int)ti, si});
        }
    }
    results_->ops()->setData(std::move(rows), ops_.analyzed, keepScroll);
}

void MainWindow::OnOpsPick(int index) {
    if (index < 0 || index >= (int)opsRows_.size() || !view_) return;
    const OpsRowRef ref = opsRows_[(size_t)index];
    if (ref.type < 0 || ref.type >= (int)ops_.types.size()) return;
    const OpType& t = ops_.types[(size_t)ref.type];
    if (ref.span < 0) {  // type row: toggle
        if (!opsExpanded_.erase(t.label)) opsExpanded_.insert(t.label);
        RenderOpsRows(/*keepScroll=*/true);
        if (status_)
            status_->setText(PlainPreview(t.label) + L" \x2014 " + std::to_wstring(t.spans.size()) +
                             L" run(s)" + (t.medianMs >= 0 ? L", typical " + draw::Widen(FormatMs((uint64_t)t.medianMs)) : L""));
        return;
    }
    if (model_.generation() != opsGen_) {
        RebuildOps();
        if (status_) status_->setText(L"View changed \x2014 operations recomputed");
        return;
    }
    const OpSpan s = t.spans[(size_t)ref.span];
    const uint32_t target = t.source == OpType::Source::UnitTest ? s.endLine : s.startLine;
    const auto& vis = model_.visible();
    int row = -1;
    for (size_t i = 0; i < vis.size(); ++i)
        if (vis[i] == target) { row = (int)i; break; }
    if (row < 0) {
        RebuildOps();
        if (status_) status_->setText(L"View changed \x2014 operations recomputed");
        return;
    }
    view_->GoToVisibleRow(row);
    lastMatchRow_ = row;
    if (!status_) return;
    std::wstring msg = s.name.empty() ? PlainPreview(t.label) : draw::Widen(s.name);
    if (s.unfinished) msg += L": started here and never ended";
    else if (s.ms >= 0) msg += L": " + draw::Widen(FormatMs((uint64_t)s.ms));
    if (t.source == OpType::Source::UnitTest) msg += L" since the thread's previous test result";
    else if (!s.unfinished)
        msg += L" (lines #" + std::to_wstring(model_.line(s.startLine).srcLineNo) + L"\x2013#" +
               std::to_wstring(model_.line(s.endLine).srcLineNo) + L")";
    if (t.medianMs >= 0 && !s.unfinished) msg += L" \x00B7 typical " + draw::Widen(FormatMs((uint64_t)t.medianMs));
    if (s.failed) msg += L" \x00B7 FAILED";
    if (s.errorsInside) msg += L" \x00B7 " + std::to_wstring(s.errorsInside) + L" error line(s) on its thread meanwhile";
    status_->setText(msg);
}

// Right-click: a type (or instance) row offers the start template's
// Top-messages menu (list lines / mute).
void MainWindow::ShowOpsMenu(int index, int screenX, int screenY) {
    if (index < 0 || index >= (int)opsRows_.size()) return;
    const OpsRowRef ref = opsRows_[(size_t)index];
    if (ref.type < 0 || ref.type >= (int)ops_.types.size()) return;
    int32_t c = ops_.types[(size_t)ref.type].startCluster;
    if (c >= 0) ShowTopMenu(c, screenX, screenY);
}

void MainWindow::OpenMerged(const std::vector<std::wstring>& paths) {
    if (paths.empty()) return;
    suppressRecent_ = true;  // record the whole set once, not each partial step
    LoadFile(paths[0]);                                   // sole source (clears model)
    for (size_t i = 1; i < paths.size(); ++i) MergeFile(paths[i]);  // append the rest
    suppressRecent_ = false;
    NoteRecent();
}

// ---- recent files ----------------------------------------------------------------

// Remember the current source set at the top of the MRU list. An entry whose
// first file is the same is replaced, so growing a set (merge, related logs,
// rotation) updates its entry instead of piling up partial copies.
void MainWindow::NoteRecent() {
    if (suppressRecent_ || sources_.empty()) return;
    std::wstring entry;
    for (const auto& s : sources_) {
        if (!entry.empty()) entry += L'|';
        entry += s.path;
    }
    auto firstOf = [](const std::wstring& e) {
        std::wstring f = e.substr(0, e.find(L'|'));
        for (wchar_t& c : f) c = (wchar_t)towlower(c);
        return f;
    };
    const std::wstring key = firstOf(entry);
    recent_.erase(std::remove_if(recent_.begin(), recent_.end(),
                                 [&](const std::wstring& e) { return firstOf(e) == key; }),
                  recent_.end());
    recent_.insert(recent_.begin(), entry);
    if (recent_.size() > 10) recent_.resize(10);
    WriteMultiSz(L"RecentFiles", recent_);
}

void MainWindow::OpenRecent(size_t index) {
    if (index >= recent_.size()) return;
    std::vector<std::wstring> paths, missing;
    const std::wstring e = recent_[index];
    size_t a = 0;
    while (a <= e.size()) {
        size_t b = e.find(L'|', a);
        if (b == std::wstring::npos) b = e.size();
        if (b > a) {
            std::wstring p = e.substr(a, b - a);
            std::error_code ec;
            (std::filesystem::exists(std::filesystem::path(p), ec) ? paths : missing).push_back(p);
        }
        a = b + 1;
    }
    if (paths.empty()) {
        recent_.erase(recent_.begin() + (ptrdiff_t)index);
        WriteMultiSz(L"RecentFiles", recent_);
        if (status_) status_->setText(L"That log no longer exists \x2014 removed from the recent list");
        return;
    }
    OpenMerged(paths);
    if (!missing.empty() && status_)
        status_->setText(std::to_wstring(missing.size()) + L" file(s) of that set no longer exist");
}

// ---- follow-tail alerts ------------------------------------------------------------

void MainWindow::JumpToLine(uint32_t lineIdx) {
    if (!view_) return;
    const auto& vis = model_.visible();
    for (size_t i = 0; i < vis.size(); ++i)
        if (vis[i] == lineIdx) {
            view_->GoToVisibleRow((int)i);
            lastMatchRow_ = (int)i;
            return;
        }
}

// Scan lines appended by the tail for errors (primary style) and/or
// search-favourite matches (case-insensitive "contains" on the plain text).
// While LogViewNG is not the foreground window the taskbar button flashes and,
// if enabled, a Windows notification shows (click = jump to the line). At most
// one flash/notification per 10 s; the status bar always reports the count.
void MainWindow::CheckAlerts(size_t fromLine) {
    if (!alertErrors_ && !alertFavs_) return;
    const size_t n = model_.lineCount();
    if (fromLine >= n) return;
    std::vector<std::wstring> favs;
    if (alertFavs_)
        for (const std::wstring& f : favourites_) {
            std::wstring l = f;
            for (wchar_t& c : l) c = (wchar_t)towlower(c);
            if (!l.empty()) favs.push_back(l);
        }
    size_t errs = 0, hits = 0;
    uint32_t first = UINT32_MAX;
    std::wstring firstWhy;
    for (size_t i = fromLine, seen = 0; i < n && seen < 20000; ++i, ++seen) {
        const LogLine& l = model_.line(i);
        bool isErr = alertErrors_ && LineSeverity(model_, l) >= 2;
        bool isFav = false;
        if (!isErr && !favs.empty()) {
            std::wstring t = draw::Widen(PlainText(tok_, model_.msg(l), 400));
            for (wchar_t& c : t) c = (wchar_t)towlower(c);
            for (const std::wstring& f : favs)
                if (t.find(f) != std::wstring::npos) { isFav = true; break; }
        }
        if (!isErr && !isFav) continue;
        isErr ? ++errs : ++hits;
        if (first == UINT32_MAX) {
            first = (uint32_t)i;
            firstWhy = isErr ? L"New error" : L"New favourite match";
        }
    }
    if (first == UINT32_MAX) return;
    alertLine_ = first;
    std::wstring summary;
    if (errs) summary = std::to_wstring(errs) + L" new error line(s)";
    if (hits) summary += (summary.empty() ? L"" : L", ") + std::to_wstring(hits) + L" favourite match(es)";
    if (status_) status_->setText(L"Following (live) \x2014 " + summary);
    unsigned long long now = GetTickCount64();
    if (GetForegroundWindow() == hwnd_ || now - lastAlertTick_ < 10000) return;
    lastAlertTick_ = now;
    FLASHWINFO fw = {sizeof(fw), hwnd_, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0};
    FlashWindowEx(&fw);
    if (alertToast_) {
        std::wstring text = PlainPreview(model_.msg(model_.line(first)));
        if (text.size() > 200) text = text.substr(0, 197) + L"…";
        ShowToast(L"LogViewNG \x2014 " + firstWhy + (errs + hits > 1 ? L" (" + summary + L")" : L""), text);
    }
}

void MainWindow::ShowToast(const std::wstring& title, const std::wstring& text) {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    if (!trayAdded_) {
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = WM_APP_TRAY;
        nid.hIcon = (HICON)LoadImageW(hinst_, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON,
                                      GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
        lstrcpynW(nid.szTip, L"LogViewNG \x2014 following", ARRAYSIZE(nid.szTip));
        if (!Shell_NotifyIconW(NIM_ADD, &nid)) return;
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
        trayAdded_ = true;
    }
    nid.uFlags = NIF_INFO;
    lstrcpynW(nid.szInfoTitle, title.c_str(), ARRAYSIZE(nid.szInfoTitle));
    lstrcpynW(nid.szInfo, text.empty() ? L" " : text.c_str(), ARRAYSIZE(nid.szInfo));
    nid.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void MainWindow::RemoveTray() {
    if (!trayAdded_) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded_ = false;
}

// ---- analysis report (HTML) -------------------------------------------------------

// Everything the analytics tabs know about the visible view, as one HTML page:
// overview facts, anomalies (incl. slow operations), operations with their
// failed / never-ended instances, top message templates and tag counts.
void MainWindow::ExportReport() {
    if (sources_.empty()) return;
    wchar_t path[MAX_PATH] = L"LogViewNG-report.html";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"HTML files\0*.html;*.htm\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"html";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetSaveFileNameW(&ofn)) return;

    SetCursor(LoadCursor(nullptr, IDC_WAIT));
    EnsureTemplates();
    const auto& vis = model_.visible();
    auto u8 = [](const std::wstring& w) { return ToUtf8(w); };
    auto lineRef = [&](uint32_t idx) {
        const LogLine& l = model_.line(idx);
        std::string r = "#" + std::to_string(l.srcLineNo);
        if (model_.merged() && l.srcFileId < model_.sources().size())
            r += " " + model_.sources()[l.srcFileId].name;
        return r;
    };
    auto timeOf = [&](uint32_t idx) { return std::string(model_.ts(model_.line(idx))); };

    ReportDoc doc;
    doc.title = "LogViewNG analysis report";
    {
        std::string files;
        for (const auto& sf : sources_) {
            if (!files.empty()) files += ", ";
            files += ToUtf8(std::filesystem::path(sf.path).filename().wstring());
        }
        doc.facts.push_back({sources_.size() > 1 ? "Files" : "File", files});
        doc.facts.push_back({"Folder", ToUtf8(std::filesystem::path(sources_[0].path).parent_path().wstring())});
        doc.facts.push_back({"Lines", std::to_string(vis.size()) + " shown of " + std::to_string(model_.lineCount()) +
                                          (vis.size() < model_.lineCount() ? " (filters active — the report covers the shown lines)" : "")});
        if (!vis.empty())
            doc.facts.push_back({"Time span", timeOf(vis.front()) + "  \xE2\x80\x93  " + timeOf(vis.back())});
        size_t errs = 0, warns = 0;
        for (uint32_t idx : vis) {
            uint8_t sv = LineSeverity(model_, model_.line(idx));
            errs += sv >= 2;
            warns += sv == 1;
        }
        doc.facts.push_back({"Errors / warnings", std::to_string(errs) + " / " + std::to_string(warns)});
        doc.facts.push_back({"Threads", std::to_string(model_.threads().size())});
        SYSTEMTIME st;
        GetLocalTime(&st);
        char b[40];
        std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
        doc.facts.push_back({"Generated", b});
    }

    const AnomalyInput in = BuildAnomalyInput(model_, lineTpl_, drain_.clusters().size());
    std::vector<AnomalyFinding> findings =
        DetectAnomalies(in, [this](int32_t id) { return drain_.templateText(id); });
    OpsResult ops = DetectOps(in);
    {
        uint64_t lastKey = 0;
        for (uint64_t k : in.tsKey)
            if (PlausibleTsKey(k)) lastKey = std::max(lastKey, k);
        MergeFindings(findings, SlowSpanFindings(ops, lastKey));
    }
    {
        static const char* kKind[] = {"rare", "gap", "late", "run", "error", "stall", "slow"};
        ReportTable t;
        t.title = "Anomalies";
        t.note = "Self-baseline findings over the shown lines, most unusual first.";
        t.columns = {"Kind", "Line", "Time", "Why", "What"};
        for (size_t i = 0; i < findings.size() && i < 40; ++i) {
            const AnomalyFinding& f = findings[i];
            std::string what = AnomalyHeadline(model_, f, [this](int32_t c) { return ToUtf8(PlainPreview(drain_.templateText(c))); });
            if (what.size() > 300) what = what.substr(0, 300) + "…";
            t.rows.push_back({kKind[(int)f.kind], lineRef(f.line), timeOf(f.line), AnomalyReason(f), what});
            if (f.kind == AnomalyFinding::Kind::RareError) t.alertRows.push_back((int)t.rows.size() - 1);
        }
        doc.tables.push_back(std::move(t));
    }
    {
        ReportTable t;
        t.title = "Operations";
        t.note = "Things that start and end (auto-detected start/finish pairs) and unit tests.";
        t.columns = {"Count", "Median", "p95", "Max", "Failed", "Never ended", "Operation"};
        t.numeric = {0, 1, 2, 3, 4, 5};
        auto ms = [](int64_t v) { return v >= 0 ? FormatMs((uint64_t)v) : std::string("-"); };
        ReportTable bad;
        bad.title = "Failed or never-ended operations";
        bad.columns = {"Outcome", "Duration", "Line", "Time", "Operation / instance"};
        bad.numeric = {1};
        for (const OpType& ty : ops.types) {
            t.rows.push_back({std::to_string(ty.spans.size()), ms(ty.medianMs), ms(ty.p95Ms), ms(ty.maxMs),
                              ty.failed ? std::to_string(ty.failed) : "", ty.unfinished ? std::to_string(ty.unfinished) : "",
                              u8(PlainPreview(ty.label))});
            if (ty.failed || ty.unfinished) t.alertRows.push_back((int)t.rows.size() - 1);
            for (const OpSpan& sp : ty.spans) {
                if (!sp.failed && !sp.unfinished) continue;
                if (bad.rows.size() >= 60) break;
                uint32_t at = ty.source == OpType::Source::UnitTest ? sp.endLine : sp.startLine;
                std::string what = sp.name.empty() ? u8(PlainPreview(model_.msg(model_.line(at)))) : sp.name;
                if (what.size() > 300) what = what.substr(0, 300) + "…";
                bad.rows.push_back({sp.unfinished ? "never ended" : "failed", ms(sp.ms), lineRef(at), timeOf(at),
                                    u8(PlainPreview(ty.label)) + " \xC2\xB7 " + what});
            }
        }
        doc.tables.push_back(std::move(t));
        if (!bad.rows.empty()) {
            for (size_t i = 0; i < bad.rows.size(); ++i) bad.alertRows.push_back((int)i);
            doc.tables.push_back(std::move(bad));
        }
    }
    {
        uint64_t total = 0;
        auto top = RankTemplates(model_, lineTpl_, drain_.clusters().size(), 25, &total);
        ReportTable t;
        t.title = "Top messages";
        t.note = "Most frequent message templates (variable parts shown as <*>), checked sources.";
        t.columns = {"Count", "%", "Template"};
        t.numeric = {0, 1};
        for (const TemplateCount& tc : top) {
            char pct[16];
            std::snprintf(pct, sizeof(pct), "%.1f", total ? 100.0 * tc.count / (double)total : 0.0);
            std::string tx = u8(PlainPreview(drain_.templateText(tc.cluster)));
            if (tx.size() > 300) tx = tx.substr(0, 300) + "…";
            t.rows.push_back({std::to_string(tc.count), pct, tx.empty() ? "(empty line)" : tx});
        }
        doc.tables.push_back(std::move(t));
    }
    {
        TagCounts tc = CountTags(model_);
        const auto& styles = model_.styleList();
        ReportTable t;
        t.title = "Tags";
        t.columns = {"Count", "%", "Tag"};
        t.numeric = {0, 1};
        for (const auto& g : tc.tags) {
            char pct[16];
            std::snprintf(pct, sizeof(pct), "%.1f", tc.total ? 100.0 * g.count / (double)tc.total : 0.0);
            t.rows.push_back({std::to_string(g.count), pct, g.styleId < styles.size() ? styles[g.styleId].name : "?"});
        }
        doc.tables.push_back(std::move(t));
    }

    std::string html = BuildReportHtml(doc);
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    if (!out) {
        MessageBoxW(hwnd_, L"Could not write the file.", L"LogViewNG", MB_ICONERROR);
        return;
    }
    out.write(html.data(), (std::streamsize)html.size());
    out.close();
    if (status_) status_->setText(std::wstring(L"Report saved: ") + path);
}

// ---- command palette ----------------------------------------------------------------

void MainWindow::ShowPalette() {
    if (!palette_) return;
    const bool loaded = !sources_.empty();
    std::vector<CommandPalette::Item> items;
    auto add = [&](const wchar_t* label, int id, const wchar_t* hint = L"", bool enabled = true) {
        if (enabled) items.push_back({label, hint, id});
    };
    auto on = [](bool b) { return b ? L"on" : L"off"; };
    add(L"Open log…", ID_FILE_OPEN, L"Ctrl+O");
    add(L"Merge logs…", ID_EDIT_MERGE);
    add(L"Load logs around now", ID_LOAD_NOW);
    add(L"Complete with related logs", ID_COMPLETE, L"", loaded);
    add(L"Go to time…", ID_GOTO, L"Ctrl+G", loaded);
    add(L"Find", ID_EDIT_FIND, L"Ctrl+F");
    add(L"Find next", ID_EDIT_FINDNEXT, L"F3");
    add(L"Find all (list every match)", ID_PAL_FINDALL);
    add(L"Find in files…", ID_EDIT_FINDINFILES, L"Ctrl+Shift+F");
    add(L"Find in files in folder…", ID_EDIT_FINDINFOLDER);
    add(L"Filter view by the search (toggle)", ID_PAL_FILTER);
    add(L"Advanced search builder (toggle)", ID_PAL_BUILDER);
    add(L"Condense repeated lines (toggle)", ID_PAL_CONDENSE, view_ && view_->condensing() ? L"on" : L"off");
    add(L"Follow tail (toggle)", ID_VIEW_FOLLOW, L"Ctrl+T", loaded);
    add(L"Add bookmark…", ID_BOOKMARK_ADD, L"Ctrl+B", loaded);
    add(L"Copy selection", ID_EDIT_COPY, L"Ctrl+C", loaded);
    add(L"Select all", ID_EDIT_SELECTALL, L"Ctrl+A", loaded);
    add(L"Save selection as RTF…", ID_EDIT_SAVE_RTF, L"", loaded);
    add(L"Save selection as HTML…", ID_EDIT_SAVE_HTML, L"", loaded);
    add(L"Export analysis report (HTML)…", ID_EXPORT_REPORT, L"", loaded);
    add(L"Time-delta column: off", ID_DELTA_BASE, deltaMode_ == 0 ? L"current" : L"");
    add(L"Time-delta column: since the previous line", ID_DELTA_BASE + 1, deltaMode_ == 1 ? L"current" : L"");
    add(L"Time-delta column: since the previous line of the same thread", ID_DELTA_BASE + 2,
        deltaMode_ == 2 ? L"current" : L"");
    add(L"Alert on new error lines while following (toggle)", ID_ALERT_ERRORS, on(alertErrors_));
    add(L"Alert on new search-favourite matches while following (toggle)", ID_ALERT_FAVS, on(alertFavs_));
    add(L"Alerts also show a Windows notification (toggle)", ID_ALERT_TOAST, on(alertToast_));
    add(L"Compact columns (toggle)", ID_VIEW_COMPACT, on(compactCols_));
    add(L"Copy line # / thread / timestamp too (toggle)", ID_VIEW_COPYMETA, on(copyMeta_));
    add(L"Light theme", ID_VIEW_LIGHT);
    add(L"Dark theme", ID_VIEW_DARK);
    add(L"Reset zoom", ID_ZOOM_RESET, L"Ctrl+0");
    add(L"Forget muted templates", ID_MUTES_FORGET, L"", !muteText_.empty());
    static const wchar_t* kTabNames[ResultsView::kTabCount] = {
        L"Show tab: Files", L"Show tab: Line matches", L"Show tab: Bookmarks", L"Show tab: Detail",
        L"Show tab: Notes", L"Show tab: Extract", L"Show tab: Log Activity", L"Show tab: Tags",
        L"Show tab: Top messages", L"Show tab: Anomalies", L"Show tab: Operations"};
    for (int i = 0; i < ResultsView::kTabCount; ++i) add(kTabNames[i], ID_PAL_TAB_BASE + i);
    for (size_t i = 0; i < recent_.size() && i < 10; ++i) {
        std::wstring first = recent_[i].substr(0, recent_[i].find(L'|'));
        std::wstring label = L"Open recent: " + std::filesystem::path(first).filename().wstring();
        items.push_back({label, std::filesystem::path(first).parent_path().filename().wstring(),
                         ID_RECENT_BASE + (int)i});
    }
    add(L"Manual (online)", ID_HELP_MANUAL);
    add(L"About LogViewNG…", ID_HELP_ABOUT);
    add(L"Exit", ID_FILE_EXIT);
    RECT rc;
    GetWindowRect(hwnd_, &rc);
    palette_->Show(rc, std::move(items));
}

// ---- log folders + load-around-now ------------------------------------------

void MainWindow::SaveWindowPlacement() {
    WINDOWPLACEMENT wp = {};
    wp.length = sizeof(wp);
    if (!GetWindowPlacement(hwnd_, &wp)) return;
    RegSetKeyValueW(HKEY_CURRENT_USER, kRegKey, L"WindowPlacement", REG_BINARY, &wp, sizeof(wp));
}

// Restore the saved normal rect (positioning the window while it's still hidden)
// and return the show command Create should pass to ShowWindow — SW_SHOWMAXIMIZED
// if the window was maximized last time, else SW_SHOWNORMAL. Returns 0 when nothing
// was restored (Create then uses its default nCmdShow).
int MainWindow::RestoreWindowPlacement() {
    if (!saveWinPos_) return 0;
    WINDOWPLACEMENT wp = {};
    DWORD cb = sizeof(wp);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"WindowPlacement", RRF_RT_REG_BINARY, nullptr,
                     &wp, &cb) != ERROR_SUCCESS || cb != sizeof(wp) || wp.length != sizeof(wp))
        return 0;
    bool maximized = (wp.showCmd == SW_SHOWMAXIMIZED || wp.showCmd == SW_MAXIMIZE);
    // Position the normal rect without showing yet; the ShowWindow in Create reveals it.
    wp.showCmd = SW_HIDE;
    SetWindowPlacement(hwnd_, &wp);
    return maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
}

void MainWindow::LoadConfig() {
    // Folders: a missing value means first run -> seed from auto-detection.
    DWORD cb = 0;
    LONG r = RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"LogFolders", RRF_RT_REG_MULTI_SZ,
                          nullptr, nullptr, &cb);
    if (r == ERROR_FILE_NOT_FOUND) {
        logFolders_ = DetectKnownLogFolders();
        SaveLogFolders();
    } else {
        logFolders_ = ReadMultiSz(L"LogFolders");
    }

    wchar_t buf[8] = L"";
    DWORD bb = sizeof(buf);
    autoLoadNow_ = (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"AutoLoadNow", RRF_RT_REG_SZ,
                                 nullptr, buf, &bb) == ERROR_SUCCESS) && buf[0] == L'1';

    wchar_t wpbuf[8] = L"";
    DWORD wpbb = sizeof(wpbuf);
    saveWinPos_ = (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"SaveWindowPos", RRF_RT_REG_SZ,
                                nullptr, wpbuf, &wpbb) == ERROR_SUCCESS) && wpbuf[0] == L'1';

    // Persisted results-panel height (drag-resizable splitter); ignore absurd values.
    DWORD rh = 0, rhcb = sizeof(rh);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsHeight", RRF_RT_REG_DWORD, nullptr, &rh,
                     &rhcb) == ERROR_SUCCESS && rh >= 60 && rh < 4000)
        resultsH_ = (int)rh;

    // Persisted filter-panel width (drag-resizable vertical splitter).
    DWORD pw = 0, pwcb = sizeof(pw);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"PanelWidth", RRF_RT_REG_DWORD, nullptr, &pw,
                     &pwcb) == ERROR_SUCCESS && pw >= 100 && pw < 4000)
        panelW_ = (int)pw;

    // Persisted whole-panel collapse (narrow rail).
    DWORD pc = 0, pccb = sizeof(pc);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"PanelCollapsed", RRF_RT_REG_DWORD, nullptr,
                     &pc, &pccb) == ERROR_SUCCESS)
        panelCollapsed_ = (pc != 0);

    // Persisted results-panel dock mode + right-dock width.
    DWORD rd = 0, rdcb = sizeof(rd);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsDockRight", RRF_RT_REG_DWORD, nullptr, &rd,
                     &rdcb) == ERROR_SUCCESS)
        resultsDockRight_ = (rd != 0);
    DWORD rw2 = 0, rw2cb = sizeof(rw2);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsWidth", RRF_RT_REG_DWORD, nullptr, &rw2,
                     &rw2cb) == ERROR_SUCCESS && rw2 >= 100 && rw2 < 4000)
        resultsW_ = (int)rw2;
    DWORD rcv = 0, rcvcb = sizeof(rcv);
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"ResultsCollapsed", RRF_RT_REG_DWORD, nullptr,
                     &rcv, &rcvcb) == ERROR_SUCCESS)
        resultsCollapsed_ = (rcv != 0);

    // Data-extraction fields (Extract tab) persist across runs.
    LoadExtractFields();

    // Search favourites: a missing value means first run -> seed the classics.
    DWORD fcb = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, L"SearchFavourites", RRF_RT_REG_MULTI_SZ, nullptr,
                     nullptr, &fcb) == ERROR_FILE_NOT_FOUND) {
        favourites_ = {L"warning", L"error", L"exception"};
        SaveFavourites();
    } else {
        favourites_ = ReadMultiSz(L"SearchFavourites");
    }

    // Muted message templates, remembered by text across loads and restarts.
    muteText_ = ReadMultiSz(L"MutedTemplates");
    for (const std::wstring& t : muteText_) mutePats_.push_back(SplitTemplate(ToUtf8(t)));
}

void MainWindow::SaveFavourites() { WriteMultiSz(L"SearchFavourites", favourites_); }

void MainWindow::SaveLogFolders() { WriteMultiSz(L"LogFolders", logFolders_); }

bool MainWindow::EnsureLogFolders() {
    if (!logFolders_.empty()) return true;
    logFolders_ = DetectKnownLogFolders();
    if (logFolders_.empty()) {
        if (MessageBoxW(hwnd_, L"No log folders are configured. Pick one now?", L"LogViewNG",
                        MB_YESNO | MB_ICONQUESTION) == IDYES) {
            std::wstring f = PickFolder();
            if (!f.empty()) logFolders_.push_back(f);
        }
    }
    if (logFolders_.empty()) return false;
    SaveLogFolders();
    return true;
}

void MainWindow::StartFollowAtBottom() {
    if (sources_.empty()) return;
    if (!following_) ToggleFollow();        // enables tail + jumps to bottom (guards zip)
    else if (view_) view_->OnLinesAppended(/*scrollToBottom=*/true);
}

void MainWindow::LoadLogsAroundNow() { OnLoadAroundNow(); }

void MainWindow::OnLoadAroundNow() {
    if (!EnsureLogFolders()) return;
    std::vector<std::wstring> reps = NewestLogsPerFamily(logFolders_);
    if (reps.empty()) {
        if (status_) status_->setText(L"No current logs found in the configured folders");
        return;
    }
    OpenMerged(reps);
    StartFollowAtBottom();  // live view: tail + scroll to the latest line
}

// The time window a related-log scan matches against: the span of the loaded
// view (plus a few minutes' slop so adjacent rotations join cleanly). Sources
// that were themselves merged in by a related scan are excluded from the span —
// otherwise each added log widens the window, the next scan matches logs that
// only overlap *those*, and repeated Complete/Add chains outward (A→B→C→D…)
// far beyond the originally-opened timeframe.
bool MainWindow::RelatedWindow(uint64_t& lo, uint64_t& hi, std::set<std::wstring>& loaded) {
    std::unordered_set<uint32_t> relatedIds;
    for (const auto& sf : sources_)
        if (sf.related) relatedIds.insert(sf.sourceId);

    uint64_t mn = ~0ull, mx = 0;
    for (size_t i = 0; i < model_.lineCount(); ++i) {
        const LogLine& ln = model_.line(i);
        if (relatedIds.count(ln.srcFileId)) continue;  // anchor to the original logs
        uint64_t k = ln.tsKey;
        // Ignore keys outside a sane calendar range: one stray mis-parsed key (a
        // bare time, a digit run in a message) would otherwise collapse `lo` to
        // near zero and make the window span months of unrelated logs.
        if (!PlausibleTsKey(k)) continue;
        mn = std::min(mn, k);
        mx = std::max(mx, k);
    }
    if (mx == 0) return false;
    constexpr uint64_t kSlop = 5ull * 60 * 1000;  // 5 min (tsKey deltas are linear)
    lo = (mn > kSlop) ? mn - kSlop : 0;
    hi = mx + kSlop;

    auto lower = [](std::wstring s) {
        for (wchar_t& c : s) c = (wchar_t)towlower(c);
        return s;
    };
    loaded.clear();
    for (const auto& sf : sources_) loaded.insert(lower(sf.path));
    return true;
}

// Shared worker body for the three related-log scans. Runs on relThread_:
// enumerates the configured folders (slow on a network share), drops the already-
// loaded logs, time-range scans the rest in parallel, and — for Add-sources —
// builds the picker labels here too (CandidateLabel parses each file). The result
// is posted back to the UI thread, which never blocks.
void MainWindow::RelatedScanWorker(RelatedParams p) {
    auto lower = [](std::wstring s) {
        for (wchar_t& c : s) c = (wchar_t)towlower(c);
        return s;
    };
    PostMessageW(hwnd_, WM_APP_RELPROGRESS, 0, 0);  // "listing folders…"
    std::vector<std::wstring> candidates;
    for (const std::wstring& f : EnumerateLogFiles(p.folders))
        if (p.loaded.empty() || !p.loaded.count(lower(f))) candidates.push_back(f);

    auto* r = new RelatedScan;
    r->action = p.action;
    r->gotoText = std::move(p.gotoText);
    const size_t total = candidates.size();
    PostMessageW(hwnd_, WM_APP_RELPROGRESS, 0, (LPARAM)total);
    // Progress every 8 files (and the last), hits right away: Add-sources hands
    // each hit to the picker as it is found instead of after the whole scan.
    bool items = p.buildItems;
    r->picks = OverlappingLogs(candidates, p.lo, p.hi, &relAbort_,
                               [this, total, items](size_t done, const std::wstring* hit) {
        if (hit && items)
            PostMessageW(hwnd_, WM_APP_RELITEM, 0,
                         (LPARAM)new SourcePicker::Item{CandidateLabel(*hit, FileTimeRange(*hit)),
                                                        *hit, true});
        if (hit || done % 8 == 0 || done == total)
            PostMessageW(hwnd_, WM_APP_RELPROGRESS, (WPARAM)done, (LPARAM)total);
    });
    std::sort(r->picks.begin(), r->picks.end());
    r->streamed = items;  // the picker already got every hit via WM_APP_RELITEM

    PostMessageW(hwnd_, WM_APP_RELATED, 0, (LPARAM)r);
}

void MainWindow::StartRelatedScan(RelatedParams p) {
    if (relThread_.joinable()) relThread_.join();
    relAbort_ = false;
    relScanning_ = true;
    relPickerShown_ = false;
    relHits_ = 0;
    if (status_) {
        status_->setBusy(true);
        status_->setText(L"Scanning logs for the matching time range…");
    }
    relThread_ = std::thread([this, p = std::move(p)]() mutable { RelatedScanWorker(std::move(p)); });
}

// UI-thread continuation once the worker posts back, dispatched by which action
// requested the scan.
void MainWindow::OnRelatedScanDone(const RelatedScan& r) {
    switch (r.action) {
        case RelatedAction::Complete: {
            if (r.picks.empty()) {
                if (status_) status_->setText(L"No additional logs overlap the current view");
                return;
            }
            for (const std::wstring& f : r.picks) MergeFile(f, /*related=*/true);
            std::wstring names;
            for (const std::wstring& f : r.picks) {
                if (!names.empty()) names += L", ";
                names += std::filesystem::path(f).filename().wstring();
            }
            if (status_)
                status_->setText(L"Added " + std::to_wstring(r.picks.size()) + L" log(s): " + names);
            return;
        }
        case RelatedAction::AddSources: {
            if (r.streamed) {
                if (picker_) picker_->SetProgress(0, 0);  // scan finished: drop the counter
                if (status_)
                    status_->setText(r.picks.empty()
                                         ? L"No additional logs overlap the current view"
                                         : std::to_wstring(r.picks.size()) +
                                               L" related log(s) overlap the current view");
                return;
            }
            if (r.items.empty()) {
                if (status_) status_->setText(L"No additional logs overlap the current view");
                return;
            }
            if (!picker_ || !panel_) return;
            RECT pr;
            GetWindowRect(panel_->hwnd(), &pr);
            picker_->Show(pr.right + 8, pr.top + 36, r.items);
            return;
        }
        case RelatedAction::LoadAround: {
            if (r.picks.empty()) {
                if (status_) status_->setText(L"No logs cover that time in the configured folders");
                return;
            }
            OpenMerged(r.picks);     // replaces the view (historical — no tailing)
            GoToTime(r.gotoText);    // scroll to the requested time in the fresh view
            return;
        }
    }
}

// Quick path: merge in every overlapping log at once. Historical enrichment —
// does not start tailing. The folder scan runs on a worker (see OnRelatedScanDone).
void MainWindow::OnCompleteWithRelated() {
    if (sources_.empty()) {
        if (status_) status_->setText(L"Open or load a log first, then complete it");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (relScanning_) { MessageBeep(MB_ICONWARNING); return; }

    namespace fs = std::filesystem;
    auto norm = [](std::wstring s) {  // lowercase, no trailing separator
        for (wchar_t& c : s) c = (wchar_t)towlower(c);
        while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
        return s;
    };

    // Distinct on-disk parent folders of the currently-loaded sources.
    std::vector<std::wstring> srcFolders;
    std::set<std::wstring> srcSeen;
    for (const auto& sf : sources_) {
        std::wstring dir = fs::path(sf.path).parent_path().wstring();
        if (!dir.empty() && srcSeen.insert(norm(dir)).second) srcFolders.push_back(dir);
    }

    // If the loaded log lives inside a configured folder, scan the configured set
    // (established behaviour). Otherwise it was opened from somewhere else, so look
    // only in its own folder and ignore the configured folders.
    bool inConfigured = false;
    for (const std::wstring& cf : logFolders_)
        if (srcSeen.count(norm(cf))) { inConfigured = true; break; }

    RelatedParams p;
    p.action = RelatedAction::Complete;
    if (inConfigured || srcFolders.empty()) {  // empty = e.g. a zip with no real folder
        if (!EnsureLogFolders()) return;
        p.folders = logFolders_;
    } else {
        p.folders = srcFolders;
    }
    if (!RelatedWindow(p.lo, p.hi, p.loaded)) {
        if (status_) status_->setText(L"No additional logs overlap the current view");
        return;
    }
    StartRelatedScan(std::move(p));
}

// Selective path (SOURCES "+ Add"): show the overlapping logs in a checklist so
// the user picks which to merge. The scan runs on a worker (see OnRelatedScanDone).
void MainWindow::OnAddSources() {
    if (!picker_) return;
    if (sources_.empty()) {
        if (status_) status_->setText(L"Open or load a log first");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    if (!EnsureLogFolders()) return;
    if (relScanning_) { MessageBeep(MB_ICONWARNING); return; }
    RelatedParams p;
    p.action = RelatedAction::AddSources;
    p.folders = logFolders_;
    p.buildItems = true;
    if (!RelatedWindow(p.lo, p.hi, p.loaded)) {
        if (status_) status_->setText(L"No additional logs overlap the current view");
        return;
    }
    StartRelatedScan(std::move(p));
}

void MainWindow::MaybeAutoLoadOnStartup() {
    if (autoLoadNow_ && !logFolders_.empty()) OnLoadAroundNow();
}

// ---- go to time -------------------------------------------------------------

void MainWindow::ShowGoTo(int x, int y) {
    if (!goto_) return;
    const auto& vis = model_.visible();
    auto tsw = [&](int row) -> std::wstring {
        if (row < 0 || row >= (int)vis.size()) return {};
        return draw::Widen(model_.ts(model_.line(vis[row])));
    };
    std::wstring startStr = vis.empty() ? L"" : tsw(0);
    std::wstring endStr = vis.empty() ? L"" : tsw((int)vis.size() - 1);
    int tr = view_ ? view_->topRow() : 0;
    std::wstring prefill = tsw(tr);
    if (prefill.empty()) {  // nothing loaded: default to now
        SYSTEMTIME st;
        GetLocalTime(&st);
        wchar_t b[40];
        swprintf(b, 40, L"%04d-%02d-%02d %02d:%02d:%02d.%03d", st.wYear, st.wMonth, st.wDay,
                 st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        prefill = b;
    }
    goto_->ShowAt(x, y, prefill, startStr, endStr);
}

// Reference key for parsing time-only input: the timestamp at the top of the
// viewport, else now.
static uint64_t NowKey() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return PackTsKey(st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                     st.wMilliseconds);
}

void MainWindow::GoToTime(const std::wstring& text) {
    if (!view_) return;
    const auto& vis = model_.visible();
    uint64_t ref = NowKey();
    int tr = view_->topRow();
    if (tr >= 0 && tr < (int)vis.size() && model_.line(vis[tr]).tsKey)
        ref = model_.line(vis[tr]).tsKey;
    uint64_t T = ParseUserTime(text, ref);
    if (T == 0) { MessageBeep(MB_ICONWARNING); return; }

    int target = -1;
    for (int i = 0; i < (int)vis.size(); ++i)
        if (model_.line(vis[i]).tsKey >= T) { target = i; break; }
    if (target < 0) target = (int)vis.size() - 1;  // past the end -> last line
    if (target >= 0) {
        view_->GoToVisibleRow(target);
        lastMatchRow_ = target;
        if (status_) status_->setText(L"Jumped to " + text);
    }
}

void MainWindow::LoadAroundTime(const std::wstring& text, int windowMin) {
    if (!EnsureLogFolders()) return;
    const auto& vis = model_.visible();
    uint64_t ref = NowKey();
    if (view_) {
        int tr = view_->topRow();
        if (tr >= 0 && tr < (int)vis.size() && model_.line(vis[tr]).tsKey)
            ref = model_.line(vis[tr]).tsKey;
    }
    uint64_t T = ParseUserTime(text, ref);
    if (T == 0) { MessageBeep(MB_ICONWARNING); return; }
    if (relScanning_) { MessageBeep(MB_ICONWARNING); return; }
    uint64_t w = (uint64_t)windowMin * 60 * 1000;

    // Scan every configured log (no loaded-skip — this replaces the view) on a
    // worker; OnRelatedScanDone opens the picks and scrolls to the time.
    RelatedParams p;
    p.action = RelatedAction::LoadAround;
    p.folders = logFolders_;
    p.lo = (T > w) ? T - w : 0;
    p.hi = T + w;
    p.gotoText = text;
    StartRelatedScan(std::move(p));
}

void MainWindow::ApplyTheme(bool dark) {
    theme_ = dark ? Theme::Dark() : Theme::Light();
    SetDarkTitleBar(dark);
    darkmode::SetAppDark(dark);  // native popup menus
    if (panel_) panel_->ApplyTheme(dark);
    if (toolbar_) { toolbar_->setDark(dark); toolbar_->ApplyTheme(dark); }
    if (queryBar_) queryBar_->ApplyTheme(dark);
    if (goto_) goto_->ApplyTheme(dark);
    if (picker_) picker_->ApplyTheme(dark);
    if (about_) about_->ApplyTheme(dark);
    if (palette_) palette_->ApplyTheme();
    if (results_) { results_->ApplyTheme(dark); RenderDetail(); }  // re-bake syntax colors
    if (splitter_) InvalidateRect(splitter_, nullptr, TRUE);
    if (status_) status_->ApplyTheme(dark);
    if (view_) view_->OnThemeChanged();
    SaveThemePref(dark);
}

void MainWindow::ShowDetail(int visRow) {
    detailRow_ = visRow;
    RenderDetail();
    results_->setActiveTab(3);  // Detail
    ExpandResultsIfCollapsed();
}

void MainWindow::RenderDetail() {
    if (!results_) return;
    const auto& vis = model_.visible();
    ExportLines lines;
    if (detailRow_ >= 0 && detailRow_ < (int)vis.size()) {
        const LogLine& l = model_.line(vis[detailRow_]);
        const char* sep = "  \xC2\xB7  ";  // U+00B7 middot
        std::string meta = "Line " + std::to_string(l.srcLineNo);
        std::string thr(model_.threadName(l.threadId));
        if (!thr.empty()) meta += sep + thr;
        std::string ts(model_.ts(l));
        if (!ts.empty()) meta += sep + ts;
        if (l.srcFileId < model_.sources().size())
            meta += sep + model_.sources()[l.srcFileId].name;
        lines = BuildDetailLines(meta, model_.msg(l), theme_, model_.styles);
    } else {
        // Placeholder hint while nothing has been inspected yet.
        Run hint;
        hint.text = "Double-click a line in the log to inspect it here.";
        hint.fg = theme_.muted;
        lines.push_back({hint});
    }
    results_->setDetail(BuildRtf(lines));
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
    // The open query builder (with at least one filled condition) takes
    // precedence over the simple search box; every search action — find,
    // find-all, find-in-files, filter — goes through this one spot.
    std::string sig;  // change signature, to restart find-next on a new query
    if (queryVisible_ && queryBar_ && queryBar_->hasConditions()) {
        QuerySpec qs = queryBar_->spec();
        searcher_.setAdvanced(qs);
        sig = qs.anyMode ? "\x01any" : "\x01" "all";
        for (const QueryCond& c : qs.conds) {
            sig += '\x1E';
            sig += (char)('0' + (int)c.op);
            sig += c.negate ? '!' : '.';
            sig += c.caseSensitive ? 'C' : 'c';
            sig += c.text;
        }
    } else {
        sig = toolbar_->text();
        searcher_.setQuery(sig, toolbar_->mode(), toolbar_->caseSensitive());
    }
    if (view_) view_->SetSearchHighlight(&searcher_);  // mark hits in the canvas
    if (sig != lastQuery_) {
        lastQuery_ = sig;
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

void MainWindow::OnToggleSearchFilter() {
    if (searchFilterOn_)
        ClearSearchFilter();
    else
        ApplySearchFilter();
}

void MainWindow::ClearSearchFilter() {
    if (!searchFilterOn_) return;
    searchFilterOn_ = false;
    model_.setTextFilter(nullptr);
    model_.applyFilter();
    if (panel_) panel_->Refresh();
    if (view_) view_->OnVisibleChanged();
    lastMatchRow_ = -1;
    MarkAnomaliesChanged();  // the anomaly scope follows the visible set
    if (toolbar_) toolbar_->setFilterActive(false);
    if (status_)
        status_->setText(L"Filter cleared — " + std::to_wstring(model_.visible().size()) +
                         L" lines shown");
}

void MainWindow::ApplySearchFilter() {
    if (!toolbar_) return;
    BuildSearcher();
    if (searcher_.empty()) { toolbar_->Focus(); return; }
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }

    // Snapshot the searcher: the model's predicate keeps matching what was in
    // the box when the filter was applied, even if the user keeps typing.
    filterSearcher_ = searcher_;
    model_.setTextFilter(
        [this](const LogLine& l) { return filterSearcher_.matchesLine(model_, l); });
    model_.applyFilter();
    if (panel_) panel_->Refresh();
    if (view_) view_->OnVisibleChanged();
    lastMatchRow_ = -1;
    MarkAnomaliesChanged();  // the anomaly scope follows the visible set
    searchFilterOn_ = true;
    toolbar_->setFilterActive(true);
    if (status_)
        status_->setText(L"Filtered: " + std::to_wstring(model_.visible().size()) + L" of " +
                         std::to_wstring(model_.lineCount()) +
                         L" lines match — click the funnel again to show all");
}

void MainWindow::ToggleQueryBuilder() {
    if (!queryBar_ || !toolbar_) return;
    queryVisible_ = !queryVisible_;
    toolbar_->setBuilderActive(queryVisible_);
    if (queryVisible_) {
        // Start from what's already in the simple search box (once) — seed before
        // clearing it below.
        queryBar_->seedIfEmpty(toolbar_->text(), toolbar_->mode(), toolbar_->caseSensitive());
        // The simple box no longer drives searches while advanced is open, so
        // clear + grey it out to make that unmistakable.
        toolbar_->setSearchEnabled(false);
        ShowWindow(queryBar_->hwnd(), SW_SHOW);
        LayoutChildren();
        queryBar_->FocusFirst();
        if (status_)
            status_->setText(L"Advanced search: add conditions, then Find / Filter — "
                             L"save the query as a preset to reuse it");
    } else {
        toolbar_->setSearchEnabled(true);  // simple search is editable again
        ShowWindow(queryBar_->hwnd(), SW_HIDE);
        LayoutChildren();
        BuildSearcher();  // canvas highlight falls back to the simple search
    }
}

void MainWindow::OnFindAll() {
    if (!toolbar_ || !results_) return;
    // Clicking the (accented) button while a scan is running aborts it, same
    // gesture as find-in-files: the worker observes findAllAbort_, finishes, and
    // posts WM_APP_FINDALLDONE which resets the button + status.
    if (findAllScanning_) {
        findAllAbort_ = true;
        toolbar_->setFindAllAborting(true);
        if (status_) status_->setText(L"Stopping search…");
        return;
    }
    BuildSearcher();
    results_->clearLines();
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }
    StartFindAll();
}

void MainWindow::StartFindAll() {
    // Snapshot the visible rows' raw text now, on the UI thread — the only point
    // the model is guaranteed stable — so the worker thread never touches the
    // live LogModel, which follow-tail can mutate (and reallocate) concurrently.
    const auto& vis = model_.visible();
    FindAllResult snap;
    snap.msgs.reserve(vis.size());
    snap.lineNos.reserve(vis.size());
    snap.tss.reserve(vis.size());
    snap.keys.reserve(vis.size());
    for (uint32_t idx : vis) {
        const LogLine& l = model_.line(idx);
        snap.msgs.emplace_back(model_.msg(l));
        snap.lineNos.push_back(l.srcLineNo);
        snap.tss.emplace_back(model_.ts(l));
        snap.keys.push_back(l.tsKey);
        if (searcher_.usesFields()) {  // thread/tag conditions need the line's fields too
            snap.threads.emplace_back(model_.threadName(l.threadId));
            Searcher::LineTagNames(model_, l, snap.tags.emplace_back());
        }
    }
    snap.gen = model_.generation();

    findAllAbort_ = false;
    findAllScanning_ = true;
    toolbar_->setFindAllActive(true);
    toolbar_->setFindAllAborting(false);
    if (status_) { status_->setBusy(true); status_->setText(L"Searching…"); }

    // Hand the worker a *copy* of the compiled searcher so it carries the exact
    // query being displayed — including an advanced multi-condition query the
    // (query, mode, cs) triple can't express.
    if (findAllThread_.joinable()) findAllThread_.join();
    findAllThread_ = std::thread([this, snap = std::move(snap), s = searcher_]() mutable {
        FindAllWorker(std::move(snap), std::move(s));
    });
}

void MainWindow::FindAllWorker(FindAllResult snap, Searcher s) {
    auto* r = new FindAllResult(std::move(snap));
    r->rows = s.findAllIn(r->msgs, findAllAbort_, s.usesFields() ? &r->threads : nullptr,
                          s.usesFields() ? &r->tags : nullptr);
    r->aborted = findAllAbort_.load(std::memory_order_relaxed);
    PostMessageW(hwnd_, WM_APP_FINDALLDONE, 0, (LPARAM)r);
}

void MainWindow::SetSearchAndFindAll(const std::string& term, SearchMode mode, bool caseSensitive) {
    if (!toolbar_ || term.empty()) return;
    toolbar_->setSearch(term, mode, caseSensitive);
    OnFindAll();
}

void MainWindow::OnDropFiles(HDROP hdrop) {
    UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
    std::vector<std::wstring> paths;
    wchar_t path[MAX_PATH];
    for (UINT i = 0; i < count; ++i)
        if (DragQueryFileW(hdrop, i, path, MAX_PATH)) paths.push_back(path);
    DragFinish(hdrop);
    if (paths.empty()) return;
    if (paths.size() == 1) {
        LoadFile(paths[0]);
    } else {
        for (const std::wstring& p : paths) MergeFile(p);
    }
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
    // Clicking the (accented) button while a scan is running aborts it; the
    // worker observes scanAbort_, finishes, and posts WM_APP_SCANDONE which
    // resets the button + status.
    if (scanning_) {
        scanAbort_ = true;
        if (toolbar_) toolbar_->setFindFilesAborting(true);  // amber until the worker stops
        if (status_) status_->setText(L"Stopping search…");
        return;
    }
    BuildSearcher();
    if (searcher_.empty()) { if (toolbar_) toolbar_->Focus(); return; }
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }
    // Default to the folder of the currently-open file (the common workflow);
    // only prompt if nothing is loaded.
    std::wstring folder;
    if (!sources_.empty())
        folder = std::filesystem::path(sources_.front().path).parent_path().wstring();
    if (folder.empty()) folder = PickFolder();
    if (folder.empty()) return;
    StartScan(folder);
}

void MainWindow::OnFindInFolder() {
    if (scanning_) { MessageBeep(MB_ICONWARNING); return; }
    BuildSearcher();
    if (searcher_.empty()) { if (toolbar_) toolbar_->Focus(); return; }
    if (!searcher_.ok()) { MessageBeep(MB_ICONWARNING); return; }
    std::wstring folder = PickFolder();
    if (folder.empty()) return;
    StartScan(folder);
}

// resultFiles_ stays sorted by path (WM_APP_FILEMATCH inserts in order); the
// list shows that order or, if chosen, most hits first (path breaks ties).
// Row data stays the index into resultFiles_, so opening is order-agnostic.
void MainWindow::RebuildFileResults() {
    if (!results_) return;
    std::vector<size_t> order(resultFiles_.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    if (fileSortByHits_)
        std::stable_sort(order.begin(), order.end(),
                         [&](size_t a, size_t b) { return resultCounts_[a] > resultCounts_[b]; });
    results_->clearFiles();
    for (size_t i : order) {
        wchar_t buf[16];
        swprintf(buf, 16, L"%5d   ", resultCounts_[i]);
        results_->addFile(buf + resultFiles_[i], (int)i);
    }
}

void MainWindow::ExpandResultsIfCollapsed() {
    if (!results_ || !results_->collapsed()) return;
    results_->expand();
    resultsCollapsed_ = false;
    SaveResultsCollapsed();
    LayoutChildren();  // grow the band back now that it is no longer collapsed
}

void MainWindow::StartScan(const std::wstring& folder) {
    resultFiles_.clear();
    resultCounts_.clear();
    if (results_) { results_->clearFiles(); results_->setActiveTab(0); }
    ExpandResultsIfCollapsed();
    scanAbort_ = false;
    scanning_ = true;
    if (toolbar_) { toolbar_->setFindFilesActive(true); toolbar_->setFindFilesAborting(false); }
    if (status_) {
        status_->setBusy(true);
        // Find-in-files scans raw text: there is no parsed thread/tag to test.
        status_->setText(L"Searching " + folder + L" …" +
                         (searcher_.usesFields() ? L"  (thread/tag conditions are ignored here)"
                                                 : L""));
    }

    // The worker gets a copy of the compiled searcher (see StartFindAll).
    if (scanThread_.joinable()) scanThread_.join();
    scanThread_ = std::thread([this, folder, s = searcher_] { ScanWorker(folder, s); });
}

void MainWindow::ScanWorker(std::wstring root, Searcher s) {
    ScanFolder(std::filesystem::path(root), s,
               [this](const std::filesystem::path& p, int hits) {
                   PostMessageW(hwnd_, WM_APP_FILEMATCH, 0, (LPARAM)new FileHit{p.wstring(), hits});
               },
               [this](int scanned) {
                   PostMessageW(hwnd_, WM_APP_PROGRESS, (WPARAM)scanned, 0);
               },
               scanAbort_, scanZlf_);
    PostMessageW(hwnd_, WM_APP_SCANDONE, 0, 0);
}

void MainWindow::ToggleFollow() {
    followSuspended_ = false;  // any explicit/auto toggle resolves the suspended state
    if (toolbar_) toolbar_->setFollowPaused(false);
    following_ = !following_;
    bool anyZip = false;
    for (const auto& sf : sources_) anyZip = anyZip || sf.fromZip;
    if (following_ && (sources_.empty() || anyZip)) {
        following_ = false;
        if (anyZip)
            MessageBoxW(hwnd_, L"Follow-tail is not available for compressed logs (.zlf, .gz) and Windows event logs.",
                        L"LogViewNG", MB_ICONINFORMATION);
        else
            MessageBeep(MB_ICONWARNING);
        return;
    }
    if (toolbar_) toolbar_->setFollow(following_);
    if (status_) status_->setFollowing(following_);
    if (following_) {
        if (view_) view_->OnLinesAppended(/*scrollToBottom=*/true);
        SnapshotTailFiles();  // baseline so only logs that rotate in later get added
        lastMonitorTick_ = GetTickCount64();
        SetTimer(hwnd_, TIMER_TAIL, 500, nullptr);
        if (status_) status_->setText(L"Following (live)…");
    } else {
        KillTimer(hwnd_, TIMER_TAIL);
        if (status_) status_->setText(L"Follow stopped");
    }
}

void MainWindow::PollTail() {
    if (!following_ || sources_.empty()) return;

    // Truncation/rotation can't be applied incrementally (the contiguous model
    // has no per-line removal), so a shrunk source triggers a full reload of all
    // sources from disk — cheap relative to how rarely it happens.
    for (auto& sf : sources_) {
        std::error_code ec;
        auto sz = std::filesystem::file_size(std::filesystem::path(sf.path), ec);
        if (!ec && sz < sf.parsedOffset) {
            std::vector<std::wstring> paths;
            for (auto& s : sources_) paths.push_back(s.path);
            model_.clear();
            sources_.clear();
            model_.setMerged(false);
            detailRow_ = -1;
            for (const std::wstring& p : paths) {
                std::string data;
                bool fromZip = false;
                if (ReadSource(p, data, fromZip)) AddSourceFromData(p, data, fromZip);
            }
            model_.setMerged(sources_.size() > 1);
            model_.applyFilter();
            RefreshAfterModelChange();
            if (view_) view_->OnLinesAppended(/*scrollToBottom=*/true);
            if (status_)
                status_->setText(L"Following (live) — " + std::to_wstring(model_.lineCount()) +
                                 L" lines");
            return;
        }
    }

    bool atBottom = view_ ? view_->isAtBottom() : true;
    size_t oldCount = model_.lineCount();

    // Poll each source independently, appending only its own new bytes under its
    // own source id so merged lines are stamped correctly.
    for (auto& sf : sources_) {
        if (!sf.parser || sf.fromZip) continue;
        std::error_code ec;
        std::filesystem::path path(sf.path);
        auto sz = std::filesystem::file_size(path, ec);
        if (ec || sz == sf.parsedOffset) continue;  // gone or nothing new

        std::ifstream in(path, std::ios::binary);
        if (!in) continue;
        in.seekg((std::streamoff)sf.parsedOffset);
        std::string chunk((size_t)(sz - sf.parsedOffset), '\0');
        in.read(chunk.data(), (std::streamsize)chunk.size());
        chunk.resize((size_t)in.gcount());
        if (chunk.empty()) continue;

        model_.setCurrentSource(sf.sourceId);
        if (sf.utf16) {
            // UTF-16: hand on the whole lines, as UTF-8.
            std::string utf8;
            size_t used = DecodeUtf16Lines(chunk, sf.utf16 == 2, utf8);
            if (used) sf.parser->feed(utf8, model_, /*final=*/false);
            sf.parsedOffset += used;
            continue;
        }
        size_t consumed = sf.parser->feed(chunk, model_, /*final=*/false);
        sf.parsedOffset += consumed;
    }

    if (model_.lineCount() > oldCount) {
        model_.filterNewLines(oldCount);  // merge-sorts the appended tail
        if (view_) view_->OnLinesAppended(atBottom);
        const size_t alertFrom = oldCount;
        // New lines may carry threads/tags not seen before; pick them up (and
        // refresh the live counts) so the filter panel stays in sync.
        if (panel_) panel_->Refresh();
        ApplyPersistedMutes();   // new templates may match a remembered mute
        MarkAnalyticsChanged();  // keep a visible Log Activity chart growing live
        if (status_)
            status_->setText(L"Following (live) — " + std::to_wstring(model_.lineCount()) +
                             L" lines");
        CheckAlerts(alertFrom);  // may overwrite the status with the alert summary
    }

    // Watch for rotated/new logs of the same family (throttled — a directory
    // listing every ~2 s is plenty for log rotation).
    unsigned long long now = GetTickCount64();
    if (now - lastMonitorTick_ >= 2000) {
        lastMonitorTick_ = now;
        CheckForNewSourceFiles();
    }
}

namespace {
// The (folder, family) groups and the already-loaded paths of the current
// sources. Used by both the snapshot and the monitor.
struct WatchSet {
    std::set<std::wstring> folders;
    std::set<std::wstring> families;
    std::set<std::wstring> loaded;  // lowercased full paths
};
WatchSet WatchSetOf(const auto& sources) {
    WatchSet w;
    for (const auto& sf : sources) {
        std::filesystem::path p(sf.path);
        w.folders.insert(p.parent_path().wstring());
        w.families.insert(FamilyKey(p.filename().wstring()));
        std::wstring lp = sf.path;
        for (wchar_t& c : lp) c = (wchar_t)towlower(c);
        w.loaded.insert(lp);
    }
    return w;
}
}  // namespace

void MainWindow::SnapshotTailFiles() {
    tailKnownFiles_.clear();
    namespace fs = std::filesystem;
    WatchSet w = WatchSetOf(sources_);
    for (const std::wstring& folder : w.folders) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_regular_file(ec2)) continue;
            const fs::path& p = it->path();
            if (!IsLogExtension(p.extension().wstring())) continue;
            if (!w.families.count(FamilyKey(p.filename().wstring()))) continue;
            std::wstring lp = p.wstring();
            for (wchar_t& c : lp) c = (wchar_t)towlower(c);
            tailKnownFiles_.insert(lp);
        }
    }
}

void MainWindow::CheckForNewSourceFiles() {
    if (sources_.empty()) return;
    namespace fs = std::filesystem;
    WatchSet w = WatchSetOf(sources_);
    std::vector<std::wstring> appeared;
    for (const std::wstring& folder : w.folders) {
        std::error_code ec;
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code ec2;
            if (!it->is_regular_file(ec2)) continue;
            const fs::path& p = it->path();
            if (!IsLogExtension(p.extension().wstring())) continue;
            if (!w.families.count(FamilyKey(p.filename().wstring()))) continue;
            std::wstring lp = p.wstring();
            for (wchar_t& c : lp) c = (wchar_t)towlower(c);
            if (tailKnownFiles_.count(lp)) continue;  // present at start / already added
            tailKnownFiles_.insert(lp);               // mark so we add it once
            if (!w.loaded.count(lp)) appeared.push_back(p.wstring());
        }
    }
    for (const std::wstring& f : appeared) AddTailSource(f);
}

// Merge a freshly-rotated log while keeping the tail going: re-sorts the view,
// and stays at the bottom if we were following there.
void MainWindow::AddTailSource(const std::wstring& path) {
    std::string data;
    bool fromZip = false;
    if (!ReadSource(path, data, fromZip)) return;

    bool atBottom = view_ ? view_->isAtBottom() : true;
    bool wasMerged = model_.merged();
    AddSourceFromData(path, data, fromZip);
    model_.setMerged(sources_.size() > 1);
    model_.applyFilter();  // the new log's lines slot in by timestamp

    lastMatchRow_ = -1;
    if (results_) results_->clearLines();
    if (panel_) panel_->Refresh();
    if (view_) {
        if (!wasMerged && model_.merged())
            view_->OnModelChanged();   // first source pair: gutter/columns changed
        else
            view_->OnVisibleChanged();  // keep position; visible set was re-sorted
        view_->OnLinesAppended(atBottom);
    }
    RebuildAnnotationIndex();  // a rotated source was added -> re-resolve note ids
    UpdateChromeCounts();
    if (status_)
        status_->setText(L"New log added: " + std::filesystem::path(path).filename().wstring() +
                         L" — following " + std::to_wstring(sources_.size()) + L" sources");
}

std::wstring MainWindow::PlainPreview(std::string_view msg) const {
    return draw::Widen(PlainText(tok_, msg));
}

// ---- data extraction (Extract tab) -------------------------------------------

namespace {
// One MULTI_SZ entry per field: name \x1F rule \x1F width.
std::wstring SerializeExtractField(const ExtractField& f) {
    return f.name + L'\x1F' + f.rule + L'\x1F' + std::to_wstring(f.width);
}

bool ParseExtractField(const std::wstring& e, ExtractField& f) {
    size_t p1 = e.find(L'\x1F');
    if (p1 == std::wstring::npos) return false;
    size_t p2 = e.find(L'\x1F', p1 + 1);
    f.name = e.substr(0, p1);
    f.rule = e.substr(p1 + 1, (p2 == std::wstring::npos ? e.size() : p2) - (p1 + 1));
    f.width = 14;
    if (p2 != std::wstring::npos) {
        int w = _wtoi(e.c_str() + p2 + 1);
        if (w >= 4 && w <= 120) f.width = w;
    }
    return !f.name.empty() && !f.rule.empty();
}

constexpr const wchar_t* kExtractRuleHint =
    L"Rule examples:\n"
    L"  FunctionID            text of the first <FunctionID>…</FunctionID>\n"
    L"  Log@Severity         value of Severity on the first <Log …> tag\n"
    L"  @DeviceID              value of the first DeviceID=\"…\" on any tag\n"
    L"  re:temp=(\\d+)         regex — the first capture group (any log format)";
}  // namespace

void MainWindow::LoadExtractFields() {
    extractFields_.clear();
    for (const std::wstring& e : ReadMultiSz(L"ExtractFields")) {
        ExtractField f;
        if (ParseExtractField(e, f)) extractFields_.push_back(std::move(f));
    }
}

void MainWindow::SaveExtractFields() {
    std::vector<std::wstring> v;
    for (const ExtractField& f : extractFields_) v.push_back(SerializeExtractField(f));
    WriteMultiSz(L"ExtractFields", v);
}

void MainWindow::RefreshExtractTab() {
    if (!results_) return;
    results_->clearExtract();
    for (size_t i = 0; i < extractFields_.size(); ++i) {
        const ExtractField& f = extractFields_[i];
        results_->addExtract(f.name + L"  \x2014  " + f.rule, (int)i);
    }
}

void MainWindow::ApplyExtractFields(bool save) {
    extractors_.clear();
    extractors_.resize(extractFields_.size());
    for (size_t i = 0; i < extractFields_.size(); ++i)
        extractors_[i].compile(extractFields_[i]);
    extractCache_.clear();
    extractCacheOk_.clear();
    if (view_) {
        std::vector<LogView::ExtractCol> cols;
        for (const ExtractField& f : extractFields_)
            cols.push_back(LogView::ExtractCol{f.name, f.width});
        view_->SetExtractColumns(std::move(cols));
    }
    RefreshExtractTab();
    if (save) SaveExtractFields();
}

std::wstring MainWindow::ExtractCell(uint32_t lineIdx, size_t f) {
    size_t n = extractFields_.size();
    if (f >= n || lineIdx >= model_.lineCount() || extractors_.size() != n) return {};
    size_t need = model_.lineCount() * n;
    if (extractCache_.size() < need) {
        extractCache_.resize(need);
        extractCacheOk_.resize(need, 0);
    }
    size_t idx = (size_t)lineIdx * n + f;
    if (!extractCacheOk_[idx]) {
        extractCacheOk_[idx] = 1;
        extractCache_[idx] =
            draw::Widen(extractors_[f].extract(model_.msg(model_.line(lineIdx))));
    }
    return extractCache_[idx];
}

void MainWindow::AddExtractField() {
    std::wstring name, rule;
    if (!PromptTwoFields(hinst_, hwnd_, theme_, L"Add extraction field", L"Column label",
                         L"Rule  (what to pull out of each line)", kExtractRuleHint, name, rule))
        return;
    if (name.empty() || rule.empty()) return;
    extractFields_.push_back(ExtractField{name, rule, 14});
    ApplyExtractFields(/*save=*/true);
    if (results_) results_->setActiveTab(5);
    if (status_)
        status_->setText(L"Extraction column added — values show at the right of the log");
}

void MainWindow::EditExtractField(int index) {
    if (index < 0 || index >= (int)extractFields_.size()) return;
    ExtractField& f = extractFields_[index];
    std::wstring name = f.name, rule = f.rule;
    if (!PromptTwoFields(hinst_, hwnd_, theme_, L"Edit extraction field", L"Column label",
                         L"Rule  (what to pull out of each line)", kExtractRuleHint, name, rule))
        return;
    if (name.empty() || rule.empty()) return;
    f.name = name;
    f.rule = rule;
    ApplyExtractFields(/*save=*/true);
}

// Presets: one MULTI_SZ entry per preset in "ExtractPresets" — the preset name,
// then each field as \x1E name \x1F rule \x1F width.
void MainWindow::SaveExtractPreset() {
    if (extractFields_.empty()) {
        if (status_) status_->setText(L"Define at least one extraction field first");
        MessageBeep(MB_ICONWARNING);
        return;
    }
    std::wstring name, unused;
    if (!PromptTwoFields(hinst_, hwnd_, theme_, L"Save extraction preset", L"Preset name",
                         L"(fields saved: current Extract list)", L"", name, unused))
        return;
    if (name.empty()) return;
    std::wstring entry = name;
    for (const ExtractField& f : extractFields_) entry += L'\x1E' + SerializeExtractField(f);

    std::vector<std::wstring> entries = ReadMultiSz(L"ExtractPresets");
    bool replaced = false;
    for (std::wstring& e : entries) {
        std::wstring en = e.substr(0, e.find(L'\x1E'));
        if (_wcsicmp(en.c_str(), name.c_str()) == 0) {
            e = entry;
            replaced = true;
            break;
        }
    }
    if (!replaced) entries.push_back(entry);
    WriteMultiSz(L"ExtractPresets", entries);
    if (status_) status_->setText(L"Extraction preset saved: " + name);
}

void MainWindow::ShowExtractPresetMenu(int x, int y) {
    std::vector<std::wstring> entries = ReadMultiSz(L"ExtractPresets");
    struct Preset { std::wstring name; std::vector<ExtractField> fields; };
    std::vector<Preset> presets;
    for (const std::wstring& e : entries) {
        Preset p;
        size_t rec = e.find(L'\x1E');
        p.name = e.substr(0, rec);
        while (rec != std::wstring::npos) {
            size_t start = rec + 1;
            rec = e.find(L'\x1E', start);
            ExtractField f;
            if (ParseExtractField(
                    e.substr(start, (rec == std::wstring::npos ? e.size() : rec) - start), f))
                p.fields.push_back(std::move(f));
        }
        if (!p.name.empty() && !p.fields.empty()) presets.push_back(std::move(p));
    }

    HMENU m = CreatePopupMenu();
    for (size_t i = 0; i < presets.size(); ++i)
        AppendMenuW(m, MF_STRING, 100 + (UINT)i, presets[i].name.c_str());
    if (presets.empty())
        AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"(no presets yet — use Save preset…)");
    else {
        HMENU del = CreatePopupMenu();
        for (size_t i = 0; i < presets.size(); ++i)
            AppendMenuW(del, MF_STRING, 200 + (UINT)i, presets[i].name.c_str());
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)del, L"Delete preset");
    }
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, x, y, 0, hwnd_,
                                  nullptr);
    DestroyMenu(m);
    if (cmd >= 200 && cmd < 200 + (int)presets.size()) {
        entries.erase(entries.begin() + (cmd - 200));
        WriteMultiSz(L"ExtractPresets", entries);
    } else if (cmd >= 100 && cmd < 100 + (int)presets.size()) {
        extractFields_ = presets[cmd - 100].fields;
        ApplyExtractFields(/*save=*/true);
        if (status_)
            status_->setText(L"Extraction preset loaded: " + presets[cmd - 100].name);
    }
}

// ---- bookmarks --------------------------------------------------------------

void MainWindow::JoinBmThread() {
    if (bmThread_.joinable()) bmThread_.join();
}

void MainWindow::StartBookmarkAvailabilityScan() {
    JoinBmThread();
    if (bmStore_.items().empty()) return;
    bmThread_ = std::thread([this] {
        bmStore_.RefreshAvailability();
        PostMessageW(hwnd_, WM_APP_BM_AVAIL, 0, 0);
    });
}

void MainWindow::RefreshBookmarkTab() {
    if (!results_) return;
    results_->clearBookmarks();
    const auto& items = bmStore_.items();
    for (size_t i = 0; i < items.size(); ++i) {
        const Bookmark& b = items[i];
        std::wstring name = b.name.empty() ? draw::Widen(b.created) : b.name;
        std::wstring meta = std::to_wstring(b.sources.size()) +
                            (b.sources.size() == 1 ? L" source · " : L" sources · ") +
                            draw::Widen(b.created);
        // "name \t description \t meta" — ResultsView splits this for the 2-line row.
        std::wstring row = name + L"\t" + b.description + L"\t" + meta;
        results_->addBookmark(row, (int)i, b.avail);
    }
}

BmAnchor MainWindow::CaptureAnchor(int visRow, int col) const {
    BmAnchor a;
    const auto& vis = model_.visible();
    if (visRow < 0 || visRow >= (int)vis.size()) return a;
    const LogLine& l = model_.line(vis[visRow]);
    if (l.srcFileId < model_.sources().size())
        a.srcPath = draw::Widen(model_.sources()[l.srcFileId].path);
    a.srcLineNo = l.srcLineNo;
    a.tsKey = l.tsKey;
    a.col = col;
    a.valid = true;
    return a;
}

int MainWindow::ResolveAnchor(const BmAnchor& a) const {
    const auto& vis = model_.visible();
    if (vis.empty() || !a.valid) return -1;

    // Resolve the source id from the stored path (model source paths are UTF-8).
    int srcId = -1;
    std::string want = ToUtf8(a.srcPath);
    const auto& srcs = model_.sources();
    for (size_t i = 0; i < srcs.size(); ++i)
        if (srcs[i].path == want) { srcId = (int)i; break; }

    // Primary: the *exact* line, identified by (source, source line number). This
    // is unique regardless of merge order — unlike tsKey, which collides across
    // merged sources and on continuation lines (so a tsKey search lands on the
    // wrong row in a multi-file view). A linear scan is fine here: restore is a
    // one-off user action, not a hot path.
    if (srcId >= 0)
        for (size_t i = 0; i < vis.size(); ++i) {
            const LogLine& l = model_.line(vis[i]);
            if (l.srcFileId == (uint32_t)srcId && l.srcLineNo == a.srcLineNo)
                return (int)i;
        }

    // Fallback: the exact line isn't in the visible set (hidden by a filter, or a
    // source went missing) — pick the nearest visible row by the merge key.
    int lo = 0, hi = (int)vis.size();
    if (model_.merged()) {
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (model_.line(vis[mid]).tsKey < a.tsKey) lo = mid + 1;
            else hi = mid;
        }
    } else {
        while (lo < hi) {
            int mid = (lo + hi) / 2;
            if (model_.line(vis[mid]).srcLineNo < a.srcLineNo) lo = mid + 1;
            else hi = mid;
        }
    }
    if (lo >= (int)vis.size()) lo = (int)vis.size() - 1;
    return lo;
}

// ---- annotations ------------------------------------------------------------

void MainWindow::RebuildAnnotationIndex() {
    annotatedKeys_.clear();
    const auto& srcs = model_.sources();
    for (const Annotation& a : annStore_.items()) {
        std::string want = ToUtf8(a.anchor.srcPath);
        for (uint32_t i = 0; i < srcs.size(); ++i)
            if (srcs[i].path == want) {
                annotatedKeys_.insert(((uint64_t)i << 32) | a.anchor.srcLineNo);
                break;
            }
    }
    if (view_) view_->SetAnnotations(&annotatedKeys_);  // also repaints
    RefreshNotesTab();  // the tab lists notes for the loaded sources -> refresh with them
}

const Annotation* MainWindow::AnnotationForRow(int visRow) const {
    const auto& vis = model_.visible();
    if (visRow < 0 || visRow >= (int)vis.size()) return nullptr;
    const LogLine& l = model_.line(vis[visRow]);
    if (!annotatedKeys_.count(((uint64_t)l.srcFileId << 32) | l.srcLineNo)) return nullptr;
    std::string path =
        l.srcFileId < model_.sources().size() ? model_.sources()[l.srcFileId].path : std::string();
    for (const Annotation& a : annStore_.items())
        if (a.anchor.srcLineNo == l.srcLineNo && ToUtf8(a.anchor.srcPath) == path) return &a;
    return nullptr;
}

void MainWindow::ShowLineMenu(int visRow, int screenX, int screenY) {
    if (visRow < 0 || visRow >= (int)model_.visible().size()) return;
    const Annotation* ann = AnnotationForRow(visRow);
    std::string annId = ann ? ann->id : std::string();  // copy: the store may move

    const LogLine& l = model_.line(model_.visible()[visRow]);
    uint32_t threadId = l.threadId;
    uint32_t srcId = l.srcFileId;
    std::wstring thName = draw::Widen(model_.threadName(threadId));

    // Elide a long channel name so the menu stays sane.
    auto elide = [](std::wstring s) {
        if (s.size() > 48) s = s.substr(0, 22) + L"\x2026" + s.substr(s.size() - 24);
        return s;
    };

    enum { C_ADD = 1, C_EDIT, C_REMOVE, C_HIDE_THREAD, C_ONLY_THREAD, C_HIDE_SOURCE,
           C_SIMILAR, C_MUTE };
    // The clicked line's mined template (for "find similar" / mute).
    EnsureTemplates();
    uint32_t lineIdx = model_.visible()[visRow];
    int32_t cluster = (lineIdx < lineTpl_.size()) ? lineTpl_[lineIdx] : -1;
    bool tplMuted = cluster >= 0 && mutedTpl_.count(cluster) != 0;

    HMENU m = CreatePopupMenu();
    if (ann) {
        AppendMenuW(m, MF_STRING, C_EDIT, L"Edit note…");
        AppendMenuW(m, MF_STRING, C_REMOVE, L"Remove note");
    } else {
        AppendMenuW(m, MF_STRING, C_ADD, L"Add note…");
    }
    if (cluster >= 0) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, C_SIMILAR, L"Find similar lines");
        AppendMenuW(m, MF_STRING, C_MUTE,
                    tplMuted ? L"Unmute this message template"
                             : L"Mute lines like this (fold repeats)");
    }
    // Quick thread filtering right from the line — no hunting through the
    // THREADS list for the id. "Show only" narrows to just this channel.
    if (!thName.empty()) {
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, C_HIDE_THREAD,
                    (L"Hide thread “" + elide(thName) + L"”").c_str());
        AppendMenuW(m, MF_STRING, C_ONLY_THREAD,
                    (L"Show only thread “" + elide(thName) + L"”").c_str());
    }
    if (model_.merged() && srcId < model_.sources().size()) {
        std::wstring srcName = draw::Widen(model_.sources()[srcId].name);
        AppendMenuW(m, MF_STRING, C_HIDE_SOURCE,
                    (L"Hide source “" + elide(srcName) + L"”").c_str());
    }
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_,
                                  nullptr);
    DestroyMenu(m);
    auto refilter = [this](const std::wstring& what) {
        model_.applyFilter();
        if (panel_) panel_->Refresh();
        if (view_) view_->OnVisibleChanged();
        lastMatchRow_ = -1;
        MarkAnalyticsChanged();  // "Hide source" also drops it from the activity chart
        if (status_)
            status_->setText(what + L" — " + std::to_wstring(model_.visible().size()) +
                             L" lines visible (re-check it in the panel to undo)");
    };
    switch (cmd) {
        case C_ADD:    AddNote(visRow); break;
        case C_EDIT:   EditNote(annId); break;
        case C_REMOVE: RemoveNote(annId); break;
        case C_HIDE_THREAD:
            model_.setThreadVisible(threadId, false);
            refilter(L"Thread hidden");
            break;
        case C_ONLY_THREAD:
            for (uint32_t i = 0; i < (uint32_t)model_.threads().size(); ++i)
                model_.setThreadVisible(i, i == threadId);
            refilter(L"Showing one thread");
            break;
        case C_HIDE_SOURCE:
            model_.setSourceVisible(srcId, false);
            refilter(L"Source hidden");
            break;
        case C_SIMILAR: OnTopPick(cluster); break;
        case C_MUTE:    ToggleMuteTemplate(cluster); break;
    }
}

// "Pinned to line 1234 · 12:44:22 · thread  —  <message start>" for the note dialog.
std::wstring MainWindow::NoteContext(int visRow) const {
    if (visRow < 0 || visRow >= (int)model_.visible().size()) return {};
    const LogLine& l = model_.line(model_.visible()[visRow]);
    std::wstring s = L"Pinned to line " + std::to_wstring(l.srcLineNo);
    std::wstring ts = draw::Widen(model_.ts(l));
    if (!ts.empty()) s += L"  ·  " + ts;
    if (l.threadId < model_.threads().size())
        s += L"  ·  " + draw::Widen(model_.threadName(l.threadId));
    std::wstring msg = PlainPreview(model_.msg(l));
    if (msg.size() > 160) msg = msg.substr(0, 160) + L"…";
    return s + L"\r\n" + msg;
}

void MainWindow::AddNote(int visRow) {
    if (visRow < 0 || visRow >= (int)model_.visible().size()) return;
    std::wstring name, desc;
    if (!PromptNote(hinst_, hwnd_, theme_, L"Add note", NoteContext(visRow), name, desc)) return;
    if (name.empty()) { name = desc; desc.clear(); }  // a lone description becomes the title
    if (name.empty()) return;

    Annotation a;
    a.anchor = CaptureAnchor(visRow, 0);
    if (!a.anchor.valid) return;
    a.text = name;
    a.description = desc;  // stored separately so Edit round-trips the two fields
    annStore_.add(std::move(a));
    RebuildAnnotationIndex();  // resolves the new note + refreshes the Notes tab
    // Show it in the Notes tab — unless the results panel is collapsed, where
    // popping it open would yank the layout; the canvas marker is feedback enough.
    if (results_ && !results_->collapsed()) results_->setActiveTab(4);
    if (status_) status_->setText(L"Note added");
}

void MainWindow::EditNote(const std::string& id) {
    Annotation* a = annStore_.find(id);
    if (!a) return;
    std::wstring name = a->text, desc = a->description;  // pre-fill both fields
    int row = ResolveAnchor(a->anchor);
    if (!PromptNote(hinst_, hwnd_, theme_, L"Edit note", NoteContext(row), name, desc)) return;
    a = annStore_.find(id);  // the modal loop pumped messages: re-find (a sweep may have run)
    if (!a) return;
    if (name.empty()) { name = desc; desc.clear(); }
    if (name.empty()) return;
    a->text = name;
    a->description = desc;
    annStore_.saveOne(*a);
    RefreshNotesTab();
    if (status_) status_->setText(L"Note updated");
}

void MainWindow::ShowNoteMenu(const std::string& id, int screenX, int screenY) {
    if (!annStore_.find(id)) return;
    enum { C_GOTO = 1, C_EDIT, C_REMOVE };
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, C_GOTO, L"Go to line");
    AppendMenuW(m, MF_STRING, C_EDIT, L"Edit note…");
    AppendMenuW(m, MF_STRING, C_REMOVE, L"Remove note");
    int cmd = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, screenX, screenY, 0, hwnd_,
                                  nullptr);
    DestroyMenu(m);
    if (cmd == C_EDIT) {
        EditNote(id);
    } else if (cmd == C_REMOVE) {
        RemoveNote(id);
    } else if (cmd == C_GOTO) {
        Annotation* a = annStore_.find(id);
        if (a && view_) {
            int row = ResolveAnchor(a->anchor);
            if (row >= 0) { view_->GoToVisibleRow(row); lastMatchRow_ = row; }
        }
    }
}

void MainWindow::RemoveNote(const std::string& id) {
    if (id.empty()) return;
    annStore_.remove(id);
    RebuildAnnotationIndex();  // drops the marker + refreshes the Notes tab
    if (status_) status_->setText(L"Note removed");
}

void MainWindow::RefreshNotesTab() {
    if (!results_) return;
    results_->clearNotes();
    // List only notes that belong to a currently-loaded source, so the tab stays
    // relevant (a support machine accumulates notes across many closed cases) and
    // every listed note resolves to a real line. Orphaned notes stay on disk until
    // the grace-period sweep removes them.
    const auto& srcs = model_.sources();
    const auto& items = annStore_.items();
    for (size_t i = 0; i < items.size(); ++i) {
        const Annotation& a = items[i];
        std::string want = ToUtf8(a.anchor.srcPath);
        bool loaded = false;
        for (const auto& s : srcs)
            if (s.path == want) { loaded = true; break; }
        if (!loaded) continue;
        std::wstring row = std::to_wstring(a.anchor.srcLineNo) + L":  " + NoteLabel(a);
        results_->addNote(row, (int)i);
    }
}

void MainWindow::AddBookmark() {
    if (sources_.empty()) {
        if (status_) status_->setText(L"Nothing to bookmark — open a log first");
        return;
    }
    Bookmark b;
    for (const SourceFile& sf : sources_) {
        BmSource s;
        s.path = sf.path;
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(sf.path.c_str(), GetFileExInfoStandard, &fa)) {
            s.size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
            s.mtime = ((long long)fa.ftLastWriteTime.dwHighDateTime << 32) |
                      fa.ftLastWriteTime.dwLowDateTime;
        }
        b.sources.push_back(std::move(s));
    }

    int top = view_ ? view_->topRow() : 0;
    b.top = CaptureAnchor(top, 0);

    if (view_) {
        int aR, aC, bR, bC;
        if (view_->GetSelection(aR, aC, bR, bC)) {
            b.hasSelection = true;
            b.selA = CaptureAnchor(aR, aC);
            b.selB = CaptureAnchor(bR, bC);
        }
    }

    if (toolbar_) {
        b.searchTerm = toolbar_->text();
        b.searchMode = toolbar_->mode();
        b.searchCase = toolbar_->caseSensitive();
    }

    // Store the *unchecked* sets (empty == everything visible, the common case).
    for (const auto& s : model_.sources())
        if (!s.visible) b.hiddenSources.push_back(s.path);
    for (const auto& t : model_.threads())
        if (!t.visible) b.hiddenThreads.push_back(t.name);
    for (const auto& st : model_.styleList())
        if (!st.visible) b.hiddenTags.push_back(st.name);

    // Default the name to the top visible line's timestamp; prompt for name+desc.
    std::wstring name, desc;
    if (top >= 0 && top < (int)model_.visible().size())
        name = draw::Widen(model_.ts(model_.line(model_.visible()[top])));
    if (name.empty()) name = L"Bookmark";
    if (!PromptBookmark(hinst_, hwnd_, theme_, L"Add bookmark", name, desc)) return;
    b.name = name;
    b.description = desc;
    b.avail = BmAvail::Green;  // every source was just loaded

    JoinBmThread();
    bmStore_.add(std::move(b));
    RefreshBookmarkTab();
    if (results_) results_->setActiveTab(2);
    if (status_) status_->setText(L"Bookmark added");
}

void MainWindow::EditBookmark(int index) {
    auto& items = bmStore_.items();
    if (index < 0 || index >= (int)items.size()) return;
    std::wstring name = items[index].name, desc = items[index].description;
    if (!PromptBookmark(hinst_, hwnd_, theme_, L"Edit bookmark", name, desc)) return;
    JoinBmThread();
    items[index].name = name;
    items[index].description = desc;
    bmStore_.saveOne(items[index]);
    RefreshBookmarkTab();
}

void MainWindow::RestoreBookmark(const Bookmark& bIn, bool newInstance) {
    Bookmark b = bIn;  // copy: reloading mutates the store vector

    // Which source files still exist?
    std::vector<std::wstring> avail;
    for (const BmSource& s : b.sources) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(s.path.c_str(), GetFileExInfoStandard, &fa) &&
            !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            avail.push_back(s.path);
    }
    if (avail.empty()) {
        if (status_) status_->setText(L"Cannot restore: all source files are missing");
        return;
    }

    if (newInstance) {
        // Ctrl+restore: open a fresh LogView window with the same logs + search.
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring params;
        for (const std::wstring& p : avail) params += L"\"" + p + L"\" ";
        if (!b.searchTerm.empty()) {
            params += L"/find \"" + draw::Widen(b.searchTerm) + L"\"";
            if (b.searchMode == SearchMode::Glob) params += L" /glob";
            if (b.searchCase) params += L" /case";
        }
        ShellExecuteW(hwnd_, L"open", exe, params.c_str(), nullptr, SW_SHOWNORMAL);
        return;
    }

    OpenMerged(avail);  // replaces the current view (clears filters + search)

    // Re-apply filters from the stored unchecked-name lists.
    auto contains = [](const std::vector<std::string>& v, const std::string& s) {
        return std::find(v.begin(), v.end(), s) != v.end();
    };
    for (uint32_t i = 0; i < model_.sources().size(); ++i)
        model_.setSourceVisible(i, !contains(b.hiddenSources, model_.sources()[i].path));
    for (uint32_t i = 0; i < model_.threads().size(); ++i)
        model_.setThreadVisible(i, !contains(b.hiddenThreads, model_.threads()[i].name));
    for (uint16_t i = 0; i < (uint16_t)model_.styleList().size(); ++i)
        model_.setStyleVisible(i, !contains(b.hiddenTags, model_.styleList()[i].name));
    model_.applyFilter();
    if (panel_) panel_->Refresh();
    if (view_) view_->OnVisibleChanged();
    MarkAnalyticsChanged();  // restored source visibility gates the chart too

    // Search (also repopulates the line-matches tab).
    if (!b.searchTerm.empty())
        SetSearchAndFindAll(b.searchTerm, b.searchMode, b.searchCase);
    else if (toolbar_) {
        toolbar_->setSearch(std::string(), b.searchMode, b.searchCase);
        if (results_) results_->clearLines();
    }

    // Selection, then scroll (so the bookmarked top line ends up at the top).
    if (b.hasSelection && view_) {
        int aR = ResolveAnchor(b.selA), bR = ResolveAnchor(b.selB);
        if (aR >= 0 && bR >= 0) view_->SetSelection(aR, b.selA.col, bR, b.selB.col);
    }
    int topRow = ResolveAnchor(b.top);
    if (topRow >= 0 && view_) view_->ScrollToTopRow(topRow);

    if (status_) {
        if (avail.size() < b.sources.size())
            status_->setText(L"Bookmark restored (" +
                             std::to_wstring(b.sources.size() - avail.size()) +
                             L" source(s) missing)");
        else
            status_->setText(L"Bookmark restored");
    }
}

}  // namespace lv
