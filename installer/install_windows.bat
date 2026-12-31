@echo off
rem Ys Seven for the MiSTer: installer for Windows 10 and 11. Double-click, or drop your ISO on this file.
rem Fetches Python for itself (tools\, nothing is installed on the system) and starts files\pc.py.
setlocal DisableDelayedExpansion
title Ys Seven for the MiSTer
set "D=%~dp0"
set "S=%SystemRoot%\System32"
set "A=x86_64"
if /i "%PROCESSOR_ARCHITECTURE%"=="ARM64" set "A=aarch64"
set "P=%D%tools\python-%A%-windows"
if exist "%P%\ok" goto run
for /f "usebackq tokens=1-3" %%a in ("%D%files\downloads.txt") do if "%%a"=="python-%A%-windows" (set "U=%%b" & set "H=%%c")
if not exist "%P%" mkdir "%P%" || goto bad
echo Downloading Python for the installer (about 20 MB) from github.com/astral-sh
"%S%\curl.exe" -fL --retry 3 -o "%P%\p.tar.gz" "%U%" || (echo The download did not work. Is the PC online? & goto bad)
"%S%\certutil.exe" -hashfile "%P%\p.tar.gz" SHA256 | "%S%\findstr.exe" /i /c:"%H%" >nul || (echo The downloaded file is not the expected one. Start the installer again. & goto bad)
"%S%\tar.exe" -xzf "%P%\p.tar.gz" -C "%P%" || goto bad
del "%P%\p.tar.gz"
type nul > "%P%\ok"
:run
"%P%\python\python.exe" "%D%files\pc.py" %1
set "R=%errorlevel%"
if not defined YS7_NOPAUSE pause
exit /b %R%
:bad
if not defined YS7_NOPAUSE pause
exit /b 1
