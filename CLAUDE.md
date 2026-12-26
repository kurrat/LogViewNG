# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

LogView ("LogViewNG") is a fast, standalone **Windows desktop log viewer**. It opens
instrument log files (Pegasus, EVOware, FluentControl, Director/FlowPilot) that carry
inline markup tags, renders them with colors/styles on a GPU
canvas, and provides thread/tag filtering, a regex+glob search engine (incl. find-in-files),
follow-tail, copy-with-formatting, and a light/dark theme.

This is a **ground-up rewrite** ("LogView NG") of a legacy Borland/Embarcadero C++Builder
(VCL) app that could no longer be maintained. The legacy sources have been removed; all
current code lives under **`src/`**.
The core (everything in `src/` that needs no window) has **unit tests**: `lv_tests`, from
`tests/unit/` (doctest, one header in `third_party/doctest/`). The GUI has none. `lv_probe` is a
headless harness, and `tests/run_tests.py` runs `lv_tests` and drives `lv_probe` and `lv_report`
over made-up logs of every format (below).
`lv_report` is a second console tool: a headless log overview (CLI + stdio MCP server for
Claude Code) built from the same core.

## Building

**Toolchain:** MSYS2 **MinGW-w64 / UCRT64** (GCC) at `C:\msys64\ucrt64\bin`, CMake + Ninja.
C++23. The `.exe` is statically linked (no MSYS2 DLLs) and depends only on system DLLs.

```sh
# From the harness bash shell:
export PATH="/c/msys64/ucrt64/bin:$PATH"
cmake --preset mingw-x64
cmake --build build/mingw-x64 --target LogView     # -> build/mingw-x64/bin/LogView.exe
cmake --build build/mingw-x64 --target lv_probe lv_report lv_tests
```

- `build_gcc.bat` builds all exes and copies `lv_report.exe` to `build\mcp\` (the copy
  the MCP server runs, so a running server never locks the link output; a running copy there is
  renamed to `lv_report.old*.exe`, reconnect with `/mcp` to get the new one). From the harness, run
  it through the **PowerShell** tool (`cmd /c "D:\Projects\LogView\build_gcc.bat"`); via
  `cmd.exe /c` from the bash shell it only prints the banner.
- MinGW entry point is `wWinMain`, which needs the `-municode` link flag (already in
  `CMakeLists.txt`); without it linking fails with "undefined reference to WinMain".
- Verify standalone: `objdump -p build/mingw-x64/bin/LogView.exe | grep "DLL Name"` should
  list only system DLLs + `api-ms-win-crt-*` (no libstdc++/libgcc).

## Architecture

UI is **native Win32 + Direct2D/DirectWrite** (the log canvas) with all chrome **owner-drawn
with GDI** so light/dark stay cohesive. No third-party GUI framework, no `DataStore` (the
legacy collection lib) — just the STL. Layout under `src/`:

- **`main.cpp`** — `wWinMain`, message pump, opens a file passed on the command line.
- **`app/MainWindow.*`** — top-level window: hosts the toolbar, filter panel, canvas, results
  view, status bar; owns file loading, search wiring, follow-tail, theme, and the `⋯` overflow
  menu. **There is no menu bar** — everything is on the toolbar or its overflow popup. Holds the
  `sources_` vector (one resumable parser + byte offset per merged file) and the **log-folder
  config**: `LogFolders` (REG_MULTI_SZ, auto-detected on first run) + `AutoLoadNow`. *Load logs
  around now* groups each configured folder's files by **family** (`FamilyKey` strips the
  trailing date/sequence token, so `Pegasus_…`/`Audit_…`/`DataStore_…`/`Thread_…` are distinct),
  loads the newest file of each family as a merged source, and tails. With `AutoLoadNow` on and
  no file argument, startup does this automatically (`MaybeAutoLoadOnStartup`). **Rotation
  monitor:** while following, `PollTail` (throttled ~2 s) calls `CheckForNewSourceFiles` to watch
  the loaded sources' folders for *new* same-family logs and `AddTailSource`s them as they appear
  (`SnapshotTailFiles` records the baseline at tail start so only later arrivals are added).
- **`app/Toolbar.*`** — owner-drawn toolbar: logo + file name, search field (borderless child
  EDIT + `.*`/`Aa` chips), and icon buttons (find-all, find-in-files, **go-to-time (clock)**,
  follow, light/dark, overflow) using **Segoe MDL2 Assets** glyphs, with hover tooltips. New
  glyph constants use a `\uXXXX` escape (the Write/Edit tools mangle literal PUA chars). A **▾
  dropdown on the left of the search field** (`onSearchMenu`) opens the **search favourites** menu
  (default *warning/error/exception*, stored in `HKCU…\SearchFavourites`): picking one runs
  find-all; Add/Remove curate the list from the current term.
- **`app/QueryBar.*`** — the **advanced-search builder**: a band docked under the toolbar
  (toolbar button toggles it). Rows of conditions (op chip *contains/regex/glob*, or the field
  ops *thread/tag* — a comma-separated glob list tested against the thread name / any tag name,
  `QueryOp::Thread/Tag`, evaluated via `Searcher::matchesLine` / `LineFields`; raw-text scans
  like find-in-files skip them — + NOT + text + Aa), combined ALL/ANY; runs through the same
  `Searcher` (see `setAdvanced`) so Find / Find-all / Find-in-files / **Filter view** all honor it; named presets in `HKCU…\QueryPresets`.
  The toolbar also gained a **funnel (filter) button**: `MainWindow::ApplySearchFilter` snapshots
  the searcher into `LogModel::setTextFilter`, so the visible set shows only matching lines and
  follow-tail keeps appending matches live (`filterNewLines` applies the predicate too;
  `setTextFilter` takes a `LogLine` predicate so thread/tag conditions work there). The find-all
  worker snapshot carries thread/tag names only when `Searcher::usesFields()`.
- **`app/Extract.*`** — **data-extraction** rules (Extract tab in the results panel): named
  fields (`Element`, `Element@attr`, `@attr`, `re:pattern` — first capture group) compiled by
  `FieldExtractor` and rendered by the canvas as **right-pinned, drag-resizable columns** with a
  header band (`LogView::SetExtractColumns` + the `extractValue` provider; MainWindow caches
  values per line/field). Current fields persist in `HKCU…\ExtractFields`, named presets in
  `ExtractPresets`.
- **`app/GoToBar.*`** — owner-drawn *go to time* popup (clock button / Ctrl+G): time field +
  now/-5m/-1h/start/end chips + a ± window; `onGo` scrolls the view to a time, `onLoad` pulls a
  ± window of logs from the configured folders. **`app/SourcePicker.*`** — owner-drawn checklist
  popup behind the SOURCES `＋ Add` action (overlapping candidate logs to merge). The related
  scan (`RelatedScanWorker`) streams: `WM_APP_RELPROGRESS` drives a "N of M checked, K overlap"
  status (and a counter in the picker title), and for Add-sources each hit arrives as
  `WM_APP_RELITEM` — the picker opens on the first one and `Add`s the rest, sorted by path.
  **Notes** (`app/Annotations.*`, per-line notes) use a dedicated `PromptNote` dialog in
  `app/BookmarkDialog.*` (title + multi-line details + a dim "pinned to line …" strip; Ctrl+Enter
  saves); adding one switches to the Notes tab unless the results panel is collapsed. The
  startup orphan sweep is split so the slow part runs off the UI thread: `ProbeSources` stats
  the notes' source paths on `noteThread_`, `ApplyPresence` (UI, `WM_APP_NOTESWEEP`) stamps /
  deletes; the grace period is `⋯ → Notes whose log was deleted` (`NoteGraceDays`, default 14,
  0 = never).
- **`app/FilterPanel.*`** — owner-drawn side panel, **collapsible to a narrow rail** (chevron in
  its FILTERS top strip; state persists as `PanelCollapsed`, layout in `MainWindow`
  `LayoutChildren`). The canvas right-click menu offers *Hide thread / Show only thread / Hide
  source* for the clicked line (`MainWindow::ShowLineMenu`), mirroring the panel checkboxes,
  plus *Find similar lines* (lists the line's Drain-template siblings in Line matches) and
  *Mute lines like this* (folds the template's runs — see `app/TopView.*`).
  Three indexed sections (`SEC_SOURCES`,
  `SEC_THREADS`, `SEC_TAGS`): **SOURCES** sits compact at the top (shown whenever ≥1 log is open
  so its **＋ Add** action is reachable; hidden only when nothing is loaded), **THREADS** scrolls
  in the middle, **TAGS** is pinned to the bottom; each has its own
  scrollbar. Custom check rows with a per-source/per-tag color swatch and counts; All/None/Invert
  header actions.
- **`app/ResultsView.*`** — collapsible results area: Files / Line-matches / Bookmarks / Detail /
  Notes / Extract / Log Activity / Tags / Top-messages / Anomalies / Operations tabs (`kTabCount` = 11). When docked **right** and too narrow for the tab row, the tabs stack
  **vertically** under the buttons-only header (`tabsVertical()`/`bandHeight()`). Tabs sit over
  owner-drawn (`LBS_OWNERDRAWFIXED`) list boxes, plus a **Detail** tab backed by a read-only
  **RichEdit** (`MSFTEDIT_CLASS`, loaded via `Msftedit.dll`). **Note:** owner-drawn list boxes need
  `LBS_HASSTRINGS` or `LB_GETTEXT` returns garbage and rows draw blank. Line-match rows are
  sorted chronologically (stable sort on the snapshot's `tsKey`s) and their dim prefix carries
  the per-file line# **and the timestamp** (time-of-day only in compact-columns mode), built in
  the `WM_APP_FINDALLDONE` handler. Double-clicking a line in
  the canvas (`LogView::onShowDetail`) renders it in the Detail tab via `app/DetailRender.*`:
  `BuildDetailLines` returns styled `ExportLines` (a dim line#/thread/ts/source header + the
  message — XML pretty-printed with tag/attr/value syntax colors, else word-wrapped plain text),
  which `BuildRtf` turns into RTF that's streamed in (`EM_STREAMIN`). Colors come from `Theme`, so
  the dark toggle re-bakes the detail (`MainWindow::RenderDetail`).
- **`app/ActivityView.*`** — the **Log Activity** tab's GDI chart (the tab shown by default at
  startup): log lines per time bucket,
  one 2 px polyline per source in its `SourceColor` swatch hue over a recessive grid; legend on
  top, rate labels (lines/s or lines/min per the bucket width) left, wall-clock ticks below.
  A thin **severity strip** under the x-axis baseline mirrors the canvas minimap (amber =
  warning, red = error/exception in the bucket; classification shared via `model/Severity.h`),
  and the hover readout appends the bucket's warning/error counts.
  The **y axis is logarithmic by default** — `log10(1+count)`, so 0 stays on the baseline and a
  startup burst can't flatten the main run into invisibility — with decade gridlines; a `log`/
  `lin` chip at the legend row's right edge toggles back to linear (0 / 50% / 100% gridlines).
  `MainWindow::RebuildActivity` scans the parsed lines' `tsKey`s of the **checked** sources only
  (unchecked SOURCES drop out and the axis shrinks; thread/tag filters don't apply; keys
  failing `PlausibleTsKey` are skipped), picks a day-dividing bucket width capping the bucket
  count, and pushes per-source histograms via `setData`; a dirty flag (`MarkActivityChanged`)
  defers the rebuild until the tab is actually visible (incl. live follow-tail growth). Hover =
  crosshair + per-source counts for the bucket; click fires `onJumpToTime`, which scrolls the
  canvas to the first visible line at/after that time. A **`heatmap` chip** (left of log/lin,
  persisted as `ActivityHeatmap`) switches to a **time-of-day grid** from `ComputeHeatmap`
  (`analysis/Analytics.*`): calendar-day rows × 24 hours, folding to 7 weekday rows when the span
  exceeds 31 days; cell shade = count (log/lin), red/amber foot = errors/warnings, hover readout,
  click jumps to the cell's first line. `RebuildActivity` computes only the shown mode
  (`onModeChanged` rebuilds). lv_probe: `== heatmap check ==`.
- **`app/TagChartView.*`** — the **Tags** tab's GDI chart: one horizontal count bar per named
  style/tag in its FILTERS-panel swatch color (resolved by probing the tokenizer, dark-adapted
  via `Theme::AdaptFg`), with count + % of all counted lines and a trailing muted "(no tag)"
  context row. Bar length is **log-scaled by default** (lin/log chip, same affordance as the
  activity chart) so ERROR/WARNING slivers stay visible under a dominant DEBUG tag.
  `MainWindow::RebuildTagChart` counts lines per tag over the **checked sources** (thread/tag
  filters don't shrink counts — the current tag-filter state shows as **filled vs outlined**
  bars instead); `MarkAnalyticsChanged` shares the dirty-flag deferral with the activity tab.
  Clicking a bar solos that tag (`OnTagChartClick`: only it checked + `applyFilter`), clicking
  the soloed bar restores all tags; wheel scrolls when the tag list overflows.
- **`app/TopView.*`** — the **Top messages** tab: message templates mined by **`model/Drain.*`**
  (classic Drain parse tree — token count → 2 masked prefix tokens → similarity-matched leaf
  clusters, ≥50% equal tokens to join, differing positions become `<*>`; digit-bearing tokens
  are pre-masked via `model/Signature.h`, the condense fold's rule). Ranked rows show the
  template (markup stripped via `PlainPreview`) over a subtle accent data bar (log/lin chip)
  with count + %. Drain is **online**: `MainWindow::RebuildTopList` keeps a per-line cluster-id
  vector (`lineTpl_`) and feeds only lines added since the last pass, so follow-tail stays
  cheap; `LoadFile` resets the miner with the model. Clicking a row fills the Line-matches tab
  with that template's visible lines (same line#+timestamp prefix as find-all) and jumps the
  canvas. All three analytics tabs share `MarkAnalyticsChanged`'s dirty-flag deferral.
  **Muting:** right-click a row (or a canvas line) → *Mute this template*: the canvas folds
  every adjacent run of ≥2 muted-template lines into a `▸ [muted] ×N` summary **even while the
  condense toggle is off** (`LogView::lineMuted` predicate + `MutesChanged`; `foldActive()` =
  condense OR mutes; `DisplayRow.period == 0` marks a muted fold). Muted rows read dimmed in
  the tab. Cluster ids reset with `LoadFile`, so mutes are **persisted by template text**
  (`HKCU…\MutedTemplates`, `muteText_`/`mutePats_`): `ApplyPersistedMutes` (after load/merge and
  tail growth) mutes the cluster(s) each pattern fits best — `BestPatternClusters` /
  `TemplateMatchScore` in `analysis/Analytics.*` (same token count, no conflicting literal, most
  agreeing literals; an identical template wins), so a pattern survives Drain generalizing a
  position to `<*>` without catching sibling templates. Unmute drops every matching pattern;
  `⋯ → Forget muted templates (N)` clears them all. lv_probe: `== persisted mute check ==`.
- **`app/AnomalyView.*`** — the **Anomalies** tab: ranked findings from
  **`analysis/Anomaly.*`** (roadmap #5 Phase A, self-baseline heuristics — see
  `todo/anomaly-and-diff-design.md`): **rare** templates (count ≪ the log's median template
  count), **silence gaps** (≫ the log's own gap distribution), **late first appearances**
  (template born in the last 10% of the run), and **run-length outliers** (a consecutive
  repeat ≫ the template's own typical run — stuck retry loops; needs ≥5 runs as baseline, so
  single-run progress spam never flags), and **rare errors** (`Kind::RareError`, red `error`
  chip: error templates — by the line's primary style, `AnomalyInput::severity` — seen ≤ 2× in
  the scope, chronological, ranked above the statistical kinds since a one-off error is the
  likeliest root cause; supersedes a plain *rare* row for the same template), and **thread
  stalls** (`Kind::ThreadGap`, orange `stall` chip — needs `AnomalyInput::thread`): one thread's
  longest silence beats its own gap distribution (Gap's rule), is ≥ 3× its next-longest *own*
  pause (pauses everyone shared don't count) and ≥ 20 other-thread lines were logged
  meanwhile; a trailing "went silent until the end" only counts for threads active over ≥ 25%
  of the run; silences overlapping another thread's candidate are a phase change and dropped.
  lv_probe checks it on synthetic input (`== stall detector (synthetic) ==`). **Slow spans**
  (`Kind::SlowSpan`, teal `slow` chip) come from `analysis/Operations.*` (`SlowSpanFindings`,
  merged in with `MergeFindings` by MainWindow / lv_report — not by `DetectAnomalies`). Each row = typed chip + description + dim reason +
  time column; click jumps the canvas (status bar explains why it was flagged), right-click on a
  template finding reuses the Top-messages menu (list lines / mute). Detectors are STL-only
  pure functions over `(visible lines, tsKeys, Drain cluster ids)` — unlike the other analytics
  tabs the scope is the **visible set**, so the existing filters scope the analysis
  (`MarkAnomaliesChanged` re-marks on text-filter/tag-solo changes that bypass
  `MarkAnalyticsChanged`); findings anchor model line ids and re-detect if the view changed
  under them. lv_probe runs the detectors on every file (`== anomaly check ==`).
- **`app/OpsView.*`** — the **Operations** tab: operation types from **`analysis/Operations.*`**
  (`DetectOperations` over the visible set, input = `BuildAnomalyInput` + Drain template tokens).
  Auto-detected spans: a line whose template (or, where Drain made it `<*>`, its own token) has a
  start verb (*Sending, started, Init…*) or end verb (*Completed, finished, done, result…*) gets
  a role and a key = leading literal words minus the verbs; per key, starts and ends pair per
  thread (an end closes the open start sharing most variable tokens, else the innermost), falling
  back to cross-thread; a key is a type only if ≥ 2 pairs and pairs ≥ half of max(starts, ends).
  Recognizer: **Pegasus unit tests** (`testing <clear>Class (n) name <ok|nok>`; duration = since
  the thread's previous result). Per span: duration, failed, unfinished, error lines inside. Rows
  = type (chevron, `op`/`test` chip, stats) expanding to instances (problems, then slowest);
  expand state by label in `opsExpanded_`. DF driver macros: no recognizer yet — waiting for
  field logs (auto-detection may already catch them). lv_probe `== operations ==`, lv_report
  `--section operations` / MCP `log_operations`.
- **`app/CommandPalette.*`** — Ctrl+Shift+P popup (owned `WS_POPUP`, edit + owner-drawn list,
  word-prefix ranking); `MainWindow::ShowPalette` builds the items from command ids (palette-only
  ids `ID_PAL_*`). `main.cpp` only translates accelerators for messages to the main window tree,
  so owned popups keep Ctrl+C/Ctrl+A for their edit fields.
- **`app/HtmlReport.*`** — `⋯ → Export analysis report (HTML)`: `MainWindow::ExportReport` fills a
  `ReportDoc` (overview facts, anomalies incl. slow spans, operations + failed/never-ended
  instances, top templates, tags; visible scope) and `BuildReportHtml` lays it out.
- **Recent files** (`⋯ → Recent`, `RecentFiles` REG_MULTI_SZ of `|`-joined source paths;
  `NoteRecent` after Load/Merge replaces the entry with the same first file; `OpenMerged`
  suppresses the partial steps). **Follow-tail alerts** (`AlertErrors` / `AlertFavourites` /
  `AlertToast`): `CheckAlerts` scans tail-appended lines, flashes the taskbar when not
  foreground (≤ 1 per 10 s), optional notification-area balloon (`WM_APP_TRAY`, click jumps).
- **`app/StatusBar.*`** — follow dot + message + info + busy bar. `app/DrawUtil.h` holds shared
  GDI helpers.
- **`view/LogView.*`** — the virtualized Direct2D canvas. Only viewport lines are laid
  out/drawn each frame; **owner-drawn scrollbars** (accent thumb + two-tone track — darker
  above the thumb = scrolled-past, lighter below = remaining — so position reads at a glance;
  no native `WS_*SCROLL`, geometry in `UpdateScrollBars`, content area = client minus the
  shown bar gutters); fixed line#/thread/timestamp columns + scrolling
  message area. Handles text selection, copy, zebra striping, current-line/match highlight.
  `Widen()` replaces C0 control chars (`< 0x20`) with spaces so each record stays on one row.
  A **severity minimap** (`DrawMinimap`) rides just left of the vertical scrollbar (shown
  whenever the vbar is): each visible line maps to a pixel row colored red (error/exception)
  or amber (warning). Severity comes from the line's **primary (first) named style**
  (`EnsureSeverity`: `ERROR`/`EXCEPTION`/`*NOK` red, `WARNING` amber), cached per line in `sev_`.
  Only the *leading* style counts — Pegasus reuses `<nok>`/`<warning>` as inline markers inside
  ordinary debug lines, so scanning the whole style set (or the message text, which flagged paths
  like `class\exception\exception.pts`) lit up hundreds of non-error lines.
  Click/drag the ruler to jump (`MinimapJumpTo`); a faint accent box marks the current viewport.
  **Time-delta column** (`SetDeltaMode`, host pref `DeltaColumn`): after the timestamp, ms since
  the previous visible line (1) or previous same-thread line (2), cached per visible row
  (`EnsureDeltas`, keyed by model generation + size); `onSelectionSpan` reports a multi-row mouse
  selection so the host shows the elapsed time. Calendar-correct ms: `TsKeyToMs`/`TsSpanMs` in
  `model/TimeKey.h` (the packed key is only linear within a month).
- **`view/Theme.h`** — the single source of truth for all colors (canvas **and** chrome),
  light + dark. Every owner-drawn widget reads from it, so the dark toggle recolors everything.
- **`model/LogModel.*`** — contiguous `std::vector<LogLine>` + a shared text pool (offsets/
  spans, not per-line allocations). Thread table, style table, **source table** (multi-file
  merge), per-line style set, and a `visible[]` index. **Filtering:** source = include (only
  checked sources); thread = include (only checked threads); tag = include too (if every tag is
  checked nothing is filtered, else a line shows only if it carries ≥1 checked tag; untagged
  lines hide while a tag filter is active). Source AND thread AND tag combine. **Merge:** each
  line carries a `srcFileId` and a packed `tsKey` (`model/TimeKey.h`); when >1 source is loaded
  the model is `merged()` and `visible[]` is sorted by `(tsKey, append-index)` so the canvas
  renders a chronological interleave. `applyFilter()` sorts; `filterNewLines()` (follow-tail)
  `inplace_merge`s the new tail into the already-sorted set. Single-file mode never sorts
  (`visible[]` == parse order). `view/SourceColors.h` maps a source id → swatch/gutter color.
- **`parse/`** — `ILogParser` (resumable: `feed()` consumes whole lines/records and keeps
  state for follow-tail) + auto-detection in `Detect.cpp`. Parsers:
  - `PegasusParser` — Pegasus text logs (`thread : ts : msg` + STX/ETX CRC).
  - `EVOwareParser` — classic Freedom EVOware / Gemini logs (`<class-letter> hh:mm:ss  msg`,
    message at fixed col 14). The date lives only in the `yyyymmdd_hhmmss` header line, so it carries
    it forward, pairs it with each line's `hh:mm:ss` (rolling the day at midnight), and synthesizes
    a Pegasus-style `yyyy.mm.dd-hh:mm:ss` for display + merge key. The class letter becomes the
    line's "thread"; indented lines attach to the previous entry. No CRC trailer.
  - `FluentUlfParser` — FluentControl `.ulf` XML (`<Log .../>` per line, tolerant line scan).
  - `DirectorParser` — Director / **FlowPilot** .NET logs (`YYYY-MM-DD HH:MM:SS.mmm [LEVEL]
    msg`); single "FlowPilot" thread, LEVEL mapped to a named style for color + tag filtering.
  - `ZedParser` — Zed editor (Rust `tracing`-style) logs (`<ISO-8601 ts> LEVEL  [module] msg`,
    e.g. `2026-06-19T23:39:02+02:00 INFO  [zed] …`). The bare LEVEL maps to a named style; the
    bracketed **module** (crate / file path) becomes the line's thread for filtering. The 'T' at
    offset 10 is what splits it from Director (space there). Display ts drops the 'T' + timezone.
  - `BuildMonitorParser` — our build system's Rust service logs (BuildMonitor / BuildMonitorRunner).
    Since 2026-10-24: `YYYY-MM-DD HH:MM:SS.mmm LEVEL component: msg` (producers' `rust/logfmt.rs`,
    one line per entry); older logs lack ms + level. The short letters-only prefix before the
    first `:` is the thread (`runner api`, `commit watch`; `… poll failed` folds into its
    component). Without a level the severity is inferred from the wording (`failed`/`error`/
    `panic`, not after a `0 ` count; a failed *poll* = warning). `[component]` and old
    `YYYY/MM/DD` stamps are honored; untimed lines (HTTP bodies) attach as continuations. Runs
    after Director in `Detect.cpp` (Director has `.mmm [` — a bracket after the stamp).
  - `NimbraParser` — the Nimbra mail app's `nimbra.log` (`HH:MM:SS nimbra: msg`, stderr with the
    time before each line). Thread `nimbra`, GPUI's crate for `nimbra [LEVEL target] msg`, `stderr`
    for the rest (a panic and its lines = error). Severity from the wording (a count of none, `0 passed
    over`, is neither). Each start of the app has the tag `START`. **No dates in the log**:
    `ILogParser::setFileDate` (the file's last-write day, `FileLocalDate` in `io/LogFiles.h`; called by
    MainWindow, Report, lv_probe and `LogTimeRange`) lets the first `feed()` count the midnights (a time
    earlier than the line before) and date the lines back from the last one. `datedByFile()` tells
    `LogTimeRange` to read such a file whole. Without the date, lines show the time only. Runs before
    EVOware in `Detect.cpp`.
  - `ApacheAccessParser` / `ApacheErrorParser` (`ApacheParser.*`) — Apache HTTP Server. Access
    log (Common/Combined, also nginx; `host ident user [dd/Mon/yyyy:hh:mm:ss zone] "request"
    status bytes …`, an optional `vhost:port` in front): client host = thread, status = severity
    (5xx error, 4xx warning), message = the request onward (a user's name in front). Error log
    (`[Www Mmm dd hh:mm:ss[.µs] yyyy] [module:level] …`, 2.2 without module): module = thread
    (`httpd` without one), level = severity, lines without the stamp are continuations. Times as
    logged (zone dropped).
  - `W3CParser` — IIS / HTTP.sys W3C extended logs (`#Software` / `#Fields:` directives, kept as
    `NOTE` lines). Columns come from the last `#Fields:` (it may change mid-file): `date`+`time`
    = timestamp (UTC as logged; without a date column the day of `#Date:`), `c-ip` = thread
    (`w3c` without), `sc-status` = severity; message = the other columns. These three run before
    Zed in `Detect.cpp`. A chunk without `#Fields:` (a `LogTimeRange` tail) assumes date, time first.
  - **General formats** (`GeneralParsers.h`; `TextParser` = the line loop they share, `ParseUtil.h`
    = `ScanTimestamp`, `LevelStyle`, `InferSeverity`, `YearGuess`, `LineSink`):
    - `GenericParser` (`GeneralParsers.cpp`) — the fallback for any text whose lines start with a
      date and time (`yyyy-mm-dd[ T]hh:mm:ss[.,frac][zone]`, `yyyy/mm/dd`, `dd.mm.yyyy`, also in
      brackets): then a level (bare / `[LEVEL]` / `LEVEL:`) and a `[thread]` in any order; Python's
      `name - LEVEL - msg` and Spring Boot's `LEVEL pid --- [thread]` too. Thread `log` /
      INFORMATION when absent. Covers Log4j, log4net, NLog, Serilog, Windows CBS/DISM. Runs last,
      before the Pegasus fallback.
    - `SyslogParser` — RFC 3164 (`Jan 15 14:00:01 host tag[pid]: msg`), RFC 5424 (`<pri>1 ts host
      app pid id sd msg`) and rsyslog's ISO time. Tag = thread (`host/tag` for a host other than
      the file's first), message = `[pid] msg`, severity from `<pri>` else the wording. No year in
      3164: `YearGuess` counts back from `setFileDate` (not `datedByFile`: a chunk is enough).
    - `JsonLinesParser` / `LogfmtParser` (`StructuredParser.cpp`) — a line of named fields;
      `StructuredParser::emit` picks time / level / message / logger by the usual key names
      (number as time = epoch s/ms/µs/ns → local time; number as level = pino's), the other fields
      follow as `key=value`; a multi-line value (a stack) continues on lines with the same line#.
    - `NginxErrorParser` (`yyyy/mm/dd hh:mm:ss [level] pid#tid: *conn msg`, thread `worker <pid>`)
      and `LogcatParser` (Android `threadtime` / `time` output; tag = thread, level letter;
      year as for syslog).
    - Detection order matters where a leading date/time is shared: Zed now needs its `LEVEL`
      after the time, BuildMonitor needs `component: ` on half its stamped lines, nginx and logcat
      run before BuildMonitor (see `test_detect.cpp` "a date and a time in front").
  - `EvtxParser` — **Windows event logs (.evtx)** read natively (no wevtapi): file header, 64 KiB
    chunks, records of binary XML (templates + substitution values, names/templates by chunk
    offset). `BinXml` walks a record and tells a `Visitor`; `Record` picks provider (= thread,
    less `Microsoft-Windows-`), `EventID`, `Level` (+ audit-failure keyword), `TimeCreated` (shown
    in **local** time) and the `EventData`/`UserData` values → `[id] Name=value, …`. The provider's
    message DLL text is not resolved. Chunks are ordered by first record id and the events sorted
    by time. `wholeFile()`: no follow-tail, `LogTimeRange` reads it whole. Checked against
    `wevtutil qe` on real exports (provider / id / level / time of every event); the committed
    sample is made by `tests/make_evtx_sample.py`.
  - `Tokenizer` — single source of truth that turns a raw message into styled runs (named
    styles, `<color=>`/`<background=>`/`<style=>`, `<chr=nn>` chips, `<logstyledef>`); shared
    by the canvas and the exporters so screen and copied output never drift.
- **`search/`** — `Search` (regex default / `PatMatch` glob toggle), find / find-next /
  find-all, and `FileScan` (threaded recursive find-in-files; `includeZlf` = the ⋯ toggle
  `FindInFilesZlf`). `matchRangesUtf16` boxes glob hits too: the pattern's *core* (leading/
  trailing `*` stripped) is matched with `patPos` (lv_probe `== glob marks ==`). The Files tab
  keeps `resultFiles_` sorted by path; its right-click menu can show most hits first
  (`FileResultsByHits`, `RebuildFileResults`).
- **`export/ClipboardExport.*`** — builds plain + CF_HTML + RTF together for the clipboard and
  for Save-as. **`io/Zip.*`** — transparent unzip of `.zlf` rotated logs, and gunzip (`.gz`).
  **`io/Decode.*`** — `DecodeLogBytes`, the one step between a file's bytes and its parser,
  used by every loader (GUI, lv_report, lv_probe, find-in-files, `LogTimeRange`): unzip/gunzip,
  UTF-16 (LE/BE, by its mark or by the zero bytes) → UTF-8, UTF-8 mark dropped; `.evtx` stays
  binary. Follow-tail of a UTF-16 log converts the appended whole lines (`DecodeUtf16Lines`,
  `SourceFile::utf16`; `parsedOffset` is the size on disk). **`io/LogTimeRange.*`**
  — a log file's `[firstKey,lastKey]` tsKey span from a head + tail chunk (no full parse; inflates
  zips), cached per `path+mtime+size`; powers *Complete with related logs* (merge configured logs
  whose span overlaps the loaded view, ±5 min slop) and, later, *load at timepoint*.
  **`io/LogFiles.h`** — header-only filename helpers shared with lv_report: `FamilyKey`,
  `IsLogExtension`, `ParseUserTime`.
- **`analysis/Analytics.*`** — the analytics tabs' computations as pure functions over a
  `LogModel` (`ComputeActivity`, `CountTags`, `EnsureTemplates`/`RankTemplates`,
  `BuildAnomalyInput` + `AnomalyReason`/`AnomalyGapText`, `RareSeverityTemplates`,
  `LineSeverity`, `PlainText`, `ComputeHeatmap`, the persisted-mute matchers; lv_report's
  activity JSON adds `byDayHour` for multi-day logs). `MainWindow::Rebuild*` only decorate the
  results (swatch colors, wide strings), so **put new analytics here, not in MainWindow** — lv_report then
  gets them too.
- **`report/`** (lv_report only, not linked into the GUI) — `Report.*`: load/(un)zip/merge files,
  `Subset` (time window / thread / regex scope copied into a fresh model), and JSON queries
  (overview, activity + bursts, severity by thread, tags, top templates with an example line,
  rare errors, anomalies, **Pegasus unit tests** — `testing <clear>Class (n) name <ok|nok>…`
  lines, the stack frames that follow on the same thread, the thread's lines since its previous
  result, CodeGuard checks, slowest tests — find-all, find-in-files, line windows) plus
  `RenderText` for the text report. `Mcp.*`: newline-delimited JSON-RPC MCP server with an LRU
  cache of parsed logs keyed by path+size+mtime+scope. **`io/Json.*`** — small ordered JSON
  (int64, strict parser) used by report/; the GUI's `io/json.hpp` is an unrelated SimpleJSON
  (sorted keys, 32-bit ints). `tools/report.cpp` is the CLI entry.

## Log formats & tag syntax

The inline-tag and search-pattern syntax is documented in **`ReadMe.md`** — consult it before
changing the tokenizer or search. Small made-up logs of every format are in `tests/samples/`.
`log-samples/` (real logs) and `todo/` are private: on the maintainer's disk only, gitignored,
**never commit them**, nor internal server / project names.

## Conventions

- **Versioning:** `major.minor.patch` (minor = features, patch = fixes). Bump all three
  places together — `src/logview.rc` (FILEVERSION/PRODUCTVERSION + strings; About reads it),
  `src/logview.manifest`, `src/report/Mcp.cpp` `kVersion` — and add an entry to
  **`VersionHistory.md`** (repo root).

- **Grow the detectors from real misses.** When analysing a log turns up an issue the analytics
  (Anomalies tab / lv_report) did not flag but should have, add a detector in `src/analysis/`
  — both the GUI and lv_report/MCP then get it — and verify it on the log that exposed the miss.
  (That is how *rare errors* came in.)

- Owner-drawn widgets are double-buffered (paint to a memory DC, then BitBlt) and read all
  colors from `Theme`. Keep the **light theme pixel-stable**; recolor only via `Theme::Dark()`.
- **Tooling gotcha:** the Write/Edit tools strip Segoe MDL2 PUA glyph chars (U+Exxx) from
  `L'…'` literals (→ "empty character constant"). Set those code points via a small `python`
  heredoc through Bash, then verify with an `ord()` check.

- **Releases:** GitHub Actions. `build.yml` (push to develop/master, pull requests) builds, runs
  `tests/run_tests.py --gui` and packs the zips; `release.yml` (a `x.y.z` tag) does the same and
  creates a **draft** release with `LogViewNG-x.y.z.zip` + `lv_report-x.y.z.zip`, to be tried and
  published by hand. `tools/package.py` checks that all version strings and the tag agree and
  takes the release notes from `VersionHistory.md`; the zips' texts are in `tools/package/`
  (`License.txt` repeats the EULA in `app/AboutBox.cpp` — change both, and keep `LICENSE.md`,
  the source-available terms for the repo, in line). Actions are pinned by
  commit SHA. After publishing, put the released viewer zip in `doc/site/download/LogViewNG.zip`.

## Verification

- **All of it, quickly:** `python tests/run_tests.py` (stdlib only; runs `lv_tests` first). A new
  format or parser change needs a made-up log in `tests/samples/`, its line in `EXPECTED`, its
  name in the sample lists of `tests/unit/test_detect.cpp` and `test_parsers.cpp`, and a test case
  for what is special about it.
- **Unit tests:** `tests/unit/test_*.cpp` (`helpers.h`: `Sample`, `Parse`, `ParseSplit`; a new file
  goes into the `lv_tests` list in `CMakeLists.txt`). A fix in the core comes with a test that
  fails without it. One test: `lv_tests.exe -tc="Nimbra*"`. Only made-up lines in tests and
  samples, never a line of a real log. The samples have Windows line endings (`-text`): use
  `WithLineEndings` before comparing endings.

- **Build/standalone:** as above; confirm only system DLLs.
- **Parsing (headless):** `build/mingw-x64/bin/lv_probe.exe <file>` prints format, line/thread/
  style counts, a filter check, search check, clipboard builders, and an incremental-feed
  (follow-tail) check. Run it on each `log-samples/` file when touching parsers/model.
- **Report / MCP:** `build/mingw-x64/bin/lv_report.exe <file>` on each `log-samples/` file
  (`--json` must parse) and on a real build-server log
  (`\\buildserver\builds\<project>\log\feature\<branch>\Pegasus_*.log[.zip]`): a failed unit
  test must show with its thread, line number and stack. Drive `--mcp` from a small stdlib
  Python client (initialize, tools/list, tools/call) — the second call on a file must hit the
  cache (~300 ms → a few ms for a 100k-line log).
- **GUI smoke test:** launch `LogView.exe <sample>` and confirm it opens without crashing
  (light and dark — the theme persists in `HKCU\Software\LogViewNG`).
