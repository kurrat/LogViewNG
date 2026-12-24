@echo off
setlocal EnableExtensions
REM ===========================================================================
REM  Build the new LogView (MinGW-w64 / UCRT64, GCC) standalone exes.
REM  Output: build\mingw-x64\bin\LogView.exe, lv_probe.exe, lv_report.exe
REM  lv_report.exe is also copied to build\mcp\ - the copy the Claude Code MCP
REM  server runs, so a running server never locks the build output.
REM
REM  The legacy C++Builder project (LogView.cbproj) is unrelated and is NOT
REM  built here.
REM ===========================================================================

set "MSYS_BIN=C:\msys64\ucrt64\bin"
if not exist "%MSYS_BIN%\g++.exe" (
  echo ERROR: MinGW-w64 UCRT64 toolchain not found at "%MSYS_BIN%".
  echo Install MSYS2 + mingw-w64-ucrt-x86_64-{gcc,cmake,ninja} or edit MSYS_BIN.
  exit /b 1
)
set "PATH=%MSYS_BIN%;%PATH%"

REM Run from this script's own folder so the relative build dir resolves.
pushd "%~dp0"

echo === Configuring (CMake preset: mingw-x64) ===
cmake --preset mingw-x64
if errorlevel 1 (
  echo.
  echo CONFIGURE FAILED.
  popd & exit /b 1
)

echo.
echo === Building LogView, lv_probe, lv_report, lv_tests ===
cmake --build build/mingw-x64 --target LogView lv_probe lv_report lv_tests
if errorlevel 1 (
  echo.
  echo BUILD FAILED.
  popd & exit /b 1
)

echo.
for %%E in (LogView lv_probe lv_report) do (
  if not exist "build\mingw-x64\bin\%%E.exe" (
    echo MISSING: build\mingw-x64\bin\%%E.exe
    popd & exit /b 1
  )
)
if not exist "build\mcp" mkdir "build\mcp"
REM A running server locks its exe against overwriting, not against renaming: it is
REM moved aside and goes on as it is, and the next one started is the new one.
del /q "build\mcp\lv_report.old*.exe" >nul 2>nul
copy /y "build\mingw-x64\bin\lv_report.exe" "build\mcp\lv_report.exe" >nul 2>nul
if errorlevel 1 (
  move /y "build\mcp\lv_report.exe" "build\mcp\lv_report.old%RANDOM%.exe" >nul
  copy /y "build\mingw-x64\bin\lv_report.exe" "build\mcp\lv_report.exe" >nul
  if errorlevel 1 (
    echo WARNING: build\mcp\lv_report.exe could not be replaced.
  ) else (
    echo NOTE: an MCP session still runs the old lv_report.exe.
    echo       Reconnect logview ^(/mcp in Claude Code^) to use the new one.
  )
)
echo === SUCCESS: build\mingw-x64\bin\LogView.exe, lv_probe.exe, lv_report.exe ===

popd
endlocal
exit /b 0
