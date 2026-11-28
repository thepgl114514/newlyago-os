@echo off
setlocal
title Newlyago 1.1.0 - boot disk maker
cd /d "%~dp0"

echo ================================================================
echo   Newlyago OS 1.1.0  -  boot disk maker
echo ================================================================
echo   Choose the USB stick by its number. EVERYTHING on it is erased.
echo ================================================================
echo.

python "%~dp0Newlyago-DiskMaker.py" list
echo.
set /p DISK=Enter disk number to write Newlyago to (empty = cancel): 
if "%DISK%"=="" goto end

echo.
echo Requesting administrator rights ...
powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath 'python' -ArgumentList '\"%~dp0Newlyago-DiskMaker.py\" write %DISK%'"
echo.
echo A second window was opened with the writer. Confirm there with ERASE.
pause

:end
endlocal
