// Format auto-detection: sniff the buffer, pick a parser, and parse into the
// model. Returns the chosen format's display name.
#pragma once

#include <memory>
#include <string_view>

#include "parse/ILogParser.h"

namespace lv {

class LogModel;

// Pick a parser based on a sniff of the buffer head.
std::unique_ptr<ILogParser> MakeParser(std::string_view head);

// Full parse with auto-detected parser; returns the format name.
const char* ParseAuto(std::string_view data, LogModel& model);

}  // namespace lv
