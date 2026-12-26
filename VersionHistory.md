# LogViewNG — Version history

Versions follow `major.minor.patch`: **minor** for new features, **patch** for
fixes only. The number lives in `src/logview.rc` (file/product version, shown in
*About*), `src/logview.manifest` and `src/report/Mcp.cpp` (`kVersion`, the MCP
server's reported version). Keep all three in step.

## 1.4.0 — 2026-12-26

LogViewNG now reads the logs of general use too, not only those of the instruments.

### New formats
- **Windows event logs** (`.evtx`): read directly from the file, without the
  Windows event log service, so a log saved on any machine opens — and fast (a
  20 MB log with 36 000 events in a fraction of a second). The provider is the
  thread, the level the severity (an audit failure is a warning), the time is
  local as in Event Viewer, the message is the event ID and the event's own data
  (`[4624] TargetUserName=…, LogonType=…`). The sentence Event Viewer shows
  comes from the provider's message files and is not looked up. Events are shown
  in the order of their time. No follow-tail.
- **Any text with a date and a time in front** (Log4j, Logback, log4net, NLog,
  Serilog, Python `logging`, Spring Boot, Windows CBS/DISM logs …): the level
  (bare, `[LEVEL]` or `LEVEL:`) becomes the severity, a `[thread]` the thread,
  lines without a time (a stack) stay with their entry. Such a text was read as
  Pegasus before.
- **Syslog**: the classic form (`Jan 15 14:00:01 host program[pid]: …`), RFC 5424
  and rsyslog's ISO time. The program is the thread; the severity comes from the
  priority (`<34>`) or, without one, from the wording. The classic form has no
  year: it is taken from the day the file was last written.
- **JSON lines** (Serilog compact, pino, bunyan, zap, Docker …) and **logfmt**:
  time, level, message and logger are found by their usual names, the other
  fields follow the message as `key=value`. A value of several lines (a stack)
  continues on lines of its own.
- **Apache** access log (Common / Combined, also what nginx writes) and error
  log; **nginx** error log; **IIS** W3C logs (`u_ex*.log`, also HTTPERR). For
  access logs the client is the thread and the status the severity (5xx = error,
  4xx = warning). Times are shown as logged: IIS writes UTC.
- **Android logcat** (`threadtime` and `time` output): the tag is the thread.

### Files
- **UTF-16** logs (either byte order, with or without the mark at their start)
  open as text; follow-tail works on them too.
- **`.gz`** logs (as log rotation leaves them) open like `.zlf` ones, also in
  find-in-files and in lv_report. A compressed log cannot be followed.
- The file dialogs offer `.evtx`, `.gz`, `.jsonl` and `.zlf`.

### Changed
- Zed and BuildMonitor logs are recognised more strictly (by what follows the
  time), so that other logs with the same kind of time are not taken for them.

## 1.3.0 — 2026-12-24

### New format
- **Nimbra** mail app logs (`nimbra.log`, `nimbra.old.log`): the app's lines, GPUI's
  (`[LEVEL crate]`, the crate as thread) and what else went to stderr (a panic).
  Severity comes from the wording where the app wrote no level; each start of the
  app is bold and has the tag `START`. The log has times but no dates: the lines
  are dated back from the day the file was last written, one day per midnight in
  the file. A pause of more than a day cannot be seen, so dates before it are too
  late.

All formats so far are read as before: Pegasus, EVOware/Gemini, FluentControl,
Director/FlowPilot, BioNex, Zed and BuildMonitor.

## 1.2.0 — 2026-12-20

### Analysis
- **Operations tab**: finds things that start and end (device commands, driver
  and script macros, init sequences, thread lifetimes) from start/finish wording,
  with no format knowledge, plus **Pegasus unit tests**. Per kind: count,
  median / p95 / max duration, failed and never-ended instances; expand a kind to
  see its instances (problems first, then slowest) and click to jump.
- New **`slow`** anomaly: an operation far slower than its kind usually takes, or
  one that never finished.
- `lv_report --section operations` and the MCP tool **`log_operations`**; the full
  report gains an operations section and `slow-span` findings.
- **Export analysis report (HTML)**: overview, anomalies, operations, top messages
  and tags of the shown lines as one page.

### Canvas & workflow
- **Time-delta column**: time since the previous line, or the previous line of the
  same thread; long pauses are tinted. Selecting a range shows the elapsed time.
- **Command palette** (Ctrl+Shift+P): every action by name.
- **Recent** logs and merged log sets in the ⋯ menu.
- **Alerts while following**: taskbar flash, and optionally a Windows
  notification, on new error lines or search-favourite matches.
- Popups (go-to-time, palette) keep Ctrl+C / Ctrl+A for their own text field.

### lv_report
- **Separate download**: the command line tool and MCP server for AI assistants
  now comes with every release, with setup instructions.

## 1.1.1 — 2026-12-19

### Fixes
- **Load logs around now** no longer merges dormant log families (an old
  `User_<name>_…` or `Quote_…` log weeks back), which stretched the timeline to
  that date. A family is loaded only if its newest file was written during the
  current session (since the newest log started, minus 5 minutes).

## 1.1.0 — 2026-12-19

### Analysis
- **Thread stalls** (new `stall` finding in the Anomalies tab and in lv_report /
  MCP as `thread-stall`): one thread goes quiet while the others keep logging,
  e.g. a hung worker that the whole-log *gap* finding can't see. Pauses that
  many threads share, and threads that simply finished, are not flagged.
- **Heatmap** view in the Log Activity tab: calendar day × hour of day, or
  weekday × hour for spans over 31 days; click a cell to jump there. lv_report's
  activity JSON adds `byDayHour`.
- **Muted templates are remembered** across sessions (stored by template text,
  re-applied on load and while following). `⋯ → Forget muted templates` clears them.

### Search
- Query builder: **thread** and **tag** conditions (comma-separated name lists,
  globs allowed). They work in Find, Find all and Filter view; find-in-files
  skips them because it scans raw text.
- **Glob hits are boxed** in the text like regex hits.
- Find in files: the Files tab can **sort by hit count** (right-click the list);
  `⋯ → Find in files: include zipped .zlf logs` turns `.zlf` off for faster scans.

### Merging
- The related-log scan (SOURCES **＋ Add**, *Complete with related logs*, *Load
  around time*) shows **progress** ("N of M checked, K overlap"). The **＋ Add**
  picker opens on the first match and fills while the scan runs.

### Notes
- Notes have their **own dialog**: it shows the line the note is pinned to, has
  a note field plus multi-line details, and Ctrl+Enter saves. The Notes tab
  opens when a note is added, unless the results panel is collapsed.
- The startup check for notes whose log was deleted now runs in the background,
  so a dead network share no longer delays startup. The grace period is
  configurable: `⋯ → Notes whose log was deleted` (7/14/30/90 days or never).
- Multi-line note details show on one row in the Notes tab (lines joined with " · ").

## 1.0.0 — 2026-10-24

First release of the ground-up rewrite (native Win32 + Direct2D, MinGW/GCC,
statically linked single exe), replacing the legacy C++Builder LogView.

- **Formats:** Pegasus (incl. STX/ETX CRC), classic EVOware/Gemini,
  FluentControl `.ulf` and zipped `.zlf`, Director/FlowPilot, BioNex, Zed and
  BuildMonitor logs; auto-detected. Inline markup tags rendered with colors and
  styles; light and dark theme across the whole UI; Per-Monitor-V2 DPI.
- **Viewing:** virtualized GPU canvas, zoom, compact columns, severity minimap,
  condense repeated lines, follow-tail (with rotation monitor), Detail tab
  with XML/JSON pretty-print, copy with formatting (plain + HTML + RTF), save as
  RTF/HTML.
- **Filtering:** sources / threads / tags panel (collapsible), hide/show thread
  from the line menu, filter view by search.
- **Search:** regex or glob, find all (background), find in files (parallel,
  abortable), search favourites, advanced query builder with presets.
- **Multi-log merge:** chronological interleave of several logs, *Load logs
  around now* (auto-load at startup), *Complete with related logs*, go to time,
  SOURCES picker.
- **Analytics tabs:** Log Activity chart (log/lin, severity strip), Tags chart,
  Top messages (Drain template mining, find similar, mute), Anomalies (rare
  templates, silence gaps, late first appearances, run-length outliers, rare
  errors), Extract columns.
- **Troubleshooting state:** bookmarks (full view snapshots) and per-line notes.
- **Tools:** `lv_report` (headless text/JSON report and stdio MCP server for
  Claude Code) and `lv_probe` (parser/model test harness).
- Rebranded to LogViewNG with a freeware EULA (About), settings migrated to
  `HKCU\Software\LogViewNG`; manual published as a website (`doc/site`).

## Before 1.0 — legacy LogView (2016–2022)

The original Borland/Embarcadero C++Builder (VCL) application: Pegasus/EVOware
log display with `<chr=nn>` and `<logstyledef>` support, RTF export and
millisecond display. Retired in 2026; its sources were removed from the
repository (`CppBuilder/` holds leftover project files only).
