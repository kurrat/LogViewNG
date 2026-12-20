// Analysis report export (⋯ → Export analysis report): a self-contained HTML
// page with the overview, anomalies, operations, unit tests, top messages and
// tag counts of the current (visible) view — something to attach to a ticket
// or mail. The host fills plain-text sections; this only lays them out.
#pragma once

#include <string>
#include <vector>

namespace lv {

struct ReportTable {
    std::string title;                           // section heading
    std::string note;                            // dim line under the heading (may be empty)
    std::vector<std::string> columns;            // header cells
    std::vector<int> numeric;                    // column indices to right-align
    std::vector<std::vector<std::string>> rows;  // UTF-8 cells
    std::vector<int> alertRows;                  // row indices drawn in the error color
};

struct ReportDoc {
    std::string title;                                    // page title / heading
    std::vector<std::pair<std::string, std::string>> facts;  // overview key/value pairs
    std::vector<ReportTable> tables;
};

std::string BuildReportHtml(const ReportDoc& doc);

}  // namespace lv
