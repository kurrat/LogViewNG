# Stage 2 — Zipped logs + save/export

**Status:** done (2026-05-29)

## Outcome
- **Zipped logs (.zlf):** `src/io/Zip.{h,cpp}` — a minimal ZIP reader using
  zlib's raw inflate (`inflateInit2(-MAX_WBITS)`); reads the first entry
  (stored or deflate). `LoadFile` detects the `PK` signature and decompresses
  transparently before parsing; follow-tail is disabled for zipped files
  (`loadedFromZip_`). Linked `z` (static libz.a) — exe stays standalone.
  Verified via probe: `LogFile….zlf` 525 KB → 9.44 MB → FluentControl ULF,
  52,830 records (incremental-feed check matches full parse).
- **Save/export:** shipped earlier (Phase 7) as Edit ▸ Save as RTF / HTML.

Also delivered alongside: app **icon** embedded (from `CppBuilder/LogView_Icon.ico`)
and the find-in-files **default folder** = the open file's folder.

## Goal
- Ingest FluentControl's **zipped** rotated log files directly (open a `.zip`,
  list contained `.ulf`/`.log`, load on selection). Needs a minimal zip reader
  (e.g. miniz) added via CMake FetchContent — keep it static-linked.
- **Save / export** the formatted log to a file (HTML and/or RTF), reusing the
  Phase 7 export builders.

## Done criteria
- Open a zipped FluentControl log set and view a contained file.
- Export the current (filtered) view to a formatted file that opens with colors.
