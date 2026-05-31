# LogView — Analysis/Visualization Roadmap

Eight feature ideas were assessed against the current architecture. Status and
priority below; the per-feature reasoning follows.

## Status & decisions

| # | Feature | Effort | Risk | Status |
|---|---------|--------|------|--------|
| 8 | Per-line annotations | M | Low | **Done** |
| 1 | Multi filter (compound AND/OR) | M–L | Med | Planned |
| 2 | Diagrams (severity/tag counts) | M | Low | Planned |
| 3 | Time visualization (activity/bursts) | M–L | Med | Planned |
| 7 | Heatmap (time-of-day) | M | Low | Planned |
| 4 | Top-N analysis | S→L | Low→Med | Planned |
| 6 | Log diff (good vs failed run) | L–XL | Med–High | Planned |
| 5 | Anomaly detection | L–XL | High | Planned (scope first) |

Decisions made:
- **"Multi filter" = compound AND/OR** filter expressions (not just a text axis).
- **Analytics views (#2, #3, #4, #5, #7) live in a separate dockable panel**, not a
  ResultsView tab.

## Suggested build order
1. ~~Annotations (#8)~~ ✅ · Multi-filter (#1) · Diagrams (#2)
2. Dockable analytics panel + chart toolkit · Time-viz (#3) · Heatmap (#7)
3. Message normalization/templating engine → Top-N (#4) → Log-diff (#6)
4. Anomaly detection (#5), scoped to one concrete heuristic that reuses the above

## Shared building blocks (build once, reuse)
1. **Dockable analytics panel** + a small Direct2D chart toolkit — underpins #2/#3/#4/#5/#7.
2. **Message normalization/templating** (collapse numbers, hex, GUIDs, tip/well indices so
   "Pipetting tip 1/2/3…" group as one template) — underpins #4 and #6, and rare-event #5.

## Leverage already in the codebase
- `LogLine.tsKey` → `UnpackTsKey()` gives Y/M/D/h/m/s/ms — date/time buckets are free.
- The tokenizer already tags lines with named styles (ERROR/WARNING/EXCEPTION/…), so
  severity classification needs no extra parsing (`model.lineStyles` / `model.styleList`).
- `model.visible()` is the filtered, chronologically-sorted view — every analysis runs over it.
- Filtering is a 3-axis AND (source ∩ thread ∩ tag) in `LogModel::passesFilter`.
- Bookmark/annotation **anchor identity** (`BmAnchor`: source path + line no + tsKey) +
  `ResolveAnchor` survive reload/tail/merge.
- ResultsView tabs and owner-drawn panels (GoToBar/StatusBar pattern) extend cleanly.

## Per-feature notes

### 8 — Annotations (done)
Free-text note per line, reusing the bookmark anchor system. New `app/Annotations.*`
(store mirrors `BookmarkStore`, JSON-per-note under `…\LogView\annotations`). Amber gutter
dot via `Theme::noteMarker`; right-click row → Add/Edit/Remove; a "Notes" ResultsView tab.
Resolved index `annotatedKeys_` keyed by `(srcFileId<<32 | srcLineNo)`, rebuilt on every
source-set change. The Notes tab lists only notes belonging to the currently-loaded file(s)
(a support box accumulates notes across many closed cases). Orphan cleanup:
`AnnotationStore::SweepOrphans` stamps `missingSince` when a note's source log goes missing
and deletes notes gone ≥ 14 days (`kNoteGraceDays`), run once at startup — no prune button or
availability dot needed since orphans aren't shown.

### 1 — Multi filter (compound AND/OR)
Build expressions like `(thread=X OR thread=Y) AND tag=ERROR AND text~"timeout"`. Extends
the existing `passesFilter` pipeline with a parsed predicate tree (and a text/regex term as
one predicate type). The UI is the hard part — a chip/expression builder. Re-filter rides on
the existing `applyFilter()`.

### 2 — Diagrams (severity/tag counts)
Iterate `visible()`, bucket by style id, draw horizontal bars in each style's own color with
count + %. Click a bar → apply that tag filter. Data is essentially free.

### 3 — Time visualization
Bucket `visible()` by tsKey into a density histogram with a red error-rate overlay; gaps =
idle, spikes = bursts. Click/drag to navigate (reuse the tsKey binary-search from
`ResolveAnchor`). Best answers "when was action vs only repeated stuff." Doubles as a nav
minimap.

### 7 — Heatmap
`UnpackTsKey` → (weekday, hour) buckets → intensity grid; click a cell → jump/load that
window. Caveat: only meaningful over long spans; a single short run is sparse.

### 4 — Top-N analysis
Exact top-N by message/thread/tag is trivial. The valuable version needs message templating
(shared block) so near-duplicate messages group. Ranked list; click → filter/search.

### 6 — Log diff (good vs failed run)
Load run B as a second source set; normalize both message streams (shared templating), then
LCS/sequence-diff. Hard parts: alignment (differing length/timing) and normalization (ignore
timestamps, thread ids, counters, hex/GUIDs — the "ignore minor differences" knob). Render
add/remove/changed with green/red gutter marks or a two-pane view.

### 5 — Anomaly detection
Highest risk; "anomaly" is undefined and false positives erode trust. Do **not** attempt
general/ML detection. Pick one concrete heuristic that rides on the others: error-rate spikes
(#3), rare templated events (#4), silence/gaps (#3), or new-in-this-run vs a reference good
run (#6).
