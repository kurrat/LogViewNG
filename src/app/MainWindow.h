// Top-level application window: menu, theming, file loading, and hosting the
// LogView canvas, the left filter panel, the top search bar, and the bottom
// search-results list.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include "analysis/Anomaly.h"
#include "analysis/Operations.h"
#include "app/CommandPalette.h"
#include "app/AboutBox.h"
#include "app/Annotations.h"
#include "app/Bookmarks.h"
#include "app/Extract.h"
#include "app/FilterPanel.h"
#include "app/GoToBar.h"
#include "app/QueryBar.h"
#include "app/ResultsView.h"
#include "app/SourcePicker.h"
#include "app/StatusBar.h"
#include "app/Toolbar.h"
#include "model/Drain.h"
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
    // Called from startup when no file was passed: if the auto-load preference is
    // on and folders are configured, load the latest logs around now and tail.
    void MaybeAutoLoadOnStartup();
    // Force a "load logs around now" (newest-per-family merged + tail), ignoring the
    // auto-load preference. Public so the entry point can honour the --now switch.
    void LoadLogsAroundNow();
    // Seed the search field with a term/mode and list its matches (find-all).
    // Used at startup when a search term is passed on the command line.
    void SetSearchAndFindAll(const std::string& term, SearchMode mode, bool caseSensitive);
    // Load all paths as merged sources (replaces the current view). Public so the
    // entry point can open a multi-source bookmark in a fresh window.
    void OpenMerged(const std::vector<std::wstring>& paths);

    HWND hwnd() const { return hwnd_; }
    HACCEL accel() const { return accel_; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);
    // Horizontal splitter between the canvas and the results panel (drag to resize
    // the results height; the height persists in HKCU).
    static LRESULT CALLBACK SplitterProc(HWND, UINT, WPARAM, LPARAM);
    void SaveResultsHeight();
    void SaveResultsWidth();
    void SaveResultsDock();
    void SaveResultsCollapsed();
    // Vertical splitter between the filter panel and the canvas (drag to resize
    // the panel width; the width persists in HKCU).
    static LRESULT CALLBACK VSplitterProc(HWND, UINT, WPARAM, LPARAM);
    void SavePanelWidth();

    void OnCommand(int id, int code, HWND ctl);
    void OnOpen();
    void OnSaveAs(bool html);
    void LayoutChildren();
    void ShowOverflowMenu(int screenX, int screenY);  // ⋯ toolbar menu
    void ShowSearchMenu(int screenX, int screenY);    // search-favourites dropdown
    void ShowZoomMenu(int screenX, int screenY);      // zoom-presets dropdown
    void SaveFavourites();

    // Optional persistence of the window position/size (＋ maximized state) across
    // runs; toggled from the ⋯ menu. Restore is applied during Create.
    int RestoreWindowPlacement();  // -> show command for ShowWindow (0 = use default)
    void SaveWindowPlacement();

    void ApplyTheme(bool dark);
    void SetDarkTitleBar(bool dark);
    bool LoadThemePref();
    void SaveThemePref(bool dark);

    void BuildSearcher();
    void OnFind(bool forward);
    void OnFindAll();
    // Toolbar filter button: restrict the visible set to lines matching the
    // current search (works with follow-tail — new matching lines keep
    // appearing). Click again to show everything. ApplySearchFilter (re)applies
    // unconditionally (the query builder's "Filter view" uses it directly).
    void OnToggleSearchFilter();
    void ApplySearchFilter();
    void ClearSearchFilter();
    // Advanced query builder band under the toolbar (toolbar button toggles it).
    void ToggleQueryBuilder();
    std::wstring PlainPreview(std::string_view msg) const;

    // Find-all runs on a worker thread (see FindAllWorker) so a slow scan over
    // many/large loaded logs can't freeze the UI, mirroring find-in-files.
    // StartFindAll snapshots the visible rows' text on the UI thread — the only
    // point the model is guaranteed not to be mutated by a concurrent follow-tail
    // append — so the worker never touches the live LogModel.
    void StartFindAll();
    struct FindAllResult {
        std::vector<uint32_t> rows;      // matched indices into msgs/lineNos
        std::vector<std::string> msgs;   // snapshot of every visible row's raw message
        std::vector<uint32_t> lineNos;   // parallel: each row's source line number
        std::vector<std::string> tss;    // parallel: display timestamp text
        std::vector<uint64_t> keys;      // parallel: tsKey (chronological result order)
        std::vector<std::string> threads, tags;  // parallel, only for thread/tag queries
        uint64_t gen = 0;                // model_.generation() when the snapshot was taken
        bool aborted = false;
    };
    void FindAllWorker(FindAllResult snap, Searcher s);

    void OnDropFiles(HDROP hdrop);
    void OnFindInFiles();    // scans the current file's folder (or prompts if none)
    void OnFindInFolder();   // always prompts for a folder
    void StartScan(const std::wstring& folder);
    std::wstring PickFolder();
    void ScanWorker(std::wstring root, Searcher s);

    // Multi-source merge.
    bool ReadSource(const std::wstring& path, std::string& data, bool& fromZip);
    void AddSourceFromData(const std::wstring& path, std::string& data, bool fromZip);
    // Append a file as a new source. `related` marks it as merged in by a
    // related-logs scan: such sources never widen the RelatedWindow anchor, so
    // repeated Complete/Add can't chain outward (A→B→C…) beyond the span of the
    // originally-opened logs.
    void MergeFile(const std::wstring& path, bool related = false);
    void OnMergeLogs();                         // prompt + merge (multi-select)
    void RefreshAfterModelChange();             // panel/view/toolbar/status/title
    void UpdateChromeCounts();                  // toolbar file label + status info + title

    // Tail rotation monitor: while following, watch the loaded sources' folders
    // for new logs of the same family and add them as sources when they appear.
    void SnapshotTailFiles();         // record same-family files present at tail start
    void CheckForNewSourceFiles();    // add any same-family log that has since appeared
    void AddTailSource(const std::wstring& path);  // merge a rotated log, keep tail position

    // Configured log folders + "load around now" (chronological merge of the
    // currently-active log of each family in each folder, then follow-tail).
    void LoadConfig();        // read folders + auto-load pref (seed on first run)
    void SaveLogFolders();
    bool EnsureLogFolders();  // detect/prompt so logFolders_ is non-empty (or false)
    void OnLoadAroundNow();   // gather newest-per-family + open merged + tail
    void OnCompleteWithRelated();  // merge configured logs overlapping the loaded range
    void OnAddSources();           // SOURCES "+ Add": pick overlapping logs to merge
    void StartFollowAtBottom();  // ensure follow is on and jump to the latest line

    // Related-log time-range scan (Complete-with-related / Add-sources / Load-
    // around-time). The work — enumerating the configured folders and parsing each
    // candidate's head+tail for its time span — can stall on a slow/network share,
    // so it runs on relThread_ and the result is posted back (WM_APP_RELATED) and
    // dispatched by action; the UI thread never blocks (no "not responding" ghost).
    enum class RelatedAction { Complete, AddSources, LoadAround };
    struct RelatedParams {
        RelatedAction action = RelatedAction::Complete;
        std::vector<std::wstring> folders;
        uint64_t lo = 0, hi = 0;
        std::set<std::wstring> loaded;  // already-loaded paths to skip (empty = none)
        bool buildItems = false;        // AddSources: build picker labels on the worker
        std::wstring gotoText;          // LoadAround: time to scroll to after opening
    };
    struct RelatedScan {                // posted back to the UI thread when done
        RelatedAction action = RelatedAction::Complete;
        std::vector<std::wstring> picks;
        std::vector<SourcePicker::Item> items;
        std::wstring gotoText;
        bool streamed = false;          // AddSources: hits already went to the picker one by one
    };
    // Compute the loaded view's [lo,hi] tsKey window (±slop) + the set of already-
    // loaded paths; false if the model has no plausibly-dated lines. Sources merged
    // in by a related scan don't count toward the window (see MergeFile).
    bool RelatedWindow(uint64_t& lo, uint64_t& hi, std::set<std::wstring>& loaded);
    void StartRelatedScan(RelatedParams p);     // kick off the worker (sets busy)
    void RelatedScanWorker(RelatedParams p);    // worker body: enumerate + overlap
    void OnRelatedScanDone(const RelatedScan& r);  // UI continuation per action

    // Go to time (popup): scroll the loaded view to a time, or load a ± window.
    void ShowGoTo(int screenX, int screenY);
    void GoToTime(const std::wstring& text);
    void LoadAroundTime(const std::wstring& text, int windowMin);

    void ToggleFollow();
    void PollTail();

    // Detail tab: render the double-clicked visible row (meta header + pretty-
    // printed/wrapped message) into the bottom panel. ShowDetail also switches to
    // the tab and expands the panel; RenderDetail just rebuilds the content (used
    // on theme switch so the baked-in syntax colors follow light/dark).
    void ShowDetail(int visRow);
    void RenderDetail();

    // Bookmarks (troubleshooting snapshots). Capture records the loaded sources +
    // scroll/selection/search/filters; restore re-loads and re-applies them.
    void AddBookmark();
    void RestoreBookmark(const Bookmark& b, bool newInstance);
    void EditBookmark(int index);
    void RefreshBookmarkTab();              // repopulate the Bookmarks list from the store
    void StartBookmarkAvailabilityScan();   // (re)check source files on a worker
    void JoinBmThread();                    // join the availability worker if running
    // Capture/resolve a line by identity (path+lineNo+tsKey) <-> visible-set row.
    BmAnchor CaptureAnchor(int visRow, int col) const;
    int ResolveAnchor(const BmAnchor& a) const;  // -> visible row (-1 if none)

    // Per-line annotations (free-text notes). Add/Edit/Remove are reached from the
    // canvas right-click menu; RebuildAnnotationIndex re-resolves every note's
    // stored source path to the loaded source ids so the canvas can mark the rows.
    void ShowLineMenu(int visRow, int screenX, int screenY);
    void ShowNoteMenu(const std::string& id, int screenX, int screenY);  // Notes-tab right-click
    void AddNote(int visRow);
    void EditNote(const std::string& id);
    std::wstring NoteContext(int visRow) const;  // dialog strip: which line the note is on
    void RemoveNote(const std::string& id);
    void RefreshNotesTab();              // repopulate the Notes list from the store
    void RebuildAnnotationIndex();       // (re)resolve notes -> annotatedKeys_ + canvas
    const Annotation* AnnotationForRow(int visRow) const;  // note on this line, or null

    // Analytics tabs (Log Activity + Tags + Top messages + Anomalies): each
    // Rebuild* scans every parsed line, so MarkAnalyticsChanged defers them via
    // dirty flags and rebuilds only the tab that's actually showing (others
    // catch up when opened).
    void RebuildActivity();
    void RebuildTagChart();
    void RebuildTopList();
    void MarkAnalyticsChanged();
    void OnTagChartClick(int styleId);  // Tags-tab bar clicked: solo/restore the tag filter
    void OnTopPick(int32_t cluster);    // Top-messages row clicked: list its lines
    void EnsureTemplates();             // classify lines added since the last Drain pass
    void ToggleMuteTemplate(int32_t cluster);  // (un)fold this template in the canvas
    void ApplyPersistedMutes();  // mute clusters matching a remembered template pattern
    void SaveMutePatterns();
    void ForgetMutedTemplates();  // ⋯ menu: drop every remembered mute
    void ShowTopMenu(int32_t cluster, int screenX, int screenY);  // Top-messages row right-click

    // Anomalies tab (analysis/Anomaly.h detectors over the *visible* set — so
    // the existing filters scope the analysis, unlike the other analytics tabs).
    // MarkAnomaliesChanged is the extra dirty hook for visible-set changes that
    // don't go through MarkAnalyticsChanged (text filter, tag solo).
    void RebuildAnomalies();
    void MarkAnomaliesChanged();
    void OnAnomalyPick(int index);      // findings row clicked: jump the canvas
    void ShowAnomalyMenu(int index, int screenX, int screenY);  // row right-click

    // Operations tab (analysis/Operations.h: start/end spans + unit tests over
    // the visible set, same scope as Anomalies). Types expand into instances;
    // the expand state is kept by type label across rebuilds.
    OpsResult DetectOps(const AnomalyInput& in);  // run the detection (templates must be mined)
    void RebuildOps();
    void RenderOpsRows(bool keepScroll);
    void OnOpsPick(int index);
    void ShowOpsMenu(int index, int screenX, int screenY);

    // Recent files / source sets (⋯ → Recent; HKCU RecentFiles, '|'-joined paths).
    void NoteRecent();
    void OpenRecent(size_t index);
    // Follow-tail alerts: flash / notify on new error or favourite-match lines.
    void CheckAlerts(size_t fromLine);
    void ShowToast(const std::wstring& title, const std::wstring& text);
    void RemoveTray();
    void JumpToLine(uint32_t lineIdx);  // scroll the canvas to a model line if visible
    // Analysis report (HTML) of the visible view: overview, anomalies, operations, top, tags.
    void ExportReport();
    // Command palette (Ctrl+Shift+P).
    void ShowPalette();

    // Data extraction (Extract tab): named fields pulled from each line's inner
    // payload, shown as extra canvas columns. Fields + presets persist in HKCU.
    void ApplyExtractFields(bool save);  // recompile rules + push columns + refresh tab
    void RefreshExtractTab();
    void SaveExtractFields();
    void LoadExtractFields();
    void AddExtractField();
    void EditExtractField(int index);
    void ShowExtractPresetMenu(int screenX, int screenY);
    void SaveExtractPreset();
    std::wstring ExtractCell(uint32_t lineIdx, size_t field);  // cached per line/field

    HWND hwnd_ = nullptr;
    HINSTANCE hinst_ = nullptr;
    HACCEL accel_ = nullptr;
    int dpi_ = 96;                                // window's monitor DPI (PerMonitorV2)
    int S(int v) const { return MulDiv(v, dpi_, 96); }  // scale a 96-dpi px constant

    Theme theme_;
    LogModel model_;
    Tokenizer tok_;
    std::unique_ptr<LogView> view_;
    std::unique_ptr<FilterPanel> panel_;
    std::unique_ptr<Toolbar> toolbar_;
    std::unique_ptr<QueryBar> queryBar_;
    bool queryVisible_ = false;  // query-builder band shown under the toolbar
    std::unique_ptr<GoToBar> goto_;
    std::unique_ptr<SourcePicker> picker_;
    std::unique_ptr<AboutBox> about_;  // About + EULA overlay (⋯ menu)
    std::unique_ptr<ResultsView> results_;
    std::unique_ptr<StatusBar> status_;
    bool copyMeta_ = false;       // prepend line#/thread/timestamp when copying
    bool compactCols_ = false;    // shrink thread column + show time-of-day only
    bool resultsCollapsed_ = false;
    int detailRow_ = -1;          // visible row currently shown in the Detail tab (-1 = none)
    bool activityDirty_ = true;   // Log Activity chart is stale (rebuilt when shown)
    bool tagChartDirty_ = true;   // Tags chart is stale (rebuilt when shown)
    bool topDirty_ = true;        // Top-messages list is stale (rebuilt when shown)
    bool anomaliesDirty_ = true;  // Anomalies list is stale (rebuilt when shown)
    bool opsDirty_ = true;        // Operations list is stale (rebuilt when shown)
    int deltaMode_ = 0;           // time-delta column (HKCU DeltaColumn): 0 off, 1 prev line, 2 prev same thread
    std::vector<std::wstring> recent_;  // MRU entries, '|'-joined source paths
    bool suppressRecent_ = false;       // OpenMerged: record the set once at the end
    bool alertErrors_ = false;    // HKCU AlertErrors: alert on new error lines while following
    bool alertFavs_ = false;      // HKCU AlertFavourites: … and on search-favourite matches
    bool alertToast_ = false;     // HKCU AlertToast: Windows notification, not just a taskbar flash
    unsigned long long lastAlertTick_ = 0;
    uint32_t alertLine_ = UINT32_MAX;  // model line of the last alert (notification click jumps there)
    bool trayAdded_ = false;
    std::unique_ptr<CommandPalette> palette_;
    OpsResult ops_;               // Operations tab data
    uint64_t opsGen_ = 0;         // model generation ops_ was computed against
    std::set<std::string> opsExpanded_;  // expanded type labels
    struct OpsRowRef { int type = -1; int span = -1; };  // span -1 = type row
    std::vector<OpsRowRef> opsRows_;     // parallel to the tab's rows

    // Anomalies: the findings behind the tab's rows (parallel by index) and the
    // model generation they were computed against (a changed generation means
    // the visible set was rebuilt since — re-detect before trusting anchors).
    std::vector<AnomalyFinding> anomFindings_;
    uint64_t anomGen_ = 0;

    // Top messages: Drain template miner + the per-line cluster id it assigned.
    // Drain is online, so EnsureTemplates feeds only lines added since the last
    // pass (follow-tail stays cheap); LoadFile resets all three with the model
    // (cluster ids — and thus mutes — are only stable within one loaded set).
    Drain drain_;
    std::vector<int32_t> lineTpl_;  // parallel to model_.line(i)
    std::set<int32_t> mutedTpl_;    // muted templates: the canvas folds their runs
    // Mutes persist by template *text* (HKCU MutedTemplates): reapplied to the
    // current clusters after every load/merge/tail growth (see
    // TemplateMatchesPattern). muteScanLines_ = lineTpl_.size() at the last
    // pass, so an unchanged model skips the rescan.
    std::vector<std::wstring> muteText_;              // as stored (UTF-16)
    std::vector<std::vector<std::string>> mutePats_;  // parallel, tokenized (UTF-8)
    size_t muteScanLines_ = 0;

    // Results panel: dockable to the bottom (default) or the right edge. The same
    // splitter window resizes it on whichever axis is active; height/width persist
    // separately so toggling keeps both sizes. All persisted in HKCU.
    HWND splitter_ = nullptr;
    bool resultsDockRight_ = false;  // false = bottom dock, true = right dock
    int resultsH_ = 160;          // bottom-dock expanded height in pixels
    int resultsW_ = 360;          // right-dock expanded width in pixels
    bool splitDragging_ = false;
    int splitDragY_ = 0;          // screen Y at drag start (bottom dock)
    int splitDragH_ = 0;          // resultsH_ at drag start (bottom dock)
    int splitDragX_ = 0;          // screen X at drag start (right dock)
    int splitDragW_ = 0;          // resultsW_ at drag start (right dock)

    // Filter-panel width (drag-resizable via the vertical splitter; persisted).
    HWND vsplitter_ = nullptr;
    int panelW_ = 0;              // current width in px (0 = use the DPI default)
    bool panelCollapsed_ = false; // panel folded to a narrow rail (persisted)
    bool vsplitDragging_ = false;
    int vsplitDragX_ = 0;         // screen X at drag start
    int vsplitDragW_ = 0;         // panelW_ at drag start

    Searcher searcher_;
    std::string lastQuery_;
    int lastMatchRow_ = -1;

    // Filter-by-search (toolbar funnel button). filterSearcher_ is a stable copy
    // of the searcher at the moment the filter was applied, referenced by the
    // model's text-filter lambda, so later edits to the search box don't
    // silently change what is filtered.
    bool searchFilterOn_ = false;
    Searcher filterSearcher_;

    // Loaded sources. The first is the primary (single-file) source; "Merge
    // logs…" appends more. Each keeps its own resumable parser + byte offset so
    // follow-tail can poll them independently.
    struct SourceFile {
        std::wstring path;
        std::unique_ptr<ILogParser> parser;
        unsigned long long parsedOffset = 0;  // bytes parsed so far
        bool fromZip = false;                 // can't follow-tail: a zip, a gzip, an event log
        int utf16 = 0;                        // the file's text: 0 UTF-8, 1 UTF-16 LE, 2 UTF-16 BE
        bool related = false;                 // added by a related-logs scan (no window anchor)
        uint32_t sourceId = 0;
    };
    std::vector<SourceFile> sources_;
    // What ReadSource found, for the AddSourceFromData that follows it.
    unsigned long long lastReadSize_ = 0;  // the file's size on disk
    int lastReadUtf16_ = 0;
    bool following_ = false;
    bool followSuspended_ = false;  // follow auto-dropped by scrolling away; scrolling
                                    // back to the bottom re-engages it

    // Rotation monitor (active while following): files (lowercased full paths)
    // already present when tailing began, so only later-appearing logs are added.
    std::set<std::wstring> tailKnownFiles_;
    unsigned long long lastMonitorTick_ = 0;  // throttles the folder scan

    // Auto-load / log-folder configuration (persisted in HKCU).
    std::vector<std::wstring> logFolders_;
    bool autoLoadNow_ = false;
    bool saveWinPos_ = false;  // persist/restore window placement across runs

    // Search favourites (persisted in HKCU; seeded with warning/error/exception).
    std::vector<std::wstring> favourites_;

    // Find-in-files results + worker. resultFiles_/resultCounts_ are kept parallel
    // and sorted by path so the list reads alphabetically regardless of scan order.
    std::vector<std::wstring> resultFiles_;
    std::vector<int> resultCounts_;
    bool fileSortByHits_ = false;  // Files tab order: path (default) or hit count; HKCU FileResultsByHits
    bool scanZlf_ = true;          // find-in-files includes zipped .zlf logs; HKCU FindInFilesZlf
    void RebuildFileResults();  // repopulate the Files list from resultFiles_/resultCounts_
    void ExpandResultsIfCollapsed();  // auto-open the results panel for a find action
    std::thread scanThread_;
    std::atomic<bool> scanAbort_{false};
    bool scanning_ = false;

    // Find-all worker (see StartFindAll/FindAllWorker).
    std::thread findAllThread_;
    std::atomic<bool> findAllAbort_{false};
    bool findAllScanning_ = false;

    // Related-log time-range scan worker (see RelatedScanWorker).
    std::thread relThread_;
    std::atomic<bool> relAbort_{false};
    bool relScanning_ = false;
    bool relPickerShown_ = false;  // this scan already opened the picker (first hit)
    size_t relHits_ = 0;           // overlapping logs found so far (status counter)

    // Bookmarks store + the background source-availability worker.
    BookmarkStore bmStore_;
    std::thread bmThread_;

    // Per-line annotations: the on-disk store + the resolved set of annotated
    // lines (key = uint64_t(srcFileId)<<32 | srcLineNo) handed to the canvas.
    AnnotationStore annStore_;
    std::thread noteThread_;          // startup orphan-sweep probe (WM_APP_NOTESWEEP)
    int noteGraceDays_ = 14;          // HKCU NoteGraceDays; 0 = never delete orphaned notes
    std::unordered_set<uint64_t> annotatedKeys_;

    // Data extraction: the defined fields, their compiled rules, and a lazy
    // per-(line, field) value cache the canvas provider reads through.
    std::vector<ExtractField> extractFields_;
    std::vector<FieldExtractor> extractors_;
    std::vector<std::wstring> extractCache_;
    std::vector<uint8_t> extractCacheOk_;
};

}  // namespace lv
