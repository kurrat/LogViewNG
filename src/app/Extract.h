// Data extraction from log messages with an inner payload (ULF/XML records,
// or any format via regex). The user defines named fields on the Extract tab;
// each field's rule pulls one value out of a line's raw message, and the canvas
// shows the values in extra columns on the right.
//
// Rule syntax (kept simple on purpose; shown as a hint in the field editor):
//   Element         -> text of the first <Element>…</Element> in the message
//   Element@attr    -> value of attr on the first <Element …> start tag
//   @attr           -> value of the first attr="…" on any tag in the message
//   re:pattern      -> regex over the raw message; the first capture group
//                      (or the whole match when the pattern has no group)
// Element/attribute names match case-insensitively.
#pragma once

#include <regex>
#include <string>
#include <string_view>
#include <vector>

namespace lv {

struct ExtractField {
    std::wstring name;   // column label
    std::wstring rule;   // see syntax above
    int width = 14;      // column width in character cells (canvas-resizable)
};

// A compiled rule: compile once, extract per line. extract() returns "" when
// the rule finds nothing in the message.
class FieldExtractor {
public:
    void compile(const ExtractField& f);
    std::string extract(std::string_view msg) const;

private:
    enum Kind { Elem, Attr, AnyAttr, Rx } kind_ = Elem;
    std::string elem_;   // element name (Elem/Attr)
    std::string attr_;   // attribute name (Attr/AnyAttr)
    std::regex re_;      // compiled pattern (Rx)
    bool reOk_ = false;
};

}  // namespace lv
