// Builds the styled content shown in the bottom panel's "Detail" tab: a dim
// meta header (line# / thread / timestamp / source) followed by the selected
// line's message. XML messages (e.g. FluentControl .ulf records, whose embedded
// CR/LF we strip at parse time) are pretty-printed onto indented lines with
// tag/attribute/value syntax colors, and embedded JSON bodies (REST/HTTP
// payloads) likewise with key/string/number syntax colors; everything else is
// emitted as a single run that the RichEdit word-wraps. Colors come from the
// active Theme so the detail reads in both light and dark.
//
// Output is an ExportLines (the same styled-run model the clipboard exporters
// use), so the caller turns it into RTF with BuildRtf() and streams it into the
// RichEdit.
#pragma once

#include <string_view>

#include "export/ClipboardExport.h"  // ExportLines
#include "view/Theme.h"

namespace lv {

class StyleTable;  // parse/Tokenizer.h

// `meta` and `msg` are UTF-8. An empty `meta` omits the header line. Non-XML text
// (and any label preceding an XML body) is rendered through the Tokenizer with
// `styles`, so inline Pegasus/Fluent markup shows with its colors and styles.
ExportLines BuildDetailLines(std::string_view meta, std::string_view msg, const Theme& theme,
                             const StyleTable& styles);

}  // namespace lv
