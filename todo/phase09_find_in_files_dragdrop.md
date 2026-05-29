# Phase 9 — Find-in-files + drag-and-drop

**Status:** done (2026-05-29)

## Outcome
- **Find in Files** (Edit menu / Ctrl+Shift+F): uses the current query, opens a
  folder picker (`IFileOpenDialog` FOS_PICKFOLDERS), then scans recursively on a
  **worker thread** (`std::thread` + `std::atomic` abort). The scan core is the
  testable `src/search/FileScan.{h,cpp}` (`ScanFolder`, no Win32). Matches are
  posted to the UI (`WM_APP_FILEMATCH` → results ListBox in file-mode);
  **double-click** a result file → `LoadFile` + Find All for the current query.
- **Drag-and-drop**: `DragAcceptFiles` on the canvas + main window; `WM_DROPFILES`
  opens the first dropped file (canvas forwards via an `onFilesDropped` callback).
- **.zlf** (zipped FluentControl logs) detected by the ZIP `PK` signature and
  refused with a friendly "Stage 2" message instead of garbage.

## Verification
- `lv_probe`: `ScanFolder("log-samples","Pegasus")` → **2 files** matched
  (.log + .ulf), correctly skipping the .zlf (extension filter).
- Folder dialog confirmed to open on trigger; .zlf info dialog confirmed.
- The two pieces that resist automated testing — a real Explorer **drag-drop**
  and **picking a folder** in the modal dialog — are standard Win32 mechanisms;
  worth a quick manual confirm. (Synthetic cross-process WM_DROPFILES can't be
  used to test, since the HDROP handle isn't valid in the target process.)

## Post-review enhancements (2026-05-29)
Reworked the bottom region into **two side-by-side lists** (like the legacy
viewer) instead of one mode-switched list:
- **Files with matches** (left) — find-in-files results, each prefixed with the
  matching-line count; double-click opens the file *without* clearing this list
  (`LoadFile(path, keepFileList=true)`), so you can keep navigating results.
- **Line matches** (right) — Find All / the opened file's matching lines;
  click jumps.

`ScanFolder` now counts matching lines per file (and reports them) and calls an
`onProgress(scanned)` callback. Added a bottom **status strip** with a label and
a **marquee progress bar** (msctls_progress32, PBS_MARQUEE) that animates during
the scan and shows "Searching… N files scanned, M matched" → "Found M file(s)".
The scan runs on a background `std::thread`; the UI stays responsive.

Verified: probe shows per-file counts (ULF 7306 / .log 67 lines for "Pegasus");
two-list layout + line matches confirmed by screenshot.

## Folder-default refinement (2026-05-29)
**Find in Files (Ctrl+Shift+F)** now defaults to the **folder of the open log**
and runs immediately (no mandatory dialog) — matches the "open one log, then
search its folder" workflow. A separate **"Find in Files in folder…"** menu item
opens the picker for a different folder; with nothing loaded, Ctrl+Shift+F falls
back to the picker. Verified: with a file loaded, it populated 2 matches with no
dialog.

## Goal
Search a folder tree for files containing a pattern; open by click. Drag-and-drop
files to open.

## Approach
- `search/SearchFolder` — recursive scan on a worker thread; match each file
  against the current pattern (regex/patmatch). Progress + abort UI.
- Results file list; clicking a file loads it and runs Find All (the practical
  legacy workflow).
- Drag-and-drop: register the window as a drop target (`DragAcceptFiles` /
  `IDropTarget`); first dropped file loads, multiple populate the file list.

## Reference
- Legacy `Main.cpp`: `btnFindInFilesClick`, `SearchFolder`, `FileListClick`,
  `DropWatch1FilesDropped`.

## Done criteria
- Find-in-files lists matching files; loading one re-runs the search.
- Dropping a file opens it.
