@echo off
setlocal

set "LAUNCHER_DIR=%~dp0out\build\win-amd64-debug"
set "LAUNCHER=%LAUNCHER_DIR%\bfbc2_launcher.exe"

if not exist "%LAUNCHER%" (
    echo BFBC2 Recomp launcher was not found:
    echo   "%LAUNCHER%"
    echo.
    echo Build it with:
    echo   cmake --build --preset win-amd64-debug --target bfbc2_launcher
    exit /b 1
)

start "" /D "%LAUNCHER_DIR%" "%LAUNCHER%"
if errorlevel 1 (
    echo Failed to start the BFBC2 Recomp launcher.
    exit /b 1
)

endlocal
