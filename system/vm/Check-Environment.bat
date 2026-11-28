@echo off
setlocal
title Newlyago - environment check
echo ================================================================
echo   Newlyago OS 3.5.2  -  environment check
echo ================================================================
echo.

set "QEMU=%ProgramFiles%\qemu\qemu-system-x86_64.exe"
if exist "%QEMU%" goto q
echo [FAIL] QEMU not found. Install:  winget install SoftwareFreedomConservancy.QEMU
goto img

:q
echo [OK]   QEMU: %QEMU%
"%QEMU%" --version

:img
echo.
set "IMG=%~dp0..\build\newlyago-3.5.2-x64.img"
if exist "%IMG%" goto ok2
echo [FAIL] image missing - run: python src\build.py
goto hdd

:ok2
echo [OK]   image: %IMG%

:hdd
echo.
if exist "%~dp0newlyago-hdd.img" echo [OK]   virtual hard disk present
if not exist "%~dp0newlyago-hdd.img" echo [INFO] no virtual hard disk yet
echo.
echo Run Start-Newlyago.bat, then press 2 at the boot menu for the desktop.
pause
endlocal
