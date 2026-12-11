@echo off
rem ========================================
rem  PARTY GUN SHIELD: look inside the Azure Linux server.
rem  Double-click this. It logs in with the SSH key (no password) and shows:
rem    1) which Linux it is (Ubuntu version, kernel, CPU type, cores, memory)
rem    2) that the game server service is running (systemd)
rem    3) the server log, live (Ctrl+C to stop, then close the window)
rem  Needs the SSH key that created the VM: %USERPROFILE%\.ssh\id_rsa
rem  ASCII-only on purpose (see start_server.bat).
rem ========================================

chcp 65001 > nul
set AZURE_HOST=20.194.224.87
set KEY_FILE=%USERPROFILE%\.ssh\id_rsa

if not exist "%KEY_FILE%" (
    echo [ERROR] SSH key not found: %KEY_FILE%
    echo This PC cannot log in to the Azure server.
    echo.
    pause
    exit /b 1
)

ssh -t -i "%KEY_FILE%" -o ConnectTimeout=15 azureuser@%AZURE_HOST% "echo; echo '=== OS ==='; grep PRETTY_NAME /etc/os-release; uname -srm; echo \"CPU cores: $(nproc)\"; free -h | head -2; uptime -p; echo; echo '=== game server (systemd: partygun) ==='; systemctl status partygun --no-pager | head -6; echo; echo '=== server log (live, Ctrl+C to stop) ==='; journalctl -u partygun -n 25 -f -o cat"

echo.
pause
