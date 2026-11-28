@echo off
setlocal
title Newlyago OS 4.4.0 (x86-64)
cd /d "%~dp0"

set "QEMU=%ProgramFiles%\qemu\qemu-system-x86_64.exe"
if not exist "%QEMU%" set "QEMU=qemu-system-x86_64"

set "IMG=%~dp0..\build\newlyago-4.4.0-x64.img"
if not exist "%IMG%" goto noimage

echo Starting Newlyago OS 4.4.0 (64-bit kernel) ...
echo   image: %IMG%
echo   serial log: %TEMP%\newlyago64.log
echo.

"%QEMU%" -name "Newlyago 4.4.0 x64" -m 128 -vga std -rtc base=localtime ^
  -netdev user,id=net0 -device rtl8139,netdev=net0 ^
  -drive "file=%IMG%,format=raw,if=ide" -boot c ^
  -serial "file:%TEMP%\newlyago64.log"
if errorlevel 1 goto fail
goto end

:noimage
echo [ERROR] image missing: %IMG%
echo Build it with:  python src64\build64.py
pause
goto end

:fail
echo.
echo [ERROR] QEMU could not be started.
pause

:end
endlocal
