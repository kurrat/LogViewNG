# UI redesign — draft / direction

**Status:** ✅ IMPLEMENTED (2026-05-29). All six steps below are done: owner-drawn
toolbar (no menu bar), side panel, results+status, canvas polish, and a cohesive
light/dark theme driven by the central `Theme`. This also fulfilled the required
[dark theme full-UI rework](dark_theme_rework.md). The text below is the original
direction note, kept for reference.

The current UI is functional but looks dated: a classic Win32 menu bar, grey
3D-ish native buttons/listboxes, no toolbar, small labels. Below is a proposed
modern direction. Nothing here is built yet — it's for us to agree on.

## Design principles
- **One cohesive theme** (light *and* dark), everything drawn by us so there is
  no grey native chrome breaking the look — this also fixes dark mode.
- **Flat, minimal, content-first.** The log is the hero; chrome is quiet until
  needed. Generous spacing, hairline separators, a single accent color.
- **Modern type:** *Segoe UI Variable* (Win11) / Segoe UI for chrome; keep
  *Cascadia Mono* / Consolas for the log canvas.
- **Icons** from *Segoe Fluent Icons* (Win11) / Segoe MDL2 (Win10) — no bundled
  image assets needed.

## Proposed layout
```
┌──────────────────────────────────────────────────────────────────────────┐
│ ☰  Pegasus_2026….log            🔎 [ search…            ] .* Aa  ⤓  ◑  ⠿  │  ← slim toolbar (no menu bar)
├───────────────┬──────────────────────────────────────────────────────────┤
│  THREADS  ⌄   │  55  11452   20:29:58.920   Preparing TCP server on 4711   │
│  ▢ 11452      │  56  11452   20:29:58.925   bind to socket on port 4711    │
│  ▢ Shutdown   │  57  11452   20:29:58.925   TCP server on 4711 listening   │  ← log canvas
│  …            │  …                                                         │
│  TAGS  ⌄      │                                                            │
│  ▢ NOTE       │                                                            │
│  ▢ ERROR      │                                                            │
├───────────────┴──────────────────────────────────────────────────────────┤
│ Files (3)        │  Line matches (19)                                      │  ← results (collapsible)
├──────────────────────────────────────────────────────────────────────────┤
│ ● Following · FluentControl ULF · 52,830 lines · 103 threads               │  ← status bar
└──────────────────────────────────────────────────────────────────────────┘
```

### Toolbar (replaces the menu bar)
- Left: hamburger/overflow `☰` for less-common actions (Open, Save as RTF/HTML,
  theme, copy-meta toggle…), and the current file name.
- Center/right: a prominent **search field** with inline toggles rendered as
  small icon chips: `.*` (regex), `Aa` (case), plus Find/Next built into the
  field (Enter / F3). `⤓` = find-in-files, `◑` = light/dark toggle, `⠿` =
  follow-tail toggle (lights up when active).
- A classic menu can stay available via `Alt` or be dropped entirely.

### Side panel
- Section headers ("THREADS", "TAGS") with collapse chevrons and a live count.
- **Custom-drawn check rows** (not native ListView): full-row hover, a colored
  swatch next to each tag using its actual log color, count right-aligned.
- All/None/Invert as small text buttons in the header, not chunky 3D buttons.
- Whole panel collapsible to a thin rail to maximize log space.

### Results area
- Two custom-drawn lists with quiet headers + counts; collapsible. Selected row
  uses the accent tint (matches the canvas selection).

### Status bar (new)
- Follow indicator (● animated when live), detected format, line/thread counts,
  current match position ("3 / 19"), cursor line. Replaces using the title bar
  for status.

### Canvas polish
- A bit more line padding, subtle alternating row shade (optional), a thin
  current-line highlight, smoother selection, rounded match outline.

## How (implementation approach)
Owner-draw our own lightweight widgets (button, checkable list, list, toolbar)
drawn with Direct2D/GDI from a central `Theme`, instead of fighting native
controls. We already custom-draw the canvas, so this is consistent and gives a
pixel-identical light/dark look. ~1–2 widgets at a time, behind the existing
control interfaces, so behavior (already tested) is preserved.

## Decisions (locked 2026-05-29)
1. **No menu bar** — everything reachable via the toolbar + an overflow `⋯` menu.
2. **Light theme first**, get it right, then re-color for dark.
3. **Blue accent** kept (`#2563EB` light / `#60A5FA` dark).
4. **Subtle** zebra striping — just a hint, not attention-grabbing.
5. **Results area collapsible/hidden** when not in use.

## Mockup
Clickable mockup: **`ui_mockup.html`** (open in a browser; the moon icon
toggles light/dark). Rendered previews: `build/mockup_light.png`,
`build/mockup_dark.png`. This is the agreed visual direction to implement.

## Implementation order (when we start)
1. Central `Theme` palette for all chrome (light first).
2. Owner-drawn toolbar with the search field + icon buttons; drop the menu bar
   (overflow menu for the rest).
3. Owner-drawn side panel (collapsible sections, color swatches, counts).
4. Owner-drawn results lists + collapse; status bar.
5. Canvas polish (zebra hint, current-line bar, rounded selection/match).
6. Dark re-color pass + persisted toggle.
