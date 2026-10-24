# LogView — Optional / "do it if needed" backlog

Small polish items and deferrals that came up while building features. None are
needed right now (things are fast/good enough); recorded here so they aren't
forgotten. Distinct from `roadmap.md`, which tracks the larger analysis features.

## Search / scanning

### Fully decouple the parallel scans from the UI thread — DONE
The time-range scan (`OverlappingLogs` for *Complete with related* / *Add
sources* / *Load around time*) used to run on the CPU-bounded pool but **block the
UI thread** until it joined. Even a ~1 s stall makes Windows ghost the window with
a "not responding" overlay, so this had to move off the UI thread.

It now does: `OnCompleteWithRelated` / `OnAddSources` / `LoadAroundTime` build a
`RelatedParams` snapshot on the UI thread, then `StartRelatedScan` runs
`RelatedScanWorker` on `relThread_`. The worker enumerates the folders, runs
`OverlappingLogs` (still fans out across the pool — the background thread is just
one of the workers), builds the picker labels for Add-sources, and `PostMessage`s
a `RelatedScan*` back. `WM_APP_RELATED` → `OnRelatedScanDone` dispatches by action
(merge / show picker / open+goto) on the UI thread. The status bar shows the busy
bar while scanning; `relScanning_` blocks re-entry; the dtor sets `relAbort_` and
joins. Files: `app/MainWindow.cpp`, `app/MainWindow.h`.

Still possible polish (not needed yet): a "scanning N of M" count and letting
candidates trickle in instead of arriving as one batch.

(Find-in-files was already non-blocking via `scanThread_` + `PostMessage`.)

### Find-in-files result ordering
Results now arrive in worker **completion order**, not directory/sorted order
(the candidate list is sorted for deterministic *assignment*, but threads finish
at different times). It's a navigation list so order rarely matters; if wanted,
buffer matches and sort by path (or by hit count) before showing.

### Optional "exclude .zlf" toggle for find-in-files
`.zlf` rotated logs are now searched (decompressed in the worker) — correct, but
the heaviest per-file cost. If a user wants raw speed and doesn't care about
rotated history, offer a toggle to skip `.zlf`. File: `search/FileScan.cpp`
(`IsScannableExt`).

## Annotations (notes)

- **Orphan sweep runs synchronously at startup** (`AnnotationStore::SweepOrphans`).
  Fast for local paths; a note pinned to a *dead network share* could add a stat
  timeout at launch. If that ever bites, move the sweep to the same background
  worker pattern bookmarks use (orphans aren't displayed, so nothing needs to
  wait for it).
- **`missingSince` only re-evaluates at startup**, not mid-session — a log deleted
  while the app stays open for weeks won't be swept until the next launch.
  Intended/harmless; revisit only if long-running sessions need live cleanup.
- **Note dialog reuses the bookmark prompt** (Name + Description). Both fields are
  now stored separately on the `Annotation` and round-trip on edit; the Notes-tab
  row shows `Name — Description` and the canvas hover tooltip shows Name on line 1,
  Description on line 2. A dedicated note dialog (different labels/sizing) would be
  a cosmetic nicety only. File: `app/BookmarkDialog.*` / `MainWindow::AddNote`.
- **Adding a note doesn't auto-switch to the Notes tab** (deliberately
  unintrusive). Could jump there + expand on add if preferred.
- **Grace period is a hard-coded 14 days** (`kNoteGraceDays` in `MainWindow.cpp`).
  Expose as a setting if users want to tune it.

## Theme-aware popups — DONE (2026-10-24, native dark mode)

Popup menus and tooltips now follow the theme via Windows' own dark mode
(`view/DarkMode.h`): `MainWindow::ApplyTheme` forces uxtheme's preferred app mode
(ordinals 135/136, ForceDark/ForceLight + FlushMenuThemes) so every `TrackPopupMenu`
goes dark/light with the toggle, and the toolbar / filter-panel / note tooltips get
`DarkMode_Explorer`. They use the OS dark palette, not `Theme`'s exact colors — if a
pixel match is ever wanted, owner-draw (`MFT_OWNERDRAW` + `WM_MEASUREITEM`/`WM_DRAWITEM`)
is still the route. On a Windows without the ordinals menus just stay light.

## FluentControl inner-XML — message templating

FluentControl `.ulf` records often carry child XML the `Message` attribute only
labels ("Sending command"). We now **append the whole inner XML** to the message
(stripping the noise `<ThreadId>`, unwrapping CDATA, decoding entities) so the
payload shows on the canvas and pretty-prints in the Detail viewer
(`FluentUlfParser::cleanInnerXml`, `DetailRender`/`BuildDetailLines`). It's
faithful but verbose — the canvas shows the raw child elements inline (the
Tokenizer strips the tag names, leaving bare values like `4 22 0 32 … SPW
APWMSET,1,0`).

**Idea for later:** add *format templating* so known record shapes render a
concise, labeled one-liner instead of the raw dump — e.g. a "Sending command"
template extracts `<Message type="string">` → `Sending command: SPW APWMSET,1,0`;
a `<position>` template → `Position after power on: 192.58 mm`. Templates would
match on the `Message` label (and/or `Channel`/`Type`) and pick named child
elements/attributes. Keep the full inner XML for the Detail view; the template
only shapes the canvas line. This is a bigger feature (a template registry +
match/extract mini-language, possibly user-editable) — revisit if the raw inline
form proves too noisy. Files: `parse/FluentUlfParser.cpp` (where inner XML is
appended), maybe a new `parse/FluentTemplates.*`.

## Search hit marking

- **Glob searches get no in-text box**, only the current-row indicator (a glob
  matches the whole line, so there's no meaningful sub-span). Regex hits are
  boxed. Fine as-is; revisit if glob users expect text marks.
