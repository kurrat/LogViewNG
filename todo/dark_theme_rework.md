# Dark theme — full UI rework (REQUIRED)

**Status:** must address (raised 2026-05-29 after Phase 4)

## Problem
Phase 4 only themes the **log canvas** (Direct2D) and the **title bar** (DWM).
Everything else — the filter panel background, the Threads/Tags ListViews, the
All/None/Invert buttons, the menu bar, and the scrollbars — stays light. A
window that is half dark / half light looks broken and defeats the purpose of a
dark theme. This must be fixed before dark mode is considered shippable.

## Scope (what must go dark)
- Filter panel container background + labels.
- The two checklist controls (Threads, Tags/styles) incl. checkboxes + selection.
- All/None/Invert buttons.
- Scrollbars (canvas + lists).
- Menu bar (and any future toolbar / status bar / search bar).
- Future right-hand finder panel + find-in-files list (Phase 9).

## Approach options
1. **Owner-draw our own panel widgets (recommended).** We already custom-draw
   the canvas; build lightweight, consistently-themed controls (a checkable
   list + flat buttons) drawn with GDI/Direct2D. Gives a cohesive modern look
   in both themes and avoids fighting the OS. Most work, best result.
2. **Undocumented dark-mode APIs** (`uxtheme` ordinals: `SetPreferredAppMode`,
   `AllowDarkModeForWindow`, `FlushMenuThemes`) + `SetWindowTheme(.., "DarkMode_*")`.
   Quick-ish but version-fragile and unsupported; menu/scrollbar coverage is
   partial.
3. **Hybrid:** owner-draw the buttons + custom-draw the list (NM_CUSTOMDRAW),
   set list bg via `SetBkColor` with theming disabled, and use the dark-mode
   ordinals only for scrollbars.

## Notes
- Centralize all chrome colors in `Theme` so widgets read from it.
- Keep light theme pixel-identical to today.
- A `WM_CTLCOLOR*` path handles static labels / button face quickly even before
  full owner-draw.
