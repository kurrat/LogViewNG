// Color palette for the whole UI: the Direct2D log canvas *and* all the
// owner-drawn chrome (toolbar, side panel, results, status bar). Everything
// draws from this one struct so light/dark stay cohesive — a half-themed
// window (dark canvas, light chrome) looks broken, so the chrome colors live
// here right next to the canvas colors.
//
// Light is the reference design (see todo/ui_mockup.html); Dark mirrors the
// same fields with the mockup's dark values.
#pragma once

#include "parse/Style.h"

namespace lv {

struct Theme {
    bool dark = false;

    // ---- Log canvas ----
    Color bg;          // canvas background
    Color text;        // default message text (when a run has no explicit fg)
    Color gutterBg;    // line#/thread/timestamp column strip
    Color gridLine;    // column separators / row hairlines
    Color lineNo;      // line-number text
    Color meta;        // thread + timestamp text
    Color metaMillis;    // timestamp milliseconds (zzz) — dimmer than meta
    Color metaMillisSep; // timestamp ms separator (the '.') — most faint
    Color selectionBg; // text selection highlight
    Color crcBadBg;    // background tint for CRC-failed lines
    Color rowAlt;      // subtle zebra shade for alternate rows
    Color accent;      // current search-match outline / accents
    Color noteMarker;  // per-line annotation flag (gutter dot + faint row tint)

    // ---- Chrome (toolbar, panels, results, status) ----
    Color chromeBg;     // toolbar / canvas surface (= bg)
    Color chromeSoft;   // search field fill, status bar, results header
    Color panelBg;      // side panel / rail background
    Color border;       // hairline separators
    Color borderStrong; // input/chip borders
    Color chromeText;   // primary chrome text
    Color muted;        // secondary text (thread/timestamp labels, status)
    Color faint;        // tertiary text (counts, section titles, placeholders)
    Color accentWeak;   // accent tint fill (active icon bg, selected result row)
    Color hover;        // full-row / button hover background
    Color onAccent;     // text/icon on an accent-filled surface
    Color followPause;     // follow-tail "armed but scrolled away" icon (amber)
    Color followPauseWeak; // weak amber fill behind the paused follow icon

    static Theme Light() {
        Theme t;
        t.dark = false;
        // canvas
        t.bg = {255, 255, 255};
        t.text = {31, 35, 40};
        t.gutterBg = {247, 247, 248};
        t.gridLine = {229, 231, 235};
        t.lineNo = {138, 144, 153};
        t.meta = {107, 114, 128};
        t.metaMillis = {154, 160, 168};
        t.metaMillisSep = {193, 197, 203};
        t.selectionBg = {219, 234, 254};
        t.crcBadBg = {255, 228, 228};
        t.rowAlt = {250, 250, 250};
        t.accent = {37, 99, 235};
        t.noteMarker = {217, 119, 6};  // amber-600
        // chrome
        t.chromeBg = {255, 255, 255};
        t.chromeSoft = {247, 247, 248};
        t.panelBg = {243, 244, 246};
        t.border = {229, 231, 235};
        t.borderStrong = {216, 218, 222};
        t.chromeText = {31, 35, 40};
        t.muted = {107, 114, 128};
        t.faint = {154, 160, 168};
        t.accentWeak = {239, 246, 255};
        t.hover = {229, 229, 231};
        t.onAccent = {255, 255, 255};
        t.followPause = {217, 119, 6};       // amber-600
        t.followPauseWeak = {254, 243, 199}; // amber-100
        return t;
    }

    // Brighten dark log colors for chrome drawn on a dark background (mirrors
    // the canvas' LogView::adaptFg): tag swatches, chart bars. No-op in light.
    Color AdaptFg(const Color& c) const {
        if (!dark || !c.set) return c;
        int mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
        if (mx >= 150) return c;
        if (mx == 0) return text;
        float sc = 170.0f / mx;
        auto up = [&](uint8_t v) { float s = v * sc; return (uint8_t)(s > 255.0f ? 255.0f : s); };
        return Color{up(c.r), up(c.g), up(c.b)};
    }

    static Theme Dark() {
        Theme t;
        t.dark = true;
        // canvas
        t.bg = {22, 24, 29};
        t.text = {230, 232, 235};
        t.gutterBg = {27, 30, 36};
        t.gridLine = {42, 46, 54};
        t.lineNo = {107, 114, 128};
        t.meta = {154, 161, 171};
        t.metaMillis = {107, 114, 128};
        t.metaMillisSep = {78, 84, 94};
        t.selectionBg = {36, 54, 79};
        t.crcBadBg = {74, 30, 30};
        t.rowAlt = {25, 28, 33};
        t.accent = {96, 165, 250};
        t.noteMarker = {251, 191, 36};  // amber-400
        // chrome
        t.chromeBg = {22, 24, 29};
        t.chromeSoft = {27, 30, 36};
        t.panelBg = {27, 30, 36};
        t.border = {42, 46, 54};
        t.borderStrong = {54, 59, 68};
        t.chromeText = {230, 232, 235};
        t.muted = {154, 161, 171};
        t.faint = {107, 114, 128};
        t.accentWeak = {30, 41, 59};
        t.hover = {38, 41, 48};
        t.onAccent = {255, 255, 255};
        t.followPause = {251, 191, 36};     // amber-400
        t.followPauseWeak = {61, 48, 18};   // muted dark amber
        return t;
    }
};

}  // namespace lv
