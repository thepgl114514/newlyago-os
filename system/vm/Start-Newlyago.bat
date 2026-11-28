@echo off
setlocal
title Newlyago OS 2.2.1
cd /d "%~dp0"

set "QEMU=%ProgramFiles%\qemu\qemu-system-x86_64.exe"
if not exist "%QEMU%" set "QEMU=%ProgramFiles(x86)%\qemu\qemu-system-x86_64.exe"
if not exist "%QEMU%" set "QEMU=qemu-system-x86_64"

set "IMG=%~dp0..\build\newlyago-2.2.1.img"
if not exist "%IMG%" goto noimage

echo Starting Newlyago OS 2.2.1 in QEMU ...
echo   image: %IMG%
echo   boot menu: 1 = FlashShell (text), 2 = Desktop (GUI)
echo.

"%QEMU%" -name "Newlyago OS 2.2.1" -m 128 -vga std -rtc base=localtime -netdev user,id=net0 -device rtl8139,netdev=net0 -drive "file=%IMG%,format=raw,if=ide" -boot c
if errorlevel 1 goto fail
goto end

:noimage
echo [ERROR] System image not found: %IMG%
pause
goto end

:fail
echo.
echo [ERROR] QEMU could not be started.
echo Install with:  winget install SoftwareFreedomConservancy.QEMU
pause

:end
endlocal
