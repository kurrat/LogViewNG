# Phase 10 — Follow-tail

**Status:** done (2026-05-29)

## Outcome
Made the parsers **resumable**: `ILogParser` gained `reset()` + `feed(data,
final)` (returns bytes consumed; keeps state — Pegasus running CRC, msec offset,
last thread; ULF record number). `parse()` = reset + feed(final) + applyFilter.
`MakeParser()` picks the parser and is kept alive by `MainWindow` for tailing.

`LogModel::filterNewLines(fromIndex)` appends only newly-added lines to the
visible set (no full rescan). `LogView` gained `isAtBottom()` and
`OnLinesAppended(scrollToBottom)`, plus keyboard nav (Home/End/PgUp/PgDn/↑/↓).

**View ▸ Follow tail (live) / Ctrl+T** starts a 500 ms timer; each poll reads
appended bytes from `parsedOffset_`, feeds complete lines/records, filters the
new lines, and auto-scrolls **only if the view was at the bottom**. File
truncation/rotation (size < offset) triggers a full reload. Status strip shows
"Following (live) — N lines".

## Verification
- `lv_probe`: feeding a file in two chunks == single full parse (Pegasus 8359
  lines, **CRC 8359/8359** continuous across the chunk boundary; ULF 17376).
- Live GUI: loaded a 100-line file, enabled follow, appended lines 101–200 on
  disk → view updated to "200 lines" within the poll interval.

## Known follow-up
Threads/styles that appear *for the first time* mid-tail are added to the model
(and shown) but not added to the filter panel until the next manual load, to
avoid resetting the user's filter check states.

## Goal
Live-tail a growing log file.

## Approach
- `io/FileTail` — chunked reads; remember byte offset. On a timer, read only the
  appended bytes and parse incrementally into the model.
- Auto-scroll to bottom only when the view is already at the bottom.
- Active indicator (replaces legacy `TmLED`); "jump to end" toggle.

## Reference
- Legacy `Main.cpp`: `followTimerTimer`, `chkFollowClick`, `btnEndClick`,
  `lastFilePosition`, offset-based `LoadLogFile`.

## Done criteria
- Append to a copy of a log on disk; the view tails and auto-scrolls.
