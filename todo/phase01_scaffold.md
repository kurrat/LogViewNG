# Phase 1 — Scaffold + tracking artifact

**Status:** done (2026-05-29)

## Goal
A new standalone Windows app project living in this repo alongside the legacy
C++Builder files, building an empty Win32 window with the MinGW-w64/UCRT64 + GCC
toolchain — plus this `todo/` tracking dashboard.

## Deliverables
- `CMakeLists.txt` — `LogViewNG` project, `LogView` WIN32 target, C++23
  (`gnu++23`), `-O2 -fno-strict-aliasing -ffp-contract=off`, static-linked runtime
  (`-static -static-libgcc -static-libstdc++ -mwindows`), Direct2D/DirectWrite +
  shell/COM libs.
- `CMakePresets.json` — `mingw-x64` preset (Ninja, UCRT64 compilers).
- `build_gcc.bat` — mirrors Pegasus; configures + builds; output
  `build/mingw-x64/bin/LogView.exe`.
- `src/main.cpp` — window class, message pump, placeholder paint.
- `todo/overview.html` + per-phase `.md` notes.

## Done criteria
- `build_gcc.bat` produces `build/mingw-x64/bin/LogView.exe`.
- Launching it shows a window; closing it exits cleanly.
- No external DLLs required next to the exe.

## Notes
- Toolchain confirmed at `C:\msys64\ucrt64\bin` (gcc, g++, ninja, cmake, windres).
- `build/` should be git-ignored (add to `.gitignore`).
