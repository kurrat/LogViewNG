lv_report @VERSION@ - LogViewNG's log analysis without the window

One program, two uses:
- on the command line it prints an overview of a log: errors, anomalies,
  slow operations, unit tests, top messages, activity;
- as an MCP server it lets an AI assistant (Claude Code, Claude Desktop, ...)
  ask those questions itself instead of reading the raw log.

It reads the same formats as LogViewNG (Pegasus, EVOware/Gemini, FluentControl
.ulf/.zlf, Director/FlowPilot, BioNex, Zed, BuildMonitor, Nimbra, Apache, nginx,
IIS, syslog, JSON lines, logfmt, Android logcat, Windows .evtx, any text with a
date and time in front), also zipped (.zip, .gz). It only reads logs and never
changes them. Requires Windows 10/11, 64-bit.

Use as an MCP server
--------------------
Unzip lv_report.exe to a folder where it can stay, e.g. C:\Tools\lv_report.

Claude Code:
  claude mcp add logview --scope user -- C:\Tools\lv_report\lv_report.exe --mcp

Claude Desktop and other MCP clients - add this to the client's config file:
  {
    "mcpServers": {
      "logview": {
        "command": "C:\\Tools\\lv_report\\lv_report.exe",
        "args": ["--mcp"]
      }
    }
  }

Then ask, for example: "What went wrong in C:\Logs\run.log?"

PRIVACY: the server runs on your PC and sends nothing anywhere by itself. But
what it answers - including log lines - goes to your AI assistant, and from
there to the assistant's provider. Check that this is allowed before you use it
on logs with customer, patient or company data.

Use on the command line
-----------------------
  lv_report run.log                         overview of one log
  lv_report a.log b.log                     several logs merged by time
  lv_report run.log --from 10:00 --to 10:15 only this time window
  lv_report run.log --section operations    only one section (JSON)
  lv_report run.log --find "timeout|abort"  search with a regular expression
  lv_report run.log --json                  everything as JSON
  lv_report --help                          all options

More: https://github.com/kurrat/LogViewNG

License
-------
lv_report is part of LogViewNG. Freeware for private and commercial use,
provided "as is", without warranty of any kind. See License.txt.

(c) 2026 Roger Kurrat
