@echo off
rem ========================================
rem  PARTY GUN SHIELD server startup script (Gantt No.114)
rem  Double-click this to start the server.
rem
rem  NOTE: this file is kept ASCII-only on purpose. This machine's cmd.exe
rem  does not honor a UTF-8 BOM, and "chcp 65001" mid-script does not
rem  retroactively affect how cmd parses the REST of the script (it seems
rem  to read the whole file using the codepage active at launch). Mixing
rem  UTF-8 Japanese text into the .bat itself corrupted line breaks and
rem  broke parsing. The server .exe prints its own Japanese text fine
rem  (it calls SetConsoleOutputCP(CP_UTF8) itself), so this wrapper stays
rem  English-only and lets the exe do the Japanese output.
rem ========================================

rem Run from this script's own folder, regardless of where it's launched from
cd /d "%~dp0"

rem Distribution build should be Release (Debug always uses the fixed "TEST"
rem room code - see GameServer.cpp::GenerateRoomCode())
set EXE_PATH=x64\Release\party_gun_shiled_server.exe

if not exist "%EXE_PATH%" (
    echo [ERROR] Server executable not found: %EXE_PATH%
    echo Build the Release configuration first.
    echo.
    pause
    exit /b 1
)

echo Starting the server...
echo The server window shows the room code - share it with whoever you're playing with.
echo Closing the server window stops the server.
echo.

"%EXE_PATH%"

rem Keep the window open after the exe exits (crash, port bind failure, etc.)
rem so the error message doesn't flash and disappear before it can be read
echo.
echo Server stopped.
pause
