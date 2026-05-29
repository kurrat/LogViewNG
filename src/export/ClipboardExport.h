// Build clipboard payloads (plain text, CF_HTML, RTF) from selected styled
// runs. Pure string builders — no Win32 — so they can be unit-tested; the GUI
// (LogView) calls these and then puts the results on the clipboard.
//
// Colors are emitted as the runs' own colors (default black for unset fg, no
// background for unset bg) so pasted content looks right on a white email
// regardless of the app's current light/dark theme.
#pragma once

#include <string>
#include <vector>

#include "parse/Style.h"

namespace lv {

// Each selected line is a sequence of styled runs (already sliced to the
// selection). An empty inner vector is a blank line.
using ExportLines = std::vector<std::vector<Run>>;

std::string BuildPlain(const ExportLines& lines);          // UTF-8, lines joined with \r\n
std::string BuildClipboardHtml(const ExportLines& lines);  // CF_HTML (with header) for the clipboard
std::string BuildHtmlDocument(const ExportLines& lines);   // standalone .html file
std::string BuildRtf(const ExportLines& lines);            // RTF document (clipboard and .rtf file)

}  // namespace lv
