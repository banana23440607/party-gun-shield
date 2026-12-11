@echo off
rem ========================================
rem  PARTY GUN SHIELD: open the server window in watch mode and show the
rem  Azure server (no launcher needed). Double-click this.
rem  It does not start a server here; it only watches the one on Azure.
rem  Needs watch_key.txt (the same key as the Azure server) next to the exe.
rem  ASCII-only on purpose (see start_server.bat).
rem ========================================

cd /d "%~dp0"

set EXE_PATH=x64\Release\party_gun_shiled_server.exe
set AZURE_HOST=20.194.224.87

if not exist "%EXE_PATH%" (
    echo [ERROR] Server executable not found: %EXE_PATH%
    echo Build the Release configuration first.
    echo.
    pause
    exit /b 1
)

if not exist "x64\Release\watch_key.txt" (
    echo [NOTE] watch_key.txt was not found next to the exe.
    echo The window will open, but the Azure server will not send anything without the key.
    echo.
    pause
)

start "" "%EXE_PATH%" --watch %AZURE_HOST%
