# lv_report + MCP — headless log overview for Claude (plan, 2026-10-07)

Goal: a fast **overview of a Pegasus (or any supported) log before digging deeper** — what an
LLM agent needs instead of grepping a 120k-line / 15 MB log blind. Reuse LogView's core so the
report and the GUI never disagree. Requested by RK; MCP module is part of the same work.

## Why
Today Claude greps `tests done,`, `<nok>failed`, hand-built time windows. That only finds what
it already knows to look for. LogView already computes activity, tag summary, top messages
(Drain) and anomalies (rare / silence gap / late first appearance / run-length outlier).

## What exists (reuse, do not copy)
- `LOGVIEW_CORE_SOURCES` (CMakeLists.txt) is GUI-free: parsers + `Detect`, `LogModel`, `Tokenizer`,
  `Drain`, `analysis/Anomaly.*`, `Search`, `Zip`, `LogTimeRange`. `lv_probe` (src/tools/probe.cpp)
  already builds headless from it — use it as the template.
- GUI-bound and to be MOVED to `analysis/` (pure functions, GUI calls them afterwards):
  `MainWindow::RebuildActivity` (bucket width choice, per-source histogram, `PlausibleTsKey`),
  `MainWindow::RebuildTagChart` (lines per tag), the top-list part of `RebuildTopList`
  (ranking from Drain clusters), and whatever `RebuildAnomalies` prepares for `DetectAnomalies`.
- `src/io/json.hpp` (nlohmann) already in the tree.

## Steps
1. **Extract analytics** into `src/analysis/` (`Activity.*`, `TagCount.*`, `TopTemplates.*`);
   MainWindow calls them; GUI unchanged (light theme pixel-stable). Verify with lv_probe + GUI smoke.
2. **`lv_report.exe`** (new target, src/tools/report.cpp, core sources, static link like lv_probe):
   `lv_report <file|folder> [--json] [--from hh:mm:ss] [--to hh:mm:ss] [--thread N] [--top 30]`
   Sections: overview (format, span, lines, sources, threads+counts) · activity (buckets, gaps,
   bursts) · severity per thread (counts, first/last with line#) · tags · top templates (count, %,
   first line#) · anomalies (kind, reason, line#, time) · **Pegasus extras**: unit-test tally
   (`tests done,`), failed cases (`testing <clear>… <nok>failed` + the quoted source line + file/line
   that follow), CodeGuard results (`Additional handle`, thread count). Markup stripped
   (PlainPreview). Every list capped. Works on UNC paths (\\alnitak\builds\…) and .zlf.
3. **MCP mode** `lv_report --mcp`: stdio JSON-RPC (MCP protocol: initialize, tools/list,
   tools/call), json.hpp. Keep parsed models cached by path+mtime+size (LRU, a few files) so
   follow-up queries are instant. Tools: `log_overview(path)`, `log_anomalies(path, scope)`,
   `log_top(path, severity, n)`, `log_window(path, from, to, filter, page)`,
   `log_template_lines(path, templateId, n)`, `log_tests(path)`, later `log_diff(a, b)`
   (roadmap #5 phase B, todo/anomaly-and-diff-design.md). Register in Claude Code via
   `claude mcp add logview -- D:\Projects\LogView\build\mingw-x64\bin\lv_report.exe --mcp`
   (or the project .mcp.json of D:\PP\DriverFramework33).
4. **`build_gcc.bat`** builds `--target LogView lv_probe lv_report` (today: LogView only, line 32);
   note CLAUDE.md says calling it via `cmd /c` from bash only prints the banner — run the cmake
   commands directly from bash.
5. Docs: CLAUDE.md architecture + Verification sections, ReadMe usage.

## Verification
- `lv_report` on every `log-samples/` file and on a real build-server log, e.g.
  `\\alnitak\builds\DriverFramework\log\feature\17461_FlowPilot\Pegasus_2026.10.07-11.55.30#001.log`
  (4723 tests, 1 failed: CodeGuard "Additional handle" tcpSocketConnection) — the report must show
  that failure, its thread and line number without any grep.
- MCP: drive tools/list + tools/call over stdio from a small Python stdlib script; time the
  second call on the same file (cache) vs the first.

## Status (2026-10-07): steps 1-5 done, not committed
- Step 1: `analysis/Analytics.*` (+ `io/LogFiles.h` for FamilyKey/ParseUserTime); MainWindow calls
  it. lv_probe output byte-identical on all samples; GUI smoke ok.
- Deviation: `io/json.hpp` is SimpleJSON (sorted keys, 32-bit ints), not nlohmann -> new
  `io/Json.*` (ordered, int64, strict parser) for report/.
- Extensions beyond the plan: rare errors (error templates seen <= 2x), example line for
  mostly-`<*>` templates, failed-test context (thread's lines since its previous result — gives
  the root cause), slowest tests, activity bursts, `log_find` (find-all) + `log_find_in_files`
  + `log_list` MCP tools, CLI `--find`.
- PatMatch fix: leading-`*` glob no longer rescans every start offset (find-all glob on a
  105k-line log 2.4 s -> 0.2 s, same hits; also speeds up the GUI).
- MCP registered at user scope: `build\mcp\lv_report.exe --mcp` (build_gcc.bat refreshes it).
- Rare errors are now also a detector kind (`AnomalyFinding::Kind::RareError`) → GUI Anomalies
  tab shows them with a red `error` chip; lv_probe prints `[err ]`.
- Open: `log_diff(a, b)` (roadmap #5 phase B).
- Standing rule (RK): when a real issue turns up that the analyser did not flag but should
  have, add a detector in `src/analysis/` (GUI + lv_report/MCP both get it), verified on the
  log that exposed the miss.
