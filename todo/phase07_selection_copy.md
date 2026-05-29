# Phase 7 — Selection + copy (HTML/RTF/plain)

**Status:** done (2026-05-29)

## Outcome
`src/export/ClipboardExport.{h,cpp}` — pure builders `BuildPlain` / `BuildHtml`
(full CF_HTML with patched byte offsets) / `BuildRtf` (color table + per-run
groups). Colors are the runs' own (default black fg, no bg) so pasted text looks
right on a white email regardless of theme. `LogView` gained message-area,
character-granular, multi-row selection (mouse drag + Ctrl+A), a translucent
highlight overlay, and `CopySelection` which slices runs to the selection and
puts CF_UNICODETEXT + "HTML Format" + "Rich Text Format" on the clipboard at once.

Verified: `lv_probe` dumps show correct HTML (`color:#FF0000;font-weight:bold`)
and RTF (`\colortbl;\red255...`). Driven end-to-end in the GUI (SendKeys
Ctrl+A/Ctrl+C): clipboard carried plain (526K), HTML (1.29M, has the red span)
and RTF (697K, has colortbl) together; selection highlight confirmed by screenshot.

## Post-review fixes (2026-05-29)
- **Whole-file-on-copy bug:** dragging below the window made hit-testing clamp
  the caret to the *last line of the file* (mouse Y exceeded the client), so a
  ~10-line drag silently selected to EOF. Fixed by clamping Y to the client area
  in `hitTest` and adding edge auto-scroll during a drag. Verified: a 6-row drag
  now copies exactly 6 lines.
- **"No colors in Word":** the RTF was actually correct (confirmed rendering red
  +bold in the RICHEDIT engine); the missing colors were a side effect of the
  above bug pasting the whole 8000-line / 697 KB file, which Word degraded.
- **Copy line#/thread/timestamp option:** View menu toggle
  "Copy line # / thread / timestamp too" (persisted to `HKCU\...\CopyMeta`).
  When on, each copied line is prefixed with `lineNo  thread  timestamp  ` as a
  plain run. Verified.

## Second-round fix (2026-05-29): Ctrl+C did nothing → stale clipboard
User reported pasting a *different file's* lines (wrong line#/thread/date) and
no colors. Root cause: Ctrl+C was only handled via `WM_KEYDOWN` in the canvas,
so it only worked when the canvas had keyboard focus; after scrolling/clicking
elsewhere the keystroke was lost and the clipboard kept old content. The "no
colors" was a side effect — the stale lines had no vivid colors.
Fix: route **Ctrl+C / Ctrl+A through the accelerator table** to
`view_->CopySelection()/SelectAll()` (with a fallback to the search edit's own
copy when it has focus), so copy works regardless of focus. Verified end-to-end:
after scrolling to line 55 and drag-selecting, the copy starts at the correct
line 57, and the clipboard RTF renders green/gray/bold correctly in RICHEDIT.

## Extensions (2026-05-29)
- **Ctrl+Insert** added as a second copy shortcut (accelerator → same copy).
- **Edit menu**: Copy to clipboard (Ctrl+C), Select all (Ctrl+A), Save as
  RTF..., Save as HTML...
- **Save as RTF / HTML** exports the current selection, or the whole filtered
  view if nothing is selected (`LogView::BuildExport`). The HTML builder was
  split into `BuildClipboardHtml` (CF_HTML, clipboard) and `BuildHtmlDocument`
  (standalone `.html` file with `<!doctype html>`); `BuildRtf` serves both
  clipboard and `.rtf` file. Verified: Ctrl+Insert copies; standalone HTML is
  well-formed with `color:#…` spans.


## Goal
The key new capability the legacy viewer lacked: select text and copy it
**with formatting** so it pastes into an email with colors preserved.

## Approach
- Mouse hit-testing (line, column) via DirectWrite `HitTestPoint`; track a
  selection range across lines; draw a highlight overlay.
- On Ctrl+C, build from the selected styled runs:
  - `CF_UNICODETEXT` — plain text.
  - `CF_HTML` — proper CF_HTML header with byte offsets; inline `<span style>`
    colors (best for Outlook/Gmail/Word).
  - Registered `"Rich Text Format"` — reuse the escaping/color-table approach
    from legacy `FormatMessage`.
- Put all three on the clipboard so the target app picks the richest.

## Done criteria
- Select a colored region, Ctrl+C, paste into Outlook/Word (colors kept) and
  Notepad (clean plain text).
