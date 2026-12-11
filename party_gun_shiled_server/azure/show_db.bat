@echo off
rem ========================================
rem  PARTY GUN SHIELD: look at the MySQL records on the Azure VM.
rem  Double-click this. It logs in with the SSH key (no password) and shows:
rem    1) recent sessions (who joined when, from which private / global address)
rem    2) players (by PC id, how many visits)
rem    3) recent matches and each player's results
rem  Shown with Japanese table and column names (views in mysql\views_ja.sql), times in Japan time.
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

rem Send the viewer script (Japanese views) and run it on the VM. The SQL and Japanese text live in mysql\show_db.sh.
scp -q -i "%KEY_FILE%" -o ConnectTimeout=15 "%~dp0mysql\show_db.sh" azureuser@%AZURE_HOST%:~/pgs_db/show_db.sh
ssh -t -i "%KEY_FILE%" -o ConnectTimeout=15 azureuser@%AZURE_HOST% "bash ~/pgs_db/show_db.sh"

echo.
pause
