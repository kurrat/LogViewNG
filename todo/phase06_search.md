# Phase 6 — Search (regex + patmatch)

**Status:** done (2026-05-29)

## Outcome
`src/search/PatMatch.{h,cpp}` — faithful port of Pegasus `patmatch`/`patpos`
(self-contained, no CString; case-insensitive uppercases both sides).
`src/search/Search.{h,cpp}` — `Searcher` over regex (`std::regex`, default,
icase) | glob; `findFrom` (Find/Next with wrap) and `findAll` over visible rows.
`src/app/SearchBar.{h,cpp}` — top bar (edit + Find/Next/Find All + Regex/Aa
toggles; Enter via edit subclass). MainWindow wires it: current match outlined
in the canvas (`LogView::GoToVisibleRow` + accent), bottom results ListBox with
line-numbered plain-text previews and click-to-jump. Accelerators Ctrl+O /
Ctrl+F / F3.

Verified via `lv_probe`: regex `Profiler` and glob `*profiler*` both = 19 hits
(equivalent); malformed regex rejected. GUI screenshot confirms the full path.


## Goal
Modern find with a power-user glob fallback.

## Approach
- `search/PatMatch` — port `patmatch`/`patpos` from
  `D:\Projects\Pegasus\DataStore\Utilities.{h,cpp}` (glob syntax: `* ? [set]
  [^set] [set|n-m]` + `\` escape).
- `search/Search` — strategy over regex (`std::regex`, default) | patmatch.
  Case-insensitive by default. Operates over `visible[]`.
- Find / Find-Next → scroll main view to match.
- Find-All → results list; click jumps to the line.

## Reference
- Legacy `Main.cpp`: `btnSearchClick`, `btnSearchNextClick`, `btnFindAllClick`,
  `FindList*`. Old syntax in `ReadMe.md`.

## Done criteria
- A regex and an equivalent patmatch glob return the same hits.
- Find-All click jumps to the correct line.
