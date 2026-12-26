<div align="center">

# LogViewNG

**A fast, standalone Windows log viewer for instrument and service logs.**<br>
Colored markup, powerful search, chronological multi-log merge, live follow-tail
and built-in analytics that point you at what went wrong, in one portable `.exe`.

[**Download**](http://www.kurrat.ch/logview/#download) ·
[**Manual**](http://www.kurrat.ch/logview/manual.html) ·
[Version history](VersionHistory.md)

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%7C%2011-0078D4)
![Single exe](https://img.shields.io/badge/install-none%2C%20single%20exe-2ea44f)
![Version](https://img.shields.io/badge/version-1.2.0-blue)
[![Freeware](https://img.shields.io/badge/license-freeware-lightgrey)](LICENSE.md)

<img src="doc/site/images/hero-dark.png" alt="LogViewNG showing a Pegasus log in the dark theme: colored markup, thread and tag filters, and the log activity chart" width="900">

</div>

## Why LogViewNG

- **Reads your logs as they are meant to look.** Pegasus, EVOware/Gemini,
  FluentControl (`.ulf`, zipped `.zlf`), Director/FlowPilot, BioNex, Zed,
  BuildMonitor, Nimbra, Apache (access and error), nginx, IIS (W3C), syslog, JSON-lines, logfmt,
  Android logcat and Windows event logs (`.evtx`), and any text with a date and time in front
  (Log4j, Serilog, Python …) are detected automatically, and their inline markup tags
  render as colors and styles.
- **Fast on big files.** A GPU-rendered, virtualized canvas only draws what is on
  screen; search and analysis run in the background, so the window never freezes.
- **Find things quickly.** Regex or glob search with boxed hits, find all, find
  in files across whole folders (zipped rotations included), saved favourites,
  and a query builder that combines text, thread and tag conditions.
- **See the whole system at once.** Merge several logs (Pegasus, Audit,
  DataStore, Thread …) into one chronological view, load *the logs around now*
  with one click, or jump to a point in time.
- **Let it point at the problem.** The Anomalies tab flags rare errors, silences,
  stalled threads, stuck retry loops, slow operations and late surprises, each
  with the reason it was flagged. The Operations tab finds what starts and ends
  (device commands, macros, unit tests) and how long each took. Top messages
  groups lines into templates; the activity chart and heatmap show when things
  happened. One click exports it all as an HTML report.
- **Cut the noise.** Filter by source, thread or tag; fold repeated lines; mute
  chatty message templates (remembered across sessions).
- **Keep your findings.** Bookmarks snapshot the whole view; notes pin a comment
  to a line; copy keeps the colors (HTML/RTF).
- **Comfortable.** Light and dark theme across the whole UI, high-DPI aware,
  a command palette (Ctrl+Shift+P), recent files, a time-delta column, and live
  follow-tail that picks up rotated files and can alert you on new errors.
- **Scriptable.** `lv_report` gives the same analysis headless, as a text/JSON
  report or as an MCP server for AI assistants such as Claude Code.

## Getting started

Download `LogViewNG.zip` from the [website](http://www.kurrat.ch/logview/#download),
unzip, and run `LogView.exe`. There is no installer and nothing to set up; it
needs only Windows 10 or 11. Open a log by drag and drop or from the command line:

```
LogView.exe "D:\Logs\Pegasus_2026.12.19-09.18.03#001.log"
```

The [manual](http://www.kurrat.ch/logview/manual.html) walks through every feature
with screenshots.

The command line tool and MCP server `lv_report` is a separate download on the
[releases page](https://github.com/kurrat/LogViewNG/releases/latest); see
[its section](#headless-report-and-mcp-server-lv_report) for the setup.

### Building from source

MSYS2 UCRT64 (GCC, C++23) with CMake and Ninja; the result is one statically
linked exe that depends on system DLLs only.

```sh
export PATH="/c/msys64/ucrt64/bin:$PATH"
cmake --preset mingw-x64
cmake --build build/mingw-x64 --target LogView lv_report lv_probe lv_tests
```

On Windows, `build_gcc.bat` builds all three. See [CLAUDE.md](CLAUDE.md) for the
architecture and conventions.

`python tests/run_tests.py` checks the built programs against small made-up logs
of every format. GitHub runs the same checks on every push and pull request.

## Contributing and license

Questions, bug reports, ideas and code are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).
Please never post real logs, as everything on GitHub is public.

LogViewNG is free to use for everyone, privately and at work. It may not be sold, and the
source code may be changed only to contribute or for your own use. The terms are in
[LICENSE.md](LICENSE.md).

## Reference

The sections below document the markup tags, the search syntax and the
command-line options.

### Tags
*	`<name>` is a named style tag; the format defined for that name is used
*	`<#nn>` or `<chr=nn>` is a single character given by its ASCII code
*	`<color=name>` changes the color of the text
*	`<style=style>` changes the style (italic or bold)
*	`<background=colorname>` changes the color of the background

### Default Styles
The following styles are predefined (but can be changed):

*	`DEBUG<color=maroon;style=italic;/background>`
*	`DEBUGB<color=maroon;style=italic,bold;/background>`
*	`ROK<background=green>`
*	`LOK<background=lime>`
*	`RNOK<background=purple>`
*	`LNOK<background=fuchsia>`
*	`RSP<color=gray>`
*	`RSPOK<color=green>`
*	`RSPNOK<color=red>`
*	`PIPE<color=gray;style=bold>`
*	`PIPEOK<color=green;style=bold>`
*	`PIPENOK<color=red;style=bold>`
*	`HIDDEN<color=olive>`
*	`EVENT<color=navy>`
*	`STATUS<color=olive>`
*	`TRACE<color=teal>`
*	`MESSAGE<color=yellow;background=black>`
*	`VIALINFO<color=green;style=italic>`
*	`SQL<color=green>`
*	`STATUSOK<color=green;style=italic>`
*	`PIPENOK<color=gray;style=italic>`
*	`SYNC<color=teal>`
*	`PIPEANS<color=gray;style=bold>`
*	`STATUSNOK<color=red;style=italic>`
*	`RUNNING<background=green;color=white;style=bold>`
*	`INITIALIZING<background=aqua;color=black;style=bold>`
*	`WARNING<background=yellow;color=black;style=bold>`
*	`ERROR<background=red;color=white;style=bold>`
*	`IDLE<background=white;color=black;style=bold>`
*	`DEVICESTATUS<background=blue;color=white;style=bold>`

### Search Syntax
The search string can contain special wildchars as outlined below:

*	a star * can be zero to any number of any character
*	a questionmark ? is exactly one character but can be any character
*	[a-z]	is exactly one character in the range a .. z
*	[gGn]	is exactly one character, either g or G or n
*	[^a-z]	is exactly one character which is not in the range a .. z
*	[a-z|n]	is exactly n characters in this case in the range a .. z
*	[a-z|-n]	is zero to n characters in this case in the range a .. z
*	[a-z|n-]	is minimum n characters with no upper limit in the range a .. z
*	[a-z|n-m]	is minimum n characters and maximum m characters in the range a .. z
*	[a-z|0-m|subpat]       if a-z appears at least 1 time, subpat must is matched as well otherwise subpat is ignored
*	\char	is exaclty char e.g. \* specifies the character *

E.g. if you search for __"o?[Ww]*[^D]"__ in a file containing "Hello World" a positive match will be shown. 
or even more complex: __"$[0-9|1-4|[.|0-1|[0-9|2]]]"__ would match "$12" or "$12.45" but not "$12.4"

You can of course also search for simple strings.

Glob hits are boxed in the text like regex hits: the box covers the pattern's
core, i.e. without the leading/trailing `*` (`*profiler*` boxes each "profiler").

### Advanced search (query builder)

The **conditions button** next to the search box opens a builder band under the
toolbar for queries with **several conditions**. Each row is one condition —
an operator (*contains text* / *regex* / *glob* on the message, or *thread* /
*tag* on the line's thread name or tags — a comma-separated list of names, glob
`*`/`?` allowed, e.g. `8180, 5380` or `ERROR, EXCEPTION`), an optional **NOT**,
the text, and an **Aa** match-case chip — and the rows combine as **ALL** (AND)
or **ANY** (OR), selectable at the top. Find in files has no parsed thread/tag,
so it skips those rows. The buttons in the band run the whole query as
**Find next**, **Find all**, **Find in files**, or **Filter view**. **Save
preset…** stores the query under a name; **Presets ▾** recalls or deletes saved
queries (kept in `HKCU\Software\LogViewNG`, `QueryPresets`). While the
builder is open (and has at least one filled condition) it takes precedence
over the simple search box.

### Filter by search

The **funnel button** filters the main log view down to the lines matching the
current search (simple box or advanced query) — like *find all*, but in place.
With **follow-tail** on, newly arriving lines that match keep appearing live.
Click the funnel again to show all lines.

### Extraction columns (Extract tab)

For records that carry an inner payload (FluentControl `.ulf`/`.zlf` XML, or
anything a regex can grab), the **Extract** tab in the bottom panel defines
named fields that appear as **extra columns at the right of the log**, resizable
by dragging a column's left edge. Rules:

*	`Element` — text of the first `<Element>…</Element>` in the message
*	`Element@attr` — value of `attr` on the first `<Element …>` tag
*	`@attr` — value of the first `attr="…"` on any tag
*	`re:pattern` — regex over the raw message; the first capture group (or the
	whole match) — works for every log format

Field sets can be stored as **presets** (`ExtractPresets` in the registry) for
easy recall, e.g. one set per instrument driver.

### Search favourites

The little **▾ dropdown** on the left of the search box (by the magnifier) holds
**search favourites**. Picking one drops the term into the search box and runs
*find all* immediately — the quick equivalent of the old viewer's *warning* /
*error* / *exception* buttons (which are the defaults on first run). The dropdown
also offers **Add “…”** / **Remove “…”** for whatever term is currently in the
search box, so you can curate your own list. Favourites are stored in
`HKCU\Software\LogViewNG` (`SearchFavourites`).

### Command Line
LogView opens a file passed on the command line (so it also works as an *Open
with* target). Optional switches let you pre-fill the search field and list its
matches at startup:

```
LogView.exe "<file>" [/find "<term>"] [/glob] [/case]
```

*	`<file>` — the log file to open (first non-switch argument).
*	`/find "<term>"` — fill the search box with _term_ and run *find all*, so the
	Line-matches results are listed immediately.
*	`/glob` — match _term_ with the wildcard/glob syntax above instead of the
	default regular expression.
*	`/case` — make the search case-sensitive (default is case-insensitive).

These switches power the **side-by-side compare** shortcut: in the *Files*
results list (find-in-files), a plain double-click opens the file in the current
window, while **Ctrl + double-click** opens it in a **new** LogView window. The
new window is launched with the current search forwarded via `/find`, so it
opens already showing the same matches — ready to click through next to the
first log.

The THREADS and TAGS lists in the side panel are sorted (naturally, so e.g.
thread *2* comes before *10*) to make an entry easy to find, and they extend
automatically while *follow-tail* is on as new threads or tags appear in the
incoming lines.

### Headless report and MCP server (`lv_report`)
`lv_report.exe` ([download](https://github.com/kurrat/LogViewNG/releases/latest)) gives a one-page overview of a log
without the GUI. It uses the same parsers and analytics as the GUI's Log
Activity / Tags / Top messages / Anomalies tabs, so the report and the app
always agree. It reads `.log/.ulf/.zlf/.zip` files, and UNC paths work.

```
lv_report <file|folder> [more files...] [--json|--pretty] [--top N]
          [--from T] [--to T] [--thread ID]... [--filter REGEX] [--family NAME]
          [--section overview|tests|operations|severity|anomalies|rare|top|tags|activity]
          [--find PATTERN [--glob]]
lv_report --mcp
```

*	A **folder** resolves to its newest log of `--family` (default `pegasus`);
	several files are merged chronologically.
*	`--from`/`--to` take `hh:mm:ss[.mmm]` (the log's first date) or a full
	timestamp. `--thread` and `--filter` narrow the lines before any analysis.
*	Sections: overview (format, span, threads, warning/error totals) ·
	**unit tests** for Pegasus logs (the *tests done* summary, every failed test
	with its detail, stack frames and what the thread logged before it, failing
	classes, CodeGuard checks, slowest tests) · **operations** (auto-detected
	start/end pairs such as device commands and macros, plus unit tests: count,
	median/p95/max duration, failed and never-finished instances) · severity by thread (first and last
	errors) · **rare errors** (error templates seen at most twice: the one-off
	root causes the count-ranked lists bury) · anomalies · top error templates ·
	top templates (with an example line for mostly-`<*>` templates) · tags ·
	activity histogram with bursts.
*	`--find` is the GUI's *find all*: hit count, hits per thread, first/last and
	the first hits.

`--mcp` runs it as a stdio **Model Context Protocol** server for Claude Code and
other MCP clients, so an AI assistant can analyse a log itself. Register it with:

```
claude mcp add logview --scope user -- C:\Tools\lv_report\lv_report.exe --mcp
```

The server runs locally and only reads logs, but its answers, log lines included,
go to your AI assistant and its provider. Check that this is allowed before using
it on logs with customer, patient or company data.

Parsed logs stay cached, keyed by path + size + mtime + scope, so follow-up
calls on the same log take milliseconds. The tools are `log_overview`,
`log_tests`, `log_operations`, `log_anomalies`, `log_top`, `log_template_lines`, `log_window`,
`log_find`, `log_find_in_files` and `log_list`. If you build it yourself, register
the copy `build_gcc.bat` puts in `build\mcp\`, so a running server never locks the
build output.

### Merging logs (chronological multi-source view)

The driver stack writes many separate logs (Pegasus + DataStore/Threads/Audit,
FlowPilot, FluentControl, …). **Merge logs…** in the `⋯` overflow menu lets you
pick several files (multi-select) and view them as a single, **timestamp-ordered**
stream — lines from every source interleaved by their millisecond timestamp.

*	A third **SOURCES** section appears at the top of the side panel (only while
	more than one log is loaded). Each source has a colored swatch and a checkbox,
	so you can show/hide a whole log just like a thread or tag (SOURCES, THREADS
	and TAGS combine with AND).
*	The same color is drawn as a thin **bar in the canvas gutter** on every line,
	so you can see at a glance which log each line came from.
*	**Follow-tail** works on a merge: each source is polled independently and new
	lines are inserted into their correct chronological position. (Tailing is
	disabled if any merged source is a zipped `.zlf` log.)
*	**Rotated logs are picked up automatically.** While following, LogView watches
	the folders of the loaded logs for *new* files of the same family. When the
	software rotates to a new file (e.g. `pegasus_a.log` fills up and `pegasus_b.log`
	appears), the new log is added as a source and tailing continues — so you keep
	the complete picture without re-opening anything. Only logs that appear *after*
	tailing starts are added; existing history is left alone (use *Complete with
	related logs* for that).

Ordering uses a packed millisecond timestamp key with the line's append index as
a tiebreak. Within a single source lines stay in file order; across sources, lines
sharing the same millisecond (the formats' finest resolution) get a deterministic,
reproducible order.

#### Load logs around now (live system)

On a running system the relevant logs are whatever is being written right now.
**Load logs around now** (in the `⋯` overflow menu) scans your configured log
folders, picks the **newest file of each log family** (e.g. *Pegasus*, *Audit*,
*DataStore*, *Thread* — grouped by the stable part of the filename), opens them as
a chronological merge, and turns on **follow-tail** scrolled to the latest line.

*	**Log folders** are configured under `⋯ → Log folders`: *Add folder…* picks a
	folder, *Auto-detect log folders* adds known instrument-log paths that exist
	on the machine (e.g. the Pegasus log folder), and each listed folder is
	clickable to remove it. The list is auto-detected once on first run and stored
	in `HKCU\Software\LogViewNG` (`LogFolders`).
*	**Auto-load latest logs at startup** (a checkbox in `⋯`) makes LogView, when
	launched **without** a file argument, automatically *Load logs around now* and
	start tailing. So on a running system you can just start LogView and everything
	is ready — newest logs merged, live, scrolled to the bottom.

#### Complete with related logs

When you already have a log (or a few) open, **Complete with related logs** (in
the `⋯` overflow menu) scans your configured folders and merges in every other
log whose time span **overlaps the part you're looking at** (with a few minutes'
slop so an adjacent rotation joins cleanly), skipping logs already loaded. This
is the quick way to go from "I have the Pegasus log of this run" to "I have
Pegasus + Audit + DataStore + Thread (and any rotated history) all interleaved
around the same moment." It enriches the existing view in place and does not
change follow-tail.

For finer control, the **SOURCES** panel header has a **＋ Add** action: it lists
the overlapping logs in a checklist (file · time range · size) so you can pick
exactly which ones to merge in. The checklist opens as soon as the first match is
found and keeps filling while the rest of the folders are scanned; the status bar
counts along ("N of M checked, K overlap").

#### Go to time

The toolbar **clock** button (or **Ctrl+G**) opens a small *go to time* popup. The
field is pre-filled with the timestamp at the top of the view; quick chips fill it
with **now**, **-5m**, **-1h**, or the **start** / **end** of the loaded range. You
can type a full timestamp (`2026-05-28 20:40:10.132`) or just a time
(`20:40:10`, which keeps the date you're looking at). Then:

*	**Go (scroll)** jumps the loaded view to the nearest line at that time.
*	**Load ±window** pulls every log from the configured folders that covers that
	moment (± the window you set — 1/5/15/60 min) and opens them as a merge,
	scrolled to the time. This is the *load at timepoint* workflow for looking at a
	past event without hunting for the right files.
