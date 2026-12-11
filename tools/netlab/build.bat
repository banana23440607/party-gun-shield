@echo off
chcp 65001 >nul
rem 計測の道具(LagProxy・NetTraceAnalyze)をビルドする。Visual Studio 2026(C++)が入っていれば、このファイルを実行するだけ
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VSDIR=%%i"
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist bin mkdir bin
cl /nologo /O2 /std:c++20 /EHsc /utf-8 /W4 LagProxy.cpp /Fo:bin\ /Fe:bin\LagProxy.exe || exit /b 1
cl /nologo /O2 /std:c++20 /EHsc /utf-8 /W4 NetTraceAnalyze.cpp /Fo:bin\ /Fe:bin\NetTraceAnalyze.exe || exit /b 1
echo ビルドできた: %~dp0bin
