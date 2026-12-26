cmake_minimum_required(VERSION 3.25)

# ---------------------------------------------------------------------------
#  LogViewNG — modern standalone log viewer (MinGW-w64 / UCRT64 + GCC).
#  This is a brand-new app that lives alongside the legacy C++Builder project
#  in this repo. Build it with `build_gcc.bat` (or `cmake --preset mingw-x64`).
#  Output: build/mingw-x64/bin/LogView.exe
# ---------------------------------------------------------------------------
project(LogViewNG CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)            # -std=gnu++23 (matches Pegasus)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

set(RUNTIME_OUTPUT "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${RUNTIME_OUTPUT}")

# Core (non-UI) sources: model, parsers, tokenizer. Shared by the GUI app and
# the console probe so both link the exact same parsing code.
set(LOGVIEW_CORE_SOURCES
  src/parse/Style.cpp
  src/parse/Tokenizer.cpp
  src/parse/Crc32.cpp
  src/parse/PegasusParser.cpp
  src/parse/FluentUlfParser.cpp
  src/parse/DirectorParser.cpp
  src/parse/BioNexParser.cpp
  src/parse/EVOwareParser.cpp
  src/parse/ZedParser.cpp
  src/parse/BuildMonitorParser.cpp
  src/parse/NimbraParser.cpp
  src/parse/ApacheParser.cpp
  src/parse/W3CParser.cpp
  src/parse/GeneralParsers.cpp
  src/parse/StructuredParser.cpp
  src/parse/EvtxParser.cpp
  src/parse/Detect.cpp
  src/model/LogModel.cpp
  src/model/Drain.cpp
  src/analysis/Anomaly.cpp
  src/analysis/Analytics.cpp
  src/analysis/Operations.cpp
  src/search/PatMatch.cpp
  src/search/Search.cpp
  src/search/FileScan.cpp
  src/export/ClipboardExport.cpp
  src/io/Zip.cpp
  src/io/Decode.cpp
  src/io/LogTimeRange.cpp
  src/app/Bookmarks.cpp
)

add_executable(LogView WIN32)

# Sources are added incrementally as phases land.
target_sources(LogView PRIVATE
  src/main.cpp
  src/app/MainWindow.cpp
  src/app/AboutBox.cpp
  src/app/FilterPanel.cpp
  src/app/GoToBar.cpp
  src/app/SourcePicker.cpp
  src/app/Toolbar.cpp
  src/app/QueryBar.cpp
  src/app/ResultsView.cpp
  src/app/ActivityView.cpp
  src/app/TagChartView.cpp
  src/app/TopView.cpp
  src/app/AnomalyView.cpp
  src/app/OpsView.cpp
  src/app/CommandPalette.cpp
  src/app/HtmlReport.cpp
  src/app/DetailRender.cpp
  src/app/BookmarkDialog.cpp
  src/app/Annotations.cpp
  src/app/Extract.cpp
  src/app/StatusBar.cpp
  src/view/LogView.cpp
  src/logview.rc
  ${LOGVIEW_CORE_SOURCES}
)

target_include_directories(LogView PRIVATE src)

# Console probe (Phase 2 verification harness): parse a log file and print
# stats. Not part of the shipped app.
add_executable(lv_probe src/tools/probe.cpp ${LOGVIEW_CORE_SOURCES})
target_include_directories(lv_probe PRIVATE src)
target_compile_features(lv_probe PRIVATE cxx_std_23)
set_target_properties(lv_probe PROPERTIES CXX_EXTENSIONS ON)
target_link_options(lv_probe PRIVATE -static -static-libgcc -static-libstdc++)
target_link_libraries(lv_probe PRIVATE z)

# Unit tests of the core (tests/unit, doctest in third_party/). Not shipped.
add_executable(lv_tests
  tests/unit/main.cpp
  tests/unit/test_timekey.cpp
  tests/unit/test_detect.cpp
  tests/unit/test_parsers.cpp
  tests/unit/test_text.cpp
  tests/unit/test_model.cpp
  tests/unit/test_decode.cpp
  tests/unit/test_general.cpp
  ${LOGVIEW_CORE_SOURCES})
target_include_directories(lv_tests PRIVATE src third_party tests/unit)
target_compile_features(lv_tests PRIVATE cxx_std_23)
set_target_properties(lv_tests PROPERTIES CXX_EXTENSIONS ON)
target_compile_definitions(lv_tests PRIVATE
  LV_SAMPLES_DIR="${CMAKE_SOURCE_DIR}/tests/samples")
target_compile_options(lv_tests PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_options(lv_tests PRIVATE -static -static-libgcc -static-libstdc++)
target_link_libraries(lv_tests PRIVATE z)

# Headless log overview + MCP server (src/report): same core as the GUI's
# analytics tabs, so the report and the app never disagree.
add_executable(lv_report src/tools/report.cpp src/report/Report.cpp src/report/Mcp.cpp
  src/io/Json.cpp ${LOGVIEW_CORE_SOURCES})
target_include_directories(lv_report PRIVATE src)
target_compile_features(lv_report PRIVATE cxx_std_23)
set_target_properties(lv_report PROPERTIES CXX_EXTENSIONS ON)
target_compile_definitions(lv_report PRIVATE _WIN32_WINNT=0x0A00 UNICODE _UNICODE NOMINMAX)
target_compile_options(lv_report PRIVATE $<$<CONFIG:Release>:-O2> -Wall -Wextra -Wno-unused-parameter)
target_link_options(lv_report PRIVATE -static -static-libgcc -static-libstdc++)
target_link_libraries(lv_report PRIVATE z shell32)

# Windows target version: Windows 10 (Direct2D 1.1 / DirectWrite).
target_compile_definitions(LogView PRIVATE
  _WIN32_WINNT=0x0A00
  WINVER=0x0A00
  UNICODE
  _UNICODE
  NOMINMAX
)

# GCC flags mirroring the Pegasus GCC build where relevant for this GUI app.
target_compile_options(LogView PRIVATE
  $<$<CONFIG:Release>:-O2>
  -fexceptions
  -fno-strict-aliasing
  -ffp-contract=off
  -Wall
  -Wextra
  -Wno-unused-parameter
)

# Standalone: statically link the GCC/libstdc++ runtime so no MSYS2 DLLs are
# needed next to the exe. -mwindows keeps it a GUI subsystem app (no console).
# -municode makes the MinGW CRT call the wide entry point wWinMain.
target_link_options(LogView PRIVATE
  -static
  -static-libgcc
  -static-libstdc++
  -mwindows
  -municode
)

target_link_libraries(LogView PRIVATE
  d2d1          # Direct2D
  dwrite        # DirectWrite
  windowscodecs # WIC (icons/images)
  ole32         # COM / clipboard / drag-drop
  oleaut32
  uuid
  shell32       # drag-and-drop, shell APIs
  comctl32      # common controls
  comdlg32      # file dialogs
  uxtheme       # SetWindowTheme (dark list controls)
  dwmapi        # dark title bar
  user32
  gdi32
  shlwapi
  advapi32      # registry (theme persistence)
  version       # exe version resource (About box)
  z             # zlib (unzip .zlf)
)
