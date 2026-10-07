// lv_report --mcp: stdio Model Context Protocol server over report/Report.h.
#pragma once

namespace lv::report {

// Serve MCP JSON-RPC on stdin/stdout until stdin closes. Returns the exit code.
int RunMcp();

}  // namespace lv::report
