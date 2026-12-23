@echo off
rem Build dist\StockLens.exe with g++ (C++17, Win32, no runtime).
setlocal
cd /d "%~dp0"
if not exist dist mkdir dist
windres native\app.rc -O coff -o native\app.res --include-dir native
if errorlevel 1 goto fail
g++ -std=c++17 -O2 -Wall -municode -mwindows -static -s -o dist\StockLens.exe ^
  native\ui.cpp native\analysis.cpp native\sim.cpp native\report.cpp native\net.cpp native\sources.cpp native\app.res ^
  -lwinhttp -lcomctl32 -lgdi32 -luser32 -lshell32 -lole32 -loleaut32 -ladvapi32 -lcomdlg32
if errorlevel 1 goto fail
del native\app.res >nul 2>nul
echo Built dist\StockLens.exe
exit /b 0
:fail
del native\app.res >nul 2>nul
echo Build failed.
exit /b 1
