@echo off
rem ========================================
rem  PARTY GUN SHIELD: look at the MySQL records on the Azure VM in the web browser.
rem  Double-click this. It logs in with the SSH key (no password), takes out the records
rem  (Japanese views in mysql\views_ja.sql) and opens them as a page with tabs, sorting and a filter.
rem  The page is written to %LOCALAPPDATA%\PartyGunShield\db_view.html only (it has addresses, it is not uploaded).
rem  The work is done in show_db_web.ps1. show_db.bat still shows the same records in the console.
rem  ASCII-only on purpose (see start_server.bat).
rem ========================================

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0show_db_web.ps1"
