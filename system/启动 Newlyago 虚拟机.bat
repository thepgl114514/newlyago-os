@echo off
setlocal EnableDelayedExpansion
title Newlyago OS - launcher
cd /d "%~dp0"

set "QEMU=%ProgramFiles%\qemu\qemu-system-x86_64.exe"
if not exist "%QEMU%" set "QEMU=%ProgramFiles(x86)%\qemu\qemu-system-x86_64.exe"
if not exist "%QEMU%" set "QEMU=qemu-system-x86_64"

rem pick the newest 64-bit image (names sort by version)
set "IMG64="
for /f "delims=" %%f in ('dir /b /o-n "%~dp0build\newlyago-*-x64.img" 2^>nul') do (
    if not defined IMG64 set "IMG64=%~dp0build\%%f"
)
set "IMG32=%~dp0build\newlyago-2.2.1.img"

echo ================================================================
echo   Newlyago OS - launcher
echo ================================================================
echo.
if defined IMG64 (
    echo   [1] 64-bit kernel  ^(shell + browser^)
    echo       image: %IMG64%
) else (
    echo   [1] 64-bit kernel  - no image found
)
if exist "%IMG32%" echo   [2] 2.2.1  32-bit kernel  ^(graphical desktop^)
echo   [3] Install 2.2.1 to a virtual hard disk
echo   [4] Check environment
echo.
set "CHOICE="
set /p "CHOICE=Choose [1]: "
if not defined CHOICE set "CHOICE=1"

if "%CHOICE%"=="1" goto v64
if "%CHOICE%"=="2" goto v32
if "%CHOICE%"=="3" goto inst
if "%CHOICE%"=="4" goto check
goto v64

:v64
if not defined IMG64 goto noimg
echo Starting 64-bit kernel ...
"%QEMU%" -name "Newlyago x64" -m 128 -vga std -rtc base=localtime ^
  -netdev user,id=net0 -device rtl8139,netdev=net0 ^
  -drive "file=%IMG64%,format=raw,if=ide" -boot c
goto end

:v32
if not exist "%IMG32%" goto noimg32
echo Starting Newlyago 2.2.1 ...
"%QEMU%" -name "Newlyago 2.2.1" -m 128 -vga std -rtc base=localtime ^
  -netdev user,id=net0 -device rtl8139,netdev=net0 ^
  -drive "file=%IMG32%,format=raw,if=ide" -boot c
goto end

:inst
call "%~dp0vm\Install-To-VM-Disk.bat"
goto end

:check
call "%~dp0vm\Check-Environment.bat"
goto end

:noimg
echo [ERROR] no 64-bit image found in build\
echo Build it with:  python src64\build64.py
pause
goto end

:noimg32
echo [ERROR] missing image: %IMG32%
pause
goto end

:end
endlocal
