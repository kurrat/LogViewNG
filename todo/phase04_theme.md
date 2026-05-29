# Phase 4 — Light/dark theme + persistence

**Status:** done (2026-05-29)

## Outcome
`Theme::Light()/Dark()` palettes; View menu toggle; choice persisted to
`HKCU\Software\Tecan\LogView\Theme` (read at startup). DWM dark title bar via
`DWMWA_USE_IMMERSIVE_DARK_MODE`. `LogView::adaptFg` brightens dark legacy colors
(black→light text, navy/maroon scaled up) so they stay readable on the dark
canvas. A ComCtl32 v6 manifest (`src/logview.manifest` + `logview.rc`) enables
themed controls + DPI awareness.

## Known follow-up
Native panel controls (ListView/buttons) remain light in dark mode — themed
Win32 ListViews ignore `SetBkColor`, and full dark mode needs the undocumented
dark-mode APIs or owner-draw. Canvas + title bar are correctly dark.


## Goal
Modern look with white (light) and black (dark) themes.

## Approach
- `view/Theme` holds two palettes: chrome (bg, text, gridlines, selection) +
  named log-style colors tuned per theme for contrast.
- Runtime switch via menu; rebuild Direct2D brushes on change; repaint.
- Persist choice in `HKCU\Software\Tecan\LogView` (or INI next to the exe).
- Consider DWM dark title bar (`DWMWA_USE_IMMERSIVE_DARK_MODE`).

## Done criteria
- Toggle updates chrome + log colors live and persists across restart.
