# Phase 5 — Threads + Tags panels (improved filter)

**Status:** done (2026-05-29)

## Outcome
`src/app/FilterPanel.{h,cpp}`: a left container window hosting a Threads
checklist and a Tags/styles checklist (ListView + `LVS_EX_CHECKBOXES`), each
with All/None/Invert buttons. Toggling updates `LogModel` visibility, re-applies
the filter, and refreshes the view via `LogView::OnVisibleChanged()` (keeps
scroll position). Bulk ops are batched (suppress flag) to filter once.

The legacy "partial" filter is fixed: filtering uses the per-line **style-id
set** recorded by the tokenizer at parse time (a line is hidden if it carries
any hidden style; plain lines always pass), not a fragile substring scan.
Verified exact via `lv_probe`: hide thread 7464 → −1042 lines; hide NOK → −242.


## Goal
Two working side panels; fix the legacy tag/style filter that "only worked partially".

## Approach
- Threads/channels panel: checkable list + All/None/Invert. For ULF, group by
  `Channel`.
- Tags/styles panel: checkable list of styles present in the file.
- **Filter fix:** the legacy code did a naive case-folded substring `Pos("<style>")`
  per line, so attribute-form tags and show-vs-hide were unreliable. Instead use
  the per-line **style id set** recorded by the Tokenizer (Phase 2) and filter with
  explicit include/exclude semantics.
- Filtering rebuilds `LogModel::visible[]`.

## Reference
- Legacy `Main.cpp`: `FilterLogfile`, `PrepareThreadList`, `PrepareIgnoreList`,
  `ThreadBoxClickCheck`, `StyleBoxClickCheck`, `IgnoreStyles`, `chkIgnore`.

## Done criteria
- Toggling threads and styles filters correctly and predictably; counts update.
