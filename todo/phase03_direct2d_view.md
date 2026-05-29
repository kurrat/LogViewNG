# Phase 3 — Direct2D virtualized log view

**Status:** done (2026-05-29)

## Outcome
`src/view/{Theme.h,LogView.{h,cpp}}` + `src/app/MainWindow.{h,cpp}` + new
`src/main.cpp`. A child `LogView` window owns an `ID2D1HwndRenderTarget` +
DirectWrite (Consolas, 4 weight/style formats), measures monospace cell
metrics, and draws only the viewport rows each frame. Fixed columns (line#,
thread, timestamp) on a gutter strip + a clipped, horizontally-scrollable
message area whose colored runs come from the shared `Tokenizer`. Native
vertical/horizontal scrollbars + mouse wheel; CRC-bad rows get a red tint.
`File > Open` (GetOpenFileNameW) and a command-line path both load via
`PegasusParser` (auto-detect is Phase 8). Verified by screenshot on the Pegasus
sample; exe remains standalone (only d2d1/DWrite/comdlg32 + system DLLs).

## Follow-ups deferred to later phases
- Per-frame `Widen()` UTF-8→UTF-16 conversion is fine now; revisit if profiling
  shows it matters.
- DPI awareness (currently assumes 96 DPI).
- Selection/copy (Phase 7), side panels (Phase 5), theme toggle (Phase 4).


## Goal
The core rendering surface and the "snappy feel" bar.

## Approach
- Win32 child window hosting a Direct2D `ID2D1HwndRenderTarget` + DirectWrite.
- Virtualized: only viewport lines are laid out/drawn per frame.
- Fixed left columns (line #, thread, timestamp) + scrolling message area.
- Vertical scrollbar indexes `visible[]`; horizontal scrollbar pans message area.
- DirectWrite layout per visible line with colored ranges from the Tokenizer.
- Mouse wheel scroll; resize handling; device-loss recovery.

## Reference
- Legacy `Main.cpp`: `PaintBoxPaint`, `LogListDrawItem`, `ScrollV`/`ScrollH`.

## Done criteria
- Scroll the 5 MB ULF and a large Pegasus log end-to-end smoothly (≥60 fps target).
- Colors/styles render correctly; columns aligned.
