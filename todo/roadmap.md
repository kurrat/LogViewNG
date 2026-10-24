# LogView — Analysis/Visualization Roadmap

Eight feature ideas were assessed against the current architecture. Status and
priority below; the per-feature reasoning follows. (#9 added later — see notes.)

## Status & decisions

| # | Feature | Effort | Risk | Status |
|---|---------|--------|------|--------|
| 8 | Per-line annotations | M | Low | **Done** |
| 1 | Multi filter (compound AND/OR) | M–L | Med | **Mostly done** (QueryBar: AND/OR text terms + NOT + filter view; thread/tag predicates still ride the FilterPanel checkboxes, not the expression) |
| 2 | Diagrams (severity/tag counts) | M | Low | **Done** ("Tags" tab, 2026-07-14: per-tag count bars, click-to-solo-filter) |
| 3 | Time visualization (activity/bursts) | M–L | Med | **Done** ("Log Activity" tab, 2026-07: per-source lines/time chart, log/lin y, hover readout, click-to-jump; severity strip on the x axis 2026-07-14) |
| 7 | Heatmap (time-of-day) | M | Low | Planned |
| 9 | Condense repeated (collapse noise runs) | S–M | Low | **Done** (Tier A single-line + Tier B blocks) |
| 4 | Top-N analysis | S→L | Low→Med | **Done** ("Top messages" tab + `model/Drain.*` template miner, 2026-07-14; find-similar + mute-this-pattern line actions too) |
| 5 | Anomaly detection | S–M | Low (scoped) | **Done (Phase A)** — "Anomalies" tab + `analysis/Anomaly.*`: rare / gap / late / run-length / rare-error detectors (2026-07-15..19); also in lv_report + MCP |
| 6 | Log diff (good vs failed run) | M (Tier D1) → L | Med | **Next** — Phase B *Compare with reference* (bag-of-templates diff into the Anomalies tab, + `log_diff` MCP tool); see `anomaly-and-diff-design.md` |

Decisions made:
- **"Multi filter" = compound AND/OR** filter expressions (not just a text axis).
- ~~Analytics views (#2, #3, #4, #5, #7) live in a separate dockable panel.~~
  **Revised:** #3 shipped as a ResultsView tab ("Log Activity") and that worked
  out fine — the results area is itself dockable (bottom/right) and collapsible,
  so remaining analytics (#2, #4, #7) should follow as tabs too; no separate
  panel/chart toolkit needed (plain GDI à la ActivityView suffices).

## Suggested build order (updated 2026-07-14)
1. ~~Annotations (#8)~~ ✅ · ~~Multi-filter (#1)~~ ✅ (QueryBar) · ~~Condense-repeated (#9)~~ ✅ · ~~Time-viz (#3)~~ ✅ (Log Activity tab)
2. ~~Diagrams (#2)~~ ✅ ("Tags" tab)
3. ~~Drain templating engine → Top-N (#4)~~ ✅ (`model/Drain.*` + "Top messages" tab)
4. ~~"Find similar lines" context action~~ ✅ · ~~"Mute this pattern" (Drain → #9 folds)~~ ✅
   (both 2026-07-14: canvas right-click + Top-messages right-click; muted-template runs fold
   as `▸ [muted] ×N` even with condense off, session-scoped)
5. ~~Anomalies tab (#5 Phase A)~~ ✅ (+ run-length outliers, rare errors, lv_report/MCP 2026-07..10)
   **Next: Compare-with-reference (#6 Phase B/D1)** — designed in `anomaly-and-diff-design.md`;
   feeds the same findings tab. Open questions: known-good reference logs available? same
   instrument/method? is the 5 s gap floor OK for incubation idles?
6. Later small wins: heatmap (#7) as an Activity-tab view mode · persist mutes by template
   *text* so they survive reloads
7. Alignment-based diff (#6 Tier D2/D3) only if the bag diff proves insufficient

(#9 is the cheapest, highest-payoff consumer of the normalization layer — a thin
adjacency collapse can even ship before the full templating engine. See addendum.)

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

### 2 — Diagrams (severity/tag counts) (done)
Shipped as the **"Tags" ResultsView tab** (`app/TagChartView.*`, 2026-07-14): one count bar
per named style in its FILTERS-swatch color, count + % of counted lines, "(no tag)" context
row, log-length bars by default (lin/log chip). Counts run over checked sources (tag/thread
filters don't shrink them); the tag-filter state reads as filled vs outlined bars. Click a
bar → show only that tag; click the soloed bar → restore all (mirrors the panel checkboxes).

### 3 — Time visualization (done)
Shipped as the **"Log Activity" ResultsView tab** (`app/ActivityView.*`, 2026-07): per-source
lines-per-bucket polylines in the SOURCES swatch hues, log/lin y toggle, wall-clock ticks,
hover crosshair with per-source counts, click-to-jump (`onJumpToTime`). Checked sources only;
`MainWindow::RebuildActivity` + a dirty flag defer rebuilds until the tab is visible.
2026-07-14: a **severity strip** along the x axis (mirroring the canvas minimap, shared
classification in `model/Severity.h`) marks warning (amber) / error (red) buckets; the hover
readout adds the bucket's warning/error counts.

### 7 — Heatmap
`UnpackTsKey` → (weekday, hour) buckets → intensity grid; click a cell → jump/load that
window. Caveat: only meaningful over long spans; a single short run is sparse.

### 4 — Top-N analysis (done)
Shipped as the **"Top messages" ResultsView tab** (`app/TopView.*` + `model/Drain.*`,
2026-07-14). The Drain miner (Tier 1 of the addendum below) is STL-only and streaming: fixed
parse tree keyed by token count → 2 masked prefix tokens (overflow → `<*>` branch), leaf join
at ≥50% position-equal tokens, merges wildcard differing positions; digit tokens pre-masked by
`Signature.h`. Validated: volatile-tail GIO lines group to one cluster, 200k lines ≈ 0.15 s.
`MainWindow::lineTpl_` holds each line's cluster id (fed incrementally on follow-tail; reset on
LoadFile). Rows ranked by count over checked sources, click → that template's lines fill the
Line-matches tab. **Follow-ups also shipped (2026-07-14):** *Find similar lines* on the canvas
right-click menu (lists the clicked line's template siblings), and **mute this pattern** —
canvas or Top-messages right-click marks a template muted, and the canvas folds every adjacent
run of ≥2 muted lines into `▸ [muted] ×N` even while the condense toggle is off (the Drain →
#9 integration; `LogView::lineMuted` + `MutesChanged`, `DisplayRow.period==0`). Mutes are
session-scoped (cluster ids reset with the model); persisting them by template *text* is a
possible later increment.

### 6 — Log diff (good vs failed run) — designed 2026-07-14
Full design in **`anomaly-and-diff-design.md`**. The original hard parts are gone or deferred:
normalization is solved (Drain, shipped), and v1 (Tier D1) **skips alignment entirely** — a
bag-of-templates count diff (reference parsed headlessly through the *same* Drain instance, so
cluster ids align by construction) already answers "new in failed / missing / count changed".
Anchor-based phase alignment with duration deltas is Tier D2; a two-pane aligned canvas is
Tier D3, explicitly deferred.

### 5 — Anomaly detection — designed 2026-07-14
Full design in **`anomaly-and-diff-design.md`**. Scoped exactly as this section demanded: no
ML, three explainable self-baseline detectors (rare templates / silence gaps / late first
appearance), each finding stating *why* it was flagged, in a findings tab that the #6 bag diff
later feeds too ("new vs reference" is the fourth detector). All O(n) over existing data
(`lineTpl_`, tsKeys).

### 9 — Condense repeated (collapse noise runs)
**Problem (real, from a customer log):** a single template can dominate a file — e.g.
~185 000 lines of `GIO, send ICP command 86 4 RDI <*>` with the occasional "real" message
buried between them. The user effectively sees nothing else and has to hunt. Example run:

```
8180 : 18.03.2020-00:00:30 : GIO, send ICP command 86 4 RDI 28NKDBKBOH
8180 : 18.03.2020-00:00:30 : GIO, send ICP command 86 4 RDI 21MKIMCICC
5380 : 18.03.2020-00:00:30 : GIO, send ICP command 22 4 RDI 28LIDAGC@O
…
```

(Here even the thread alternates 8180/5380 and the trailing token is volatile, so plain
"identical adjacent line" dedup is *not* enough — it must collapse by *template*, ignoring
the variable tail and optionally the thread.)

**Concept.** Collapse a consecutive run of same-template lines into one **summary row** that
stays inline in the canvas: e.g. `▸ GIO, send ICP command … ×184 962  (00:00:29–02:14:11)`.
Expanding restores the run; collapsing is the default. "Real" messages (different template)
break the run and show normally, so they pop out of the noise. This is *not* filtering —
nothing is hidden, it's folded, and counts/time-span stay visible.

**Why it's the cheap win.** It's the most immediately useful consumer of the normalization
layer (shared block #2) and needs no new panel/chart toolkit — it's a fold in the existing
canvas. Two tiers:
- **Tier A (ship first):** mask volatile tokens (numbers, hex, the `…@D`-style codes,
  optionally thread) → signature; fold maximal adjacent runs with equal signature whose count
  exceeds a threshold. O(n) single pass, streaming-friendly (works during follow-tail).
- **Tier B:** use the Top-N/Drain templates (#4) as the signature source, and let the user
  pick *which* templates auto-condense (a "mute this pattern" affordance from a noisy line or
  from the Top-N list). M:N "noisy template" management.

**Implementation surface.** A fold layer over `model.visible()`: a parallel "display run"
index (run start, length, signature, count, first/last tsKey) computed after `applyFilter()`
and incrementally after `filterNewLines()`. The canvas already virtualizes viewport lines, so
it renders display rows (line or summary) instead of raw `visible[]` entries; selection/copy
need run-aware expansion. Interacts with merge (signature compare should ignore srcFileId but
the summary can note multiple sources) and with tail (a growing trailing run just bumps its
count). Right-click a summary → Expand / Expand all of this template / Keep expanded.

**Decision knobs:** which tokens to mask (reuse the shared normalizer), whether thread is part
of the signature, min run length to fold, and whether folding is on by default or a toolbar
toggle.

**Complication — multi-line repeated blocks (the harder, real case).** The repeating noise is
often not one template but a whole **cycle of lines** (a polling/handshake loop) repeated as a
unit, e.g. (one cycle, masked):

```
serial port 17: OUT [6] ch:bs{0D} Status?
serial port 17: IN  [6] bs{20}<*>{0D}
serial port 17: OUT [6] ch:bw{0D} Warning?
serial port 17: IN  [6] bw{20}<*>{0D}
WarningRegister: [MTP not loaded on handler/shovel]
Status: [BUSY] [WARNING]
serial port 17: OUT [6] ch:ba{0D} get current action
serial port 17: IN  [6] ba{20}<*>{0D}
MoveRegister: <empty>
VOID
```

…then the whole block repeats. Note (a) lines within the cycle differ between iterations (the
`IN … <*>` payloads), so block matching must run on **template ids, not raw text** — single-line
masking is a prerequisite; and (b) the `GIO, send ICP command …` lines are **interleaved**
through the block, almost certainly from a *different thread*, so adjacency in the merged view is
broken.

**Reframing that makes it tractable.** Map each line → template id (the same normalizer/Drain as
Tier A / #4). The log becomes a *string of symbols*; then:
- **Single-line run** = run of one repeated symbol (Tier A, already covered).
- **Repeated block** = a **tandem repeat** (period-`p` substring repeated `k×`) in the symbol
  string. Detection options:
  - *Cheap online:* ring buffer of the last `N` template ids; for candidate periods `p = 1…Pmax`
    (cap `Pmax`, e.g. ≤ 64), test whether the stream equals its own copy shifted by `p` for ≥ `k`
    periods → emit a "loop ×k" fold. Bounded `Pmax` keeps it O(n·Pmax), streaming-friendly.
  - *Offline/exact:* suffix automaton or suffix array + LCP over the symbol string to find maximal
    repeats; heavier, only if the cheap detector proves inadequate.
- **Interleaving:** detect periodicity **per thread (or per source) stream**, not on the merged
  interleave — splitting by thread separates the `GIO` poller from the `serial port 17` cycle so
  each loop is clean. Render the fold back in the merged canvas spanning the block's line range.

**Fold UI for blocks:** `▸ [loop · 10 lines] ×320  (00:00:29–02:14:11)`, expand → show one
representative cycle (or all). This is a meaningful complexity bump over single-line folding —
likely a Tier-B/later increment; ship single-line condense first, add block detection after the
template engine (#4) exists.

**Tier B — built (2026-06-01).** Multi-line block/loop folding, as a clean generalization of
Tier A: `visible()` is treated as a string of signature symbols and `detectRepeat()` finds, at
each row, the *smallest* period `p∈[1,kMaxPeriod=32]` whose block repeats ≥2× (a tandem repeat).
`p==1` is the Tier-A single-line run; `p>1` is a repeated block. A block fold is one summary row
(`▸ [P lines] ×R  <first template> …  (ts0–ts1)`) with `visCount = p·reps`; click expands to all
underlying lines, ▾ collapses. No new toggle, no model/search/bookmark changes — only
`RebuildDisplay`/`DisplayRow.period` and the summary label. Detection is O(n·kMaxPeriod) and the
dominant 185k-identical-line case stays O(n) (p=1 wins immediately). Validated headlessly on a
reconstruction of the customer's serial-port cycle (10-line cycle ×50 → one block summary). The
interleaving caveat (unrelated lines *between* cycles) is moot for the contiguous case; a stray
line simply ends the repeat (same as Tier A). Sample: `log-samples/Pegasus_noisy-block_*.log`.

**Tier A — built (2026-06-01).** Single-line condense shipped behind a toolbar toggle
(CollapseContent glyph, persisted at `HKCU\…\LogView\Condense`, default off). New shared
`src/model/Signature.h` (`MsgSignatureHash`/`MsgSignatureText`: mask digit-bearing tokens to
`<*>`) is the foundation Drain/#4 will reuse. The fold lives entirely in `LogView` as a
*display-row* layer (`disp_`, `expandedRuns_`, `RebuildDisplay`) so `LogModel`/search/bookmarks
were untouched; topRow/selection/goto convert display↔visible at the seam. Click a summary to
expand; ▾ caret to re-collapse; search/go-to auto-expands the containing run; copy of a folded
run yields all underlying lines. Test sample: `log-samples/Pegasus_noisy-gio_*.log`.

## Addendum — similarity & grouping techniques (exploration)

Captured from a design discussion on how to power Top-N (#4), Condense-repeated (#9), Log-diff
(#6), and a possible "find similar lines" search. **No decision yet — this records the option
space and the recommended direction.**

**Key insight.** Instrument log lines are not prose — they're `printf`-style *templates*
(fixed text + variable parameters). So "similar" almost always means **same template, different
parameters**, which collapses the problem into *log template mining* — far smaller and more
robust than general text-retrieval/NLP. Build for that, don't fight it with generic IR.

**Tiers, cheapest → heaviest:**
- **Tier 0 — Mask & hash.** Regex-replace volatile tokens (numbers, hex/CRC, GUIDs, IPs, paths,
  barcodes, well coords, durations, quoted strings) → the masked string is the group key; hash +
  count → Top-N. O(n), streaming. Timestamp/thread are already split into columns so they're out
  of the message. Brittle at template boundaries (variable-length lists split into groups).
- **Tier 1 — Drain (recommended).** The de-facto online log parser: fixed-depth tree keyed by
  token count then leading tokens, matched within a leaf by token similarity threshold; emits
  `<*>` templates and merges Tier-0's brittle cases. **Online/streaming → fits `feed()` +
  follow-tail; no training, no model, no deps → a few hundred lines of STL C++ → stays
  standalone.** Top accuracy *and* speed on the LogPai logparser benchmarks. Cousins: **Spell**
  (LCS, streaming), **SLCT/LogMine** (offline frequent-token).
- **Tier 2 — Fingerprints for graded "find similar".** Drain gives exact-bucket membership; for a
  ranked "lines like this one" use a distance:
  - **SimHash** (Charikar): 64-bit fingerprint/line, similar ⇒ small Hamming distance. 8 bytes/line,
    "find similar" = sort by `popcount(xor)`. Tiny footprint — ideal for a desktop viewer.
  - **MinHash + LSH:** estimate Jaccard over token shingles, bucket near-dups without all-pairs.
    More machinery; worth it only for whole-file near-dup clustering at scale.
  - **Token Jaccard / normalized edit distance:** simplest one-off score; prefilter by cluster or
    token-count to avoid O(n²).
- **Tier 3 — TF-IDF / vector space.** Classic IR, cosine sim. For templated logs it mostly
  rediscovers what masking gives. Skippable.
- **Tier 4 — Embeddings (semantic).** Small sentence model (e.g. all-MiniLM-L6-v2, ~22M) gives true
  semantics ("failed" ≈ "error"), but **breaks the statically-linked / system-DLLs-only property**
  (needs ONNX Runtime / llama.cpp + a model, tens of MB, latency) and buys little on templated
  machine logs. **Explicitly rejected for this app.** Cheap fake middle-ground if ever wanted:
  char n-gram **feature hashing** → fixed-dim vector (pseudo-embeddings, no model).

**Recommendation.** Drain (Tier 1) for grouping, sharing a masking layer (Tier 0) exposed as the
"skeleton" key; per-line **cluster id (free)** or **SimHash (8 B)** for ranked similarity (Tier 2).
Small, dependency-free, streaming-compatible, true to the standalone ethos.

**Fit with this codebase.** One shared pipeline serves all four features: (1) a normalizer hanging
off the existing `Tokenizer` (it already knows tag/value structure — mask `value` runs, keep tag
skeletons); (2) Drain on top → Top-N panel, clusters clickable to filter the canvas; (3) per-line
cluster id (or SimHash) → "find similar" as a line context action reusing the results line-match
list; (4) Condense-repeated (#9) folds adjacent same-signature runs. Free pivots from existing
axes: Top-N per thread / per tag / per source.

**Open question / honest test:** are there cases where two lines are "similar" in a way a human
cares about but that *don't* share a code template? On instrument logs that's rare — which is why
the small approach should win. Revisit only if real counter-examples show up.
