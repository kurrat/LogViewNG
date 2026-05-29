@echo off
setlocal EnableExtensions
REM ===========================================================================
REM  Build the new LogView (MinGW-w64 / UCRT64, GCC) standalone exe.
REM  Output: build\mingw-x64\bin\LogView.exe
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
echo === Building LogView ===
cmake --build build/mingw-x64 --target LogView
if errorlevel 1 (
  echo.
  echo BUILD FAILED.
  popd & exit /b 1
)

echo.
if exist "build\mingw-x64\bin\LogView.exe" (
  echo === SUCCESS: build\mingw-x64\bin\LogView.exe ===
) else (
  echo MISSING: build\mingw-x64\bin\LogView.exe
  popd & exit /b 1
)

popd
endlocal
exit /b 0
