# Phase 8 — FluentControl ULF parser + auto-detect

**Status:** done (2026-05-29)

## Outcome
`src/parse/FluentUlfParser.{h,cpp}` + `src/parse/Detect.{h,cpp}` (auto-detect
used by app + probe). A tolerant **record scanner** finds each `<Log ...>`,
scans the start tag honoring quoted attributes to find its end, and handles
both self-closing `/>` records and **multi-line records** with
`<LocalizedText>` / `<Exception><![CDATA[..]]></Exception>` / `<ThreadId>`
children (closing at `</Log>`). Extracts TimeStamp, Channel, Type, Severity,
Message; decodes XML entities (`&lt;`→`<`, numeric `&#..;`); leaves `{0D}{0A}`
literal; appends collapsed Exception text to error messages.

Channel → thread (display name strips the `Tecan/` prefix). Severity/Type →
named style prefix (`<error>`/`<warning>`/`<debug>`/`<note>`/`<web>`) so lines
are colored **and** filterable in the Tags panel.

Verified on `log-samples\LogFile 2018-08-07 11.52.57.669.ulf` (5 MB): detected
as ULF, 17376 records, 103 channels, styles NOTE 3615 / DEBUG 5211 / WEB 25 /
WARNING 86 / ERROR 12 (match the Type/Severity counts), entity decode + filter
verified; GUI screenshot confirms rendering. Real schema was richer than the
plan assumed (severities Debug/Info too; multi-line exception records).

## Note
Line numbers are sequential record numbers (not the FluentControl MsgID).

## Goal
Support FluentControl `.ulf` XML logs alongside Pegasus/EVOware.

## Format (from `log-samples\LogFile 2018-08-07 11.52.57.669.ulf`)
```xml
<xmllog>
 <Log MsgID="760577" TimeStamp="2018-08-07 11:52:57.670"
      Channel="Tecan/Pegasus/IT:Torrey_Pines_1.serialPort"
      Type="GeneralMessage" Severity="Normal" Message="RIC20 interrupt received: 23.2 " />
```
- One `<Log/>` per line under `<xmllog>` root.
- Map: `Channel` → thread/lane; `Type` (GeneralMessage|Note|WebInfo|…) +
  `Severity` (Normal|Warning|Error) → style.
- `Message` is XML-escaped (`&lt;BR&gt;`) and uses `{0D}{0A}` control notation.

## Approach
- Parse **line-by-line, tolerantly** (not a strict DOM load): ~5 MB files, must
  stream/follow-tail, and a crashed FluentControl may leave the file unterminated.
- Decode XML entities + `{0D}{0A}`-style control tokens.
- `parse/ILogParser` interface + auto-detection: sniff first lines
  (`<xmllog`/`<Log ` → ULF; banner or `thread : ts : msg` → Pegasus).

## Done criteria
- Load the sample; channels listed; Type/Severity map to styles; entities decode.
