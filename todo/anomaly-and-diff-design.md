# Design: Anomaly detection (#5) & Log diff (#6)

Prepared 2026-07-14 (no code yet — implementation planned for the next sessions).
Both features ride the Drain template layer shipped 2026-07-14 (`model/Drain.*`,
`MainWindow::lineTpl_`), which changes their economics completely: the roadmap's
"hard parts" (normalization, message identity) are already solved.

## The key insight: the two features converge

"What's anomalous in this log?" and "what's different from a good run?" are the
same question with different baselines:

| Question | Baseline |
|---|---|
| Rare template, big time gap, late first appearance | **the log itself** (self-baseline) |
| New / missing / count-changed templates | **a reference log** (external baseline) |

So: build **one findings pipeline** with pluggable detectors and one findings UI.
Anomaly detection (self-baseline detectors) ships first because it needs no second
file and pays off on *every* log; the reference-diff detectors slot into the same
list afterwards. This also honors the roadmap's #5 guidance: no ML, only concrete,
explainable heuristics — every finding states *why* it was flagged.

## Phase A — "Anomalies" analysis (self-baseline) — effort S–M

Pure-function detectors over `(model, lineTpl_)`, all O(n), in a new
`analysis/Anomaly.{h,cpp}` (STL-only, keep it lv_probe-testable):

1. **Rare templates.** Templates whose count ≤ max(kMinCount, p1-quantile of
   template counts) while the log's median template count is high. The 3 lines
   whose template appears once in a 200k-line file are usually the story.
   Explanation: "message seen 1× (most messages repeat ≥ 50×)".
2. **Silence gaps.** Inter-line tsKey gaps ≫ the log's own distribution
   (e.g. > max(20× p99, 5 s), top K). Instruments hang silently before dying —
   supports the "device timeout" case directly. Runs over `visible()` so the
   user can scope it (e.g. one thread) with the existing filters.
   Explanation: "4.2 min silence (typical gap 80 ms)".
3. **Late first appearance.** Templates whose *first* occurrence is in the last
   X% of the run (or within ±N s of the first ERROR line). New behavior shortly
   before failure is suspicious. Explanation: "first seen at 02:14:03, 96% into
   the run, 8 s before the first error".
4. **Run-length outliers** (shipped 2026-07-18): a template that normally
   repeats ×3 suddenly repeating ×400 (stuck retry loop). Implemented as its
   own run scan in the detector (maximal blocks of equal cluster ids), not on
   the condense scanner: a run flags when its length ≥ max(20, 10× the
   template's own median run length), needing ≥5 runs for a baseline — so
   single-run progress spam never flags. Chip `[run]` (purple).
   Explanation: "453× in a row · typical run 2×".

**UI:** a new "Anomalies" results tab, same owner-drawn list pattern as
`TopView` (typed chip `[rare]`/`[gap]`/`[late]` + one-line description + count/
time column, ranked by a simple per-type score). Click → jump the canvas
(gap → the line after the gap); right-click a template finding → the existing
*Find similar / Mute* actions. Shares `MarkAnalyticsChanged`'s dirty-flag
deferral. **No thresholds UI in v1** — constants tuned on the samples in
`log-samples/`, revisit only with real counter-examples.

Honest failure modes (accepted for v1): Drain over-splitting inflates "rare"
(mitigate: cap the list at ~50, rank by count ascending, dedupe near-identical
template texts by prefix); merged multi-source views make "gap" global rather
than per-source (acceptable: whole-system silence is meaningful; per-thread
gaps can come later).

## Phase B — "Compare with reference" (log diff, Tier D1: bag diff) — effort M

**Skip sequence alignment entirely in v1.** A template-*count* comparison
answers the support engineer's first three questions without any of the
alignment hard parts the roadmap warned about:

- Which messages appear **only in the failed run** (usually the errors + their
  precursors — this doubles as the #5 "new vs reference" detector),
- which are **missing** (steps that never ran — where the run stopped),
- which **counts changed** hugely (×3 → ×47 retry loops).

**Mechanics.** The reference log is parsed **headlessly** (proven path:
`MakeParser`/`Detect` + `io/Zip` are UI-free, `lv_probe` uses exactly this) on a
worker thread (mirroring `FindAllWorker`) — it never enters the LogModel, no
second view, no model changes. Feed its messages through **the same `drain_`
instance** so cluster ids align across both runs by construction; timestamps
and thread ids are already split out of messages by the parsers, so
normalization is free. Then one table: per template, count(A) vs count(B),
grouped into *only-A / only-B / changed / same*.

**UI:** overflow-menu entry *Compare with reference log…* (file picker;
remember the last few references per format family in HKCU). Results go into
the same findings list as Phase A with chips `[new]`/`[missing]`/`[count]`
(sorted: new first). Click a `[new]`/`[count]` finding → list its lines via the
existing `OnTopPick` path; `[missing]` findings show the reference count and
template text only. Status line reports template overlap % — a low overlap
warns the user the reference is a poor match (different software version).

**Caveat to document in-app:** counts compare the *whole* reference file vs the
*checked sources* of the current view; advise comparing one run against one run.

## Phase C — alignment (Tier D2/D3) — only if B proves insufficient

- **D2 (M–L): phase anchors.** Templates occurring exactly once in *both* runs
  = sync anchors (patience-diff idea). Segment both runs into phases between
  anchors; report per-phase status (ok / extra / missing / count-changed) *and
  duration deltas* ("Init 31 s → 4 min 12 s") — timing drift is instrument
  gold that no bag diff can see. Render as a phase list; click → jump.
- **D3 (L–XL): two-pane aligned canvas** with add/remove gutter colors. Big UI
  lift (second canvas, synced scrolling). Explicitly deferred; decide after
  living with B + D2.

## Build order proposal & why

1. **Phase A** next session: no new inputs, immediate value on every log,
   creates the findings tab that B reuses. (S–M)
2. **Phase B** after: the "new in failed run" detector is the single most
   valuable diff output and needs no alignment. (M)
3. **Phase C/D2** once real usage shows where bag-diff isn't enough. (M–L)

## Open questions (answer before/at next session)

1. Do you have **known-good reference logs** per instrument/method today, or
   should LogView help capture them (e.g. "save this run as reference")?
2. Is a comparison always *same instrument, same method*? (If versions differ a
   lot, the overlap warning matters more.)
3. For gaps: is **5 s** a sane floor for "suspicious silence" on Pegasus/
   Fluent, or do normal runs legitimately idle for minutes (incubation steps)?
   If the latter, gate gap findings on "gap not preceded by an incubation-/
   wait-template" or just rank by gap/median ratio and let the list speak.
4. Tab budget: a 10th tab "Anomalies" vs. merging into "Top messages" with a
   mode switch? (Design assumes a separate tab — cleaner mental model.)
