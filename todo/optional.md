# LogView — Optional / "do it if needed" backlog

Small polish items and deferrals that came up while building features. None are
needed right now (things are fast/good enough); recorded here so they aren't
forgotten. Distinct from `roadmap.md`, which tracks the larger analysis features.

## Search / scanning

### Fully decouple the parallel scans from the UI thread
Both the find-in-files scan and the time-range scan (`OverlappingLogs` for
*Complete with related* / *Load by timestamp*) now run on a CPU-bounded worker
pool — but the **call still blocks** until the pool joins, so the UI is busy
during the scan. On 24 cores over ~1300 logs that's sub-second, so it's fine.
If a folder ever gets big/slow enough to feel it, make these non-blocking:
- Run `OverlappingLogs` on a background thread (find-in-files already does this
  via `scanThread_` + `PostMessage`); post results back to the UI.
- Add a spinner / "scanning N of M" progress and let candidates trickle in.
- Files: `app/MainWindow.cpp` (`RelatedCandidates`, `LoadAroundTime`,
  `OverlappingLogs`), `search/FileScan.cpp`.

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

## Theme-aware popups (owner-drawn)

The note **hover tooltip** (`LogView::CreateTip`, a standard `TOOLTIPS_CLASS`) and the
**right-click context menus** (line menu, notes menu, overflow menu — native
`TrackPopupMenu`) use default OS chrome (light/yellow), which looks out of place in
dark mode. Owner-draw them to follow `Theme`:
- Tooltip: subclass/owner-draw the tooltip (or replace with a small drawn popup like
  `GoToBar`) reading `Theme` colors.
- Menus: owner-drawn menus (`MFT_OWNERDRAW` + `WM_MEASUREITEM`/`WM_DRAWITEM`), or a
  custom popup. Cosmetic only; the rest of the chrome is already fully themed.

## Search hit marking

- **Glob searches get no in-text box**, only the current-row indicator (a glob
  matches the whole line, so there's no meaningful sub-span). Regex hits are
  boxed. Fine as-is; revisit if glob users expect text marks.
