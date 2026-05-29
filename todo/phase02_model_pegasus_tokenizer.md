# Phase 2 — Model + Pegasus parser + Tokenizer

**Status:** done (2026-05-29)

## Outcome
Built `src/parse/{Style,Tokenizer,Crc32,PegasusParser}` + `src/model/LogModel`,
plus a console probe (`lv_probe`, CMake target). Verified against
`log-samples\Pegasus_2026.05.28-20.40.10#001.log`: 8359 lines, **CRC 8359/8359
ok**, 45 threads (with `<threaddef>` names like Shutdown/GarbageCleanup), 15
styles; tokenizer splits `<nok>`/`<note>`/`<mark>…<clear>` runs correctly and
keeps the profiler float as plain text. Lines whose message contains `" : "`
(e.g. "CPU Brand : Intel…") are not mis-split (first-separator + fixed offsets).


## Goal
Load a Pegasus/Gemini/EVOware log into an in-memory model and tokenize messages
into styled runs. STL only — no `DataStore`.

## Components
- `model/LogLine` — POD: thread id, timestamp, message span (offset+len into a
  backing buffer), resolved style id set, `crcOk`, source line number.
- `model/LogModel` — owns `std::vector<LogLine>` + backing char buffer; thread
  table (id↔name, visible), style table (name↔resolved style, visible/ignore);
  `visible[]` index vector + `applyFilter()`.
- `parse/PegasusParser` — parse `thread : yyyy.mm.dd-hh:mm:ss.zzz : message`;
  strip leading profiler float; validate `STX`+crc8+`ETX` trailer (flag bad
  lines); detect Gemini/EVOware via version banner.
- `parse/Tokenizer` — message → runs `{text, fg, bg, bold/italic/underline,
  isCtrlChar}`. Handles named styles, `<color=>`/`<background=>`/`<style=>`/
  `<font=>` (+ resets), `<#nnn>`/`<chr=nnn>`, `<logstyledef>`. Records the style
  id set per line for Phase 5 filtering.

## Reference
- Legacy `Main.cpp`: `LoadLogFile`, `AddEntry`, `FormatMessage`, `CreateLogStyles`.
- Sample: `log-samples\Pegasus_2026.05.28-20.40.10#001.log`.

## Done criteria
- Parse the sample; line count + a spot-checked timestamp/thread/message correct.
- CRC-bad lines flagged.
- Tokenizer unit-checked on a few tagged messages.
