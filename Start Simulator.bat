@echo off
setlocal
cd /d "%~dp0" || exit /b 1

wsl -- sh -c "make niit-os-gui && exec ./niit-os-gui"
if errorlevel 1 (
    echo.
    echo The graphics simulator could not start. See the WSL and Raylib setup in README.md.
    pause
    exit /b 1
)
