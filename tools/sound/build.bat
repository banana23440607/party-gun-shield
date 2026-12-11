@echo off
rem Build the sound synthesizer (tools\sound\SoundSynth.cpp) and write the BGM and SE into party_gun_shiled\Assets\Sound.
rem Needs Visual Studio (C++). Just run this file.
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -property installationPath`) do set "VSDIR=%%i"
rem (vcvars64.bat may print "vswhere.exe is not recognized" from inside; it is harmless)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist bin mkdir bin
cl /nologo /O2 /std:c++20 /EHsc /utf-8 /W4 SoundSynth.cpp /Fo:bin\ /Fe:bin\SoundSynth.exe || exit /b 1
bin\SoundSynth.exe "%~dp0..\..\party_gun_shiled\Assets\Sound" || exit /b 1
echo done